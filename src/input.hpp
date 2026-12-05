#pragma once

#include <cstddef>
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
void beginTextInput(std::size_t maxBytes = 64);
void endTextInput();
const std::string& textInputValue();
std::string takeTextInputValue();
void shutdownInput();
