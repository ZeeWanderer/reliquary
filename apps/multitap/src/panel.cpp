#include "panel.h"
#include <QClipboard>
#include <QCoreApplication>
#include <QDebug>
#include <QFont>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <algorithm>

QString Panel::normalized(const QString &s) const
{
    auto result = s.normalized(QString::NormalizationForm_D).toCaseFolded();
    result.removeIf([](QChar c) { return c.category() == QChar::Mark_NonSpacing; });
    return result;
}

void Panel::configureUi()
{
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
    if (!window) return;
    if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
    if (window->windowStates().testFlag(Qt::WindowMinimized))
        window->setWindowStates(window->windowStates() & ~Qt::WindowMinimized);
    window->raise();
    window->requestActivate();
}

void Panel::receive()
{
    while (helper.canReadLine()) {
        auto obj = QJsonDocument::fromJson(helper.readLine()).object();
        if (!listening) continue;
        if (obj.contains("diagnostic")) {
            if (qEnvironmentVariableIntValue("MULTITAP_DIAGNOSTICS") == 1) {
                auto line = qInfo().noquote();
                line << "Multitap" << obj.value("diagnostic").toString();
                const int detail = obj.value("detail").toInt(-1);
                if (detail >= 0) line << detail;
                line << obj.value("time").toString();
            }
        } else if (obj.value("heartbeat").toBool() && state.value("connected").toBool()) {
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
            source = obj.value("friends").toVariant().toList();
            update();
            emit refreshed();
        } else if (obj.contains("players")) {
            const auto message = obj.take("message").toString();
            if (!obj.value("connected").toBool()) {
                offline(message, obj.value("retryable").toBool());
                continue;
            }
            if (!sample) watchdog.start(5000);
            attempts = 0;
            state = obj.toVariantMap();
            confirmLaunch();
            emit changed();
            if (!message.isEmpty()) emit notice(message);
        }
    }
}

void Panel::command(const QVariantMap &request)
{
    if (helper.state() == QProcess::Running && state.value("connected").toBool())
        helper.write(QJsonDocument::fromVariant(request).toJson(QJsonDocument::Compact) + '\n');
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
    query = normalized(s.trimmed());
    mode = filter;
    update();
}

void Panel::favorite(const QString &id)
{
    if (!stars.remove(id)) stars.insert(id);
    if (!sample)
        QSettings().setValue("accounts/" + owner + "/favorites", QStringList(stars.begin(), stars.end()));
    update();
}

void Panel::update()
{
    QVariantList matching;
    for (const auto &v : source) {
        auto item = v.toMap();
        const bool favorite = stars.contains(item.value("id").toString());
        if ((mode == 1 && !item.value("presence").toInt()) || (mode == 2 && !favorite)) continue;
        if (!query.isEmpty() &&
            !normalized(item.value("name").toString() + " " + item.value("alias").toString()).contains(query))
            continue;
        item.insert("starred", favorite);
        matching.append(item);
    }
    if (!sample) {
        const auto rank = [](const QVariantMap &m) {
            return qMakePair(m.value("starred").toBool() ? 0 : 1, m.value("presence").toInt() ? 0 : 1);
        };
        std::stable_sort(matching.begin(), matching.end(), [&](const QVariant &a, const QVariant &b) {
            return rank(a.toMap()) < rank(b.toMap());
        });
    }
    if (matching != visible) {
        visible = matching;
        emit filtered();
    }
}
