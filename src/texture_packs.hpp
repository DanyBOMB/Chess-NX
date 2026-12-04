#pragma once

#include <string>
#include <vector>

enum class PackAssetState {
    Valid,
    Missing,
    Invalid
};

struct PackAsset {
    std::string relativePath;
    PackAssetState state = PackAssetState::Missing;
};

struct TexturePack {
    std::string name;
    std::string directory;
    std::vector<PackAsset> assets;
    int validAssetCount = 0;

    bool usable() const {
        return validAssetCount > 0;
    }

    int missingCount() const;
    int invalidCount() const;
};

class TexturePackManager {
public:
    TexturePackManager(std::string textureDirectory,
                       std::string preferenceFile);

    bool initialize(std::string& error, std::string& warning);
    bool refresh(std::string& error);
    bool setActivePack(const std::string& name, std::string& error);

    const std::vector<TexturePack>& packs() const;
    const std::string& activePack() const;
    const TexturePack* findPack(const std::string& name) const;
    std::string activeAssetPath(const std::string& relativePath) const;
    const std::string& textureDirectory() const;

private:
    bool loadPreference(std::string& warning);
    bool savePreference(const std::string& name, std::string& error) const;

    std::string textureDirectory_;
    std::string preferenceFile_;
    std::string activePack_;
    std::vector<TexturePack> packs_;
};
