#include "mealkit/settings/Settings.h"

#if MEALKIT_HAS_AUDIO
#include "mealkit/audio/Audio.h"
#endif
#include "mealkit/core/Clock.h"
#include "mealkit/core/Log.h"
#include "mealkit/feedback/Feedback.h"
#include "mealkit/input/Actions.h"
#include "mealkit/loc/Strings.h"
#include "mealkit/platform/Input.h"
#include "mealkit/platform/Paths.h"
#include "mealkit/platform/Speech.h"
#include "mealkit/platform/Window.h"
#include "mealkit/render/Renderer.h"
#include "mealkit/ui/Ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string_view>

namespace mealkit::settings {

// View model of the standard settings screen (bound by assets/ui/settings.ui)
MEALKIT_STRUCT(SettingsTabVm) {
    MEALKIT_FIELD(std::string, label, {}, "Name");
    MEALKIT_FIELD(bool, active, false, "Selected");
};

MEALKIT_STRUCT(SettingsRowVm) {
    MEALKIT_FIELD(std::string, label, {}, "Name");
    MEALKIT_FIELD(std::string, value, {}, "Value text");
    MEALKIT_FIELD(bool, on, false, "On (toggle)");
    MEALKIT_FIELD(f32, value01, 0.0f, "Value (slider, 0 to 1)");
    MEALKIT_FIELD(bool, isToggle, false, "Toggle row");
    MEALKIT_FIELD(bool, isSlider, false, "Slider row");
    MEALKIT_FIELD(bool, isChoice, false, "Choice row");
    MEALKIT_FIELD(bool, isKey, false, "Key row");
    MEALKIT_FIELD(bool, warning, false, "Warning");
};

MEALKIT_VIEWMODEL(SettingsVm) {
    MEALKIT_LIST(SettingsTabVm, tabs, 8, "Tabs");
    MEALKIT_LIST(SettingsRowVm, rows, 64, "Rows");
    MEALKIT_FIELD(bool, confirm, false, "Display change waits for confirmation");
    MEALKIT_FIELD(std::string, confirmText, {}, "Confirmation text");
};

namespace {

enum class RowKind : u8 { Toggle, Slider, Choice, Key };

struct RowDef {
    const char* path; // settings path ("display.vsync"), resolution is "display.resolution"
    RowKind kind;
    f32 min = 0, max = 1, step = 0.05f;
    bool percent = false;
    bool optional = false; // shown only when the game's string tables have a text for it: a game made before the row stays as it was
};

constexpr const char* kTabs[] = {"display", "audio", "controls", "keys", "gameplay"}; // tab ids (the switches below)
// Tabs shown, in order: builds without the audio module have no volume tab (nothing to set)
#if MEALKIT_HAS_AUDIO
constexpr int kShownTabs[] = {0, 1, 2, 3, 4};
#else
constexpr int kShownTabs[] = {0, 2, 3, 4};
#endif

const RowDef kDisplayRows[] = {
    {"display.windowMode", RowKind::Choice},
    {"display.resolution", RowKind::Choice},
    {"display.vsync", RowKind::Toggle},
    {"display.fpsLimit", RowKind::Choice},
    {"display.renderScale", RowKind::Slider, 0.5f, 1.0f, 0.05f, true},
    {"display.preset", RowKind::Choice},
    {"display.hdr", RowKind::Toggle, 0, 1, 0, false, true}, // the four only while the display has HDR on, the last three only with it on
    {"display.hdrPaperWhite", RowKind::Slider, 80.0f, 500.0f, 10.0f, false, true},
    {"display.hdrPeak", RowKind::Slider, 0.0f, 4000.0f, 100.0f, false, true},
    {"display.hdrUi", RowKind::Slider, 0.5f, 1.5f, 0.05f, true, true},
    {"display.fov", RowKind::Slider, 50.0f, 110.0f, 1.0f},
    {"display.brightness", RowKind::Slider, 0.5f, 1.5f, 0.05f, true},
    {"display.bloom", RowKind::Toggle},
    {"display.antiAliasing", RowKind::Toggle},
    {"display.filmGrain", RowKind::Toggle},
    {"display.chromaticAberration", RowKind::Toggle},
};
const RowDef kAudioRows[] = {
    {"audio.master", RowKind::Slider, 0, 1, 0.05f, true}, {"audio.music", RowKind::Slider, 0, 1, 0.05f, true},
    {"audio.sfx", RowKind::Slider, 0, 1, 0.05f, true},    {"audio.ui", RowKind::Slider, 0, 1, 0.05f, true},
    {"audio.voice", RowKind::Slider, 0, 1, 0.05f, true},  {"audio.muteUnfocused", RowKind::Toggle},
    {"audio.output", RowKind::Choice}, // only while sounds.events has output presets
    {"audio.surround", RowKind::Toggle}, // only with an audio module that has it
    {"audio.headphones", RowKind::Toggle}, // only while the game has a spatializer
    {"voice.mode", RowKind::Choice},                      {"voice.inputDevice", RowKind::Choice},
    {"voice.micVolume", RowKind::Slider, 0, 2, 0.05f, true},
};
const RowDef kControlRows[] = {
    {"controls.mouseSensitivity", RowKind::Slider, 0.1f, 3.0f, 0.05f},
    {"controls.invertY", RowKind::Toggle},
    {"controls.padSensitivity", RowKind::Slider, 0.1f, 3.0f, 0.05f},
    {"controls.padInvertY", RowKind::Toggle},
    {"controls.toggleHolds", RowKind::Toggle},
    {"controls.padRumble", RowKind::Slider, 0.0f, 1.0f, 0.05f, true},
};
const RowDef kGameplayRows[] = {
    {"gameplay.language", RowKind::Choice},
    {"gameplay.voiceLanguage", RowKind::Choice}, // only with voices in two languages or more
    {"gameplay.uiScale", RowKind::Slider, 0.5f, 2.0f, 0.05f, true},
    {"gameplay.textScale", RowKind::Slider, 0.8f, 2.0f, 0.05f, true, true},
    {"gameplay.reducedMotion", RowKind::Toggle, 0, 1, 0, false, true},
    {"gameplay.highContrast", RowKind::Toggle, 0, 1, 0, false, true},
    {"gameplay.screenReader", RowKind::Toggle, 0, 1, 0, false, true},
    {"gameplay.speechRate", RowKind::Slider, 0.5f, 3.0f, 0.1f, true, true}, // only with the voice on
    {"gameplay.chatFilter", RowKind::Toggle, 0, 1, 0, false, true},
    {"gameplay.subtitles", RowKind::Toggle},
    {"gameplay.shakeScale", RowKind::Slider, 0.0f, 1.0f, 0.05f, true},
    {"gameplay.flashScale", RowKind::Slider, 0.0f, 1.0f, 0.05f, true},
    {"gameplay.hitStop", RowKind::Toggle},
    {"gameplay.showNetwork", RowKind::Toggle},
    {"gameplay.colorBlind", RowKind::Choice},
};
constexpr u32 kFpsChoices[] = {0, 30, 60, 120, 144, 240};

#if MEALKIT_HAS_AUDIO
// Output presets came with audio 0.1.6. An older audio module plays without them
template <class Audio>
void setOutput(Audio& audio, const std::string& name) {
    if constexpr (requires { audio.setOutput(name); }) audio.setOutput(name);
}
template <class Audio>
std::vector<std::string> outputs(const Audio& audio) {
    if constexpr (requires { audio.outputs(); }) return audio.outputs();
    else return {};
}
// Voices in several languages came with audio 0.1.10
template <class Audio>
void setLanguage(Audio& audio, const std::string& language, const std::string& fallback) {
    if constexpr (requires { audio.setLanguage(language, fallback); }) audio.setLanguage(language, fallback);
}
template <class Audio>
std::vector<std::string> voiceLanguages(const Audio& audio) {
    if constexpr (requires { audio.voiceLanguages(); }) return audio.voiceLanguages();
    else return {};
}
// Speakers and headphones came with audio 0.1.9
template <class Audio>
void setSurround(Audio& audio, bool on) {
    if constexpr (requires { audio.setSurround(on); }) audio.setSurround(on);
}
template <class Audio>
void setHeadphones(Audio& audio, bool on) {
    if constexpr (requires { audio.setHeadphones(on); }) audio.setHeadphones(on);
}
template <class Audio>
bool hasSurround(const Audio& audio) {
    return requires { audio.surround(); };
}
template <class Audio>
bool hasSpatializer(const Audio& audio) {
    if constexpr (requires { audio.hasSpatializer(); }) return audio.hasSpatializer();
    else return false;
}
#endif

// Gamepad rumble came with feedback 0.9.2
template <class Feedback>
void setRumble(Feedback& feedback, f32 scale) {
    if constexpr (requires { feedback.setRumbleScale(scale); }) feedback.setRumbleScale(scale);
}
template <class Feedback>
bool usesRumble(const Feedback& feedback) {
    if constexpr (requires { feedback.usesRumble(); }) return feedback.usesRumble();
    else return false;
}

struct Row {
    RowDef def;
    i32 action = -1; // key rows: input action index
    u32 slot = 0;    // key rows: Button 0 (first entry of the device pressed), Axis/Axis2: direction
};

} // namespace

struct Service::Impl {
    Targets t;
    std::string file;
    Settings value, applied;
    std::string appliedVoice; // language of the voices
    bool open = false;
    ui::ScreenId screen = ui::kNoScreen;
    SettingsVm vm;
    int tab = 0;
    std::vector<Row> rows;
    // Display change confirmation
    bool confirming = false;
    f64 confirmLeft = 0.0;
    DisplaySettings previousDisplay;
    i32 rebinding = -1; // input action waiting for an input
    u32 rebindSlot = 0;
    bool rebindArmed = false; // false on the frame it starts: the click/press that started it doesn't count
    u16 prevPadButtons = 0;
    bool prevLeftTrigger = false, prevRightTrigger = false;

