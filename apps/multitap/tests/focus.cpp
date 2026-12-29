// Private X server only. Exercise real window replacement and ownership events.
#include <cstdio>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <xcb/xcb.h>
#undef NDEBUG
#include <cassert>
import multitap.gamewindow;
import multitap.gamepad;

int main()
{
    using namespace multitap;
    assert(prctl(PR_SET_NAME, pad::trialExecutable) == 0);
    auto *display = xcb_connect(nullptr, nullptr);
    assert(display && !xcb_connection_has_error(display));
    const auto root = xcb_setup_roots_iterator(xcb_get_setup(display)).data->root;
    const auto atom = [&](const char *name) {
        auto *reply = xcb_intern_atom_reply(display, xcb_intern_atom(display, 0, std::strlen(name), name), nullptr);
        assert(reply);
        auto id = reply->atom;
        std::free(reply);
        return id;
    };
    const auto app = atom("STEAM_GAME"), pid = atom("_NET_WM_PID"), clients = atom("_NET_CLIENT_LIST");
    const auto property = [&](unsigned w, unsigned key, unsigned value) {
        xcb_change_property(display, XCB_PROP_MODE_REPLACE, w, key, XCB_ATOM_CARDINAL, 32, 1, &value);
    };
    const auto create = [&] {
        auto w = xcb_generate_id(display);
        xcb_create_window(display, XCB_COPY_FROM_PARENT, w, root, 0, 0, 100, 100, 0,
                          XCB_WINDOW_CLASS_INPUT_OUTPUT, XCB_COPY_FROM_PARENT, 0, nullptr);
        property(w, app, pad::trialApp);
        property(w, pid, getpid());
        xcb_map_window(display, w);
        xcb_change_property(display, XCB_PROP_MODE_APPEND, root, clients, XCB_ATOM_WINDOW, 32, 1, &w);
        return w;
    };
    auto focus = [&](unsigned w) {
        xcb_set_input_focus(display, XCB_INPUT_FOCUS_PARENT, w, XCB_CURRENT_TIME);
        std::free(xcb_get_input_focus_reply(display, xcb_get_input_focus(display), nullptr));
    };
    live::GameWindow game;
    const auto splash = create();
    focus(splash);
    assert(game.open() && game.running() && game.focused());
    const auto before = game.focusQueries();
    for (unsigned i = 0; i < 10000; ++i) assert(game.focused());
    assert(game.focusQueries() == before);
    const auto main = create();
    focus(main);
    assert(game.focused());
    xcb_destroy_window(display, splash);
    focus(root);
    assert(!game.focused());
    focus(main);
    assert(game.focused());
    property(main, pid, getppid());
    focus(main);
    assert(!game.focused());
    xcb_destroy_window(display, main);
    const auto again = create();
    focus(again);
    assert(game.focused());
    property(again, app, 42);
    focus(again);
    assert(!game.focused());
    // Only a stopped, untraced process can need startup recovery. Never
    // start a trial on an already stopped child or signal a reused PID.
    const auto child = fork();
    assert(child >= 0);
    if (child == 0) {
        alarm(5);
        for (;;) pause();
    }
    property(again, app, pad::trialApp);
    property(again, pid, child);
    focus(again);
    live::GameWindow fresh;
    assert(fresh.open() && fresh.processId() == unsigned(child));
    assert(fresh.canStartTrial() && !fresh.resumeFailedStart());
    int status = 0;
    assert(kill(child, SIGSTOP) == 0);
    assert(waitpid(child, &status, WUNTRACED) == child && WIFSTOPPED(status));
    assert(!fresh.canStartTrial() && fresh.resumeFailedStart());
    assert(waitpid(child, &status, WCONTINUED) == child && WIFCONTINUED(status));
    assert(kill(child, SIGTERM) == 0 && waitpid(child, &status, 0) == child);
    assert(!fresh.canStartTrial() && !fresh.resumeFailedStart());
    xcb_disconnect(display);
    std::puts("10,000 steady polls without a focus query, replacement and ownership checks passed");
}
