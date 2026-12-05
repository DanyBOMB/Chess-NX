#include "ui.hpp"

#include <SDL_image.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace {

constexpr int ScreenWidth = 1280;
constexpr int ScreenHeight = 720;
constexpr SDL_Color Background{14, 21, 31, 255};
constexpr SDL_Color Panel{25, 35, 48, 255};
constexpr SDL_Color PanelRaised{34, 47, 62, 255};
constexpr SDL_Color WhiteText{240, 240, 228, 255};
constexpr SDL_Color MutedText{137, 151, 164, 255};
constexpr SDL_Color Accent{170, 205, 91, 255};
constexpr SDL_Color CursorColor{255, 215, 94, 255};
constexpr SDL_Color SelectedColor{57, 183, 199, 110};
constexpr SDL_Color LastMoveColor{244, 194, 80, 95};
constexpr SDL_Color LegalMoveColor{37, 143, 85, 180};
constexpr SDL_Color CaptureColor{232, 99, 78, 230};
constexpr SDL_Color CheckColor{225, 65, 73, 230};

std::array<Uint8, 7> glyph(char value) {
    switch (value) {
        case 'A': return {14, 17, 17, 31, 17, 17, 17};
        case 'B': return {30, 17, 17, 30, 17, 17, 30};
        case 'C': return {14, 17, 16, 16, 16, 17, 14};
        case 'D': return {30, 17, 17, 17, 17, 17, 30};
        case 'E': return {31, 16, 16, 30, 16, 16, 31};
        case 'F': return {31, 16, 16, 30, 16, 16, 16};
        case 'G': return {14, 17, 16, 23, 17, 17, 15};
        case 'H': return {17, 17, 17, 31, 17, 17, 17};
        case 'I': return {14, 4, 4, 4, 4, 4, 14};
        case 'J': return {7, 2, 2, 2, 18, 18, 12};
        case 'K': return {17, 18, 20, 24, 20, 18, 17};
        case 'L': return {16, 16, 16, 16, 16, 16, 31};
        case 'M': return {17, 27, 21, 21, 17, 17, 17};
        case 'N': return {17, 25, 25, 21, 19, 19, 17};
        case 'O': return {14, 17, 17, 17, 17, 17, 14};
        case 'P': return {30, 17, 17, 30, 16, 16, 16};
        case 'Q': return {14, 17, 17, 17, 21, 18, 13};
        case 'R': return {30, 17, 17, 30, 20, 18, 17};
        case 'S': return {15, 16, 16, 14, 1, 1, 30};
        case 'T': return {31, 4, 4, 4, 4, 4, 4};
        case 'U': return {17, 17, 17, 17, 17, 17, 14};
        case 'V': return {17, 17, 17, 17, 17, 10, 4};
        case 'W': return {17, 17, 17, 21, 21, 21, 10};
        case 'X': return {17, 17, 10, 4, 10, 17, 17};
        case 'Y': return {17, 17, 10, 4, 4, 4, 4};
        case 'Z': return {31, 1, 2, 4, 8, 16, 31};
        case '0': return {14, 17, 19, 21, 25, 17, 14};
        case '1': return {4, 12, 4, 4, 4, 4, 14};
        case '2': return {14, 17, 1, 2, 4, 8, 31};
        case '3': return {30, 1, 1, 14, 1, 1, 30};
        case '4': return {2, 6, 10, 18, 31, 2, 2};
        case '5': return {31, 16, 16, 30, 1, 1, 30};
        case '6': return {14, 16, 16, 30, 17, 17, 14};
        case '7': return {31, 1, 2, 4, 8, 8, 8};
        case '8': return {14, 17, 17, 14, 17, 17, 14};
        case '9': return {14, 17, 17, 15, 1, 1, 14};
        case '.': return {0, 0, 0, 0, 0, 12, 12};
        case ',': return {0, 0, 0, 0, 12, 12, 8};
        case ':': return {0, 12, 12, 0, 12, 12, 0};
        case '-': return {0, 0, 0, 31, 0, 0, 0};
        case '/': return {1, 2, 2, 4, 8, 8, 16};
        case '(': return {2, 4, 8, 8, 8, 4, 2};
        case ')': return {8, 4, 2, 2, 2, 4, 8};
        case '!': return {4, 4, 4, 4, 4, 0, 4};
        case '?': return {14, 17, 1, 2, 4, 0, 4};
        case '+': return {0, 4, 4, 31, 4, 4, 0};
        case '=': return {0, 31, 0, 31, 0, 0, 0};
        default: return {0, 0, 0, 0, 0, 0, 0};
    }
}

int pieceTextureIndex(chess::PieceType type) {
    switch (type) {
        case chess::PieceType::Pawn: return 0;
        case chess::PieceType::Knight: return 1;
        case chess::PieceType::Bishop: return 2;
        case chess::PieceType::Rook: return 3;
        case chess::PieceType::Queen: return 4;
        case chess::PieceType::King: return 5;
        case chess::PieceType::Empty: return -1;
    }
    return -1;
}

