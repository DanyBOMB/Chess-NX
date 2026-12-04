#pragma once

#include <SDL.h>

#include <array>
#include <string>
#include <vector>

class TexturePackManager;

enum class AudioCue {
    Move,
    Capture,
    Castle,
    Check,
    Promotion,
    GameStart,
    GameEnd,
    Notify
};

class AudioPlayer {
public:
    bool initialize(const std::string& assetDirectory, std::string& error);
    bool applyTexturePack(const TexturePackManager& packs,
                          std::string& warning, std::string& error);
    bool play(AudioCue cue);
    void shutdown();
    bool available() const;

private:
    struct Sound {
        std::vector<Uint8> bytes;
    };

    SDL_AudioDeviceID device_ = 0;
    std::array<Sound, 8> sounds_{};
    bool available_ = false;
};
