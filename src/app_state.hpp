#pragma once

enum class AppScreen {
    MainMenu,
    DifficultyMenu,
    TexturePacks,
    Playing,
    LichessMenu,
    OnlinePlaying
};

enum class BotDifficulty {
    Easy,
    Medium,
    Hard
};

constexpr int searchDepth(BotDifficulty difficulty) {
    switch (difficulty) {
        case BotDifficulty::Easy: return 1;
        case BotDifficulty::Medium: return 2;
        case BotDifficulty::Hard: return 3;
    }
    return 2;
}

constexpr const char* difficultyName(BotDifficulty difficulty) {
    switch (difficulty) {
        case BotDifficulty::Easy: return "EASY";
        case BotDifficulty::Medium: return "MEDIUM";
        case BotDifficulty::Hard: return "HARD";
    }
    return "MEDIUM";
}

class AppState {
public:
    AppScreen screen() const {
        return screen_;
    }

    BotDifficulty difficulty() const {
        return difficulty_;
    }

    bool openDifficultyMenu(int selectedMenuItem) {
        if (screen_ != AppScreen::MainMenu || selectedMenuItem != 0) return false;
        screen_ = AppScreen::DifficultyMenu;
        return true;
    }

    bool startOfflineGame(BotDifficulty difficulty) {
        if (screen_ != AppScreen::DifficultyMenu) return false;
        difficulty_ = difficulty;
        screen_ = AppScreen::Playing;
        return true;
    }

    bool openTexturePacks(int selectedMenuItem) {
        if (screen_ != AppScreen::MainMenu || selectedMenuItem != 4) return false;
        screen_ = AppScreen::TexturePacks;
        return true;
    }

    bool openLichessMenu(int selectedMenuItem) {
        if (screen_ != AppScreen::MainMenu || selectedMenuItem != 1) return false;
        screen_ = AppScreen::LichessMenu;
        return true;
    }

    bool startOnlineGame() {
        if (screen_ != AppScreen::LichessMenu) return false;
        screen_ = AppScreen::OnlinePlaying;
        return true;
    }

    void returnToLichessMenu() {
        screen_ = AppScreen::LichessMenu;
    }

    bool closeTexturePacks() {
        if (screen_ != AppScreen::TexturePacks) return false;
        screen_ = AppScreen::MainMenu;
        return true;
    }

    void returnToMenu() {
        screen_ = AppScreen::MainMenu;
    }

private:
    AppScreen screen_ = AppScreen::MainMenu;
    BotDifficulty difficulty_ = BotDifficulty::Medium;
};
