#include <QByteArray>
#include <QList>
#include <QSet>
#include <QString>
#include <algorithm>
#include <cstdio>
import multitap.compatibility;

using namespace multitap;

static Wrapper entry(QByteArray name, QList<int> args = {}, int reply = 0)
{
    Wrapper w{{name}, {name}, true, 10, 20, args, {1}};
    if (reply) w.reads.append(reply);
    return w;
}

#define CHECK(test) if (!(test)) { std::fprintf(stderr, "Failed at line %d\n", __LINE__); return 1; }

int main()
{
    QList<Wrapper> table;
    for (int i = 0; i < 32; ++i) table.append(entry("Method" + QByteArray::number(i)));
    table << entry("GetStreamClientPlayer", {4}, 36) << entry("GetStreamingSessionForRemotePlayer", {36}, 4)
          << entry("StopStreamingSession", {4}) << entry("GetAvailableRemotePlayTogetherGuestID", {}, 4)
          << entry("GetLocalRemotePlayTogetherGroupID", {4}, 4)
          << entry("BCreateRemotePlayInviteAndSession", {36, 4}, 1)
          << entry("CancelRemotePlayInviteAndSession", {36})
          << entry("SetPerUserControllerInputEnabled", {36, 1})
          << entry("SetPerUserKeyboardInputEnabled", {36, 1})
          << entry("SetPerUserMouseInputEnabled", {36, 1});
    auto methods = classify(table);
    CHECK(methods.support().sessions && methods.support().devices == 7);
    CHECK(!methods.support().desktop && !methods.support().create && !methods.support().overlay);
    CHECK(methods.issues.size() == 6);
    CHECK(methods.issues.first().api == "BCreateRemotePlayGroup");
    auto complete = table;
    complete << entry("BCreateRemotePlayGroup", {4}, 1)
             << entry("BStreamingDesktopToRemotePlayTogetherEnabled", {}, 1)
             << entry("SetStreamingDesktopToRemotePlayTogetherEnabled", {1})
             << entry("UpdateRemotePlayTogetherGroup", {4}) << entry("ShowRemotePlayTogetherUI", {4})
             << entry("OnRemotePlayUIMovedController");
    CHECK(classify(complete).issues.isEmpty());
    auto controllers = table.mid(0, 32);
    controllers << entry("GetGamepadIndexChangeCounter", {}, 4)
                << entry("GetControllerIndexForGamepadIndex", {4}, 4)
                << entry("GetNumConnectedControllers", {}, 4)
                << entry("GetHandleForGamepadIndex", {4}, 8)
                << entry("GetActualControllerDetails", {4}, 1);
    CHECK(!classify(controllers, Service::Controllers).has(PadDetails));
    controllers.last().reads.append(PadDetailsBytes);
    controllers << entry("BSwapGamepadIndex", {4, 4, 4}, 1);
    CHECK(classify(controllers, Service::Controllers).issues.isEmpty());
    controllers.last().writes = {4, 4};
    const auto readOnly = classify(controllers, Service::Controllers);
    CHECK(!readOnly.has(SwapSlots) && readOnly.has(ControllerAt) && readOnly.has(OrderRevision));
    const auto unknown = classify({});
    CHECK(unknown.issues.size() == 1 && unknown.issues.first().api == "IClientRemoteClientManager");
    CHECK(resolve(nullptr, nullptr).issues.size() == 1);
    std::ranges::reverse(table);
    table[0].writes = {1, 36};
    table[4].writes = {4, 36};
    methods = classify(table);
    CHECK(methods[Mouse] == 0 && methods[Invite] == 4 && methods.reversed[Mouse] && methods.reversed[Invite]);
    CHECK(methods.issues.size() == 6);
    const char *reasons[] = {"Unsupported argument layout", "Unsupported reply layout",
                             "Could not verify method name", "Unrecognized call structure",
                             "Unrecognized call structure", "Method not found", "Multiple matches"};
    for (int i = 0; i < 7; ++i) {
        auto broken = table;
        auto &m = broken[0];
        if (i == 0) m.writes = {36, 4};
        if (i == 1) m.reads = {1, 4};
        if (i == 2) m.repeats.clear();
        if (i == 3) m.dispatch = 11;
        if (i == 4) m.writer = 21;
        if (i == 5) m.scoped = false;
        if (i == 6) broken.last().names = m.names;
        const auto result = classify(broken);
        auto partial = result.support();
        CHECK(partial.sessions && partial.devices == 3);
        const auto issue = std::ranges::find(result.issues, QString("SetPerUserMouseInputEnabled"), &ApiIssue::api);
        CHECK(issue != result.issues.end() && issue->feature == "Mouse access" && issue->reason == reasons[i]);
    }
    auto vacant = table;
    vacant[0] = {};
    CHECK(classify(vacant).support().devices == 3 && classify(vacant)[Invite] == 4);
    table[4].writes = {4, 36, 1};
    CHECK(!classify(table).support().sessions);
    for (auto &method : table) method.dispatch++;
    table[4].writes = {36, 4};
    CHECK(classify(table).support().sessions);
    for (int i = 0; i < table.size(); ++i) table[i].dispatch = i + 1;
    CHECK(!classify(table).support().sessions);
}
