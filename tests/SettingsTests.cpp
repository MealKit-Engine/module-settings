// Unit tests of the settings module, built into the engine's mealkit_tests (engine repo builds only; docs/ENGINE_MODULES.md "Tests").
//   mealkit_tests --only settings
#include <limits>
#include <atomic>

#include "mealkit/core/SystemRegistry.h"
#include "mealkit/core/Composition.h"
#include "mealkit/core/DetMath.h"
#include "mealkit/core/Hash.h"
#include "mealkit/core/Log.h"
#include "mealkit/core/Memory.h"
#include "mealkit/core/Random.h"
#if MEALKIT_TEST_FRONT // front end (bug reports, audio): not in the Linux/macOS headless build
#include "mealkit/platform/ProcessPool.h"
#include <chrono>
#include <thread>
#endif
#include "mealkit/core/Zip.h"
#include "mealkit/jobs/Jobs.h"
#include "mealkit/core/Clock.h"
#include "mealkit/platform/Socket.h"
#include "mealkit/core/Reflect.h"
#include "mealkit/core/TextFormat.h"
#include "mealkit/input/Actions.h"
#include "mealkit/platform/Input.h"
#include "mealkit/platform/Pack.h"
#include "mealkit/platform/Paths.h"
#if MEALKIT_TEST_UI
#include "mealkit/loc/Strings.h"
#include "mealkit/settings/Settings.h"
#include "mealkit/ui/Document.h"
#include "mealkit/ui/Ui.h"
#include "mealkit/render/Renderer.h" // render::Viewport for layout
#endif

#include "TestRegistry.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace mealkit;

