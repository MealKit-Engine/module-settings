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
#if MEALKIT_HAS_AUDIO
#include "mealkit/audio/Audio.h"
#endif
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

// The output preset is saved and read back, and a file from before it or from a later version still loads
TEST_CASE(settings, settings_audio_output) {
    const std::string file = executableDirectory() + "/test_settings_output/settings.ini";
    createDirectories(parentDirectory(file));
    const auto read = [&] {
        settings::Service s;
        s.init({}, file);
        return s.values();
    };
    TEST_CHECK(writeTextFile(file, "@format settings 1\naudio.master 0.5\naudio.muteUnfocused false\n")); // before it: none
    TEST_CHECK(read().audio.output.empty() && read().audio.master == 0.5f && !read().audio.muteUnfocused);
    for (const char* name : {"night", "Living room TV", ""}) {
        {
            settings::Service s;
            s.init({}, file);
            settings::Settings value = s.values();
            value.audio.output = name;
            s.set(value);
        }
        TEST_CHECK(read().audio.output == name && read().audio.master == 0.5f && read().voice.inputDevice.empty());
    }
    // A line this version doesn't know is skipped, the ones around it are read
    TEST_CHECK(writeTextFile(file, "@format settings 1\naudio.output night\naudio.fromLater 3\ngameplay.subtitles false\n"));
    TEST_CHECK(read().audio.output == "night" && !read().gameplay.subtitles);
}

// HDR, the voice's speed and the chat filter: a file from before them gives the defaults
TEST_CASE(settings, settings_new_rows) {
    const std::string file = executableDirectory() + "/test_settings_rows/settings.ini";
    createDirectories(parentDirectory(file));
    TEST_CHECK(writeTextFile(file, "@format settings 1\naudio.master 0.5\n"));
    settings::Service s;
    s.init({}, file);
    const settings::Settings& before = s.values(); // a file from before them
    TEST_CHECK(!before.display.hdr && before.display.hdrPaperWhite == 200.0f && before.gameplay.chatFilter && before.gameplay.speechRate == 1.0f);
    settings::Settings value = before;
    value.display.hdr = true;
    value.display.hdrPeak = 1000.0f;
    value.gameplay.chatFilter = false;
    value.gameplay.speechRate = 1.5f;
    s.set(value);
    settings::Service again;
    again.init({}, file);
    TEST_CHECK(again.values().display.hdr && again.values().display.hdrPeak == 1000.0f && !again.values().gameplay.chatFilter && again.values().gameplay.speechRate == 1.5f);
}

// Surround and 3D sound for headphones are off until the player turns them on, also with a file from before them
TEST_CASE(settings, settings_audio_speakers) {
    const std::string file = executableDirectory() + "/test_settings_speakers/settings.ini";
    createDirectories(parentDirectory(file));
    TEST_CHECK(writeTextFile(file, "@format settings 1\naudio.master 0.5\n"));
    settings::Service s;
    s.init({}, file);
    TEST_CHECK(!s.values().audio.surround && !s.values().audio.headphones && s.values().audio.master == 0.5f);
    settings::Settings value = s.values();
    value.audio.surround = value.audio.headphones = true;
    s.set(value);
    settings::Service again;
    again.init({}, file);
    TEST_CHECK(again.values().audio.surround && again.values().audio.headphones && again.values().audio.master == 0.5f);
}

#if MEALKIT_HAS_AUDIO && MEALKIT_TEST_FRONT
// A change opens the device again and ends the sounds that play. Any other setting must not
template <class Audio>
void checkSpeakersApplied(Audio& audio) {
    if constexpr (requires { audio.setSurround(true); }) {
        TEST_CHECK(audio.init({4, true, true})); // no device
        settings::Service s;
        settings::Service::Targets t;
        t.audio = &audio;
        s.init(t, {});
        TEST_CHECK(!audio.surround() && !audio.headphones());
        settings::Settings value = s.values();
        value.audio.surround = value.audio.headphones = true;
        value.audio.sfx = 0.25f;
        s.set(value);
        TEST_CHECK(audio.surround() && audio.headphones() && audio.busVolume("sfx") == 0.25f);
        audio.setSurround(false); // not by the player: it stays when something else changes
        value.audio.sfx = 0.5f;
        s.set(value);
        TEST_CHECK(!audio.surround() && audio.busVolume("sfx") == 0.5f);
    }
}

