#include "panel.h"
#include "sessionpipe.h"
#include <QClipboard>
#include <QCoreApplication>
#include <QDebug>
#include <QFont>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickStyle>
#include <QQuickWindow>
#include <array>
#include <stop_token>
#include <utility>
import reliquary.jobs;
import reliquary.settings;
import reliquary.activation;
import multitap.setup;

QString Panel::normalize(const QString &s)
{
    auto result = s.normalized(QString::NormalizationForm_D).toCaseFolded();
    result.removeIf([](QChar c) { return c.category() == QChar::Mark_NonSpacing; });
    return result;
}

QString Panel::normalized(const QString &s) const
{
    return normalize(s);
}

void Panel::configureUi()
{
    QCoreApplication::setOrganizationName("multitap");
    QCoreApplication::setApplicationName("multitap");
    QGuiApplication::setApplicationDisplayName("Multitap");
    QGuiApplication::setDesktopFileName("multitap");
    QQuickStyle::setStyle("Basic");
    QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
    // A translucent surface can move between outputs with different subpixel
    // layouts. Keep native hinting without assuming a particular RGB order.
    QFont font("Lato");
    font.setPixelSize(15);
    font.setStyleStrategy(QFont::NoSubpixelAntialias);
    QGuiApplication::setFont(font);
}

Panel::~Panel()
{
    if (!helper) return;
    disconnect(helper,nullptr,this,nullptr);
    QMetaObject::invokeMethod(helper,&SessionPipe::shutdown,Qt::QueuedConnection);
}

void Panel::Activate(const QString &token, const QString &)
{
    reliquary::activateWindow(window, token);
}

void Panel::receive(const QList<QJsonObject> &batch)
{
    for (auto obj : batch) {
        if (!listening) continue;
        if (obj.contains("reply")) {
            completeControl(obj.value("reply").toString(), obj.value("error").toString());
        } else if (obj.contains("diagnostic")) {
            if (qEnvironmentVariableIntValue("MULTITAP_DIAGNOSTICS") == 1) {
                auto line = qInfo().noquote();
                line << "Multitap" << obj.value("diagnostic").toString();
                const int detail = obj.value("detail").toInt(-1);
                if (detail >= 0) line << detail;
                line << obj.value("time").toString();
            }
        } else if (obj.value("heartbeat").toBool() && state.value("connected").toBool()) {
            attempts = 0;
            watchdog.start(5000);
        } else if (obj.contains("friends")) {
            directory(obj);
        } else if (obj.contains("players")) {
            const auto message = obj.take("message").toString();
            if (!obj.value("connected").toBool()) {
                offline(message, obj.value("retryable").toBool(), obj.value("apiIssues").toArray().toVariantList());
                continue;
            }
            if (!sample) watchdog.start(5000);
            // Controller settings can open before the directory is ready.
            // Associate this session with its account before notifying QML.
            setAccount(obj.take("owner").toString());
            status(obj.toVariantMap());
            confirmLaunch();
            if (!message.isEmpty()) emit notice(message);
        }
    }
    QMetaObject::invokeMethod(helper,&SessionPipe::acknowledge,Qt::QueuedConnection);
}

void Panel::command(const QVariantMap &request)
{
    if (state.value("connected").toBool()) sendToHelper(request);
}

void Panel::sendToHelper(const QVariantMap &request)
{
    if (!running || !listening) return;
    const auto bytes = QJsonDocument::fromVariant(request).toJson(QJsonDocument::Compact)+'\n';
    QMetaObject::invokeMethod(helper,[pipe=helper,bytes] {
        if (pipe->state()!=QProcess::NotRunning) pipe->write(bytes);
    },Qt::QueuedConnection);
}

void Panel::setAutoGroup(bool enabled)
{
    if (settingsLoaded && prepareOnLaunch == enabled) return;
    prepareOnLaunch = enabled;
    if (!sample) {
        reliquary::Settings{}.setValue("remotePlay/autoGroup", enabled);
        // Also queue the change if the helper is still connecting to Steam.
        sendToHelper({{"action", "auto-group"}, {"enabled", enabled}});
    }
    emit autoGroupChanged();
}

void Panel::setCheckSlots(bool enabled)
{
    if (settingsLoaded && checkSteamSlots == enabled) return;
    checkSteamSlots = enabled;
    if (!sample) reliquary::Settings{}.setValue("remotePlay/checkSlots", enabled);
    emit checkSlotsChanged();
}