    const std::string& str(const std::string& key) const {
        static const std::string empty;
        return t.strings ? t.strings->get(key) : key.empty() ? empty : key;
    }
    std::string label(const std::string& key, const std::string& fallback) const {
        return t.strings && t.strings->has(key) ? t.strings->get(key) : fallback;
    }

    // ---------------------------------------------------------------- Apply/save

    void applyDisplay(bool force) {
        const DisplaySettings& d = value.display;
        if (t.window && (force || d.windowMode != applied.display.windowMode || d.width != applied.display.width ||
                         d.height != applied.display.height))
            t.window->setMode(static_cast<WindowMode>(d.windowMode), d.width, d.height);
        if (t.renderer) {
            t.renderer->setVsync(d.vsync);
            t.renderer->setRenderScale(d.renderScale); // upper limit of dynamic resolution
            t.renderer->setQualityLevel(t.lockQuality ? 2u : static_cast<u32>(d.preset)); // GraphicsPreset Low, Medium, High = 0, 1, 2
            render::PostOptions post;
            post.bloom = d.bloom;
            post.antiAliasing = d.antiAliasing;
            post.filmGrain = d.filmGrain;
            post.chromaticAberration = d.chromaticAberration;
            post.brightness = d.brightness;
            post.colorBlind = static_cast<render::ColorBlindMode>(value.gameplay.colorBlind);
            t.renderer->setPostOptions(post);
            render::HdrOutput hdr; // not in editor play: the window is the editor's
            hdr.on = d.hdr && t.window;
            hdr.paperWhite = d.hdrPaperWhite;
            hdr.uiWhite = d.hdrPaperWhite * d.hdrUi;
            hdr.peak = d.hdrPeak;
            if (t.window || force) t.renderer->setHdrOutput(hdr);
        }
        if (t.limiter) t.limiter->setTargetFps(static_cast<f64>(d.fpsLimit));
    }