TEST_CASE(settings, settings_audio_speakers_applied) {
    audio::Engine audio;
    checkSpeakersApplied(audio);
}

// The preset reaches the audio engine, at the start and when it changes. Nothing to check with an audio module before output presets
template <class Audio>
void checkOutputApplied(Audio& audio) {
    if constexpr (requires { audio.output(); }) {
        const std::string file = executableDirectory() + "/test_settings_output/applied.ini";
        createDirectories(parentDirectory(file));
        TEST_CHECK(writeTextFile(file, "@format settings 1\naudio.output night\naudio.sfx 0.5\n"));
        TEST_CHECK(audio.init({4, true, true})); // no device
        settings::Service s;
        settings::Service::Targets t;
        t.audio = &audio;
        s.init(t, file);
        TEST_CHECK(audio.output() == "night" && audio.busVolume("sfx") == 0.5f);
        settings::Settings value = s.values();
        value.audio.output.clear();
        s.set(value);
        TEST_CHECK(audio.output().empty() && audio.busVolume("sfx") == 0.5f);
        audio.setOutput("night"); // a tool or the game; another setting leaves it
        value.audio.sfx = 0.25f;
        s.set(value);
        TEST_CHECK(audio.output() == "night" && audio.busVolume("sfx") == 0.25f);
    }
}

TEST_CASE(settings, settings_audio_output_applied) {
    audio::Engine audio;
    checkOutputApplied(audio);
}

// A settings screen with only what the tests press: the tabs, and "next" on a row with choices
constexpr const char* kRowsScreen =
    "board settings 1000 1000\n"
    "  frame tabs\n    size 1000 40\n    layout row\n    list tabs\n"
    "    frame tab\n      size 100 40\n      button settings.tab\n    end\n  end\n"
    "  frame rows\n    pos 0 50\n    size 1000 hug\n    layout column\n    list rows\n"
    "    frame row\n      size 1000 40\n      frame next\n        size 40 40\n        visible isChoice\n"
    "        button settings.next\n      end\n    end\n  end\n"
    "end\n";

// The language of the voices follows the text unless the player chose one. Its row needs recordings in two languages, and audio 0.1.10
template <class Audio>
void checkVoiceLanguage(Audio& audio, bool two) {
    if constexpr (requires { audio.voiceLanguages(); }) {
        TEST_CHECK(audio.init({4, true, true})); // no device
        ui::System sys;
        sys.init(nullptr, nullptr);
        settings::Service s;
        settings::Service::Targets t;
        t.ui = &sys;
        t.audio = &audio;
        t.projectLanguage = "ko";
        s.init(t, {});
        TEST_CHECK(audio.language() == "ko");
        settings::Settings value = s.values();
        value.gameplay.language = "en";
        s.set(value);
        TEST_CHECK(audio.language() == "en" && audio.fallbackLanguage() == "ko");
        value.gameplay.voiceLanguage = "fr"; // no folder (any more): as the text, and the choice is kept
        s.set(value);
        TEST_CHECK(audio.language() == "en" && s.values().gameplay.voiceLanguage == "fr");
        value.gameplay.voiceLanguage.clear();
        s.set(value);
        s.open();
        const auto press = [&](const char* node) {
            sys.update({}, {0, 0, 1000, 1000}, 0.016);
            sys.layout({0, 0, 1000, 1000});
            const bool pressed = sys.press(1, node);
            s.update(nullptr, 0.016);
            return pressed;
        };
        TEST_CHECK(press("tab#4") && press("next#1")); // the second choice of this tab, after the language of the text
        TEST_CHECK(s.values().gameplay.voiceLanguage == (two ? "en" : ""));
        if (!two) return;
        TEST_CHECK(press("next#1") && s.values().gameplay.voiceLanguage == "ko" && audio.language() == "ko");
        TEST_CHECK(press("next#1") && s.values().gameplay.voiceLanguage.empty() && audio.language() == "en"); // round to "like the text"
    }
}

