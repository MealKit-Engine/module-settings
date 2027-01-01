#pragma once

#include "mealkit/core/Reflect.h"
#include "mealkit/core/Types.h"
#include "mealkit/platform/Gamepad.h"
#include "mealkit/platform/Window.h"

#include <string>
#include <vector>

namespace mealkit {
class Input;
class Window;
class FrameLimiter;
namespace render {
class Renderer;
}
namespace audio {
class Engine;
}
namespace feedback {
class Player;
}
namespace loc {
class Strings;
}
namespace ui {
class System;
}
namespace input {
class Actions;
}
} // namespace mealkit

// Player settings (ROADMAP stage 1 "Settings system + standard settings screen"): display, sound, controls, gameplay.
//   The field declarations are the schema. The file is settings.ini in the user folder ("path value" lines, game::userFolder), unrelated to the content hash.
//   The engine opens the standard settings screen assets/ui/settings.ui (the "settings.open" action on a button in any .ui; games use ctx.settings.open()).
//   Item rows are filled from these declarations via list bindings. Changing resolution/window mode reverts unless confirmed within 15 seconds.
// The simulation doesn't read settings (SimCheck blocks including mealkit/settings/). Sensitivity/invert are applied in input actions before quantization.
namespace mealkit::settings {

MEALKIT_ENUM(WindowModeSetting, u8, Windowed, Borderless, Fullscreen);
MEALKIT_ENUM(GraphicsPreset, u8, Low, Medium, High);

// Field descriptions are editor text (English, ko.txt). Game screen text uses the string table "settings.<path>"
MEALKIT_STRUCT(DisplaySettings) {
    MEALKIT_FIELD(WindowModeSetting, windowMode, WindowModeSetting::Windowed, "Window mode");
    MEALKIT_FIELD(u32, width, 1280, "Window width");
    MEALKIT_FIELD(u32, height, 720, "Window height");
    MEALKIT_FIELD(bool, vsync, true, "Vertical sync");
    MEALKIT_FIELD(u32, fpsLimit, 0, "Frame limit (0 is none)");
    MEALKIT_FIELD(f32, renderScale, 1.0f, "Render scale");
    MEALKIT_FIELD(GraphicsPreset, preset, GraphicsPreset::High, "Graphics preset (render::Renderer::setQualityLevel: High is every feature as the project set it)");
    MEALKIT_FIELD(f32, fov, 60.0f, "Field of view (degrees)");
    MEALKIT_FIELD(f32, brightness, 1.0f, "Brightness");
    // Disabling post effects (render::PostOptions, before the scene's values)
    MEALKIT_FIELD(bool, bloom, true, "Bloom");
    MEALKIT_FIELD(bool, antiAliasing, true, "Anti-aliasing (FXAA)");
    MEALKIT_FIELD(bool, filmGrain, true, "Film grain");
    MEALKIT_FIELD(bool, chromaticAberration, true, "Chromatic aberration");
    // HDR output (render::HdrOutput), used while the display under the window has HDR on. The standard settings screen has the rows then, in a game with
    // the texts for them ("settings.display.hdr" ...)
    MEALKIT_FIELD(bool, hdr, false, "HDR output");
    MEALKIT_FIELD(f32, hdrPaperWhite, 200.0f, "HDR: brightness of white (nits)");
    MEALKIT_FIELD(f32, hdrPeak, 0.0f, "HDR: brightest highlights (nits, 0 is what the display says)");
    MEALKIT_FIELD(f32, hdrUi, 1.0f, "HDR: brightness of the interface (1 is as white)");
};

MEALKIT_ENUM(ColorBlindSetting, u8, Off, Protanopia, Deuteranopia, Tritanopia); // render::ColorBlindMode order

MEALKIT_STRUCT(AudioSettings) {
    MEALKIT_FIELD(f32, master, 1.0f, "Master volume");
    MEALKIT_FIELD(f32, music, 0.8f, "Music volume");
    MEALKIT_FIELD(f32, sfx, 1.0f, "Effects volume");
    MEALKIT_FIELD(f32, ui, 1.0f, "Interface volume");
    MEALKIT_FIELD(f32, voice, 1.0f, "Voice volume");
    MEALKIT_FIELD(bool, muteUnfocused, true, "Mute when the window is in the background");
    // Applied like the volumes (audio 0.1.6 on; an older engine only keeps it). The standard settings screen has a row for it when the project has
    // output presets (audio::Engine::outputs())
    MEALKIT_FIELD(std::string, output, {}, "Output preset, a snapshot of sounds.events (headphones, TV, night; empty is none)");
    // Audio 0.1.9 on. A change of surround opens the sound device again; the row for headphones is only there when the game has a spatializer
    MEALKIT_FIELD(bool, surround, false, "Surround (5.1 or 7.1 when the device has it; off is stereo)");
    MEALKIT_FIELD(bool, headphones, false, "3D sound for headphones (HRTF)");
};

MEALKIT_ENUM(VoiceModeSetting, u8, Off, PushToTalk, Activation); // voice::TalkMode order

// Voice chat (the voice module). Off by default: nothing is captured or sent until the player turns it on
MEALKIT_STRUCT(VoiceSettings) {
    MEALKIT_FIELD(VoiceModeSetting, mode, VoiceModeSetting::Off, "Voice chat (Off, Push to talk, Voice activation)");
    MEALKIT_FIELD(std::string, inputDevice, {}, "Microphone (empty is the system default)");
    MEALKIT_FIELD(f32, micVolume, 1.0f, "Microphone volume");
};

MEALKIT_STRUCT(ControlSettings) {
    MEALKIT_FIELD(f32, mouseSensitivity, 1.0f, "Mouse sensitivity");
    MEALKIT_FIELD(bool, invertY, false, "Invert mouse Y");
    MEALKIT_FIELD(f32, padSensitivity, 1.0f, "Gamepad sensitivity");
    MEALKIT_FIELD(bool, padInvertY, false, "Invert gamepad Y");
    // Accessibility: bindings marked `hold` in input.bindings switch on/off with a press instead of being held
    MEALKIT_FIELD(bool, toggleHolds, false, "Toggle instead of holding buttons");
    // How strong the gamepad rumbles, 0 is off (view only: feedback::Player::setRumbleScale). The standard settings screen has the row when the game has
    // a "settings.controls.padRumble" text or its feedback table rumbles
    MEALKIT_FIELD(f32, padRumble, 1.0f, "Gamepad rumble");
};

MEALKIT_STRUCT(GameplaySettings) {
    MEALKIT_FIELD(std::string, language, {}, "Language (empty follows the player's system)");
    MEALKIT_FIELD(f32, uiScale, 1.0f, "Interface scale");
    // Audio 0.1.10 on. The standard settings screen has a row for it when assets/voices/ has two languages or more
    MEALKIT_FIELD(std::string, voiceLanguage, {}, "Voice language (empty follows the text)");
    // Accessibility of the game's screens (ui::System). The standard settings screen has a row for each one the game has a text for
    // ("settings.gameplay.textScale" ... in its string tables)
    MEALKIT_FIELD(f32, textScale, 1.0f, "Text size");
    MEALKIT_FIELD(bool, reducedMotion, false, "Less motion in menus");
    MEALKIT_FIELD(bool, highContrast, false, "High contrast");
    // Starts on when the player's system has a screen reader running (Service::init without a settings file, in a game with the text for the row)
    MEALKIT_FIELD(bool, screenReader, false, "Read menus aloud");
    MEALKIT_FIELD(f32, speechRate, 1.0f, "Speed of the voice");
    MEALKIT_FIELD(bool, chatFilter, true, "Hide bad words in chat and names");
    MEALKIT_FIELD(bool, subtitles, true, "Subtitles");
    // Accessibility: reduce or turn off the feedback table's shake/flash (screen color)/hitstop (view only, unrelated to the simulation)
    MEALKIT_FIELD(f32, shakeScale, 1.0f, "Screen shake");
    MEALKIT_FIELD(f32, flashScale, 1.0f, "Screen flashes");
    MEALKIT_FIELD(bool, hitStop, true, "Hit stop (brief screen freeze)");
    MEALKIT_FIELD(bool, showNetwork, true, "Show network status (ping, waiting for a player)");
    MEALKIT_FIELD(bool, crossplay, true, "Crossplay (play with other operating systems)");
    MEALKIT_FIELD(ColorBlindSetting, colorBlind, ColorBlindSetting::Off, "Color blindness correction"); // screen color LUT
};

MEALKIT_STRUCT(Settings) {
    MEALKIT_FIELD(DisplaySettings, display, {}, "Display");
    MEALKIT_FIELD(AudioSettings, audio, {}, "Audio");
    MEALKIT_FIELD(VoiceSettings, voice, {}, "Voice chat");
    MEALKIT_FIELD(ControlSettings, controls, {}, "Controls");
    MEALKIT_FIELD(GameplaySettings, gameplay, {}, "Gameplay");
};

inline constexpr const char* kSettingsFile = "settings.ini";     // user folder
inline constexpr const char* kSettingsScreen = "ui/settings.ui"; // relative to assets
inline constexpr f64 kConfirmSeconds = 15.0;                       // display change confirmation

// Holds settings, reads/writes them, applies them to the engine, and opens the standard settings screen. The engine (shipping exe, editor play, join windows) makes one.
class Service {
public:
    struct Targets { // where to apply (missing ones are skipped)
        Window* window = nullptr; // nullptr in editor play (doesn't change the editor window's mode)
        render::Renderer* renderer = nullptr;
        FrameLimiter* limiter = nullptr;
        audio::Engine* audio = nullptr;
        feedback::Player* feedback = nullptr; // accessibility scales (shake/flash/hitstop)
        loc::Strings* strings = nullptr;
        ui::System* ui = nullptr;
        input::Actions* actions = nullptr;
        std::string projectLanguage = "ko"; // texts missing in the shown language come from here
        std::string startLanguage;          // shown while the player picked none (0.3.1, empty: projectLanguage)
        bool lockQuality = false; // the project locks the graphics preset at High (ProjectSettings::qualityLock)
    };

