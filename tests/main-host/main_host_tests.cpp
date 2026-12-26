// One compile of src/main.cpp for the tests that include it as it is: same flags, nothing defined before it, no
// manifest of their own. On the release runner each of them recompiled src/main.cpp for itself (2 to 5 minutes each, one
// at a time: they are the suite's long compiles); here they share one.
//
// Each test file is included in a namespace of its own with its entry point renamed, so two tests may use the same
// helper names. A test still runs in a process of its own (main_host_tests.exe <test> [its arguments]): nothing is
// shared between two tests but the compile. Each file still compiles alone too (its own script, test-*.ps1,
// tests/popup/run_touched_fixtures.py): BROWSER_MAIN_HOST_TESTS only skips its own #include of src/main.cpp.
//
// A test fits here when it includes src/main.cpp first, with nothing defined before it, needs no resource of its own,
// and keeps no code at file scope that acts before its main (every test's file-scope objects exist in every run).
// Not here: tests that redefine Win32 calls before the include (tab_favorite_drag_test), that link the browser's
// manifest (split_frames_ui_test, icon_layer_test), or that compile the update host in (the stamped hosts).
//
// Compiled and run by tests/update-integration/run_all.py (hosted()).
#include "../../src/main.cpp"
// What the tests include after src/main.cpp, here at file scope (inside the namespaces their own #include lines find
// these already included).
#include <uiautomationclient.h>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <random>
#include <thread>

#define BROWSER_MAIN_HOST_TESTS 1
#define main HostedMain
#define wmain HostedMain
namespace Hosted::tab_drag_test {
#include "../ui/tab_drag_test.cpp"
}
namespace Hosted::split_ui_test {
#include "../ui/split_ui_test.cpp"
}
namespace Hosted::window_title_test {
#include "../ui/window_title_test.cpp"
}
namespace Hosted::accessibility_test {
#include "../accessibility/accessibility_test.cpp"
}
namespace Hosted::navigation_errors_test {
#include "../navigation_errors_test.cpp"
}
namespace Hosted::shortcuts_test {
#include "../shortcuts_test.cpp"
#undef Assert
}
namespace Hosted::bookmarks_ui_test {
#include "../bookmarks/bookmarks_ui_test.cpp"
}
namespace Hosted::history_undo_test {
#include "../ui/history_undo_test.cpp"
}
namespace Hosted::settings_layout_keep_test {
#include "../atelier-a/settings_layout_keep_test.cpp"
}
namespace Hosted::new_tab_test {
#include "../new-tab/new_tab_test.cpp"
}
namespace Hosted::on_demand_test {
#include "../restore-first-load/on_demand_test.cpp"
}
namespace Hosted::duplicate_tab_test {
#include "../ui/duplicate_tab_test.cpp"
}
namespace Hosted::tabs_qa_test {
#include "../ui/tabs_qa_test.cpp"
}
namespace Hosted::hidden_pages_test {
#include "../ui/hidden_pages_test.cpp"
}
namespace Hosted::layout_glide_test {
#include "../ui/layout_glide_test.cpp"
}
namespace Hosted::session_autosave_test {
#include "../ui/session_autosave_test.cpp"
}
namespace Hosted::title_changes_test {
#include "../ui/title_changes_test.cpp"
}
namespace Hosted::profile_sound_test {
#include "../ui/profile_sound_test.cpp"
}
namespace Hosted::download_icon_end_test {
#include "../downloads/download_icon_end_test.cpp"
}
#undef main
#undef wmain

namespace Hosted {
// A test's entry point takes no argument, or the command line (its own name first, then its arguments).
inline int Call(int (*test)(), int, wchar_t**) { return test(); }
inline int Call(int (*test)(int, wchar_t**), int argc, wchar_t** argv) { return test(argc, argv); }
}

#define HOSTED_WIDE_(text) L##text
#define HOSTED_WIDE(text) HOSTED_WIDE_(text)
#define HOSTED(test) \
    if (name == HOSTED_WIDE(#test)) return Hosted::Call(Hosted::test::HostedMain, argc - 1, argv + 1); \
    known += " " #test;

int wmain(int argc, wchar_t** argv) {
    const std::wstring name = argc > 1 ? argv[1] : L"";
    std::string known;
    HOSTED(tab_drag_test)
    HOSTED(split_ui_test)
    HOSTED(window_title_test)
    HOSTED(accessibility_test)
    HOSTED(navigation_errors_test)
    HOSTED(shortcuts_test)
    HOSTED(bookmarks_ui_test)
    HOSTED(history_undo_test)
    HOSTED(settings_layout_keep_test)
    HOSTED(new_tab_test)
    HOSTED(on_demand_test)
    HOSTED(duplicate_tab_test)
    HOSTED(tabs_qa_test)
    HOSTED(hidden_pages_test)
    HOSTED(layout_glide_test)
    HOSTED(session_autosave_test)
    HOSTED(title_changes_test)
    HOSTED(profile_sound_test)
    HOSTED(download_icon_end_test)
    std::fprintf(stderr, "usage: main_host_tests <test> [its arguments]\ntests:%s\n", known.c_str());
    return 2;
}