    const std::string& startLanguage() const { return t.startLanguage.empty() ? t.projectLanguage : t.startLanguage; }

    void apply(bool force) {
        applyDisplay(force);
#if MEALKIT_HAS_AUDIO
        const AudioSettings& a = value.audio;
        if (t.audio) {
            t.audio->setBusVolume("master", a.master);
            t.audio->setBusVolume("music", a.music);
            t.audio->setBusVolume("sfx", a.sfx);
            t.audio->setBusVolume("ui", a.ui);
            t.audio->setBusVolume("voice", a.voice);
            // Only the player's own change: another setting must not undo a preset that a tool or the game turned on
            if (force || a.output != applied.audio.output) setOutput(*t.audio, a.output);
            if (force || a.surround != applied.audio.surround) setSurround(*t.audio, a.surround);
            if (force || a.headphones != applied.audio.headphones) setHeadphones(*t.audio, a.headphones);
        }
#endif
        const GameplaySettings& g = value.gameplay;
        const std::string lang = g.language.empty() ? startLanguage() : g.language;
#if MEALKIT_HAS_AUDIO
        std::string voice = lang;
        if (t.audio && !g.voiceLanguage.empty()) { // a saved language whose folder is gone stays saved, and is as the text meanwhile
            const std::vector<std::string> all = voiceLanguages(*t.audio);
            if (std::find(all.begin(), all.end(), g.voiceLanguage) != all.end()) voice = g.voiceLanguage;
        }
        if (t.audio && (force || voice != appliedVoice)) {
            setLanguage(*t.audio, voice, t.projectLanguage);
            appliedVoice = voice;
        }
#endif
        if (t.strings) {
            if (lang != t.strings->language()) t.strings->load(lang, t.projectLanguage);
        }
        if (t.ui) {
            t.ui->setScale(g.uiScale);
            t.ui->setTextScale(g.textScale);
            t.ui->setReducedMotion(g.reducedMotion);
            t.ui->setHighContrast(g.highContrast);
            t.ui->setSpeechRate(g.speechRate);
            t.ui->setScreenReader(g.screenReader);
        }
        if (t.feedback) {
            t.feedback->setAccessibility(g.shakeScale, g.flashScale, g.hitStop);
            setRumble(*t.feedback, value.controls.padRumble);
        }
        const ControlSettings& c = value.controls;
        if (t.actions) {
            t.actions->setLookSettings(c.mouseSensitivity, c.padSensitivity, c.invertY, c.padInvertY);
            t.actions->setToggleHolds(c.toggleHolds);
        }
        applied = value;
    }

