#pragma once

#include "chess.hpp"
#include "app_state.hpp"
#include "piece_animation.hpp"
#include "texture_packs.hpp"

#include <SDL.h>

#include <string>
#include <vector>

struct GameView {
    bool online = false;
    bool flipped = false;
    std::string heading;
    std::string opponent;
    std::string player;
    std::string opponentInfo;
    std::string playerInfo;
    std::string controls;
};

class ChessUI {
public:
    bool initialize(const std::string& assetDirectory, bool hidden,
                    std::string& error);
    void drawMenu(int selected, const std::string& notice = {},
                  const std::string& activePack = {});
    void drawDifficulty(int selected);
    void drawLichessMenu(const std::vector<std::string>& options, int selected,
                         const std::string& account,
                         const std::string& detail,
                         const std::string& notice = {});
    void drawLichessTokenLogin(bool tokenEntered, bool validating,
                               const std::string& status);
    void drawTexturePacks(const std::vector<TexturePack>& packs, int selected,
                          int page, const std::string& activePack,
                          const std::string& textureDirectory,
                          const std::string& notice = {});
    bool applyTexturePack(const TexturePackManager& packs,
                          std::string& warning, std::string& error);
    void drawGame(const chess::Position& position, int cursor, int selected,
                  const std::vector<chess::Move>& selectedMoves,
                  const chess::GameStatus& status, const std::string& lastMove,
                  int lastMoveFrom, int lastMoveTo, bool choosingPromotion,
                  int promotionChoice, bool botThinking,
                  const std::vector<PieceAnimation>& animations = {},
                  const std::string& historyLabel = {},
                  BotDifficulty difficulty = BotDifficulty::Medium,
                  const GameView& view = {});
    void shutdown();

private:
    SDL_Texture* loadTexture(const std::string& path, bool blend,
                             std::string& error);
    void drawText(const std::string& text, int x, int y, int scale,
                  SDL_Color color);
    void drawPiece(chess::Piece piece, const SDL_Rect& destination);
    SDL_Rect squareRect(int square) const;
    void fillRect(const SDL_Rect& rect, SDL_Color color);
    void outlineRect(const SDL_Rect& rect, SDL_Color color, int thickness);
    void drawCircle(int centerX, int centerY, int radius, SDL_Color color);
    void drawCheckmark(int x, int y, SDL_Color color);

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* boardTexture_ = nullptr;
    SDL_Texture* logoTexture_ = nullptr;
    SDL_Texture* pieceTextures_[2][6]{};
    std::string imageDirectory_;
    int boardX_ = 36;
    int boardY_ = 36;
    int boardSize_ = 640;
    bool boardFlipped_ = false;
};
