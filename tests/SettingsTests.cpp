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
#include "mealkit/platform/Input.h"
#include "mealkit/platform/Pack.h"
#include "mealkit/platform/Paths.h"
#if MEALKIT_TEST_UI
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
#endif

} // namespace