    void save() {
        if (file.empty()) return;
        createDirectories(parentDirectory(file));
        if (!reflect::saveTextFile(reflect::typeOf<Settings>(), &value, file, text::kSettings, "MealKit player settings (the game's settings screen writes this)"))
            MEALKIT_WARN("Settings: cannot write %s", file.c_str());
    }

    void change() {
        const bool displayChanged = value.display.windowMode != applied.display.windowMode ||
                                    value.display.width != applied.display.width || value.display.height != applied.display.height;
        if (displayChanged && t.window && !confirming) {
            confirming = true;
            confirmLeft = kConfirmSeconds;
            previousDisplay = applied.display;
        }
        apply(false);
        save();
    }

    // ---------------------------------------------------------------- Rows

    bool shown(const RowDef& def) const { // rows that would do nothing are left out
        if (def.optional && !(t.strings && t.strings->has(std::string("settings.") + def.path))) return false;
        const std::string_view path = def.path;
        if (path == "controls.padRumble") // also where nothing rumbles yet but the game has the text
            return (t.strings && t.strings->has("settings.controls.padRumble")) || (t.feedback && usesRumble(*t.feedback));
        if (path.starts_with("display.hdr")) return t.window && t.renderer && t.renderer->hdrAvailable() && (path == "display.hdr" || value.display.hdr);
        if (path == "gameplay.speechRate") return value.gameplay.screenReader;
        if (path == "audio.output") return !outputPresets().empty();
        if (path == "gameplay.voiceLanguage") return voices().size() > 1;
#if MEALKIT_HAS_AUDIO
        if (path == "audio.surround") return t.audio && hasSurround(*t.audio);
        if (path == "audio.headphones") return t.audio && hasSpatializer(*t.audio);
#endif
        return true;
    }

    void buildRows() {
        rows.clear();
        auto add = [&](const RowDef* defs, size_t n) {
            for (size_t i = 0; i < n; ++i)
                if (shown(defs[i])) rows.push_back({defs[i], -1, 0});
        };
        switch (kShownTabs[tab]) {
        case 0: add(kDisplayRows, std::size(kDisplayRows)); break;
        case 1: add(kAudioRows, std::size(kAudioRows)); break;
        case 2: add(kControlRows, std::size(kControlRows)); break;
        case 4: add(kGameplayRows, std::size(kGameplayRows)); break;
        default:
            if (t.actions)
                for (u32 i = 0; i < t.actions->count(); ++i) {
                    const std::string& id = t.actions->id(i);
                    const input::ActionKind kind = t.actions->binding(i).kind;
                    if (id.rfind("ui.", 0) == 0) continue;
                    if (kind == input::ActionKind::Button) rows.push_back({{"", RowKind::Key}, static_cast<i32>(i), 0});
                    else if (kind == input::ActionKind::Axis || kind == input::ActionKind::Axis2) // one row per direction
                        for (u32 d = 0; d < t.actions->slotCount(i, input::Source::Key); ++d)
                            rows.push_back({{"", RowKind::Key}, static_cast<i32>(i), d});
                }
            break;
        }
    }

    bool resolve(const char* path, const reflect::ValueInfo*& v, void*& data) {
        return reflect::resolvePath(reflect::typeOf<Settings>(), &value, path, v, data);
    }

    std::vector<std::string> outputPresets() const {
#if MEALKIT_HAS_AUDIO
        if (t.audio) return outputs(*t.audio);
#endif
        return {};
    }

    std::vector<std::string> voices() const { // languages
#if MEALKIT_HAS_AUDIO
        if (t.audio) return voiceLanguages(*t.audio);
#endif
        return {};
    }