void Panel::setStartupFilter(int filter)
{
    if (filter < 0 || filter > 2 || (settingsLoaded && initialFilter == filter)) return;
    filterEdited = true;
    if (!sample) reliquary::Settings{}.setValue("friends/startupFilter", filter);
    if (initialFilter == filter) return;
    initialFilter = filter;
    emit startupFilterChanged();
}

QString Panel::launchOption() const
{
    return setup.value("launchOption").toString();
}

void Panel::checkControllers()
{
    if (setup.value("saving").toBool()) return;
    const auto number = ++checkNumber;
    const auto account = state.value("connected").toBool() ? owner : QString{};
    const auto game = state.value("game").toString();
    const bool eligible = state.value("connected").toBool() && !state.value("desktop").toBool();
    const auto title = game.toUInt() ? state.value("title").toString() : QString{};
    using namespace reliquary::jobs;
    if (!submit(this,"multitap.setup",Lane::Io,Priority::Visible,
                [this,number,root=environment.root,account,launcher=multitap::setup::launchPath(),game,title,sample=sample,eligible](std::stop_token) {
                    // Only the running Steam game has settings to inspect.
                    auto result = sample ? QVariantMap{} : !eligible ? QVariantMap{{"game","none"}} :
                                  multitap::setup::inspect(root,account,launcher,game);
                    if (sample || (eligible && result.value("game") != "other")) {
                        result.insert("launchOption",multitap::setup::option(launcher));
                        result.insert("title", title.isEmpty() ? QStringLiteral("Shared controller") : title);
                    }
                    result.insert("sessionGame", game);
                    return [this,number,result,game] {
                        if (number!=checkNumber || state.value("game").toString()!=game || setup==result) return;
                        setup = result;
                        emit controllerSetupChanged();
                    };
                })) emit notice("Controller setup is busy. Try again.");
}

void Panel::configureScope(bool enable)
{
    if (sample || setup.value("saving").toBool() || setup.value("sessionGame") != state.value("game") ||
        setup.value("scope").toString() != (enable ? "available" : "linked")) return;
    const auto account = state.value("connected").toBool() ? owner : QString{};
    ++checkNumber;
    setup.insert("saving", true);
    emit controllerSetupChanged();
    auto done = [this](bool success) {
        setup.remove("saving");
        setup.remove("scope");
        emit controllerSetupChanged();
        emit scopeFinished(success);
        checkControllers();
    };
    using namespace reliquary::jobs;
    if (!submit(this,"multitap.scope",Lane::Write,Priority::Control,
                [done,root=environment.root,account,launcher=multitap::setup::launchPath(),id=setup.value("sessionGame").toUInt(),enable](std::stop_token) {
                    const auto success = multitap::setup::configureScope(root,account,launcher,id,enable);
                    return [done,success] { done(success); };
                },{.resource=environment.root,.onFailure=[done]{done(false);}})) done(false);
}

bool Panel::copyLaunchOption()
{
    const auto option = launchOption();
    if (option.isEmpty()) return false;
    QGuiApplication::clipboard()->setText(option);
    return true;
}

void Panel::copyCompatibility()
{
    const auto issues = state.value("apiIssues").toList();
    if (issues.isEmpty()) return;
    QStringList lines{!state.value("connected").toBool() ? "Multitap: Steam connection unavailable"
                      : issues.size() == 1 && state.value("gamepad").toMap().contains("issue") ? "Multitap: Shared controller unavailable"
                      : state.value("sessions").toBool() ? "Multitap: Partial Remote Play support"
                                                         : "Multitap: Remote Play sessions unavailable"};
    for (const auto &issue : issues) {
        const auto row = issue.toMap();
        lines << QString("%1: %2 (%3)").arg(row.value("feature").toString(), row.value("api").toString(),
                                            row.value("reason").toString());
    }
    QGuiApplication::clipboard()->setText(lines.join('\n'));
}

void Panel::copyLink(const QString &token)
{
    QString link;
    if (token.isEmpty())
        link = state.value("link").toString();
    else {
        const auto players = state.value("players").toList();
        for (const auto &player : players) {
            const auto seat = player.toMap();
            if (seat.value("token") == token) link = seat.value("url").toString();
        }
    }
    if (!link.isEmpty()) {
        QGuiApplication::clipboard()->setText(link);
        emit notice(sample ? "Example link copied" : "Guest link copied");
    }
}

void Panel::loadFavorites()
{
    reliquary::Settings settings;
    const auto key = "accounts/"+owner+"/favorites";
    if (settings.contains("favorites")) {
        settings.setValue(key,settings.value("favorites"));
        settings.remove("favorites");
    }
    const auto saved = settings.value(key).toStringList();
    stars = {saved.begin(),saved.end()};
}