bool isCapture(const chess::Position& position, const chess::Move& move) {
    return position.squares[move.to].type != chess::PieceType::Empty ||
           (position.squares[move.from].type == chess::PieceType::Pawn &&
            move.to == position.enPassantSquare &&
            move.from % 8 != move.to % 8);
}

std::string displayPackName(const std::string& name, std::size_t maxLength) {
    std::string display;
    display.reserve(std::min(name.size(), maxLength));
    for (unsigned char character : name) {
        display.push_back(character >= 32 && character <= 126
            ? static_cast<char>(character) : '?');
    }
    if (display.size() > maxLength) {
        display.resize(maxLength - 3);
        display += "...";
    }
    return display;
}

const char* pieceFile(int color, int index) {
    static const char* names[2][6] = {
        {"wp.png", "wn.png", "wb.png", "wr.png", "wq.png", "wk.png"},
        {"bp.png", "bn.png", "bb.png", "br.png", "bq.png", "bk.png"}};
    return names[color][index];
}

}  // namespace

bool ChessUI::initialize(const std::string& assetDirectory, bool hidden,
                         std::string& error) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0) {
        error = SDL_GetError();
        return false;
    }

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
#ifdef CHESS_NX_SWITCH
    const Uint32 windowFlags = SDL_WINDOW_FULLSCREEN_DESKTOP;
#else
    const Uint32 windowFlags = hidden ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE;
#endif
    window_ = SDL_CreateWindow("Chess NX", SDL_WINDOWPOS_CENTERED,
                               SDL_WINDOWPOS_CENTERED, ScreenWidth, ScreenHeight,
                               windowFlags);
    if (window_ == nullptr) {
        error = SDL_GetError();
        shutdown();
        return false;
    }

    renderer_ = SDL_CreateRenderer(window_, -1,
                                  SDL_RENDERER_ACCELERATED |
                                      SDL_RENDERER_PRESENTVSYNC);
    if (renderer_ == nullptr) {
        renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
    }
    if (renderer_ == nullptr) {
        error = SDL_GetError();
        shutdown();
        return false;
    }
    if (SDL_RenderSetLogicalSize(renderer_, ScreenWidth, ScreenHeight) != 0) {
        error = SDL_GetError();
        shutdown();
        return false;
    }
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    const int imageFlags = IMG_INIT_PNG;
    if ((IMG_Init(imageFlags) & imageFlags) != imageFlags) {
        error = IMG_GetError();
        shutdown();
        return false;
    }

#ifdef CHESS_NX_SWITCH
    imageDirectory_ = "romfs:/assets/images";
#else
    imageDirectory_ = assetDirectory + "/images";
#endif
    boardTexture_ = loadTexture(imageDirectory_ + "/board.png", false, error);
    if (boardTexture_ == nullptr) {
        shutdown();
        return false;
    }
    logoTexture_ = loadTexture(imageDirectory_ + "/chess-nx-logo.png", false, error);
    if (logoTexture_ == nullptr) {
        shutdown();
        return false;
    }

    for (int color = 0; color < 2; ++color) {
        for (int index = 0; index < 6; ++index) {
            pieceTextures_[color][index] = loadTexture(
                imageDirectory_ + "/pieces/" + pieceFile(color, index), true, error);
            if (pieceTextures_[color][index] == nullptr) {
                shutdown();
                return false;
            }
        }
    }
    return true;
}

SDL_Texture* ChessUI::loadTexture(const std::string& path, bool blend,
                                  std::string& error) {
    SDL_Surface* surface = IMG_Load(path.c_str());
    if (surface == nullptr) {
        error = std::string("Unable to load ") + path + ": " + IMG_GetError();
        return nullptr;
    }
    SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer_, surface);
    SDL_FreeSurface(surface);
    if (texture == nullptr) {
        error = std::string("Unable to create texture for ") + path + ": " + SDL_GetError();
        return nullptr;
    }
    if (SDL_SetTextureBlendMode(texture,
                               blend ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE) != 0) {
        error = SDL_GetError();
        SDL_DestroyTexture(texture);
        return nullptr;
    }
    return texture;
}