TEST_CASE(settings, settings_voice_language) {
    const std::string oldRoot = projectRoot();
    for (const bool two : {false, true}) {
        const std::string dir = executableDirectory() + (two ? "/test_settings_voices_two" : "/test_settings_voices_one");
        createDirectories(dir + "/assets/ui");
        createDirectories(dir + "/assets/voices/en");
        if (two) createDirectories(dir + "/assets/voices/ko");
        TEST_CHECK(writeTextFile(dir + "/assets/ui/settings.ui", kRowsScreen));
        setProjectRoot(dir);
        audio::Engine audio;
        checkVoiceLanguage(audio, two);
    }
    setProjectRoot(oldRoot);
}

// The row on the audio tab: none first, then the presets of sounds.events. Without presets, or with an audio module before them, there is no row
template <class Audio>
void checkOutputRow(Audio& audio, bool presets) {
    const std::string dir = projectRoot();
    TEST_CHECK(writeTextFile(dir + "/assets/sounds.events", presets ? "@format audio-events 3\n\nsnapshot pause\n\nsnapshot tv\noutput true\n\nsnapshot night\noutput true\n"
                                                                    : "@format audio-events 2\n\nsnapshot pause\n"));
    TEST_CHECK(audio.init({4, true, true})); // no device
    ui::System sys;
    sys.init(nullptr, nullptr);
    settings::Service s;
    settings::Service::Targets t;
    t.ui = &sys;
    t.audio = &audio;
    s.init(t, {});
    s.open();
    const auto press = [&](const char* node) {
        sys.update({}, {0, 0, 1000, 1000}, 0.016);
        sys.layout({0, 0, 1000, 1000});
        const bool pressed = sys.press(1, node);
        s.update(nullptr, 0.016);
        return pressed;
    };
    TEST_CHECK(press("tab#1")); // the first choice of this tab is the output preset when there is one, the voice mode otherwise
    bool row = false;
    if constexpr (requires { audio.output(); }) {
        row = presets;
        if (row) {
            TEST_CHECK(press("next") && s.values().audio.output == "tv" && audio.output() == "tv");
            TEST_CHECK(press("next") && s.values().audio.output == "night" && audio.output() == "night");
            TEST_CHECK(press("next") && s.values().audio.output.empty() && audio.output().empty()); // round to none
        }
    }
    TEST_CHECK(s.values().voice.mode == settings::Settings{}.voice.mode);
    if (!row) TEST_CHECK(press("next") && s.values().audio.output.empty() && s.values().voice.mode != settings::Settings{}.voice.mode);
}

TEST_CASE(settings, settings_audio_output_row) {
    const std::string oldRoot = projectRoot();
    const std::string dir = executableDirectory() + "/test_settings_output_row";
    createDirectories(dir + "/assets/ui");
    TEST_CHECK(writeTextFile(dir + "/assets/ui/settings.ui", kRowsScreen));
    setProjectRoot(dir);
    for (const bool presets : {true, false}) {
        audio::Engine audio;
        checkOutputRow(audio, presets);
    }
    setProjectRoot(oldRoot);
}
#endif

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

// The rumble strength: 1 for a file from before it, kept when set (what it does to the rumble: feedback's gamepad_rumble test)
TEST_CASE(settings, settings_pad_rumble) {
    const std::string file = executableDirectory() + "/test_settings_rumble/settings.ini";
    createDirectories(parentDirectory(file));
    TEST_CHECK(writeTextFile(file, "@format settings 1\ncontrols.padSensitivity 2\n"));
    {
        settings::Service s;
        s.init({}, file);
        TEST_CHECK(s.values().controls.padRumble == 1.0f && s.values().controls.padSensitivity == 2.0f);
        settings::Settings value = s.values();
        value.controls.padRumble = 0.0f;
        s.set(value);
    }
    settings::Service again;
    again.init({}, file);
    TEST_CHECK(again.values().controls.padRumble == 0.0f);
}

#endif

} // namespace
