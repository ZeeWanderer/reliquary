module;
#include <QList>
#include <QFile>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <array>
#include <span>

module multitap.steam:pads_p;
import :roster_p;
import multitap.gamepad;

namespace multitap
{
struct Controllers {
    pad::Host bridge;
    pad::Mixer mixer;
    QJsonObject state;
    bool enabled = false;
    QElapsedTimer checked;

    static QString launchIssue(unsigned app)
    {
        const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
        if (runtime.isEmpty()) return {};
        QFile marker(runtime + "/multitap-pad-" + QString::number(app));
        if (!marker.open(QIODevice::ReadOnly)) return {};
        const auto fields = marker.read(128).split(' ');
        if (fields.size() != 3 || fields[0].toInt() <= 0) return {};
        // A previous launch, even one with a recycled PID, cannot light
        // the indicator for a game started without the launch option.
        QFile stat("/proc/" + QString::number(fields[0].toInt()) + "/stat");
        if (!stat.open(QIODevice::ReadOnly)) return {};
        const auto row = stat.read(1024);
        const auto start = row.lastIndexOf(") ");
        if (start < 0 || row.mid(start + 2).split(' ').value(19) != fields[1]) return {};
        if (fields[2] == "Proton") return "This Proton build has an unrecognized Steam Input layout.";
        if (fields[2] == "Bubblewrap") return "Install Bubblewrap and restart the game.";
        if (fields[2] == "Adapter") return "Rebuild Multitap and restart the game.";
        return {};
    }

    void stopSharing()
    {
        enabled = false;
        mixer = {};
    }

    void clear()
    {
        stopSharing();
        bridge.reset();
        state = {};
        checked.invalidate();
    }

    static bool permitted(const Seat &s)
    {
        return s.stream && (s.inputs.observed & 1) && (s.inputs.requested & 1) &&
               !((s.inputs.awaiting | s.inputs.unknown) & 1);
    }

    static bool simulate(Seat &s, const QJsonObject &request)
    {
        if (!permitted(s)) return false;
        const auto control = request.value("control").toString();
        for (unsigned i = 0; i < pad::wolf.buttons.size(); ++i) {
            if (control != pad::wolf.buttons[i]) continue;
            if (request.value("enabled").toBool()) s.demoPad.pressed |= 1u << i;
            else s.demoPad.pressed &= ~(1u << i);
            return true;
        }
        for (unsigned i = 0; i < pad::wolf.sticks.size(); ++i) {
            if (control != pad::wolf.sticks[i]) continue;
            s.demoPad.axes[i] = {float(request.value("x").toDouble()), float(request.value("y").toDouble())};
            return true;
        }
        return false;
    }

    bool update(bool demo, unsigned app, QList<Seat> &seats)
    {
        if (!demo && app != pad::wolf.app) return false;
        pad::Policy policy{};
        policy.enabled = enabled;
        std::array<pad::Source, pad::limit> eligible{};
        unsigned count = 0;
        for (auto &s : seats) {
            if (!permitted(s)) {
                if (demo) s.demoPad = {};
                continue;
            }
            if (count == pad::limit) break;
            if (demo) eligible[count] = {s.stream, s.demoPad};
            policy.sessions[count++] = s.stream;
        }
        QString issue;
        if (!demo && !bridge.detected) {
            if (!checked.isValid() || checked.hasExpired(1000)) {
                issue = launchIssue(app);
                checked.start();
            } else {
                issue = state.value("issue").toString();
            }
        }
        const bool available = demo || (issue.isEmpty() && bridge.publish(app, policy));
        const unsigned members = demo ? count : (available ? bridge.report.contributors : 0);
        QJsonObject next{{"detected", demo || bridge.detected}, {"available", available}, {"enabled", enabled},
                         {"controllers", int(demo ? count : (available ? bridge.report.controllers : 0))},
                         {"permitted", int(count)}, {"contributors", int(enabled ? members : 0)},
                         {"active", enabled && members > 1}};
        if (!issue.isEmpty()) next.insert("issue", issue);
        if (demo) {
            const auto output = enabled ? mixer.combine({eligible.data(), count}) : eligible.front().state;
            QJsonArray pressed;
            for (unsigned i = 0; i < pad::wolf.buttons.size(); ++i)
                if ((output.pressed >> i) & 1) pressed.append(pad::wolf.buttons[i]);
            next.insert("buttons", pressed);
            for (unsigned i = 0; i < pad::wolf.sticks.size(); ++i)
                next.insert(pad::wolf.sticks[i], QJsonArray{output.axes[i].x, output.axes[i].y});
        }
        if (state == next) return false;
        state = next;
        return true;
    }
};
}
