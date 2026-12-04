#include "texture_packs.hpp"

#include <SDL.h>
#include <SDL_image.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

namespace {

const std::array<const char*, 21> RequiredAssets = {
    "board.png",
    "Pieces/bb.png", "Pieces/bq.png", "Pieces/bk.png",
    "Pieces/bp.png", "Pieces/bn.png", "Pieces/br.png",
    "Pieces/wb.png", "Pieces/wq.png", "Pieces/wk.png",
    "Pieces/wp.png", "Pieces/wn.png", "Pieces/wr.png",
    "Audio/capture.wav", "Audio/castle.wav", "Audio/game-end.wav",
    "Audio/game-start.wav", "Audio/move-check.wav", "Audio/move-self.wav",
    "Audio/notify.wav", "Audio/promote.wav"};
constexpr std::uintmax_t MaxPackImageBytes = 32 * 1024 * 1024;
constexpr std::uintmax_t MaxPackAudioBytes = 16 * 1024 * 1024;

bool validPng(const std::string& path, int expectedSize) {
    std::error_code fileSizeError;
    const std::uintmax_t fileSize = std::filesystem::file_size(path, fileSizeError);
    if (fileSizeError || fileSize > MaxPackImageBytes) return false;

    std::ifstream file(path, std::ios::binary);
    std::array<unsigned char, 24> header{};
    if (!file.read(reinterpret_cast<char*>(header.data()), header.size())) {
        return false;
    }

    constexpr std::array<unsigned char, 8> signature = {
        137, 80, 78, 71, 13, 10, 26, 10};
    for (std::size_t i = 0; i < signature.size(); ++i) {
        if (header[i] != signature[i]) return false;
    }
    if (header[12] != 'I' || header[13] != 'H' ||
        header[14] != 'D' || header[15] != 'R') {
        return false;
    }

    const auto readBigEndian = [&header](std::size_t offset) {
        return (static_cast<std::uint32_t>(header[offset]) << 24) |
               (static_cast<std::uint32_t>(header[offset + 1]) << 16) |
               (static_cast<std::uint32_t>(header[offset + 2]) << 8) |
               static_cast<std::uint32_t>(header[offset + 3]);
    };
    if (readBigEndian(16) != static_cast<std::uint32_t>(expectedSize) ||
        readBigEndian(20) != static_cast<std::uint32_t>(expectedSize)) {
        return false;
    }

    SDL_Surface* image = IMG_Load(path.c_str());
    if (image == nullptr) return false;
    const bool valid = image->w == expectedSize && image->h == expectedSize;
    SDL_FreeSurface(image);
    return valid;
}

bool validWav(const std::string& path) {
    std::error_code fileSizeError;
    const std::uintmax_t fileSize = std::filesystem::file_size(path, fileSizeError);
    if (fileSizeError || fileSize == 0 || fileSize > MaxPackAudioBytes) {
        return false;
    }

    SDL_AudioSpec spec{};
    Uint8* buffer = nullptr;
    Uint32 length = 0;
    if (SDL_LoadWAV(path.c_str(), &spec, &buffer, &length) == nullptr) {
        return false;
    }
    SDL_FreeWAV(buffer);
    return length > 0 && spec.channels > 0 && spec.freq > 0;
}

PackAssetState inspectAsset(const std::string& packDirectory,
                            const std::string& relativePath) {
    const std::string path =
        (std::filesystem::path(packDirectory) / relativePath).string();
    std::error_code statusError;
    const std::filesystem::file_status status =
        std::filesystem::symlink_status(path, statusError);
    if (statusError || std::filesystem::is_symlink(status) ||
        !std::filesystem::is_regular_file(status)) {
        return PackAssetState::Missing;
    }

    if (relativePath == "board.png") {
        return validPng(path, 1600)
            ? PackAssetState::Valid : PackAssetState::Invalid;
    }
    if (relativePath.rfind("Pieces/", 0) == 0) {
        return validPng(path, 300)
            ? PackAssetState::Valid : PackAssetState::Invalid;
    }
    return validWav(path)
        ? PackAssetState::Valid : PackAssetState::Invalid;
}

}  // namespace

int TexturePack::missingCount() const {
    int count = 0;
    for (const PackAsset& asset : assets) {
        if (asset.state == PackAssetState::Missing) ++count;
    }
    return count;
}

int TexturePack::invalidCount() const {
    int count = 0;
    for (const PackAsset& asset : assets) {
        if (asset.state == PackAssetState::Invalid) ++count;
    }
    return count;
}

TexturePackManager::TexturePackManager(std::string textureDirectory,
                                       std::string preferenceFile)
    : textureDirectory_(std::move(textureDirectory)),
      preferenceFile_(std::move(preferenceFile)) {}

bool TexturePackManager::initialize(std::string& error, std::string& warning) {
    std::error_code createError;
    std::filesystem::create_directories(textureDirectory_, createError);
    if (createError) {
        error = "Unable to create ChessSkins directory: " + createError.message();
        return false;
    }

    std::filesystem::create_directories(
        std::filesystem::path(preferenceFile_).parent_path(), createError);
    if (createError) {
        error = "Unable to create Chess NX settings directory: " +
                createError.message();
        return false;
    }

    loadPreference(warning);
    return refresh(error);
}