bool ChessUI::applyTexturePack(const TexturePackManager& packs,
                               std::string& warning, std::string& error) {
    SDL_Texture* replacementBoard = nullptr;
    SDL_Texture* replacementPieces[2][6]{};
    std::string loadError;
    const std::string customBoard = packs.activeAssetPath("board.png");
    if (!customBoard.empty()) {
        replacementBoard = loadTexture(customBoard, false, loadError);
        if (replacementBoard == nullptr) {
            warning = "DEFAULT BOARD USED: CUSTOM BOARD COULD NOT BE LOADED.";
        }
    }
    if (replacementBoard == nullptr) {
        replacementBoard = loadTexture(imageDirectory_ + "/board.png", false, error);
        if (replacementBoard == nullptr) return false;
    }

    for (int color = 0; color < 2; ++color) {
        for (int index = 0; index < 6; ++index) {
            const char* filename = pieceFile(color, index);
            const std::string customPath =
                packs.activeAssetPath(std::string("Pieces/") + filename);
            if (!customPath.empty()) {
                loadError.clear();
                replacementPieces[color][index] =
                    loadTexture(customPath, true, loadError);
                if (replacementPieces[color][index] == nullptr) {
                    if (!warning.empty()) warning += " ";
                    warning += std::string("DEFAULT PIECE USED: ") + filename + ".";
                }
            }
            if (replacementPieces[color][index] == nullptr) {
                replacementPieces[color][index] = loadTexture(
                    imageDirectory_ + "/pieces/" + filename, true, error);
                if (replacementPieces[color][index] == nullptr) {
                    SDL_DestroyTexture(replacementBoard);
                    for (auto& side : replacementPieces) {
                        for (SDL_Texture* texture : side) {
                            if (texture != nullptr) SDL_DestroyTexture(texture);
                        }
                    }
                    return false;
                }
            }
        }
    }

    SDL_DestroyTexture(boardTexture_);
    boardTexture_ = replacementBoard;
    for (int color = 0; color < 2; ++color) {
        for (int index = 0; index < 6; ++index) {
            SDL_DestroyTexture(pieceTextures_[color][index]);
            pieceTextures_[color][index] = replacementPieces[color][index];
        }
    }
    return true;
}

void ChessUI::drawMenu(int selected, const std::string& notice,
                       const std::string& activePack) {
    SDL_SetRenderDrawColor(renderer_, Background.r, Background.g, Background.b,
                           Background.a);
    SDL_RenderClear(renderer_);

    const SDL_Rect logo{355, 14, 570, 285};
    SDL_RenderCopy(renderer_, logoTexture_, nullptr, &logo);

    const char* entries[5] = {
        "PLAY OFFLINE (BOT)",
        "PLAY ONLINE (LICHESS.ORG)",
        "PLAY ONLINE (NEXTENDO)",
        "PLAY ONLINE (CHESS.COM)",
        "CHESS SKINS"};
    const char* statuses[5] = {
        "READY", "AVAILABLE", "COMING SOON", "MAYBE COMING",
        activePack.empty() ? "DEFAULT" : "CUSTOM ACTIVE"};
    const int firstY = 326;
    for (int i = 0; i < 5; ++i) {
        const SDL_Rect row{180, firstY + i * 57, 920, 48};
        fillRect(row, i == selected ? PanelRaised : Panel);
        if (i == selected) outlineRect(row, i <= 1 || i == 4 ? Accent : MutedText, 2);
        drawText(i == selected ? ">" : "-", row.x + 16, row.y + 12, 2,
                 i <= 1 || i == 4 ? Accent : MutedText);
        drawText(entries[i], row.x + 54, row.y + 12, 2,
                 i <= 1 || i == 4 ? WhiteText : MutedText);
        drawText(statuses[i], row.x + 675, row.y + 16, 1,
                 i <= 1 || i == 4 ? Accent : MutedText);
    }
    drawText("D-PAD / LEFT STICK  MOVE     A  SELECT     PLUS  QUIT",
             256, 680, 1, MutedText);
    if (!notice.empty()) {
        drawText(displayPackName(notice, 96), 120, 640, 1, Accent);
    }
    SDL_RenderPresent(renderer_);
}

void ChessUI::drawLichessMenu(const std::vector<std::string>& options,
                              int selected, const std::string& account,
                              const std::string& detail,
                              const std::string& notice) {
    SDL_SetRenderDrawColor(renderer_, Background.r, Background.g, Background.b,
                           Background.a);
    SDL_RenderClear(renderer_);
    drawText("LICHESS.ORG  /  BOARD API", 56, 32, 3, Accent);
    drawText(account.empty() ? "NOT CONNECTED"
                             : "ACCOUNT  " + displayPackName(account, 38),
             58, 90, 2, account.empty() ? MutedText : WhiteText);

    const int rowHeight = options.size() > 7 ? 48 : 56;
    const int firstY = 152;
    const int maxRows = 8;
    for (std::size_t i = 0; i < options.size() &&
                            i < static_cast<std::size_t>(maxRows); ++i) {
        const SDL_Rect row{58, firstY + static_cast<int>(i) * rowHeight,
                           1164, rowHeight - 6};
        fillRect(row, static_cast<int>(i) == selected ? PanelRaised : Panel);
        if (static_cast<int>(i) == selected) outlineRect(row, Accent, 2);
        drawText(static_cast<int>(i) == selected ? ">" : "-",
                 row.x + 14, row.y + 10, 2,
                 static_cast<int>(i) == selected ? Accent : MutedText);
        std::string label = options[i];
        if (label.size() > 48) label = label.substr(0, 48);
        drawText(label, row.x + 50, row.y + 12, 1,
                 static_cast<int>(i) == selected ? WhiteText : MutedText);
    }

    const SDL_Rect detailPanel{58, 604, 1164, 56};
    fillRect(detailPanel, PanelRaised);
    std::string detailText = detail;
    if (detailText.size() > 95) detailText = displayPackName(detailText, 95);
    drawText(detailText, 78, 618, 1, WhiteText);
    drawText("D-PAD / STICK SELECT   A CONFIRM   B BACK",
             58, 678, 1, MutedText);
    if (!notice.empty()) {
        std::string noticeText = notice;
        if (noticeText.size() > 95) noticeText = displayPackName(noticeText, 95);
        drawText(noticeText, 58, 570, 1, CaptureColor);
    }
    SDL_RenderPresent(renderer_);
}

