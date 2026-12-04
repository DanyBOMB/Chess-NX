#pragma once

#include <string>

enum class InputAction {
    None,
    Up,
    Down,
    Left,
    Right,
    Previous,
    Next,
    Confirm,
    Cancel,
    Draw,
    Resign,
    Quit
};

bool initializeInput();
InputAction pollInput();
void beginTextInput();
void endTextInput();
const std::string& textInputValue();
void shutdownInput();
