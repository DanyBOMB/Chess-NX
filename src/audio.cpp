#include "audio.hpp"
#include "texture_packs.hpp"

#include <array>
#include <climits>
#include <cstring>
#include <filesystem>
#include <utility>

namespace {

constexpr std::array<const char*, 8> audioFiles = {
    "move-self.wav", "capture.wav", "castle.wav", "move-check.wav",
    "promote.wav", "game-start.wav", "game-end.wav", "notify.wav"};

std::size_t cueIndex(AudioCue cue) {
    return static_cast<std::size_t>(cue);
}

bool loadSound(const std::string& path, const SDL_AudioSpec& desired,
               std::vector<Uint8>& output, std::string& error) {
    std::error_code fileSizeError;
    const std::uintmax_t fileSize = std::filesystem::file_size(path, fileSizeError);
    if (fileSizeError || fileSize == 0 || fileSize > 16 * 1024 * 1024) {
        error = std::string("Audio clip has an invalid or excessive size: ") + path;
        return false;
    }

    SDL_AudioSpec sourceSpec{};
    Uint8* sourceBuffer = nullptr;
    Uint32 sourceLength = 0;
    if (SDL_LoadWAV(path.c_str(), &sourceSpec, &sourceBuffer, &sourceLength) == nullptr) {
        error = std::string("Unable to load ") + path + ": " + SDL_GetError();
        return false;
    }

    SDL_AudioCVT converter;
    const int conversionRequired = SDL_BuildAudioCVT(
        &converter, sourceSpec.format, sourceSpec.channels, sourceSpec.freq,
        desired.format, desired.channels, desired.freq);
    if (conversionRequired < 0) {
        error = std::string("Unable to convert ") + path + ": " + SDL_GetError();
        SDL_FreeWAV(sourceBuffer);
        return false;
    }

    if (conversionRequired == 0) {
        output.assign(sourceBuffer, sourceBuffer + sourceLength);
    } else {
        if (converter.len_mult <= 0 ||
            sourceLength > static_cast<Uint32>(INT_MAX / converter.len_mult) ||
            static_cast<std::uint64_t>(sourceLength) *
                    static_cast<unsigned int>(converter.len_mult) >
                32ULL * 1024 * 1024) {
            error = std::string("Audio clip is too large: ") + path;
            SDL_FreeWAV(sourceBuffer);
            return false;
        }
        converter.len = static_cast<int>(sourceLength);
        converter.buf = static_cast<Uint8*>(
            SDL_malloc(static_cast<std::size_t>(sourceLength) * converter.len_mult));
        if (converter.buf == nullptr) {
            error = std::string("Unable to allocate audio buffer for ") + path;
            SDL_FreeWAV(sourceBuffer);
            return false;
        }
        std::memcpy(converter.buf, sourceBuffer, sourceLength);
        if (SDL_ConvertAudio(&converter) != 0) {
            error = std::string("Unable to convert ") + path + ": " + SDL_GetError();
            SDL_free(converter.buf);
            SDL_FreeWAV(sourceBuffer);
            return false;
        }
        output.assign(converter.buf, converter.buf + converter.len_cvt);
        SDL_free(converter.buf);
    }
    SDL_FreeWAV(sourceBuffer);
    return true;
}

}  // namespace

bool AudioPlayer::initialize(const std::string& assetDirectory, std::string& error) {
    (void)assetDirectory;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        error = SDL_GetError();
        return false;
    }

    SDL_AudioSpec desired{};
    desired.freq = 22050;
    desired.format = AUDIO_S16SYS;
    desired.channels = 2;
    desired.samples = 1024;
    device_ = SDL_OpenAudioDevice(nullptr, 0, &desired, nullptr, 0);
    if (device_ == 0) {
        error = SDL_GetError();
        return false;
    }

    SDL_PauseAudioDevice(device_, 0);
    sounds_ = {};
    available_ = true;
    return true;
}

bool AudioPlayer::applyTexturePack(const TexturePackManager& packs,
                                   std::string& warning, std::string& error) {
    if (!available_) {
        error = "Audio is not initialized.";
        return false;
    }

    SDL_AudioSpec desired{};
    desired.freq = 22050;
    desired.format = AUDIO_S16SYS;
    desired.channels = 2;
    desired.samples = 1024;
    std::array<Sound, 8> replacement{};

    for (std::size_t i = 0; i < audioFiles.size(); ++i) {
        const std::string customPath =
            packs.activeAssetPath(std::string("Audio/") + audioFiles[i]);
        std::string customError;
        if (!customPath.empty() &&
            loadSound(customPath, desired, replacement[i].bytes, customError)) {
            continue;
        } else if (!customPath.empty()) {
            if (!warning.empty()) warning += " ";
            warning += std::string("SOUND DISABLED FOR ") + audioFiles[i] + ".";
        }
    }

    sounds_ = std::move(replacement);
    return true;
}

bool AudioPlayer::play(AudioCue cue) {
    if (!available_) return false;
    const Sound& sound = sounds_[cueIndex(cue)];
    if (sound.bytes.empty()) return false;
    SDL_ClearQueuedAudio(device_);
    if (SDL_QueueAudio(device_, sound.bytes.data(),
                       static_cast<Uint32>(sound.bytes.size())) != 0) {
        return false;
    }
    return true;
}

void AudioPlayer::shutdown() {
    available_ = false;
    sounds_ = {};
    if (device_ != 0) {
        SDL_ClearQueuedAudio(device_);
        SDL_CloseAudioDevice(device_);
        device_ = 0;
    }
}

bool AudioPlayer::available() const {
    return available_;
}