void ChessUI::drawLichessTokenLogin(bool tokenEntered, bool validating,
                                    const std::string& status) {
    SDL_SetRenderDrawColor(renderer_, Background.r, Background.g, Background.b,
                           Background.a);
    SDL_RenderClear(renderer_);
    drawText("LICHESS ACCOUNT", 64, 52, 3, Accent);
    drawText("Connect using a personal API token.", 78, 132, 2, WhiteText);
    drawText("Generate it on another device at:", 78, 184, 1, MutedText);
    drawText("HTTPS://LICHESS.ORG/ACCOUNT/OAUTH/TOKEN", 78, 216, 2, Accent);
    drawText("Select the board:play permission.", 78, 270, 1, MutedText);
    drawText("Your password is never requested here.", 78, 298, 1, MutedText);

    const SDL_Rect tokenPanel{78, 356, 1124, 88};
    fillRect(tokenPanel, PanelRaised);
    outlineRect(tokenPanel, validating ? MutedText : Accent, 2);
    drawText("API TOKEN:", tokenPanel.x + 24, tokenPanel.y + 18, 2,
             MutedText);
    drawText(tokenEntered ? "TOKEN ENTERED - HIDDEN" : "ENTER OR PASTE TOKEN",
             tokenPanel.x + 226, tokenPanel.y + 24, 2, WhiteText);

    const SDL_Rect connectButton{78, 480, 530, 70};
    const SDL_Rect backButton{630, 480, 572, 70};
    fillRect(connectButton, validating ? Panel : PanelRaised);
    fillRect(backButton, Panel);
    drawText(validating ? "VALIDATING..." : "A  CONNECT",
             connectButton.x + 28, connectButton.y + 22, 2,
             validating ? MutedText : Accent);
    drawText("B  BACK", backButton.x + 28, backButton.y + 22, 2, WhiteText);
    drawText(status, 78, 590, 1, validating ? Accent : CaptureColor);
    drawText("TOKEN IS SENT DIRECTLY TO LICHESS.ORG ONLY.", 78, 642, 1,
             MutedText);
    drawText("TOKENS ARE SAVED LOCALLY AS PLAIN TEXT.", 78, 670, 1, MutedText);
    SDL_RenderPresent(renderer_);
}

