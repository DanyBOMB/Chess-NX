#include "input.hpp"

#include <SDL.h>

#include <cstring>
#include <string>

namespace {

SDL_GameController* controller = nullptr;
SDL_Joystick* joystick = nullptr;
InputAction lastStickAction = InputAction::None;
Uint32 lastStickRepeat = 0;
bool textInputActive = false;
std::size_t textInputMaxBytes = 64;
std::string textInput;

void clearText() {
    volatile char* bytes = textInput.empty() ? nullptr : &textInput[0];
    for (std::size_t i = 0; i < textInput.size(); ++i) bytes[i] = '\0';
    textInput.clear();
}

void removeLastUtf8Codepoint(std::string& value) {
    if (value.empty()) return;
    std::size_t start = value.size() - 1;
    while (start > 0 &&
           (static_cast<unsigned char>(value[start]) & 0xC0) == 0x80) {
        --start;
    }
    value.erase(start);
}

InputAction controllerButton(SDL_GameControllerButton button) {
    switch (button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: return InputAction::Up;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return InputAction::Down;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return InputAction::Left;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return InputAction::Right;
        case SDL_CONTROLLER_BUTTON_A: return InputAction::Cancel;
        case SDL_CONTROLLER_BUTTON_B: return InputAction::Confirm;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return InputAction::Previous;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return InputAction::Next;
        case SDL_CONTROLLER_BUTTON_START: return InputAction::Quit;
        case SDL_CONTROLLER_BUTTON_X: return InputAction::Draw;
        case SDL_CONTROLLER_BUTTON_Y: return InputAction::Resign;
        default: return InputAction::None;
    }
}

void openController(int deviceIndex) {
    if (SDL_IsGameController(deviceIndex)) {
        if (controller != nullptr) SDL_GameControllerClose(controller);
        controller = SDL_GameControllerOpen(deviceIndex);
    } else {
        if (joystick != nullptr) SDL_JoystickClose(joystick);
        joystick = SDL_JoystickOpen(deviceIndex);
    }
}

InputAction axisAction(Sint16 x, Sint16 y) {
    if (y < -14000) return InputAction::Up;
    if (y > 14000) return InputAction::Down;
    if (x < -14000) return InputAction::Left;
    if (x > 14000) return InputAction::Right;
    return InputAction::None;
}

InputAction readStick() {
    Sint16 x = 0;
    Sint16 y = 0;
    if (controller != nullptr && SDL_GameControllerGetAttached(controller)) {
        x = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX);
        y = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTY);
    } else if (joystick != nullptr && SDL_JoystickGetAttached(joystick)) {
        if (SDL_JoystickNumAxes(joystick) > 0) x = SDL_JoystickGetAxis(joystick, 0);
        if (SDL_JoystickNumAxes(joystick) > 1) y = SDL_JoystickGetAxis(joystick, 1);
    }

    const InputAction action = axisAction(x, y);
    const Uint32 now = SDL_GetTicks();
    if (action == InputAction::None) {
        lastStickAction = InputAction::None;
        return InputAction::None;
    }
    if (action != lastStickAction || now - lastStickRepeat >= 160) {
        lastStickAction = action;
        lastStickRepeat = now;
        return action;
    }
    return InputAction::None;
}

}  // namespace

bool initializeInput() {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        openController(i);
        if (controller != nullptr || joystick != nullptr) break;
    }
    return true;
}

InputAction pollInput() {
    InputAction action = InputAction::None;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        InputAction eventAction = InputAction::None;
        switch (event.type) {
            case SDL_QUIT:
                eventAction = InputAction::Quit;
                break;
            case SDL_KEYDOWN:
                if (event.key.repeat) break;
                if (textInputActive) {
                    if (event.key.keysym.sym == SDLK_RETURN ||
                        event.key.keysym.sym == SDLK_KP_ENTER) {
                        eventAction = InputAction::Confirm;
                    } else if (event.key.keysym.sym == SDLK_ESCAPE) {
                        eventAction = InputAction::Cancel;
                    } else if (event.key.keysym.sym == SDLK_BACKSPACE) {
                        removeLastUtf8Codepoint(textInput);
                    }
                    break;
                }
                switch (event.key.keysym.sym) {
                    case SDLK_UP:
                    case SDLK_w: eventAction = InputAction::Up; break;
                    case SDLK_DOWN:
                    case SDLK_s: eventAction = InputAction::Down; break;
                    case SDLK_LEFT:
                    case SDLK_a: eventAction = InputAction::Left; break;
                    case SDLK_RIGHT:
                    case SDLK_d: eventAction = InputAction::Right; break;
                    case SDLK_RETURN:
                    case SDLK_SPACE: eventAction = InputAction::Confirm; break;
                    case SDLK_ESCAPE:
                    case SDLK_BACKSPACE:
                    case SDLK_b: eventAction = InputAction::Cancel; break;
                    case SDLK_q: eventAction = InputAction::Quit; break;
                    case SDLK_x: eventAction = InputAction::Draw; break;
                    case SDLK_y: eventAction = InputAction::Resign; break;
                    default: break;
                }
                break;
            case SDL_TEXTINPUT:
                if (textInputActive &&
                    textInput.size() + std::strlen(event.text.text) <=
                        textInputMaxBytes) {
                    textInput += event.text.text;
                }
                break;
            case SDL_CONTROLLERDEVICEADDED:
                if (controller == nullptr && joystick == nullptr) {
                    openController(event.cdevice.which);
                }
                break;
            case SDL_CONTROLLERDEVICEREMOVED:
                if (controller != nullptr &&
                    SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller)) == event.cdevice.which) {
                    SDL_GameControllerClose(controller);
                    controller = nullptr;
                }
                break;
            case SDL_CONTROLLERBUTTONDOWN:
                eventAction = controllerButton(
                    static_cast<SDL_GameControllerButton>(event.cbutton.button));
                break;
            case SDL_JOYHATMOTION:
                if (event.jhat.value & SDL_HAT_UP) eventAction = InputAction::Up;
                else if (event.jhat.value & SDL_HAT_DOWN) eventAction = InputAction::Down;
                else if (event.jhat.value & SDL_HAT_LEFT) eventAction = InputAction::Left;
                else if (event.jhat.value & SDL_HAT_RIGHT) eventAction = InputAction::Right;
                break;
            case SDL_JOYBUTTONDOWN:
                if (event.jbutton.button == 0) eventAction = InputAction::Cancel;
                else if (event.jbutton.button == 1) eventAction = InputAction::Confirm;
                else if (event.jbutton.button == 4) eventAction = InputAction::Previous;
                else if (event.jbutton.button == 5) eventAction = InputAction::Next;
                else if (event.jbutton.button == 6) eventAction = InputAction::Quit;
                break;
            default:
                break;
        }
        if (action == InputAction::None && eventAction != InputAction::None) {
            action = eventAction;
        }
    }
    return action != InputAction::None ? action : readStick();
}

void beginTextInput(std::size_t maxBytes) {
    clearText();
    textInputMaxBytes = maxBytes;
    textInputActive = true;
    SDL_StartTextInput();
}

void endTextInput() {
    if (textInputActive) SDL_StopTextInput();
    textInputActive = false;
    clearText();
}

const std::string& textInputValue() {
    return textInput;
}

std::string takeTextInputValue() {
    std::string value = textInput;
    clearText();
    return value;
}

void shutdownInput() {
    endTextInput();
    if (controller != nullptr) {
        SDL_GameControllerClose(controller);
        controller = nullptr;
    }
    if (joystick != nullptr) {
        SDL_JoystickClose(joystick);
        joystick = nullptr;
    }
}