    std::vector<std::string> choices(const Row& r) {
        std::vector<std::string> out;
        const std::string path = r.def.path;
        if (path == "display.resolution") {
            if (t.window)
                for (const DisplaySize& s : t.window->displaySizes()) out.push_back(std::to_string(s.width) + " x " + std::to_string(s.height));
            if (out.empty()) out.push_back(std::to_string(value.display.width) + " x " + std::to_string(value.display.height));
        } else if (path == "display.fpsLimit") {
            for (u32 f : kFpsChoices) out.push_back(f == 0 ? str("settings.display.fpsLimit.none") : std::to_string(f));
        } else if (path == "audio.output") {
            out.push_back(str("settings.audio.output.none"));
            for (const std::string& name : outputPresets()) out.push_back(label("settings.audio.output." + name, name));
        } else if (path == "voice.inputDevice") {
            out.push_back(str("settings.voice.inputDevice.default"));
#if MEALKIT_HAS_AUDIO
            if (t.audio)
                for (const std::string& name : audio::Engine::captureDevices()) out.push_back(name);
#endif
        } else if (path == "gameplay.language") {
            if (t.strings)
                for (const std::string& lang : t.strings->languages()) out.push_back(label("language." + lang, lang));
        } else if (path == "gameplay.voiceLanguage") {
            out.push_back(str("settings.gameplay.voiceLanguage.text"));
            for (const std::string& lang : voices()) out.push_back(label("language." + lang, lang));
        } else {
            const reflect::ValueInfo* v = nullptr;
            void* data = nullptr;
            if (resolve(r.def.path, v, data))
                for (const std::string& name : v->enumNames) out.push_back(label("settings." + path + "." + name, name));
        }
        return out;
    }

    int choiceIndex(const Row& r) {
        const std::string path = r.def.path;
        if (path == "display.resolution") {
            const std::string cur = std::to_string(value.display.width) + " x " + std::to_string(value.display.height);
            const std::vector<std::string> list = choices(r);
            for (size_t i = 0; i < list.size(); ++i)
                if (list[i] == cur) return static_cast<int>(i);
            return 0;
        }
        if (path == "display.fpsLimit") {
            for (size_t i = 0; i < std::size(kFpsChoices); ++i)
                if (kFpsChoices[i] == value.display.fpsLimit) return static_cast<int>(i);
            return 0;
        }
        if (path == "audio.output") {
            const std::vector<std::string> names = outputPresets();
            for (size_t i = 0; i < names.size(); ++i)
                if (names[i] == value.audio.output) return static_cast<int>(i) + 1;
            return 0; // none, also when the saved preset is gone from the file
        }
        if (path == "voice.inputDevice") {
            const std::vector<std::string> list = choices(r);
            for (size_t i = 1; i < list.size(); ++i)
                if (list[i] == value.voice.inputDevice) return static_cast<int>(i);
            return 0; // the default, also when the saved microphone is not plugged in
        }
        if (path == "gameplay.language") {
            if (!t.strings) return 0;
            const std::vector<std::string> langs = t.strings->languages();
            const std::string cur = value.gameplay.language.empty() ? startLanguage() : value.gameplay.language;
            for (size_t i = 0; i < langs.size(); ++i)
                if (langs[i] == cur) return static_cast<int>(i);
            return 0;
        }
        if (path == "gameplay.voiceLanguage") {
            const std::vector<std::string> langs = voices();
            for (size_t i = 0; i < langs.size(); ++i)
                if (langs[i] == value.gameplay.voiceLanguage) return static_cast<int>(i) + 1;
            return 0; // like the text, also when the folder is gone
        }
        const reflect::ValueInfo* v = nullptr;
        void* data = nullptr;
        return resolve(r.def.path, v, data) ? static_cast<int>(*static_cast<u8*>(data)) : 0;
    }

    void setChoice(const Row& r, int index) {
        const std::string path = r.def.path;
        const std::vector<std::string> list = choices(r);
        if (list.empty()) return;
        index = ((index % static_cast<int>(list.size())) + static_cast<int>(list.size())) % static_cast<int>(list.size());
        if (path == "display.resolution") {
            if (!t.window) return;
            const std::vector<DisplaySize> sizes = t.window->displaySizes();
            if (index < static_cast<int>(sizes.size())) {
                value.display.width = sizes[static_cast<size_t>(index)].width;
                value.display.height = sizes[static_cast<size_t>(index)].height;
            }
        } else if (path == "display.fpsLimit") {
            value.display.fpsLimit = kFpsChoices[static_cast<size_t>(index)];
        } else if (path == "audio.output") {
            const std::vector<std::string> names = outputPresets();
            value.audio.output = index == 0 ? std::string() : names[static_cast<size_t>(index) - 1];
        } else if (path == "voice.inputDevice") {
            value.voice.inputDevice = index == 0 ? std::string() : list[static_cast<size_t>(index)];
        } else if (path == "gameplay.language") {
            const std::vector<std::string> langs = t.strings ? t.strings->languages() : std::vector<std::string>{};
            if (index < static_cast<int>(langs.size())) value.gameplay.language = langs[static_cast<size_t>(index)];
        } else if (path == "gameplay.voiceLanguage") {
            const std::vector<std::string> langs = voices();
            value.gameplay.voiceLanguage = index == 0 || index > static_cast<int>(langs.size()) ? std::string() : langs[static_cast<size_t>(index) - 1];
        } else {
            const reflect::ValueInfo* v = nullptr;
            void* data = nullptr;
            if (resolve(r.def.path, v, data)) *static_cast<u8*>(data) = static_cast<u8>(index);
        }
        change();
    }