void ChessUI::drawTexturePacks(const std::vector<TexturePack>& packs,
                               int selected, int page,
                               const std::string& activePack,
                               const std::string& textureDirectory,
                               const std::string& notice) {
    SDL_SetRenderDrawColor(renderer_, Background.r, Background.g, Background.b,
                           Background.a);
    SDL_RenderClear(renderer_);
    constexpr int textScale = 2;
    drawText("CHESS SKINS  /  CUSTOM TEXTURE PACKS", 48, 28, textScale, Accent);

    const SDL_Rect listPanel{32, 82, 520, 536};
    fillRect(listPanel, Panel);
    drawText("AVAILABLE PACKS", 52, 101, textScale, WhiteText);
    const int visibleCount = 8;
    const int first = selected >= 0 ? (selected / visibleCount) * visibleCount : 0;
    for (int row = 0; row < visibleCount; ++row) {
        const int index = first + row;
        if (index >= static_cast<int>(packs.size())) break;
        const TexturePack& pack = packs[static_cast<std::size_t>(index)];
        const int y = 132 + row * 59;
        const bool isSelected = index == selected;
        const bool isActive = pack.name == activePack;
        const SDL_Rect item{48, y, 488, 50};
        fillRect(item, isSelected ? PanelRaised : Panel);
        if (isSelected) outlineRect(item, Accent, 2);
        drawText(isSelected ? ">" : "-", 58, y + 15, textScale,
                 isSelected ? Accent : MutedText);
        const std::string displayName = displayPackName(pack.name, 31);
        drawText(displayName, 84, y + 15, textScale, WhiteText);
        if (isActive) drawCheckmark(506, y + 18, Accent);
    }
    if (packs.empty()) {
        drawText("NO TEXTURE PACKS FOUND.", 58, 162, textScale, MutedText);
        drawText("ADD A FOLDER USING THE GUIDE.", 58, 192, textScale, MutedText);
    }

    if (page == 0) {
        const SDL_Rect info{572, 82, 676, 536};
        fillRect(info, Panel);
        if (selected >= 0 && selected < static_cast<int>(packs.size())) {
            const TexturePack& pack = packs[static_cast<std::size_t>(selected)];
            drawText("TEXTURE PACK NAME:", 596, 104, textScale, MutedText);
            const std::string displayName = displayPackName(pack.name, 31);
            drawText(displayName, 596, 132, textScale, WhiteText);
            drawText(pack.name == activePack ? "ACTIVE" : "INACTIVE",
                     596, 168, textScale,
                     pack.name == activePack ? Accent : MutedText);
            drawText(std::string("USABLE FILES: ") +
                         std::to_string(pack.validAssetCount) + "/21",
                     596, 204, textScale, WhiteText);
            drawText(std::string("MISSING: ") +
                         std::to_string(pack.missingCount()) +
                         "   INVALID: " + std::to_string(pack.invalidCount()),
                     596, 234, textScale,
                     pack.missingCount() + pack.invalidCount() > 0
                         ? CaptureColor : Accent);
            if (pack.name == activePack) {
                drawText("A  DEACTIVATE PACK", 596, 276, textScale, Accent);
            } else if (pack.usable()) {
                drawText("A  ACTIVATE PACK", 596, 276, textScale, Accent);
            } else {
                drawText("PACK CANNOT BE ACTIVATED", 596, 276,
                         textScale, CaptureColor);
            }
            drawText("SEE L/R PAGES FOR FILE ERRORS.", 596, 318,
                     textScale, MutedText);
        } else {
            drawText("NO TEXTURE PACKS FOUND.", 596, 112, textScale, WhiteText);
            drawText("DEFAULT CHESS NX ASSETS ARE ACTIVE.", 596, 142,
                     textScale, Accent);
            drawText("OPEN THE INSTALL GUIDE TO ADD A PACK.", 596, 178,
                     textScale, MutedText);
        }
        drawText("PACKS FOLDER:", 596, 426, textScale, MutedText);
        drawText(textureDirectory, 596, 454, textScale, WhiteText);
        drawText("IMAGE FALLBACKS USE DEFAULTS; AUDIO IS SILENT.",
                 596, 498, textScale, MutedText);
        drawText("A COMPLETELY UNUSABLE PACK CANNOT BE ACTIVATED.",
                 596, 528, textScale, MutedText);
    } else if (page == 1) {
        const SDL_Rect info{572, 82, 676, 536};
        fillRect(info, Panel);
        drawText("FILE CHECK  /  OK, MISSING, OR INVALID",
                 592, 101, textScale, WhiteText);
        if (selected < 0 || selected >= static_cast<int>(packs.size())) {
            drawText("SELECT A TEXTURE PACK TO INSPECT ITS FILES.",
                     592, 144, textScale, MutedText);
        } else {
            const TexturePack& pack = packs[static_cast<std::size_t>(selected)];
            const std::string displayName = displayPackName(pack.name, 31);
            drawText(std::string("TEXTURE PACK NAME: ") + displayName,
                     592, 134, textScale, Accent);
            for (std::size_t i = 0; i < pack.assets.size(); ++i) {
                const int column = static_cast<int>(i / 11);
                const int row = static_cast<int>(i % 11);
                const PackAsset& asset = pack.assets[i];
                const char* state = asset.state == PackAssetState::Valid
                    ? "OK" : asset.state == PackAssetState::Missing
                    ? "MISSING" : "INVALID";
                const SDL_Color color = asset.state == PackAssetState::Valid
                    ? Accent : CaptureColor;
                drawText(asset.relativePath,
                         592 + column * 326, 176 + row * 38,
                         textScale, WhiteText);
                drawText(state, 592 + column * 326, 196 + row * 38,
                         textScale, color);
            }
        }
    } else if (page == 2) {
        const SDL_Rect info{572, 82, 676, 536};
        fillRect(info, Panel);
        drawText("INSTALL GUIDE  /  FOLDER STRUCTURE",
                 592, 101, textScale, WhiteText);
        const char* tree[] = {
            "sdmc:/switch/ChessSkins/",
            "  CoolSkins1/",
            "    board.png",
            "    Audio/",
            "      capture.wav  castle.wav",
            "      game-end.wav  game-start.wav",
            "      move-check.wav  move-self.wav",
            "      notify.wav  promote.wav",
            "    Pieces/",
            "      bb.png  bq.png  bk.png",
            "      bp.png  bn.png  br.png",
            "      wb.png  wq.png  wk.png",
            "      wp.png  wn.png  wr.png"};
        for (std::size_t i = 0; i < sizeof(tree) / sizeof(tree[0]); ++i) {
            drawText(tree[i], 592, 138 + static_cast<int>(i) * 29, textScale,
                     WhiteText);
        }
        drawText("BOARD: PNG 1600 X 1600 PIXELS.", 592, 528, textScale, Accent);
        drawText("EACH PIECE: PNG 300 X 300 PIXELS.", 592, 556, textScale, Accent);
        drawText("EACH SOUND: WAV FORMAT.", 592, 584, textScale, Accent);
    } else {
        const SDL_Rect info{572, 82, 676, 536};
        fillRect(info, Panel);
        drawText("INSTALL GUIDE  /  SD CARD STEPS",
                 592, 101, textScale, WhiteText);
        const char* steps[] = {
            "1. CONNECT THE SWITCH SD CARD TO A PC.",
            "2. OPEN THE switch DIRECTORY.",
            "3. OPEN THE ChessSkins DIRECTORY.",
            "4. CREATE A PACK FOLDER, E.G. CoolSkins1.",
            "5. CREATE Audio AND Pieces INSIDE IT.",
            "6. PUT THE EIGHT WAV FILES IN Audio.",
            "7. PUT THE TWELVE PNG FILES IN Pieces.",
            "8. PUT board.png IN THE PACK FOLDER.",
            "9. RETURN TO CHESS NX, OPEN CHESS SKINS.",
            "10. SELECT A PACK AND PRESS A TO ACTIVATE."};
        for (std::size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); ++i) {
            drawText(steps[i], 592, 144 + static_cast<int>(i) * 42,
                     textScale,
                     WhiteText);
        }
    }

    if (!notice.empty()) {
        drawText(displayPackName(notice, 95), 48, 632, textScale,
                 CaptureColor);
    }
    drawText("UP/DOWN SELECT PACK   A ACTIVATE/DEACTIVATE   B BACK",
             48, 664, textScale, MutedText);
    drawText("L/R CHANGE PAGE", 950, 664, textScale, Accent);
    drawText(std::string("PAGE ") + std::to_string(page + 1) + "/4",
             1120, 38, textScale, MutedText);
    SDL_RenderPresent(renderer_);
}

