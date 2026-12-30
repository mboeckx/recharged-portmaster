// A handheld's pad without sticks (the GKD Pixel 2's) as a Wii Remote and
// Nunchuk: a virtual pad with buttons and no axes, through SDL and native WPAD.
#include "platform/desktop_dpd.h"
#include "platform/desktop_wpad.h"
#include "platform/wpad_sdl.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <revolution/wpad/WPAD.h>

#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace {
unsigned checks{};
SDL_Window* window{};
SDL_Joystick* pad{};
void Check(bool value, const std::string& message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}
void Service() {
    SDL_PumpEvents();
    mscharged::platform::ServiceDesktopWpad();
    mscharged::platform::ServiceWpadSDL();
}
template<class F> void Until(F fn, const std::string& message) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!fn()) {
        Service();
        Check(std::chrono::steady_clock::now() < deadline, message);
        SDL_Delay(2);
    }
    ++checks;
}
WPADFSStatus Report() {
    WPADFSStatus status{};
    WPADRead(0, reinterpret_cast<WPADStatus*>(&status));
    return status;
}
void Press(SDL_GamepadButton button, bool down) { SDL_SetJoystickVirtualButton(pad, button, down); }
void Settle() { for (int n = 0; n != 15; ++n) { Service(); SDL_Delay(2); } }
// `button` (with `held` down too) presses exactly `wii`.
void Presses(SDL_GamepadButton button, unsigned wii, const char* what, int held = -1) {
    if (held >= 0) Press(SDL_GamepadButton(held), true);
    Press(button, true);
    Until([&] { return Report().button == wii; }, std::string(what) + ": not pressed");
    Settle();
    Check(Report().button == wii, std::string(what) + ": presses something else too");
    Press(button, false);
    if (held >= 0) Press(SDL_GamepadButton(held), false);
    Until([] { return Report().button == 0 && Report().fsStickX == 0 && Report().fsStickY == 0; },
          std::string(what) + ": not let go");
}
void Stick(SDL_GamepadButton button, int x, int y, const char* what) {
    Press(button, true);
    Until([&] { const auto r = Report(); return r.fsStickX * x + r.fsStickY * y > 60; }, std::string(what) + ": no stick");
    Check(Report().button == 0, std::string(what) + ": presses a button in a match");
    Press(button, false);
    Until([] { return Report().fsStickX == 0 && Report().fsStickY == 0; }, std::string(what) + ": not let go");
}
bool WholeWindow(void*, SDL_Window* target, mscharged::platform::DesktopDpdProjection* projection) {
    int w = 0, h = 0;
    SDL_GetWindowSize(target, &w, &h);
    *projection = {1, 0.0f, 0.0f, float(w), float(h)};
    return true;
}
}