    std::string keysText(const input::Action& a) const {
        std::string out = a.keys;
        auto part = [&](const std::string& prefix, const std::string& v) {
            if (v.empty()) return;
            out += (out.empty() ? "" : " / ") + prefix + v;
        };
        part("Mouse ", a.mouse);
        part("Pad ", a.pad);
        return out.empty() ? str("settings.keys.none") : out;
    }
    static const char* directionKey(input::ActionKind kind, u32 slot) {
        static const char* const axis2[] = {"settings.keys.up", "settings.keys.down", "settings.keys.left", "settings.keys.right"};
        static const char* const axis[] = {"settings.keys.negative", "settings.keys.positive"};
        return kind == input::ActionKind::Axis2 ? axis2[slot & 3] : axis[slot & 1];
    }

    void fillVm() {
        vm.tabsCount = static_cast<u32>(std::size(kShownTabs));
        for (u32 i = 0; i < vm.tabsCount; ++i) {
            vm.tabs[i].label = str(std::string("settings.tab.") + kTabs[kShownTabs[i]]);
            vm.tabs[i].active = static_cast<int>(i) == tab;
        }
        vm.rowsCount = static_cast<u32>(std::min<size_t>(rows.size(), vm.rows.size()));
        for (u32 i = 0; i < vm.rowsCount; ++i) {
            const Row& r = rows[i];
            SettingsRowVm& row = vm.rows[i];
            row = {};
            row.isToggle = r.def.kind == RowKind::Toggle;
            row.isSlider = r.def.kind == RowKind::Slider;
            row.isChoice = r.def.kind == RowKind::Choice;
            row.isKey = r.def.kind == RowKind::Key;
            if (row.isKey) {
                const u32 ai = static_cast<u32>(r.action);
                const input::Action& a = t.actions->binding(ai);
                const std::string& id = t.actions->id(ai);
                row.label = label("action." + id, a.label.empty() ? id : a.label);
                const bool waiting = rebinding == r.action && rebindSlot == r.slot;
                if (a.kind == input::ActionKind::Button) {
                    row.value = waiting ? str("settings.keys.press") : keysText(a);
                    for (input::Source s : {input::Source::Key, input::Source::Mouse, input::Source::Pad})
                        for (u32 k = 0; k < t.actions->slotCount(ai, s) && !row.warning; ++k) row.warning = t.actions->hasDuplicate(ai, s, k);
                } else { // Axis / Axis2: a key per direction
                    row.label += " - " + str(directionKey(a.kind, r.slot));
                    const std::string e = t.actions->entry(ai, input::Source::Key, r.slot);
                    row.value = waiting ? str("settings.keys.press") : e.empty() ? str("settings.keys.none") : e;
                    row.warning = t.actions->hasDuplicate(ai, input::Source::Key, r.slot);
                }
                if (row.warning) row.value += "  " + str("settings.keys.duplicate");
                continue;
            }
            row.label = str(std::string("settings.") + r.def.path);
            if (std::string_view(r.def.path) == "controls.padRumble") row.label = label("settings.controls.padRumble", "Gamepad rumble"); // an older game
            const reflect::ValueInfo* v = nullptr;
            void* data = nullptr;
            if (row.isToggle && resolve(r.def.path, v, data)) row.on = *static_cast<bool*>(data);
            if (row.isSlider && resolve(r.def.path, v, data)) {
                const f32 x = *static_cast<f32*>(data);
                row.value01 = std::clamp((x - r.def.min) / (r.def.max - r.def.min), 0.0f, 1.0f);
                char buf[32];
                if (r.def.percent) std::snprintf(buf, sizeof(buf), "%.0f%%", x * 100.0f);
                else if (r.def.step >= 1.0f) std::snprintf(buf, sizeof(buf), "%.0f", x);
                else std::snprintf(buf, sizeof(buf), "%.2f", x);
                row.value = buf;
                if (x == 0.0f && std::string_view(r.def.path) == "display.hdrPeak") row.value = label("settings.display.hdrPeak.auto", "0");
            }
            if (row.isChoice) {
                const std::vector<std::string> list = choices(r);
                const int c = choiceIndex(r);
                row.value = c < static_cast<int>(list.size()) ? list[static_cast<size_t>(c)] : std::string();
            }
        }
        vm.confirm = confirming;
        vm.confirmText = t.strings ? t.strings->format("settings.confirm", {{"seconds", std::to_string(static_cast<int>(std::ceil(confirmLeft)))}}) : "";
    }