void ChessUI::drawDifficulty(int selected) {
    SDL_SetRenderDrawColor(renderer_, Background.r, Background.g, Background.b,
                           Background.a);
    SDL_RenderClear(renderer_);

    const SDL_Rect logo{412, 52, 456, 228};
    SDL_RenderCopy(renderer_, logoTexture_, nullptr, &logo);
    drawText("CHOOSE BOT DIFFICULTY", 434, 305, 2, WhiteText);

    const char* names[3] = {"EASY", "MEDIUM", "HARD"};
    const char* details[3] = {
        "SHALLOW SEARCH  /  FAST MOVES",
        "BALANCED SEARCH",
        "DEEPEST SEARCH  /  STRONGEST PLAY"};
    for (int i = 0; i < 3; ++i) {
        const SDL_Rect row{302, 354 + i * 82, 676, 66};
        fillRect(row, i == selected ? PanelRaised : Panel);
        if (i == selected) outlineRect(row, Accent, 2);
        drawText(i == selected ? ">" : "-", row.x + 22, row.y + 22, 2,
                 i == selected ? Accent : MutedText);
        drawText(names[i], row.x + 70, row.y + 15, 2, WhiteText);
        drawText(details[i], row.x + 255, row.y + 24, 1, MutedText);
    }
    drawText("D-PAD / LEFT STICK  MOVE     A  SELECT     B  BACK",
             325, 650, 1, MutedText);
    SDL_RenderPresent(renderer_);
}

