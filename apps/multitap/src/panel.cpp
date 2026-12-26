#include "panel.h"
#include <QClipboard>
#include <QCoreApplication>
#include <QDebug>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <array>
import reliquary.activation;

QString Panel::normalized(const QString &s) const
{
    auto result = s.normalized(QString::NormalizationForm_D).toCaseFolded();
    result.removeIf([](QChar c) { return c.category() == QChar::Mark_NonSpacing; });
    return result;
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
    disconnect(&helper, nullptr, this, nullptr);
    helper.closeWriteChannel();
    if (helper.state() != QProcess::NotRunning && !helper.waitForFinished(3000)) {
        helper.kill();
        helper.waitForFinished(1000);
    }
}

void Panel::Activate(const QString &token, const QString &)
{
    reliquary::activateWindow(window, token);
}

void Panel::receive()
{
    while (helper.canReadLine()) {
        auto obj = QJsonDocument::fromJson(helper.readLine()).object();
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
            const auto account = obj.value("owner").toString();
            if (!sample && account != owner && account != "0") {
                if (!owner.isEmpty()) emit resetDirectory();
                owner = account;
                QSettings settings;
                const auto key = "accounts/" + owner + "/favorites";
                if (settings.contains("favorites")) {
                    settings.setValue(key, settings.value("favorites"));
                    settings.remove("favorites");
                }
                const auto saved = settings.value(key).toStringList();
                stars = {saved.begin(), saved.end()};
            }
            emit refreshing();
            const auto friends = obj.value("friends").toArray();
            source.clear();
            source.reserve(friends.size());
            for (const auto row : friends) {
                const auto entry = row.toObject();
                const bool starred = stars.contains(entry.value("id").toString());
                auto &item = source.emplaceBack(entry.toVariantMap(), QString{},
                                                entry.value("presence").toInt() != 0, starred);
                item.fields.insert("starred", starred);
            }
            update();
            emit refreshed();
        } else if (obj.contains("players")) {
            const auto message = obj.take("message").toString();
            if (!obj.value("connected").toBool()) {
                offline(message, obj.value("retryable").toBool(), obj.value("apiIssues").toArray().toVariantList());
                continue;
            }
            if (!sample) watchdog.start(5000);
            status(obj.toVariantMap());
            confirmLaunch();
            if (!message.isEmpty()) emit notice(message);
        }
    }
}

void Panel::command(const QVariantMap &request)
{
    if (helper.state() == QProcess::Running && state.value("connected").toBool())
        helper.write(QJsonDocument::fromVariant(request).toJson(QJsonDocument::Compact) + '\n');
}

void Panel::setStartupFilter(int filter)
{
    if (filter < 0 || filter > 2 || initialFilter == filter) return;
    initialFilter = filter;
    if (!sample) QSettings().setValue("friends/startupFilter", filter);
    emit startupFilterChanged();
}

QString Panel::launchOption() const
{
    auto path = QCoreApplication::applicationDirPath() + "/" MULTITAP_LAUNCHER;
    const QFileInfo launcher(path);
    if (!launcher.isFile() || !launcher.isExecutable()) return {};
    // Steam expands the command placeholder and passes the result to a shell.
    if (path.contains("%command%") || path.contains('\n')) return {};
    for (const auto ch : {u'\\', u'"', u'$', u'`'})
        path.replace(ch, QString("\\") + ch);
    return "\"" + path + "\" %command%";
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

void Panel::search(const QString &s, int filter)
{
    const auto term = normalized(s.trimmed());
    if (query == term && mode == filter) return;
    query = term;
    mode = filter;
    update();
}

void Panel::favorite(const QString &id)
{
    if (!stars.remove(id)) stars.insert(id);
    for (auto &item : source) {
        if (item.fields.value("id").toString() != id) continue;
        item.starred = stars.contains(id);
        item.fields.insert("starred", item.starred);
        break;
    }
    if (!sample)
        QSettings().setValue("accounts/" + owner + "/favorites", QStringList(stars.begin(), stars.end()));
    update();
}

void Panel::update()
{
    // Preserve Steam order within each favorite/presence group. The demo
    // uses a fixed sequence. Normalize names only when first searched.
    std::array<QVariantList, 4> groups;
    for (auto &item : source) {
        if ((mode == 1 && !item.online) || (mode == 2 && !item.starred)) continue;
        if (!query.isEmpty()) {
            if (item.search.isNull())
                item.search = normalized(item.fields.value("name").toString() + " " +
                                         item.fields.value("alias").toString());
            if (!item.search.contains(query)) continue;
        }
        const int rank = sample ? 0 : 2 * !item.starred + !item.online;
        groups[rank].append(item.fields);
    }
    auto matching = std::move(groups[0]);
    for (int i = 1; i < 4; ++i) matching.append(std::move(groups[i]));
    if (matching != visible) {
        visible = std::move(matching);
        emit filtered();
    }
}