bool TexturePackManager::refresh(std::string& error) {
    packs_.clear();
    std::error_code iteratorError;
    std::filesystem::directory_iterator iterator(
        textureDirectory_, std::filesystem::directory_options::skip_permission_denied,
        iteratorError);
    if (iteratorError) {
        error = "Unable to read ChessSkins directory: " + iteratorError.message();
        return false;
    }

    const std::filesystem::directory_iterator end;
    for (; iterator != end; iterator.increment(iteratorError)) {
        if (iteratorError) {
            error = "Unable to read ChessSkins entries: " + iteratorError.message();
            return false;
        }

        const std::filesystem::directory_entry& entry = *iterator;
        std::error_code entryError;
        if (entry.is_symlink(entryError) || entryError ||
            !entry.is_directory(entryError) || entryError) {
            continue;
        }

        const std::string name = entry.path().filename().string();
        if (name.empty()) continue;

        TexturePack pack;
        pack.name = name;
        pack.directory = entry.path().string();
        pack.assets.reserve(RequiredAssets.size());
        for (const char* relativePath : RequiredAssets) {
            const PackAssetState state = inspectAsset(pack.directory, relativePath);
            pack.assets.push_back({relativePath, state});
            if (state == PackAssetState::Valid) ++pack.validAssetCount;
        }
        packs_.push_back(std::move(pack));
    }
    if (iteratorError) {
        error = "Unable to read ChessSkins entries: " + iteratorError.message();
        return false;
    }
    std::sort(packs_.begin(), packs_.end(),
              [](const TexturePack& left, const TexturePack& right) {
                  return left.name < right.name;
              });

    if (!activePack_.empty()) {
        const TexturePack* active = findPack(activePack_);
        if (active == nullptr || !active->usable()) activePack_.clear();
    }
    return true;
}

bool TexturePackManager::setActivePack(const std::string& name,
                                       std::string& error) {
    if (!name.empty()) {
        const TexturePack* pack = findPack(name);
        if (pack == nullptr) {
            error = "That texture pack is no longer available.";
            return false;
        }
        if (!pack->usable()) {
            error = "This texture pack has no usable images or audio.";
            return false;
        }
    }
    if (!savePreference(name, error)) return false;
    activePack_ = name;
    return true;
}

const std::vector<TexturePack>& TexturePackManager::packs() const {
    return packs_;
}

const std::string& TexturePackManager::activePack() const {
    return activePack_;
}

const TexturePack* TexturePackManager::findPack(const std::string& name) const {
    for (const TexturePack& pack : packs_) {
        if (pack.name == name) return &pack;
    }
    return nullptr;
}

std::string TexturePackManager::activeAssetPath(
    const std::string& relativePath) const {
    const TexturePack* active = findPack(activePack_);
    if (active == nullptr) return {};
    for (const PackAsset& asset : active->assets) {
        if (asset.relativePath == relativePath &&
            asset.state == PackAssetState::Valid) {
            return (std::filesystem::path(active->directory) /
                    relativePath).string();
        }
    }
    return {};
}

const std::string& TexturePackManager::textureDirectory() const {
    return textureDirectory_;
}

bool TexturePackManager::loadPreference(std::string& warning) {
    std::ifstream preference(preferenceFile_, std::ios::binary);
    if (!preference) return true;

    std::array<unsigned char, 4> lengthBytes{};
    preference.read(reinterpret_cast<char*>(lengthBytes.data()),
                    static_cast<std::streamsize>(lengthBytes.size()));
    if (preference.gcount() != static_cast<std::streamsize>(lengthBytes.size())) {
        warning = "SAVED TEXTURE PACK NAME IS INVALID; USING DEFAULT ASSETS.";
        return false;
    }
    const std::uint32_t length =
        static_cast<std::uint32_t>(lengthBytes[0]) |
        (static_cast<std::uint32_t>(lengthBytes[1]) << 8) |
        (static_cast<std::uint32_t>(lengthBytes[2]) << 16) |
        (static_cast<std::uint32_t>(lengthBytes[3]) << 24);
    if (length > 4096) {
        warning = "SAVED TEXTURE PACK NAME IS INVALID; USING DEFAULT ASSETS.";
        return false;
    }

    std::string name(length, '\0');
    if (length > 0) {
        preference.read(name.data(), static_cast<std::streamsize>(length));
        if (preference.gcount() != static_cast<std::streamsize>(length)) {
            warning = "SAVED TEXTURE PACK NAME IS INVALID; USING DEFAULT ASSETS.";
            return false;
        }
    }
    if (name.find('\0') != std::string::npos ||
        preference.peek() != std::char_traits<char>::eof()) {
        warning = "SAVED TEXTURE PACK NAME IS INVALID; USING DEFAULT ASSETS.";
        return false;
    }
    activePack_ = std::move(name);
    return true;
}

bool TexturePackManager::savePreference(const std::string& name,
                                        std::string& error) const {
    if (name.size() > 4096) {
        error = "Texture pack folder name is too long to save.";
        return false;
    }
    std::ofstream preference(preferenceFile_, std::ios::binary | std::ios::trunc);
    if (!preference) {
        error = "Unable to save the active texture pack selection.";
        return false;
    }
    const auto length = static_cast<std::uint32_t>(name.size());
    const std::array<unsigned char, 4> lengthBytes = {
        static_cast<unsigned char>(length & 0xFF),
        static_cast<unsigned char>((length >> 8) & 0xFF),
        static_cast<unsigned char>((length >> 16) & 0xFF),
        static_cast<unsigned char>((length >> 24) & 0xFF)};
    preference.write(reinterpret_cast<const char*>(lengthBytes.data()),
                     static_cast<std::streamsize>(lengthBytes.size()));
    preference.write(name.data(), static_cast<std::streamsize>(name.size()));
    preference.flush();
    if (!preference) {
        error = "Unable to save the active texture pack selection.";
        return false;
    }
    return true;
}