void ChessUI::drawGame(const chess::Position& position, int cursor, int selected,
                       const std::vector<chess::Move>& selectedMoves,
                       const chess::GameStatus& status, const std::string& lastMove,
                       int lastMoveFrom, int lastMoveTo, bool choosingPromotion,
                       int promotionChoice, bool botThinking,
                       const std::vector<PieceAnimation>& animations,
                       const std::string& historyLabel,
                       BotDifficulty difficulty,
                       const GameView& view) {
    boardFlipped_ = view.flipped;
    SDL_SetRenderDrawColor(renderer_, Background.r, Background.g, Background.b,
                           Background.a);
    SDL_RenderClear(renderer_);

    const SDL_Rect board{boardX_, boardY_, boardSize_, boardSize_};
    SDL_RenderCopy(renderer_, boardTexture_, nullptr, &board);

    for (int square : {lastMoveFrom, lastMoveTo}) {
        if (square >= 0 && square < 64) fillRect(squareRect(square), LastMoveColor);
    }
    for (const chess::Move& move : selectedMoves) {
        const SDL_Rect tile = squareRect(move.to);
        if (isCapture(position, move)) {
            outlineRect(tile, CaptureColor, 5);
        } else {
            drawCircle(tile.x + tile.w / 2, tile.y + tile.h / 2,
                       std::max(7, tile.w / 10), LegalMoveColor);
        }
    }
    if (selected >= 0 && selected < 64) {
        fillRect(squareRect(selected), SelectedColor);
    }

    int checkedKing = -1;
    if (status.inCheck) {
        for (int square = 0; square < 64; ++square) {
            const chess::Piece piece = position.squares[square];
            if (piece.type == chess::PieceType::King &&
                piece.color == position.sideToMove) {
                checkedKing = square;
                break;
            }
        }
        if (checkedKing >= 0) outlineRect(squareRect(checkedKing), CheckColor, 6);
    }
    outlineRect(squareRect(cursor), CursorColor, 4);

    for (int square = 0; square < 64; ++square) {
        const chess::Piece piece = position.squares[square];
        if (piece.type == chess::PieceType::Empty) continue;
        const bool animatedDestination = std::any_of(
            animations.begin(), animations.end(),
            [square](const PieceAnimation& animation) {
                return animation.to == square;
            });
        if (animatedDestination) continue;
        SDL_Rect destination = squareRect(square);
        const int inset = std::max(5, destination.w / 12);
        destination.x += inset;
        destination.y += inset;
        destination.w -= inset * 2;
        destination.h -= inset * 2;
        drawPiece(piece, destination);
    }

    const Uint32 now = SDL_GetTicks();
    for (const PieceAnimation& animation : animations) {
        const float progress = easedAnimationProgress(now, animation);
        const SDL_Rect from = squareRect(animation.from);
        const SDL_Rect to = squareRect(animation.to);
        SDL_Rect destination{
            from.x + static_cast<int>((to.x - from.x) * progress),
            from.y + static_cast<int>((to.y - from.y) * progress),
            from.w, from.h};
        const int inset = std::max(5, destination.w / 12);
        destination.x += inset;
        destination.y += inset;
        destination.w -= inset * 2;
        destination.h -= inset * 2;
        drawPiece(animation.piece, destination);
    }

    for (int file = 0; file < 8; ++file) {
        const int shownFile = boardFlipped_ ? 7 - file : file;
        const std::string label(1, static_cast<char>('A' + shownFile));
        drawText(label, boardX_ + file * boardSize_ / 8 + boardSize_ / 16 - 4,
                 boardY_ + boardSize_ + 2, 1, MutedText);
        const int shownRank = boardFlipped_ ? file + 1 : 8 - file;
        const std::string rank(1, static_cast<char>('0' + shownRank));
        drawText(rank, boardX_ - 18,
                 boardY_ + (7 - file) * boardSize_ / 8 + boardSize_ / 16 - 4,
                 1, MutedText);
    }

    const SDL_Rect panel{708, 30, 536, 658};
    fillRect(panel, Panel);
    drawText(view.heading.empty() ? "CHESS NX  /  OFFLINE" : view.heading,
             742, 52, 2, Accent);
    drawText(view.online ? "OPPONENT" : "BLACK  /  COMPUTER",
             742, 111, 2, MutedText);
    const chess::Color opponentColor = view.flipped
        ? chess::Color::White : chess::Color::Black;
    const chess::Color playerColor = view.flipped
        ? chess::Color::Black : chess::Color::White;
    drawPiece({chess::PieceType::King, opponentColor},
              SDL_Rect{746, 147, 62, 62});
    drawText(view.opponent.empty() ? "BOT"
                                   : displayPackName(view.opponent, 34),
             824, 155, 2, WhiteText);
    drawText(view.online ? displayPackName(view.opponentInfo, 34)
                         : std::string(difficultyName(difficulty)) + " DIFFICULTY",
             824, 185, 1, MutedText);

    const SDL_Rect statusPanel{740, 238, 472, 120};
    fillRect(statusPanel, PanelRaised);
    const std::string turn = botThinking
        ? "BOT THINKING..."
        : status.message;
    drawText(displayPackName(turn, 36), 760, 262, 2,
             status.inCheck ? CaptureColor : WhiteText);
    if (status.inCheck) drawText("CHECK!", 760, 307, 2, CaptureColor);
    if (!lastMove.empty()) {
        drawText(std::string("LAST MOVE  ") + lastMove, 742, 382, 1, MutedText);
    }
    if (!historyLabel.empty()) {
        drawText(historyLabel, 742, 408, 1, Accent);
    }

    drawPiece({chess::PieceType::King, playerColor},
              SDL_Rect{746, 469, 62, 62});
    drawText(view.player.empty() ? "YOU  /  WHITE"
                                 : displayPackName(view.player, 34),
             824, 476, 2, WhiteText);
    drawText(view.online ? displayPackName(view.playerInfo, 34)
                         : "USE A TO SELECT A PIECE",
             824, 508, 1, MutedText);

    drawText("D-PAD / STICK  MOVE", 742, 558, 1, MutedText);
    if (view.online) {
        drawText("X  OFFER / ACCEPT    R  DECLINE DRAW", 742, 582, 1, MutedText);
        drawText("Y  RESIGN", 742, 606, 1, MutedText);
        drawText("A  SELECT / MOVE   B  BACK", 742, 630, 1, MutedText);
    } else {
        drawText("L / R  PREVIOUS / NEXT", 742, 582, 1, MutedText);
        drawText("A  SELECT / MOVE", 742, 606, 1, MutedText);
        drawText("B  CANCEL / MAIN MENU", 742, 630, 1, MutedText);
    }

    if (choosingPromotion) {
        const SDL_Rect overlay{234, 278, 812, 166};
        fillRect(overlay, PanelRaised);
        outlineRect(overlay, Accent, 3);
        drawText("CHOOSE PROMOTION", 468, 293, 2, WhiteText);
        const chess::PieceType choices[4] = {
            chess::PieceType::Queen, chess::PieceType::Rook,
            chess::PieceType::Bishop, chess::PieceType::Knight};
        const char* names[4] = {"QUEEN", "ROOK", "BISHOP", "KNIGHT"};
        for (int i = 0; i < 4; ++i) {
            const SDL_Rect choice{287 + i * 176, 333, 154, 94};
            if (i == promotionChoice) outlineRect(choice, CursorColor, 3);
            drawPiece({choices[i], view.flipped ? chess::Color::Black
                                                 : chess::Color::White},
                      SDL_Rect{choice.x + 7, choice.y + 5, 58, 76});
            drawText(names[i], choice.x + 68, choice.y + 37, 1, WhiteText);
        }
    }

    if (status.result != chess::Result::Ongoing) {
        const SDL_Rect overlay{254, 282, 772, 140};
        fillRect(overlay, PanelRaised);
        outlineRect(overlay, status.result == chess::Result::Draw ? CursorColor : Accent, 3);
        drawText(status.message, 324, 315, 2, WhiteText);
        drawText(view.online ? "A OR B  RETURN TO LICHESS MENU"
                             : "A  MAIN MENU      B  MAIN MENU",
                 435, 365, 1, MutedText);
    }

    SDL_RenderPresent(renderer_);
}