    void readRow(u32 index, const std::string& field, bool dragging) { // value written to vm by a widget → settings
        if (index >= rows.size()) return;
        const Row& r = rows[index];
        const SettingsRowVm& row = vm.rows[index];
        const reflect::ValueInfo* v = nullptr;
        void* data = nullptr;
        if (!resolve(r.def.path, v, data)) return;
        if (field == "on" && r.def.kind == RowKind::Toggle) *static_cast<bool*>(data) = row.on;
        if (field == "value01" && r.def.kind == RowKind::Slider) {
            f32 x = r.def.min + row.value01 * (r.def.max - r.def.min);
            if (r.def.step > 0) x = r.def.min + std::round((x - r.def.min) / r.def.step) * r.def.step;
            *static_cast<f32*>(data) = std::clamp(x, r.def.min, r.def.max);
            // UI scale and text size only change the number while dragging and apply on release (applying immediately would move the slider under the mouse and flicker)
            if (dragging && (std::string_view(r.def.path) == "gameplay.uiScale" || std::string_view(r.def.path) == "gameplay.textScale")) return;
        }
        change();
        // Switches with rows of their own
        if (field == "on" && (std::string_view(r.def.path) == "display.hdr" || std::string_view(r.def.path) == "gameplay.screenReader")) buildRows();
    }

    void resetTab() {
        const Settings defaults;
        switch (kShownTabs[tab]) {
        case 0: value.display = defaults.display; break;
        case 1: value.audio = defaults.audio; break;
        case 2: value.controls = defaults.controls; break;
        case 4: value.gameplay = defaults.gameplay; break;
        default: resetKeys(); break;
        }
        change();
        buildRows();
    }

    void startRebind(i32 action, u32 slot) {
        rebinding = action;
        rebindSlot = slot;
        rebindArmed = false;
    }

    // Binds `name` of `source` to the waiting slot (a swap with whatever used it) and saves
    void finishRebind(input::Source source, const char* name) {
        if (!name || rebinding < 0 || !t.actions) return;
        const u32 index = static_cast<u32>(rebinding);
        if (t.actions->assign(t.actions->id(index), source, rebindSlot, name, input::Conflict::Swap)) t.actions->saveUser();
        rebinding = -1;
    }

    void resetKeys() {
        if (!t.actions) return;
        for (u32 i = 0; i < t.actions->count(); ++i) t.actions->resetBinding(t.actions->id(i));
        t.actions->saveUser();
    }

    void handle(const ui::Action& a) {
        const u32 index = a.listIndex >= 0 ? static_cast<u32>(a.listIndex) : 0u;
        if (a.name == "settings.close") {
            closeScreen();
        } else if (a.name == "settings.tab" && a.listIndex >= 0) {
            tab = std::clamp(a.listIndex, 0, static_cast<int>(std::size(kShownTabs)) - 1);
            rebinding = -1;
            buildRows();
        } else if (a.name == "settings.changed") {
            readRow(index, a.field, a.dragging);
        } else if ((a.name == "settings.prev" || a.name == "settings.next") && index < rows.size()) {
            setChoice(rows[index], choiceIndex(rows[index]) + (a.name == "settings.next" ? 1 : -1));
        } else if (a.name == "settings.rebind" && index < rows.size() && rows[index].def.kind == RowKind::Key) {
            startRebind(rows[index].action, rows[index].slot);
        } else if (a.name == "settings.reset") {
            resetTab();
        } else if (a.name == "settings.keep") {
            confirming = false;
        } else if (a.name == "settings.revert") {
            revert();
        }
    }

    void revert() {
        confirming = false;
        value.display = previousDisplay;
        apply(false);
        save();
    }

    void openScreen() {
        if (open || !t.ui) return;
        screen = t.ui->open(kSettingsScreen, 100);
        t.ui->bind(screen, vm);
        open = true;
        tab = 0;
        rebinding = -1;
        buildRows();
        fillVm();
    }

