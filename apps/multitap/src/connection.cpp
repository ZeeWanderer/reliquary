#include "panel.h"
#include <QCoreApplication>
#include <QFile>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
import multitap.local;

namespace
{
constexpr int maxAttempts = 6;
}

Panel::Panel(bool demo, int guests, bool desktopDemo)
    : Panel({demo ? QString{} : multitap::local::steamRoot(),
             QCoreApplication::applicationDirPath() + "/" MULTITAP_HELPER, multitap::local::clientPid},
            demo, guests, desktopDemo)
{}

Panel::Panel(Environment local) : Panel(std::move(local), false, 0, false) {}

Panel::Panel(Environment local, bool demo, int guests, bool desktopDemo)
    : environment(std::move(local)), sample(demo)
{
    if (sample) {
        arguments = {"--demo", "--guests", QString::number(guests)};
        if (desktopDemo) arguments << "--desktop-demo";
        stars = {"1", "2", "3"};
    }
    watchdog.setSingleShot(true);
    watchdog.setObjectName("sessionWatchdog");
    poll.setSingleShot(true);
    poll.setObjectName("presenceTimer");
    connect(&poll, &QTimer::timeout, this, &Panel::probe);
    launchDeadline.setSingleShot(true);
    launchDeadline.setObjectName("launchDeadline");
    connect(&launchDeadline, &QTimer::timeout, this, [this] {
        finishLaunch(requestedApp.isEmpty() ? "Steam did not start. Check the client and try again."
                                           : "Steam didn’t report the selected game. Check it in Steam.");
        if (!listening) probe();
    });
    connect(&watchdog, &QTimer::timeout, this, [this] {
        offline("Multitap lost contact with Steam. Check sharing in Steam.");
        helper.kill();
    });
    connect(&helper, &QProcess::readyReadStandardOutput, this, &Panel::receive);
    connect(&helper, &QProcess::finished, this, [this] {
        receive();
        if (listening) offline("Multitap stopped receiving updates. Check sharing in Steam.");
        // Retire the old process and drain its entire pipe before any retry.
        if (sample) return;
        const int delay = attempts >= maxAttempts ? 3000 : std::min(15000, 1000 << std::max(0, attempts - 1));
        poll.start(delay);
    });
    connect(&helper, &QProcess::errorOccurred, this, [this](auto error) {
        if (error == QProcess::FailedToStart) {
            offline("Could not launch the Multitap helper.", false);
            if (!sample) poll.start(3000);
        }
    });
    helper.setStandardErrorFile(QProcess::nullDevice());
    retry();
}

void Panel::retry()
{
    if (listening || helper.state() != QProcess::NotRunning || dispatchRequested) return;
    attempts = 0;
    if (sample) startHelper();
    else probe();
}

void Panel::probe()
{
    if (checking || listening || helper.state() != QProcess::NotRunning) return;
    poll.stop();
    checking = true;
    // A click during a background check needs a fresh check after validating
    // the installation, never a launch based on the old result.
    const bool launching = dispatchRequested;
    const auto app = launching ? requestedApp : QString();
    QtConcurrent::run([local = environment, app] {
        const bool valid = app.isEmpty() || multitap::local::installed(local.root, app);
        return std::pair{local.presence(), valid};
    }).then(this, [this, launching](std::pair<int, bool> result) {
        checking = false;
        if (dispatchRequested && !launching) {
            probe();
            return;
        }
        const auto [pid, valid] = result;
        if (launching) {
            dispatchRequested = false;
            if (!valid) finishLaunch("This game is no longer installed.");
            else if (pid != 0) finishLaunch("Steam’s status changed. No launch was sent.");
            else dispatch();
        }
        attach(pid);
    });
}

void Panel::attach(int pid)
{
    if (pid < 0) {
        status({{"title", "Steam unavailable"}, {"reason", "Couldn’t check whether Steam is running."}});
        poll.start(3000);
        return;
    }
    if (pid != client) {
        attempts = 0;
        // During startup the bootstrap process can hand off to another PID.
        if (client && !pid && launchDeadline.isActive()) finishLaunch("Steam closed before the game was ready.");
        client = pid;
    }
    if (!pid) {
        // A detached launcher may fork. Give Steam time to appear before
        // diagnosing an early exit and never signal the detached process.
        if (launcherPid > 0 && launchDeadline.interval() - launchDeadline.remainingTime() >= 5000 &&
            !QFile::exists("/proc/" + QString::number(launcherPid)))
            finishLaunch("The launcher exited before Steam appeared.");
        if (launchDeadline.isActive()) {
            status({{"title", "Starting Steam…"}, {"waiting", "Starting Steam…"}});
            poll.start(1000);
        } else {
            status({{"title", "Steam closed"}, {"closed", true}});
            poll.start(3000);
        }
    } else if (attempts >= maxAttempts) {
        poll.start(3000);
    } else {
        ++attempts;
        startHelper();
    }
}

void Panel::startHelper()
{
    listening = true;
    status({{"title", owner.isEmpty() ? "Connecting…" : "Reconnecting…"},
            {"waiting", owner.isEmpty() ? "Connecting to Steam…" : "Reconnecting to Steam…"}});
    if (!sample) watchdog.start(15000);
    helper.start(environment.helper, arguments);
}

void Panel::status(const QVariantMap &snapshot)
{
    if (state == snapshot) return;
    if (state.value("closed").toBool()) ++scan;
    state = snapshot;
    emit changed();
}

void Panel::offline(const QString &message, bool retryable)
{
    listening = false;
    watchdog.stop();
    if (!retryable) {
        attempts = maxAttempts;
        finishLaunch();
    }
    emit refreshing();
    source.clear();
    update();
    status({{"title", "Steam offline"}, {"reason", message}});
}