namespace {

#if MEALKIT_TEST_UI

TEST_CASE(settings, settings_service) {
    const std::string oldRoot = projectRoot();
    const std::string dir = executableDirectory() + "/test_settings";
    createDirectories(dir + "/assets/ui");
    TEST_CHECK(writeTextFile(dir + "/assets/ui/settings.ui",
                             "board settings 1000 1000\n"
                             "  frame rows\n    size 1000 hug\n    layout column\n    list rows\n"
                             "    frame row\n      size 1000 40\n      frame toggle\n        size 40 40\n        visible isToggle\n"
                             "        toggle on settings.changed\n      end\n    end\n  end\n"
                             "  frame close\n    pos 0 900\n    size 100 50\n    button settings.close\n  end\n"
                             "end\n"));
    const std::string file = dir + "/user/settings.ini";
    removeFile(file);
    setProjectRoot(dir);
    {
        ui::System sys;
        sys.init(nullptr, nullptr);
        settings::Service s;
        settings::Service::Targets t;
        t.ui = &sys;
        s.init(t, file);
        TEST_CHECK(s.values().display.vsync && !s.isOpen());
        s.open();
        TEST_CHECK(s.isOpen());
        sys.layout({0, 0, 1000, 1000});
        // Display tab: window mode, resolution, vsync (first toggle) ... → pressing the toggle changes and saves the setting
        TEST_CHECK(sys.press(1, "toggle"));
        s.update(nullptr, 0.0);
        TEST_CHECK(!s.values().display.vsync && fileExists(file));
        TEST_CHECK(sys.press(1, "close"));
        s.update(nullptr, 0.0);
        TEST_CHECK(!s.isOpen());
    }
    {
        settings::Service again; // rereading gives the changed value
        again.init({}, file);
        TEST_CHECK(!again.values().display.vsync && again.values().audio.master == 1.0f);
    }
    setProjectRoot(oldRoot);
}

// The accessibility rows appear when the game has a text for them, and reach the UI
TEST_CASE(settings, settings_accessibility) {
    const std::string oldRoot = projectRoot();
    const std::string dir = executableDirectory() + "/test_settings_access";
    createDirectories(dir + "/assets/ui");
    createDirectories(dir + "/assets/strings");
    TEST_CHECK(writeTextFile(dir + "/assets/ui/settings.ui",
                             "board settings 1000 1000\n"
                             "  frame tabs\n    size 1000 hug\n    layout row\n    list tabs\n"
                             "    frame tab\n      size 100 40\n      button settings.tab\n    end\n  end\n"
                             "  frame rows\n    pos 0 100\n    size 1000 hug\n    layout column\n    list rows\n    frame row\n      size 1000 40\n    end\n  end\nend\n"));
    setProjectRoot(dir);
    u32 shown[2] = {};
    for (int with = 0; with < 2; ++with) {
        removeFile(dir + "/user/settings.ini");
        TEST_CHECK(writeTextFile(dir + "/assets/strings/en.txt", with ? "settings.gameplay.textScale = Text size\nsettings.gameplay.reducedMotion = Less motion\n"
                                                                      : "settings.gameplay.uiScale = Interface size\n"));
        loc::Strings strings;
        strings.load("en", "en");
        ui::System sys;
        sys.init(nullptr, &strings);
        settings::Service s;
        settings::Service::Targets t;
        t.ui = &sys;
        t.strings = &strings;
        t.projectLanguage = "en";
        s.init(t, dir + "/user/settings.ini");
        s.open();
        sys.layout({0, 0, 1000, 1000});
        const ui::ScreenId screen = sys.screens().front();
        const reflect::View vm = sys.viewModel(screen);
        const auto count = [&](const char* field) {
            const reflect::ValueInfo* info = nullptr;
            void* data = nullptr;
            return reflect::resolvePath(*vm.type, const_cast<void*>(vm.data), field, info, data) ? *static_cast<u32*>(data) : 0u;
        };
        TEST_CHECK(sys.press(screen, "tab#" + std::to_string(count("tabsCount") - 1))); // the last tab is gameplay
        s.update(nullptr, 0.0);
        shown[with] = count("rowsCount");
        settings::Settings value = s.values();
        value.gameplay.textScale = 1.5f;
        value.gameplay.reducedMotion = true;
        s.set(value);
        TEST_CHECK(sys.runtime().textScale() == 1.5f && sys.runtime().reducedMotion());
    }
    TEST_CHECK(shown[0] > 0 && shown[1] == shown[0] + 2);
    setProjectRoot(oldRoot);
}

TEST_CASE(settings, settings_rebinding) {
    const std::string oldRoot = projectRoot();
    const std::string dir = executableDirectory() + "/test_settings_rebind";
    createDirectories(dir + "/assets");
    TEST_CHECK(writeTextFile(dir + "/assets/input.bindings",
                             "@format bindings 1\n"
                             "action move Axis2\n  keys W S A D\n"
                             "action jump\n  keys Space\n  pad A\n"
                             "action fire\n  keys F\n  hold true\n"));
    removeFile(dir + "/user.bindings");
    removeFile(dir + "/user/settings.ini");
    setProjectRoot(dir);
    input::Actions actions;
    actions.setUserFile(dir + "/user.bindings");
    actions.load();
    settings::Service s;
    settings::Service::Targets t;
    t.actions = &actions;
    s.init(t, dir + "/user/settings.ini");
    Input in;
    PadState pad;
    pad.connected = true;

    // A key: the frame it starts is skipped, then the next key press binds (the other devices stay)
    s.rebind(1);
    s.update(&in, 0.1, &pad);
    TEST_CHECK(s.rebindingAction() == 1);
    in.beginFrame();
    in.setKey('K', true);
    s.update(&in, 0.1, &pad);
    TEST_CHECK(s.rebindingAction() == -1 && actions.binding(1).keys == "K" && actions.binding(1).pad == "A");
    // A gamepad button
    s.rebind(1);
    s.update(&in, 0.1, &pad);
    in.beginFrame();
    pad.buttons = pad::X;
    s.update(&in, 0.1, &pad);
    TEST_CHECK(s.rebindingAction() == -1 && actions.binding(1).pad == "X");
    // A move direction takes a key and swaps with the action that had it; Esc cancels
    s.rebind(0, 1);
    TEST_CHECK(s.rebindingSlot() == 1);
    s.update(&in, 0.1, &pad);
    in.beginFrame();
    in.setKey('K', false);
    in.setKey('F', true);
    s.update(&in, 0.1, &pad);
    TEST_CHECK(actions.binding(0).keys == "W F A D" && actions.binding(2).keys == "S");
    s.rebind(0, 0);
    s.update(&in, 0.1, &pad);
    in.beginFrame();
    in.setKey(key::Escape, true);
    s.update(&in, 0.1, &pad);
    TEST_CHECK(s.rebindingAction() == -1 && actions.binding(0).keys == "W F A D");
    // The setting turns on toggling for `hold` actions
    settings::Settings value = s.values();
    value.controls.toggleHolds = true;
    s.set(value);
    in.beginFrame();
    in.clear();
    in.setKey('S', true);
    actions.update(in, PadState{}, true, true, 0.1);
    in.beginFrame();
    in.setKey('S', false);
    actions.update(in, PadState{}, true, true, 0.1);
    TEST_CHECK(actions.down("fire"));
    setProjectRoot(oldRoot);
}
#endif

} // namespace
