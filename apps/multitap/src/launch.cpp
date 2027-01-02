#include "panel.h"
#include <QFileInfo>
#include <QScreen>
#include <QProcess>
#include <QStandardPaths>
#include <stop_token>
import reliquary.jobs;
import reliquary.settings;
import multitap.local;

namespace
{
struct FullscreenModes {
    QSize pixels;
    int refresh = 60;
    QStringList keys{"native"};
    QStringList names;

    explicit FullscreenModes(const QWindow *window)
    {
        if (!window || !window->screen()) return;
        const auto screen = window->screen();
        // Wayland supplies logical geometry. Use the window's fractional
        // scale and full output, including the area reserved for Plasma.
        const auto even = [scale = window->devicePixelRatio()](int size) {
            return 2 * qRound(size * scale / 2);
        };
        pixels = {even(screen->size().width()), even(screen->size().height())};
        refresh = qRound(screen->refreshRate());
        const auto label = [](int height, int hz) { return QString("%1p · %2 Hz").arg(height).arg(hz); };
        names << label(pixels.height(), 60);
        if (refresh > 0 && refresh != 60) {
            keys << "refresh";
            names << label(pixels.height(), refresh);
        }
        if (pixels.width() >= 1920 && pixels.height() > 1080) {
            keys << "1080p";
            names << label(1080, 60);
        }
    }
};
}

QVariantMap Panel::display() const
{
    const FullscreenModes screen(window);
    return {{"keys", screen.keys}, {"names", screen.names},
            {"size", QString("%1 × %2").arg(screen.pixels.width()).arg(screen.pixels.height())}};
}

void Panel::discover()
{
    if (sample || !experimental || !state.value("closed").toBool()) return;
    const auto current = ++scan;
    using namespace reliquary::jobs;
    if (!submit(this,"multitap.games",Lane::Io,Priority::Visible,
                [this,current,root=environment.root](std::stop_token) {
                    auto games = multitap::local::games(root);
                    for (auto &game : games) {
                        auto fields = game.toMap();
                        fields["search"] = normalize(fields.value("name").toString());
                        game = fields;
                    }
                    return [this,current,games=std::move(games)]() mutable {
                        if (current!=scan) return;
                        reliquary::Settings settings;
                        for (auto &game : games) {
                            auto fields = game.toMap();
                            fields["profile"] = settings.value("hosting/"+fields.value("id").toString(),"ordinary");
                            game = fields;
                        }
                        emit discovered(games,settings.value("hosting/recent").toString());
                    };
                })) emit notice("Game lookup is busy. Try again.");
}

void Panel::launch(const QString &app, const QString &profile)
{
    if (sample || !experimental || !state.value("closed").toBool() || dispatchRequested ||
        launchDeadline.isActive()) return;
    if (app.isEmpty() && profile != "ordinary") return;
    requestedApp = app;
    requestedProfile = profile;
    dispatchRequested = true;
    waiting();
    probe();
}

static QString startGame(const FullscreenModes &screen,const QString &helper,
                         const QString &requestedApp,const QString &requestedProfile,qint64 &launcherPid)
{
    auto steam = QStandardPaths::findExecutable("bazzite-steam");
    if (steam.isEmpty()) steam = QStandardPaths::findExecutable("steam");
    if (steam.isEmpty()) return "Couldn’t find the native steam command.";
    QProcess launcher;
    QStringList args;
    if (requestedProfile == "ordinary") {
        launcher.setProgram(steam);
    } else {
        if (!screen.pixels.isValid() || !screen.keys.contains(requestedProfile))
            return "The display mode changed. Choose a fullscreen mode again.";
        auto env = QProcessEnvironment::systemEnvironment();
        if (env.value("WAYLAND_DISPLAY").isEmpty())
            return "The guest mouse fix needs a Wayland desktop.";
        if (env.value("LD_PRELOAD").contains("libextest.so"))
            return "Start Multitap outside the extest launcher to use the mouse fix.";
        const auto gamescope = QStandardPaths::findExecutable("gamescope");
        if (gamescope.isEmpty() || QStandardPaths::findExecutable("Xwayland").isEmpty())
            return "Install Gamescope and Xwayland to use the guest mouse fix.";
        if (!QFileInfo(helper).isExecutable())
            return "Couldn’t find the Multitap helper.";
        launcher.setProgram(gamescope);
        env.insert("WLR_XWAYLAND", helper);
        env.insert("MULTITAP_XWAYLAND", "1");
        launcher.setProcessEnvironment(env);
        const auto inner = requestedProfile == "1080p" ? QSize(1920, 1080) : screen.pixels;
        const auto hz = requestedProfile == "refresh" ? screen.refresh : 60;
        // Keep the desktop overlay and per-game capture inside the nested
        // display. Steam's Gamescope session interface expects a managed session.
        args = {"--backend", "wayland", "-f", "-W", QString::number(screen.pixels.width()),
                "-H", QString::number(screen.pixels.height()), "-w", QString::number(inner.width()),
                "-h", QString::number(inner.height()), "-r", QString::number(hz), "-S", "fit", "--",
                "/usr/bin/env", "-u", "WLR_XWAYLAND", "-u", "MULTITAP_XWAYLAND",
                "-u", "MULTITAP_EXPERIMENTAL_HOSTING",
                "-u", "GAMESCOPE_WAYLAND_DISPLAY", "-u", "GAMESCOPE_LIMITER_FILE",
                "-u", "ENABLE_GAMESCOPE_WSI", "XDG_CURRENT_DESKTOP=" + env.value("XDG_CURRENT_DESKTOP", "KDE"),
                steam};
    }
    if (!requestedApp.isEmpty()) args << "-applaunch" << requestedApp;
    launcher.setArguments(args);
    if (!launcher.startDetached(&launcherPid)) return "Couldn’t start " + launcher.program() + ".";
    return {};
}

void Panel::dispatch()
{
    const FullscreenModes screen(window);
    using namespace reliquary::jobs;
    checking = true;
    if (!submit(this,"multitap.launch",Lane::Write,Priority::Control,
                [this,screen,helper=environment.helper,app=requestedApp,profile=requestedProfile](std::stop_token) {
                    qint64 pid = 0;
                    const auto problem = startGame(screen,helper,app,profile,pid);
                    return [this,pid,problem] {
                        checking = false;
                        if (!problem.isEmpty()) finishLaunch(problem);
                        else {
                            launcherPid = pid;
                            launchDeadline.start(requestedApp.isEmpty() ? 45000 : 90000);
                        }
                        attach(0);
                    };
                },{.onFailure=[this] {
                    checking=false;
                    finishLaunch("Could not confirm launch. Check Steam.");
                    probe();
                }})) {
        checking = false;
        finishLaunch("Launcher busy. Try again.");
        attach(0);
    }
}

void Panel::confirmLaunch()
{
    if (!launchDeadline.isActive()) return;
    if (requestedApp.isEmpty()) return finishLaunch();
    if (!state.value("ready").toBool()) return;
    if (state.value("game").toString() != requestedApp)
        return finishLaunch("Steam is running a different game.");
    reliquary::Settings settings;
    settings.setValue("hosting/recent", requestedApp);
    settings.setValue("hosting/" + requestedApp, requestedProfile);
    finishLaunch();
}

void Panel::finishLaunch(const QString &message)
{
    launchDeadline.stop();
    launcherPid = 0;
    requestedApp.clear();
    requestedProfile.clear();
    if (!message.isEmpty()) emit notice(message);
}
