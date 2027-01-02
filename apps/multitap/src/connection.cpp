#include "panel.h"
#include "sessionpipe.h"
#include <QCoreApplication>
#include <QFile>
#include <algorithm>
#include <stop_token>
import reliquary.jobs;
import reliquary.settings;
import multitap.local;

namespace
{
constexpr int maxAttempts = 6;
}

Panel::Panel(bool demo, int guests, bool desktopDemo)
    : Panel({{},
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
        settingsLoaded = true;
    } else {
        reliquary::settingsReady(this,[this] {
            settingsLoaded = true;
            emit favoritesAvailableChanged();
            const bool automatic = reliquary::Settings{}.value("remotePlay/autoGroup", false).toBool();
            if (prepareOnLaunch != automatic) {
                prepareOnLaunch = automatic;
                emit autoGroupChanged();
            }
            const bool slotsEnabled = reliquary::Settings{}.value("remotePlay/checkSlots", false).toBool();
            if (checkSteamSlots != slotsEnabled) {
                checkSteamSlots = slotsEnabled;
                emit checkSlotsChanged();
            }
            const int saved = reliquary::Settings{}.value("friends/startupFilter", 0).toInt();
            if (saved>=0 && saved<=2) {
                // Settings always shows the saved preference. Only an untouched
                // directory should adopt it as the current filter.
                if (initialFilter != saved) {
                    initialFilter = saved;
                    emit startupFilterChanged();
                }
                if (!filterEdited) {
                    mode = saved;
                    emit initialFilterLoaded();
                }
            }
            if (!owner.isEmpty()) {
                loadFavorites();
                update();
            }
        });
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
        if (helper) QMetaObject::invokeMethod(helper,&QProcess::kill,Qt::QueuedConnection);
    });
    waiting();
    // Presence is read-only. Only the helper needs the saved policy.
    retry();
    if (!settingsLoaded) reliquary::settingsReady(this,[this]{ probe(); });
}

void Panel::retry()
{
    if (listening || running || dispatchRequested) return;
    attempts = 0;
    if (sample) startHelper();
    else probe();
}

void Panel::probe()
{
    if (checking || listening || running) return;
    poll.stop();
    checking = true;
    // A click during a background check needs a fresh check after validating
    // the installation, never a launch based on the old result.
    const bool launching = dispatchRequested;
    const auto app = launching ? requestedApp : QString();
    using namespace reliquary::jobs;
    if (!submit(this,"multitap.presence",Lane::Io,Priority::Foreground,
                [this,local=environment,app,launching,checkPid=launcherPid](std::stop_token) {
                    const auto root = local.root.isEmpty() ? multitap::local::steamRoot() : local.root;
                    const bool valid = app.isEmpty() || multitap::local::installed(root,app);
                    const bool exited = checkPid>0 && !QFile::exists("/proc/"+QString::number(checkPid));
                    return [this,launching,pid=local.presence(),valid,exited,root] {
                        completeProbe(launching,pid,valid,exited,root);
                    };
                },{.onFailure=[this] {
                    checking=false;
                    if (dispatchRequested) finishLaunch("Could not verify Steam. No launch was sent.");
                    status({{"title","Steam unavailable"},{"reason","Could not check Steam."}});
                    poll.start(3000);
                }})) {
        checking = false;
        poll.start(1000);
    }
}

void Panel::completeProbe(bool launching, int pid, bool valid, bool exited, const QString &root)
{
    checking = false;
    environment.root = root;
    if (!settingsLoaded) {
        status({{"title",pid>0 ? "Steam detected" : "Loading settings"},
                {"waiting","Loading settings…"}});
        return;
    }
    if (dispatchRequested && !launching) {
        probe();
        return;
    }
    if (launching) {
        dispatchRequested = false;
        if (!valid) finishLaunch("This game is no longer installed.");
        else if (pid != 0) finishLaunch("Steam’s status changed. No launch was sent.");
        else return dispatch();
    }
    if (!pid && exited && launchDeadline.interval()-launchDeadline.remainingTime()>=5000)
        finishLaunch("The launcher exited before Steam appeared.");
    attach(pid);
}

void Panel::attach(int pid)
{
    // A bootstrap handoff can briefly look like an exit. Keep the same
    // card and retry budget until absence has been observed twice.
    if (pid == 0) {
        if (launchDeadline.isActive() || (client != 0 && !confirmingExit)) {
            confirmingExit = true;
            poll.start(1000);
            return;
        }
        client = attempts = 0;
        status({{"title", "Steam closed"}, {"closed", true}});
        poll.start(3000);
        return;
    }
    confirmingExit = false;
    if (pid == multitap::local::Unknown) {
        status({{"title", "Steam unavailable"}, {"reason", "Couldn’t check whether Steam is running."}});
        poll.start(3000);
        return;
    }
    if (pid == multitap::local::Starting) {
        if (!client) client = pid;
        if (attempts < maxAttempts) waiting();
        poll.start(1000);
        return;
    }
    if (pid != client) {
        attempts = 0;
        client = pid;
    }
    if (attempts >= maxAttempts) {
        poll.start(3000);
        return;
    }
    ++attempts;
    waiting();
    startHelper();
}

void Panel::startHelper()
{
    resetControl();
    listening = true;
    indexing = true;
    setFiltering(true);
    if (!sample) watchdog.start(15000);
    if (!helper) {
        helper = new SessionPipe;
        connect(helper,&SessionPipe::frames,this,&Panel::receive);
        connect(helper,&SessionPipe::stopped,this,[this](bool startupError) {
            running = false;
            if (startupError) offline("Could not launch the Multitap helper.", false);
            else if (listening) offline("Multitap stopped receiving updates. Check sharing in Steam.");
            if (sample) return;
            const int delay = attempts>=maxAttempts ? 3000 : std::min(15000,1000<<std::max(0,attempts-1));
            poll.start(delay);
        });
    }
    running = true;
    auto args = arguments;
    if (prepareOnLaunch && !sample) args << "--auto-group";
    QMetaObject::invokeMethod(helper,[pipe=helper,path=environment.helper,args] {
        pipe->launch(path,args);
    },Qt::QueuedConnection);
}

void Panel::waiting()
{
    status({{"title", "Waiting for Steam"}, {"waiting", "Waiting for Steam…"}});
}

void Panel::status(const QVariantMap &snapshot)
{
    if (state == snapshot) return;
    if (state.value("closed").toBool()) ++scan;
    state = snapshot;
    emit changed();
}

void Panel::offline(const QString &message, bool retryable, const QVariantList &apiIssues)
{
    resetControl();
    listening = false;
    watchdog.stop();
    if (!retryable) attempts = maxAttempts;
    if (sample || attempts >= maxAttempts) {
        finishLaunch();
        status({{"title", "Steam offline"}, {"reason", message}, {"apiIssues", apiIssues}});
    } else {
        waiting();
    }
    clearDirectory();
}