void ChessUI::drawText(const std::string& text, int x, int y, int scale,
                       SDL_Color color) {
    scale = std::max(2, scale);
    SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
    int cursorX = x;
    for (char raw : text) {
        if (raw == '\n') {
            cursorX = x;
            y += 9 * scale;
            continue;
        }
        if (cursorX + 5 * scale > ScreenWidth ||
            y + 7 * scale > ScreenHeight) {
            break;
        }
        const unsigned char code = static_cast<unsigned char>(raw);
        const char value = code >= 'a' && code <= 'z'
            ? static_cast<char>(code - 'a' + 'A')
            : raw;
        const std::array<Uint8, 7> rows = glyph(value);
        for (int row = 0; row < 7; ++row) {
            for (int column = 0; column < 5; ++column) {
                if ((rows[row] & (1U << (4 - column))) == 0) continue;
                const SDL_Rect pixel{
                    cursorX + column * scale, y + row * scale, scale, scale};
                SDL_RenderFillRect(renderer_, &pixel);
            }
        }
        cursorX += 6 * scale;
    }
}

void ChessUI::drawPiece(chess::Piece piece, const SDL_Rect& destination) {
    const int color = piece.color == chess::Color::White ? 0 : 1;
    const int index = pieceTextureIndex(piece.type);
    if (index >= 0) {
        SDL_RenderCopy(renderer_, pieceTextures_[color][index], nullptr, &destination);
    }
}

SDL_Rect ChessUI::squareRect(int square) const {
    int file = square % 8;
    int rank = square / 8;
    if (boardFlipped_) {
        file = 7 - file;
        rank = 7 - rank;
    }
    const int squareSize = boardSize_ / 8;
    return {boardX_ + file * squareSize,
            boardY_ + (7 - rank) * squareSize,
            squareSize, squareSize};
}

void ChessUI::fillRect(const SDL_Rect& rect, SDL_Color color) {
    SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer_, &rect);
}

void ChessUI::outlineRect(const SDL_Rect& rect, SDL_Color color, int thickness) {
    SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
    for (int i = 0; i < thickness; ++i) {
        SDL_Rect edge{rect.x + i, rect.y + i, rect.w - i * 2, rect.h - i * 2};
        if (edge.w > 0 && edge.h > 0) SDL_RenderDrawRect(renderer_, &edge);
    }
}

void ChessUI::drawCircle(int centerX, int centerY, int radius, SDL_Color color) {
    SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
    for (int y = -radius; y <= radius; ++y) {
        const int extent = static_cast<int>(
            std::sqrt(static_cast<double>(radius * radius - y * y)));
        SDL_RenderDrawLine(renderer_, centerX - extent, centerY + y,
                           centerX + extent, centerY + y);
    }
}

void ChessUI::drawCheckmark(int x, int y, SDL_Color color) {
    SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
    SDL_RenderDrawLine(renderer_, x, y + 6, x + 5, y + 11);
    SDL_RenderDrawLine(renderer_, x + 5, y + 11, x + 14, y);
    SDL_RenderDrawLine(renderer_, x, y + 7, x + 5, y + 12);
    SDL_RenderDrawLine(renderer_, x + 5, y + 12, x + 14, y + 1);
}

void ChessUI::shutdown() {
    for (auto& side : pieceTextures_) {
        for (SDL_Texture*& texture : side) {
            if (texture != nullptr) SDL_DestroyTexture(texture);
            texture = nullptr;
        }
    }
    if (boardTexture_ != nullptr) {
        SDL_DestroyTexture(boardTexture_);
        boardTexture_ = nullptr;
    }
    if (logoTexture_ != nullptr) {
        SDL_DestroyTexture(logoTexture_);
        logoTexture_ = nullptr;
    }
    if (renderer_ != nullptr) {
        SDL_DestroyRenderer(renderer_);
        renderer_ = nullptr;
    }
    if (window_ != nullptr) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }
    IMG_Quit();
}