    void closeScreen() {
        if (!open) return;
        if (t.ui) t.ui->close(screen);
        screen = ui::kNoScreen;
        open = false;
        rebinding = -1;
    }
};

Service::Service() : m(new Impl()) {}
Service::~Service() { delete m; }

void Service::init(const Targets& targets, const std::string& filePath) {
    m->t = targets;
    m->file = filePath;
    m->value = {};
    if (!filePath.empty() && fileExists(filePath)) {
        std::string error;
        if (!reflect::loadTextFile(reflect::typeOf<Settings>(), &m->value, filePath, text::kSettings, &error))
            MEALKIT_WARN("Settings: %s: %s", filePath.c_str(), error.c_str());
    }
    m->applied = m->value;
    m->apply(true);
    // Somebody who has a screen reader on would not find the switch. Only in a game that offers it, so that it can be switched off again
    if (!filePath.empty() && !fileExists(filePath) && targets.strings && targets.strings->has("settings.gameplay.screenReader") && systemScreenReader()) {
        m->value.gameplay.screenReader = true;
        m->apply(false);
    }
}

const Settings& Service::values() const { return m->value; }

void Service::set(const Settings& value) {
    m->value = value;
    m->change();
}

void Service::open() { m->openScreen(); }
void Service::close() { m->closeScreen(); }
bool Service::isOpen() const { return m->open; }

std::vector<DisplaySize> Service::displaySizes() const { return m->t.window ? m->t.window->displaySizes() : std::vector<DisplaySize>{}; }
bool Service::confirming() const { return m->confirming; }
f64 Service::confirmSecondsLeft() const { return m->confirming ? m->confirmLeft : 0.0; }
void Service::keep() { m->confirming = false; }
void Service::revert() {
    if (m->confirming) m->revert();
}
void Service::rebind(i32 action, u32 slot) {
    const bool ok = m->t.actions && action >= 0 && static_cast<u32>(action) < m->t.actions->count();
    if (ok) m->startRebind(action, slot);
    else m->rebinding = -1;
}
i32 Service::rebindingAction() const { return m->rebinding; }
i32 Service::rebindingSlot() const { return m->rebinding < 0 ? -1 : static_cast<i32>(m->rebindSlot); }
void Service::resetKeys() { m->resetKeys(); }

void Service::update(const Input* input, f64 dt, const PadState* pad) {
    if (m->t.ui) {
        for (const ui::Action& a : m->t.ui->actions()) {
            if (a.name == "settings.open") m->openScreen();
            else if (m->open && a.screen == m->screen) m->handle(a);
        }
    }
    if (m->confirming) {
        m->confirmLeft -= dt;
        if (m->confirmLeft <= 0.0) m->revert(); // reverted if not confirmed
    }
    // Rebinding: the next key, mouse button or gamepad button pressed (Esc cancels)
    if (m->rebinding >= 0 && input && m->t.actions && static_cast<u32>(m->rebinding) < m->t.actions->count()) {
        const u16 buttons = pad && pad->connected ? pad->buttons : 0;
        const bool left = pad && pad->connected && pad->leftTrigger > 0.5f, right = pad && pad->connected && pad->rightTrigger > 0.5f;
        if (!m->rebindArmed) { // the frame it started: remember what's already held
            m->rebindArmed = true;
        } else if (input->keyPressed(key::Escape)) {
            m->rebinding = -1;
        } else {
            const bool isButton = m->t.actions->binding(static_cast<u32>(m->rebinding)).kind == input::ActionKind::Button;
            for (u32 vk = 1; vk < 256 && m->rebinding >= 0; ++vk) {
                if (!input->keyPressed(static_cast<u8>(vk)) || vk == key::Enter) continue; // menu keys aren't rebound
                if (const char* name = input::keyName(static_cast<u8>(vk))) m->finishRebind(input::Source::Key, name);
            }
            if (isButton && m->rebinding >= 0) {
                for (MouseButton mb : {MouseButton::Left, MouseButton::Right, MouseButton::Middle})
                    if (m->rebinding >= 0 && input->mousePressed(mb))
                        m->finishRebind(input::Source::Mouse, mb == MouseButton::Left ? "Left" : mb == MouseButton::Right ? "Right" : "Middle");
                const u16 fresh = static_cast<u16>(buttons & ~m->prevPadButtons);
                for (u32 bit = 0; bit < 16 && m->rebinding >= 0; ++bit)
                    if (fresh & (1u << bit)) m->finishRebind(input::Source::Pad, input::padButtonName(static_cast<u16>(1u << bit)));
                if (m->rebinding >= 0 && left && !m->prevLeftTrigger) m->finishRebind(input::Source::Pad, "LeftTrigger");
                if (m->rebinding >= 0 && right && !m->prevRightTrigger) m->finishRebind(input::Source::Pad, "RightTrigger");
            }
        }
        m->prevPadButtons = buttons;
        m->prevLeftTrigger = left;
        m->prevRightTrigger = right;
    }
    if (m->open) m->fillVm();
}

} // namespace mealkit::settings