int main(int, char**) {
    try {
        Check(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD), "SDL did not start");
        window = SDL_CreateWindow("Stickless pad", 640, 480, SDL_WINDOW_HIDDEN);
        Check(window, "No window");
        SDL_VirtualJoystickDesc d;
        SDL_INIT_INTERFACE(&d);
        d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        d.vendor_id = 0x1234;
        d.product_id = 0x4321;
        d.name = "Handheld pad without sticks";
        d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        d.naxes = 2;
        d.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
        // Its L2 and R2 are digital; it has no stick at all.
        d.axis_mask = (1u << SDL_GAMEPAD_AXIS_LEFT_TRIGGER) | (1u << SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
        const SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
        Check(id != 0, "No virtual pad");
        pad = SDL_OpenJoystick(id);
        Check(pad, "The virtual pad did not open");
        SDL_SetJoystickVirtualAxis(pad, 0, SDL_JOYSTICK_AXIS_MIN);
        SDL_SetJoystickVirtualAxis(pad, 1, SDL_JOYSTICK_AXIS_MIN);

        mscharged::platform::ConfigureWpadSDL({0, 3, false, false});
        mscharged::platform::DesktopWpadSettings settings{};
        settings.gamepads = settings.gamepad_players = true;
        settings.gamepad_channels = {0, -1, -1, -1};
        settings.pointer_projection = WholeWindow;
        settings.gamepad_profiles[0].follow_controller = true;
        mscharged::platform::InitializeDesktopWpad(window, settings);
        WPADInit();
        SDL_Event focus{};
        focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
        focus.window.windowID = SDL_GetWindowID(window);
        SDL_PushEvent(&focus);
        WPADDeviceType type{};
        Until([&] { return WPADProbe(0, &type) == WPAD_ERR_OK && type == WPAD_DEV_FREESTYLE; },
              "The pad did not connect as a Wii Remote with Nunchuk");
        Check(WPADSetDataFormat(0, WPAD_FMT_FS_BTN_ACC) == WPAD_ERR_OK, "Format rejected");
        Until([] { return Report().button == 0; }, "The pad rests with a button pressed");

        // The match's controls (docs/HANDHELD.md).
        Presses(SDL_GAMEPAD_BUTTON_SOUTH, WPAD_BUTTON_B, "A");
        Presses(SDL_GAMEPAD_BUTTON_EAST, WPAD_BUTTON_A, "B");
        Presses(SDL_GAMEPAD_BUTTON_WEST, WPAD_BUTTON_A | WPAD_BUTTON_FS_Z, "X");
        Presses(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, WPAD_BUTTON_FS_C, "L1");
        Presses(SDL_GAMEPAD_BUTTON_START, WPAD_BUTTON_1, "START");
        Presses(SDL_GAMEPAD_BUTTON_BACK, WPAD_BUTTON_HOME, "SELECT");
        Presses(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, WPAD_BUTTON_RIGHT, "R1");
        Presses(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, WPAD_BUTTON_LEFT, "R1 with left", SDL_GAMEPAD_BUTTON_DPAD_LEFT);
        Presses(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, WPAD_BUTTON_UP, "R1 with up", SDL_GAMEPAD_BUTTON_DPAD_UP);
        Presses(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, WPAD_BUTTON_DOWN, "R1 with down", SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        Stick(SDL_GAMEPAD_BUTTON_DPAD_LEFT, -1, 0, "Left");
        Stick(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, 1, 0, "Right");
        Stick(SDL_GAMEPAD_BUTTON_DPAD_UP, 0, 1, "Up");
        Stick(SDL_GAMEPAD_BUTTON_DPAD_DOWN, 0, -1, "Down");
        // R2: Z alone.
        SDL_SetJoystickVirtualAxis(pad, 1, SDL_JOYSTICK_AXIS_MAX);
        Until([] { return Report().button == WPAD_BUTTON_FS_Z; }, "R2: not pressed");
        SDL_SetJoystickVirtualAxis(pad, 1, SDL_JOYSTICK_AXIS_MIN);
        Until([] { return Report().button == 0; }, "R2: not let go");
        // Y shakes the Remote and L2 the Nunchuk: motion, never a button.
        for (const bool remote : {true, false}) {
            const auto press = [&](bool down) {
                if (remote) Press(SDL_GAMEPAD_BUTTON_NORTH, down);
                else SDL_SetJoystickVirtualAxis(pad, 0, down ? SDL_JOYSTICK_AXIS_MAX : SDL_JOYSTICK_AXIS_MIN);
            };
            const auto rest = Report();
            press(true);
            Until([&] {
                const auto r = Report();
                return remote ? r.accX != rest.accX || r.accY != rest.accY || r.accZ != rest.accZ
                              : r.fsAccX != rest.fsAccX || r.fsAccY != rest.fsAccY || r.fsAccZ != rest.fsAccZ;
            }, remote ? "Y: no shake" : "L2: no shake");
            Check(Report().button == 0, "A shake pressed a button");
            press(false);
            Settle();
        }
        // In menus the pointer camera is on: A confirms, B goes back, L1 and R1
        // turn pages. A held from the menu into the match does not shoot.
        WPADControlDpd(0, WPAD_DPD_STANDARD, nullptr);
        Until([] { return WPADIsDpdEnabled(0); }, "The pointer camera did not start");
        Settle();
        Presses(SDL_GAMEPAD_BUTTON_SOUTH, WPAD_BUTTON_A, "A in a menu");
        Presses(SDL_GAMEPAD_BUTTON_EAST, WPAD_BUTTON_B, "B in a menu");
        Presses(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, WPAD_BUTTON_MINUS, "L1 in a menu");
        Presses(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, WPAD_BUTTON_PLUS, "R1 in a menu");
        // The D-pad for the game's menus: held, and each press told once, also
        // one that was let go before it was asked for.
        const auto dpad = [] { return mscharged::platform::TakeDesktopDpad(0); };
        dpad();
        Check(dpad().focus && !mscharged::platform::TakeDesktopDpad(1).focus, "The pad without sticks has no focus");
        for (const auto& [button, bit] : {std::pair{SDL_GAMEPAD_BUTTON_DPAD_UP, 1u}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, 2u},
                                          {SDL_GAMEPAD_BUTTON_DPAD_LEFT, 4u}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, 8u}}) {
            Press(button, true);
            Settle();
            const auto held = dpad();
            Check(held.held == bit && held.pressed == bit, "The D-pad's direction in a menu");
            Settle();
            Check(dpad().held == bit && dpad().pressed == 0, "A held direction is no new press");
            Press(button, false);
            Settle();
            Check(dpad().held == 0, "A direction let go");
            Press(button, true);
            Settle();
            Press(button, false);
            Settle();
            const auto tapped = dpad();
            Check(tapped.held == 0 && tapped.pressed == bit, "A tap between two frames is lost");
        }
        // Recharged's pages take the D-pad while they show.
        mscharged::platform::SetNativeWpadPanelHold(true);
        Settle();
        Press(SDL_GAMEPAD_BUTTON_DPAD_UP, true);
        Settle();
        Check(dpad().held == 0 && dpad().pressed == 0, "The D-pad moves the menu under a page");
        Press(SDL_GAMEPAD_BUTTON_DPAD_UP, false);
        Settle();
        mscharged::platform::SetNativeWpadPanelHold(false);
        Settle();
        Press(SDL_GAMEPAD_BUTTON_SOUTH, true);
        Until([] { return Report().button == WPAD_BUTTON_A; }, "A in a menu: not pressed");
        WPADControlDpd(0, WPAD_DPD_DISABLE, nullptr);
        Until([] { return !WPADIsDpdEnabled(0); }, "The pointer camera did not stop");
        Settle();
        Check(Report().button == WPAD_BUTTON_A, "A held from a menu into a match changed");
        Press(SDL_GAMEPAD_BUTTON_SOUTH, false);
        Until([] { return Report().button == 0; }, "A: not let go");
        Presses(SDL_GAMEPAD_BUTTON_SOUTH, WPAD_BUTTON_B, "A after a menu");
        // The game says what is played: the match's controls with the pointer
        // camera on (a hard hit leaves it on), a menu's with it off.
        using mscharged::platform::SetDesktopMatch;
        SetDesktopMatch(true, {});
        WPADControlDpd(0, WPAD_DPD_STANDARD, nullptr);
        Until([] { return WPADIsDpdEnabled(0); }, "The pointer camera did not start again");
        Settle();
        Presses(SDL_GAMEPAD_BUTTON_SOUTH, WPAD_BUTTON_B, "A in a match with the camera on");
        Presses(SDL_GAMEPAD_BUTTON_EAST, WPAD_BUTTON_A, "B in a match with the camera on");
        Presses(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, WPAD_BUTTON_FS_C, "L1 in a match with the camera on");
        Presses(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, WPAD_BUTTON_RIGHT, "R1 in a match with the camera on");
        Presses(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, WPAD_BUTTON_UP, "R1 with up, camera on", SDL_GAMEPAD_BUTTON_DPAD_UP);
        // Off the ball A switches players as B does; another player's state is theirs.
        SetDesktopMatch(true, {true, false, false, false});
        Presses(SDL_GAMEPAD_BUTTON_SOUTH, WPAD_BUTTON_A, "A off the ball");
        Presses(SDL_GAMEPAD_BUTTON_EAST, WPAD_BUTTON_A, "B off the ball");
        SetDesktopMatch(true, {false, true, true, true});
        Presses(SDL_GAMEPAD_BUTTON_SOUTH, WPAD_BUTTON_B, "A on the ball");
        // One press stays what it was as the ball changes hands.
        for (const bool off : {true, false}) {
            SetDesktopMatch(true, {off, false, false, false});
            const unsigned wii = off ? WPAD_BUTTON_A : WPAD_BUTTON_B;
            Press(SDL_GAMEPAD_BUTTON_SOUTH, true);
            Until([&] { return Report().button == wii; }, "A as the ball changes hands: not pressed");
            SetDesktopMatch(true, {!off, false, false, false});
            Settle();
            Check(Report().button == wii, "A changed while it was held");
            Press(SDL_GAMEPAD_BUTTON_SOUTH, false);
            Until([] { return Report().button == 0; }, "A as the ball changes hands: not let go");
        }
        SetDesktopMatch(false, {});
        WPADControlDpd(0, WPAD_DPD_DISABLE, nullptr);
        Until([] { return !WPADIsDpdEnabled(0); }, "The pointer camera did not stop again");
        Settle();
        Presses(SDL_GAMEPAD_BUTTON_SOUTH, WPAD_BUTTON_A, "A in a film");
        mscharged::platform::ShutdownDesktopWpad();
        WPADShutdown();
        std::printf("Stickless pad: %u checks passed\n", checks);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Stickless pad test failed: %s\n", error.what());
        return 1;
    }
}