    Service();
    ~Service();
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;

    // Reads the file (not saved if empty string) and applies everything
    void init(const Targets& targets, const std::string& filePath);
    const Settings& values() const;
    // Changes a value, applies, and saves (a confirmation window when display size/mode change)
    void set(const Settings& value);

    void open();  // standard settings screen
    void close();
    bool isOpen() const;

    // For a game that draws its own settings window instead of the standard screen (the same behaviour as that screen)
    std::vector<DisplaySize> displaySizes() const; // the window's monitor sizes; empty in editor play (no window is changed)
    bool confirming() const;                       // a display size/mode change waits for keep() or revert()
    f64 confirmSecondsLeft() const;                // reverts by itself at 0
    void keep();
    void revert();
    // The next input pressed becomes the binding in `slot` of input action `action` (input::Actions index; Esc cancels), saved to the
    // player's bindings. A Button takes a key, a mouse button (Left, Right, Middle) or a gamepad button/trigger (slot = which word of
    // that device's list); Axis/Axis2 take a key for direction `slot`. Another action already using it swaps with this one's old input.
    // -1: none waiting
    void rebind(i32 action, u32 slot = 0);
    i32 rebindingAction() const;
    i32 rebindingSlot() const;
    void resetKeys(); // every action back to the project's bindings
    // Every frame (after ui.update, before game update): settings screen actions, rebinding input, confirmation timer.
    // `pad` (the first gamepad) lets a gamepad button be pressed while rebinding; nullptr: keyboard and mouse only
    void update(const Input* input, f64 dt, const PadState* pad = nullptr);

private:
    struct Impl;
    Impl* m;
};

} // namespace mealkit::settings