void Panel::setAccount(const QString &account)
{
    if (sample || account==owner || account=="0" || account.isEmpty()) return;
    if (!owner.isEmpty()) {
        clearDirectory();
        emit resetDirectory();
        indexing = true;
        setFiltering(true);
    }
    owner = account;
    stars.clear();
    if (settingsLoaded) loadFavorites();
}

void Panel::directory(const QJsonObject &snapshot)
{
    setAccount(snapshot.value("owner").toString());
    using namespace reliquary::jobs;
    preserving = true;
    indexing = true;
    setFiltering(true);
    cancel(this,"multitap.directory");
    const auto version = ++directoryVersion;
    // Normalize once per directory. Search and favorite changes arriving
    // during indexing will project the latest request from the new snapshot.
    const auto rows = snapshot.value("friends").toArray();
    if (!submit(this,"multitap.contacts",Lane::Cpu,Priority::Visible,
                [this,version,rows](std::stop_token stop) -> Delivery {
                    QList<Contact> contacts;
                    contacts.reserve(rows.size());
                    for (const auto row : rows) {
                        if (stop.stop_requested()) return {};
                        const auto item = row.toObject();
                        auto fields = item.toVariantMap();
                        fields.insert("starred",false);
                        const auto search = normalize(item.value("name").toString()+" "+item.value("alias").toString());
                        contacts.emplaceBack(std::move(fields),search,item.value("id").toString(),
                                             item.value("presence").toInt()!=0);
                    }
                    return [this,version,contacts=std::move(contacts)] {
                        if (version!=directoryVersion) return;
                        source = contacts;
                        indexing = false;
                        update();
                    };
                })) {
        QTimer::singleShot(150,this,[this,version,snapshot] {
            if (version==directoryVersion) directory(snapshot);
        });
    }
}

void Panel::setFiltering(bool active)
{
    if (pendingFilter==active) return;
    pendingFilter = active;
    emit filteringChanged();
}

void Panel::clearDirectory()
{
    ++directoryVersion;
    reliquary::jobs::cancel(this,"multitap.contacts");
    reliquary::jobs::cancel(this,"multitap.directory");
    source.clear();
    preserving = indexing = false;
    setFiltering(false);
    if (!visible.isEmpty()) {
        emit refreshing();
        visible.clear();
        emit filtered();
    }
}

void Panel::search(const QString &s, int filter)
{
    const auto term = normalized(s.trimmed());
    filterEdited = true;
    if (query==term && mode==filter) return;
    query = term;
    mode = filter;
    preserving = false;
    update();
}

void Panel::favorite(const QString &id)
{
    if (!settingsLoaded || id.isEmpty() || (!sample && owner.isEmpty())) return;
    if (!stars.remove(id)) stars.insert(id);
    if (!sample) {
        reliquary::Settings{}.setValue("accounts/"+owner+"/favorites",QStringList(stars.begin(),stars.end()));
        reliquary::saveSettings(this,[this](bool ok) {
            if (!ok) emit notice("Could not save favorites. Check your settings directory.");
        });
    }
    update();
}

void Panel::update()
{
    if (indexing) return;
    if (source.isEmpty()) return clearDirectory();
    using namespace reliquary::jobs;
    const auto version = ++directoryVersion;
    setFiltering(true);
    // Search always derives from the last complete directory, even while a
    // previous filter is being built. A disconnect revokes both deliveries.
    auto work = [this,version,source=source,mode=mode,query=query,stars=stars,sample=sample](std::stop_token stop) -> Delivery {
        std::array<QVariantList,4> groups;
        for (const auto &row : source) {
            if (stop.stop_requested()) return {};
            const bool starred = stars.contains(row.id);
            if ((mode==1 && !row.online) || (mode==2 && !starred)) continue;
            if (!query.isEmpty() && !row.search.contains(query)) continue;
            auto fields = row.fields;
            if (starred) fields.insert("starred",true);
            groups[sample ? 0 : 2*!starred + !row.online].append(fields);
        }
        auto matching = std::move(groups[0]);
        for (int i=1;i<4;++i) matching.append(std::move(groups[i]));
        return [this,version,matching=std::move(matching)] {
            if (version!=directoryVersion) return;
            if (preserving) emit refreshing();
            visible = matching;
            emit filtered();
            if (preserving) emit refreshed();
            preserving = false;
            setFiltering(false);
        };
    };
    if (!submit(this,"multitap.directory",Lane::Cpu,Priority::Visible,std::move(work)))
        QTimer::singleShot(150,this,[this,version] { if (version==directoryVersion) update(); });
}
