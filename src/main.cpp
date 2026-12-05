#include "ai.hpp"
#include "app_state.hpp"
#include "audio.hpp"
#include "chess.hpp"
#include "input.hpp"
#include "lichess_client.hpp"
#include "lichess_json.hpp"
#include "match_history.hpp"
#include "move_presentation.hpp"
#include "piece_animation.hpp"
#include "texture_packs.hpp"
#include "ui.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <iostream>
#include <iomanip>
#include <optional>
#include <string>
#include <sstream>
#include <vector>

#ifdef CHESS_NX_SWITCH
#include <switch.h>
#endif

namespace {

constexpr chess::PieceType promotionTypes[] = {
    chess::PieceType::Queen, chess::PieceType::Rook,
    chess::PieceType::Bishop, chess::PieceType::Knight};

int moveCursor(int square, InputAction action, bool flipped = false) {
    int file = square % 8;
    int rank = square / 8;
    if (flipped) {
        if (action == InputAction::Up) action = InputAction::Down;
        else if (action == InputAction::Down) action = InputAction::Up;
        else if (action == InputAction::Left) action = InputAction::Right;
        else if (action == InputAction::Right) action = InputAction::Left;
    }
    switch (action) {
        case InputAction::Up: rank = std::min(rank + 1, 7); break;
        case InputAction::Down: rank = std::max(rank - 1, 0); break;
        case InputAction::Left: file = std::max(file - 1, 0); break;
        case InputAction::Right: file = std::min(file + 1, 7); break;
        default: break;
    }
    return rank * 8 + file;
}

struct OnlineGameState {
    std::string id;
    std::string initialFen;
    std::string opponent;
    std::string player;
    std::string opponentInfo;
    std::string playerInfo;
    std::string remoteStatus;
    std::string winner;
    chess::Color playerColor = chess::Color::White;
    chess::Position position = chess::initialPosition();
    std::vector<std::string> repetitionHistory{
        chess::positionKey(chess::initialPosition())};
    int whiteTimeMs = -1;
    int blackTimeMs = -1;
    std::size_t moveCount = 0;
    int cursor = 12;
    int selected = -1;
    int promotionChoice = 0;
    int lastMoveFrom = -1;
    int lastMoveTo = -1;
    std::string lastMove;
    std::vector<chess::Move> selectedMoves;
    bool pendingMove = false;
    bool choosingPromotion = false;
    bool offerDrawWithNextMove = false;
    bool opponentOfferedDraw = false;
    bool opponentGone = false;
    bool confirmResign = false;
    bool confirmLeave = false;
    bool finished = false;
    bool finishedSoundPlayed = false;
    bool stateInitialized = false;
    Uint32 clockUpdatedAt = 0;
};

std::string jsonString(const lichess::JsonValue& value, const char* key) {
    const lichess::JsonValue* field = value.find(key);
    return field == nullptr ? std::string{} : field->stringOr();
}

int jsonInt(const lichess::JsonValue& value, const char* key, int fallback = -1) {
    const lichess::JsonValue* field = value.find(key);
    return field == nullptr ? fallback : field->intOr(fallback);
}

bool parseUciMove(const std::string& uci, chess::Move& move) {
    if (uci.size() != 4 && uci.size() != 5) return false;
    auto square = [&uci](std::size_t offset, int& result) {
        const char file = uci[offset];
        const char rank = uci[offset + 1];
        if (file < 'a' || file > 'h' || rank < '1' || rank > '8') return false;
        result = (rank - '1') * 8 + (file - 'a');
        return true;
    };
    if (!square(0, move.from) || !square(2, move.to)) return false;
    move.promotion = chess::PieceType::Empty;
    if (uci.size() == 5) {
        switch (uci[4]) {
            case 'q': move.promotion = chess::PieceType::Queen; break;
            case 'r': move.promotion = chess::PieceType::Rook; break;
            case 'b': move.promotion = chess::PieceType::Bishop; break;
            case 'n': move.promotion = chess::PieceType::Knight; break;
            default: return false;
        }
    }
    return true;
}

std::string uciMoveName(const chess::Move& move) {
    std::string uci = chess::squareName(move.from) + chess::squareName(move.to);
    if (move.promotion != chess::PieceType::Empty) {
        char piece = chess::pieceSymbol({move.promotion, chess::Color::White});
        uci.push_back(static_cast<char>(
            std::tolower(static_cast<unsigned char>(piece))));
    }
    return uci;
}

bool synchronizeOnlineGame(OnlineGameState& game,
                           const lichess::JsonValue& event,
                           bool fullGame, std::string& error,
                           AudioPlayer& audio,
                           std::vector<PieceAnimation>& animations) {
    if (fullGame) {
        const std::string color = jsonString(event, "color");
        if (color == "white") game.playerColor = chess::Color::White;
        else if (color == "black") game.playerColor = chess::Color::Black;
        game.initialFen = jsonString(event, "initialFen");

        const lichess::JsonValue* white = event.find("white");
        const lichess::JsonValue* black = event.find("black");
        if (white != nullptr && black != nullptr) {
            const lichess::JsonValue& mine = game.playerColor == chess::Color::White
                ? *white : *black;
            const lichess::JsonValue& opponent =
                game.playerColor == chess::Color::White ? *black : *white;
            game.player = jsonString(mine, "name");
            game.opponent = jsonString(opponent, "name");
            if (game.player.empty()) game.player = jsonString(mine, "id");
            if (game.opponent.empty()) game.opponent = jsonString(opponent, "id");
            const int playerRating = jsonInt(mine, "rating");
            const int opponentRating = jsonInt(opponent, "rating");
            game.playerInfo = playerRating > 0
                ? "RATING " + std::to_string(playerRating) : "UNRATED";
            game.opponentInfo = opponentRating > 0
                ? "RATING " + std::to_string(opponentRating) : "UNRATED";
        }
    }

    const lichess::JsonValue* state = fullGame
        ? event.find("state") : &event;
    if (state == nullptr) {
        error = "Lichess game update did not include a state.";
        return false;
    }
    const std::string movesText = jsonString(*state, "moves");
    chess::Position position;
    try {
        position = game.initialFen.empty() || game.initialFen == "startpos"
            ? chess::initialPosition()
            : chess::positionFromFen(game.initialFen);
    } catch (const std::exception&) {
        error = "Lichess sent an invalid starting position.";
        return false;
    }
    std::vector<std::string> repetitions{chess::positionKey(position)};
    std::istringstream moves(movesText);
    std::string uci;
    int lastFrom = -1;
    int lastTo = -1;
    std::string lastName;
    std::size_t moveCount = 0;
    const std::size_t previousMoveCount = game.moveCount;
    const bool animateNewMove =
        game.stateInitialized && !fullGame;
    std::optional<chess::Position> animationPosition;
    std::optional<chess::Move> animationMove;
    while (moves >> uci) {
        chess::Move requested;
        if (!parseUciMove(uci, requested)) {
            error = "Lichess sent a move in an invalid format.";
            return false;
        }
        const std::vector<chess::Move> legal = chess::legalMoves(position);
        const auto found = std::find(legal.begin(), legal.end(), requested);
        if (found == legal.end()) {
            error = "Lichess game moves could not be synchronized safely.";
            return false;
        }
        if (animateNewMove && moveCount >= previousMoveCount) {
            animationPosition = position;
            animationMove = *found;
        }
        chess::Undo undo;
        chess::makeMove(position, *found, undo);
        repetitions.push_back(chess::positionKey(position));
        lastFrom = found->from;
        lastTo = found->to;
        lastName = uci;
        ++moveCount;
    }

    if (animationPosition && animationMove &&
        shouldAnimateOnlineMove(game.stateInitialized, fullGame,
                                previousMoveCount, moveCount)) {
        startMoveAnimation(*animationPosition, *animationMove,
                           SDL_GetTicks(), animations);
        const AudioCue cue = moveAudioCue(*animationPosition, *animationMove);
        const chess::GameStatus status = chess::gameStatus(position, repetitions);
        if (status.result != chess::Result::Ongoing) {
            audio.play(AudioCue::GameEnd);
            game.finishedSoundPlayed = true;
        }
        else if (status.inCheck) audio.play(AudioCue::Check);
        else audio.play(cue);
    }
    game.position = position;
    game.repetitionHistory = std::move(repetitions);
    game.lastMoveFrom = lastFrom;
    game.lastMoveTo = lastTo;
    game.lastMove = std::move(lastName);
    game.whiteTimeMs = jsonInt(*state, "wtime");
    game.blackTimeMs = jsonInt(*state, "btime");
    game.clockUpdatedAt = SDL_GetTicks();
    game.remoteStatus = jsonString(*state, "status");
    game.winner = jsonString(*state, "winner");
    const bool whiteDraw = state->find("wdraw") != nullptr &&
                           state->find("wdraw")->boolOr();
    const bool blackDraw = state->find("bdraw") != nullptr &&
                           state->find("bdraw")->boolOr();
    game.opponentOfferedDraw = game.playerColor == chess::Color::White
        ? blackDraw : whiteDraw;
    if (fullGame || moveCount != game.moveCount) {
        game.pendingMove = false;
        game.selected = -1;
        game.selectedMoves.clear();
        game.choosingPromotion = false;
    }
    game.moveCount = moveCount;
    game.stateInitialized = true;
    game.finished = !game.remoteStatus.empty() &&
                    game.remoteStatus != "started";
    return true;
}

chess::GameStatus onlineGameStatus(const OnlineGameState& game) {
    chess::GameStatus status;
    status.inCheck = chess::isInCheck(game.position, game.position.sideToMove);
    if (!game.finished) {
        status.message = game.position.sideToMove == game.playerColor
            ? "YOUR TURN" : "OPPONENT TURN";
        return status;
    }
    if (game.winner == "white") status.result = chess::Result::WhiteWins;
    else if (game.winner == "black") status.result = chess::Result::BlackWins;
    else status.result = chess::Result::Draw;
    if (game.remoteStatus == "mate") status.message = "CHECKMATE";
    else if (game.remoteStatus == "resign") status.message = "RESIGNATION";
    else if (game.remoteStatus == "stalemate") status.message = "STALEMATE";
    else if (game.remoteStatus == "timeout") status.message = "TIMEOUT";
    else if (game.remoteStatus == "draw") status.message = "DRAW";
    else if (game.remoteStatus == "outoftime") status.message = "OUT OF TIME";
    else if (game.remoteStatus == "aborted") status.message = "GAME ABORTED";
    else status.message = "GAME FINISHED";
    return status;
}

std::string formatClock(int milliseconds, Uint32 elapsed, bool running) {
    if (milliseconds < 0) return "NO CLOCK";
    const int remaining = std::max(
        0, milliseconds - (running ? static_cast<int>(elapsed) : 0));
    std::ostringstream formatted;
    formatted << std::setfill('0') << std::setw(2) << remaining / 60000
              << ':' << std::setw(2) << (remaining / 1000) % 60;
    return formatted.str();
}

#ifdef CHESS_NX_SWITCH
bool promptSwitchUsername(std::string& username) {
    SwkbdConfig keyboard{};
    if (R_FAILED(swkbdCreate(&keyboard, 0))) return false;
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, "Challenge a Lichess user");
    swkbdConfigSetGuideText(&keyboard, "Enter their Lichess username");
    swkbdConfigSetStringLenMax(&keyboard, 64);
    char input[65]{};
    const Result result = swkbdShow(&keyboard, input, sizeof(input));
    swkbdClose(&keyboard);
    if (R_FAILED(result) || input[0] == '\0') return false;
    username = input;
    return true;
}

bool promptSwitchPersonalToken(std::string& token) {
    SwkbdConfig keyboard{};
    if (R_FAILED(swkbdCreate(&keyboard, 0))) return false;
    swkbdConfigMakePresetPassword(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, "Connect to Lichess");
    swkbdConfigSetGuideText(
        &keyboard, "Paste a personal token with board:play permission");
    swkbdConfigSetStringLenMax(&keyboard, 512);
    char input[513]{};
    const Result result = swkbdShow(&keyboard, input, sizeof(input));
    swkbdClose(&keyboard);
    if (R_FAILED(result) || input[0] == '\0') {
        std::fill(input, input + sizeof(input), '\0');
        return false;
    }
    token.assign(input);
    std::fill(input, input + sizeof(input), '\0');
    return true;
}
#endif

bool isCapture(const chess::Position& position, const chess::Move& move) {
    return position.squares[move.to].type != chess::PieceType::Empty ||
           (position.squares[move.from].type == chess::PieceType::Pawn &&
            move.to == position.enPassantSquare &&
            move.from % 8 != move.to % 8);
}

std::string moveName(const chess::Move& move) {
    std::string name = chess::squareName(move.from) + "-" + chess::squareName(move.to);
    if (move.promotion != chess::PieceType::Empty) {
        name.push_back('=');
        name.push_back(chess::pieceSymbol({move.promotion, chess::Color::White}));
    }
    return name;
}

void paceFrame(Uint32 frameStartedAt) {
    constexpr Uint32 frameDuration = 16;
    const Uint32 elapsed = SDL_GetTicks() - frameStartedAt;
    if (elapsed < frameDuration) SDL_Delay(frameDuration - elapsed);
}

void commitMove(chess::Position& position, const chess::Move& move,
                std::vector<std::string>& history, std::string& lastMove,
                int& lastMoveFrom, int& lastMoveTo, AudioPlayer& audio,
                MatchHistory& matchHistory,
                std::vector<PieceAnimation>& animations) {
    const chess::Position before = position;
    startMoveAnimation(position, move, SDL_GetTicks(), animations);

    chess::Undo undo;
    chess::makeMove(position, move, undo);
    history.push_back(chess::positionKey(position));
    lastMove = moveName(move);
    lastMoveFrom = move.from;
    lastMoveTo = move.to;
    matchHistory.record(position, history, lastMove, lastMoveFrom, lastMoveTo);

    const chess::GameStatus status = chess::gameStatus(position, history);
    if (status.result != chess::Result::Ongoing) audio.play(AudioCue::GameEnd);
    else if (status.inCheck) audio.play(AudioCue::Check);
    else audio.play(moveAudioCue(before, move));
}

bool playOffline(ChessUI& ui, AudioPlayer& audio, BotDifficulty difficulty) {
    chess::Position position = chess::initialPosition();
    std::vector<std::string> history{chess::positionKey(position)};
    MatchHistory matchHistory(position);
    std::vector<PieceAnimation> animations;
    int cursor = 12;
    int selected = -1;
    std::vector<chess::Move> selectedMoves;
    std::string lastMove;
    int lastMoveFrom = -1;
    int lastMoveTo = -1;
    bool choosingPromotion = false;
    int promotionChoice = 0;
    bool botThinking = false;
    audio.play(AudioCue::GameStart);

    while (true) {
        const Uint32 frameStartedAt = SDL_GetTicks();
        const bool reviewing = matchHistory.viewingOlderPosition();
        const MatchSnapshot& displayed = matchHistory.current();
        const chess::Position& displayedPosition =
            reviewing ? displayed.position : position;
        const std::vector<std::string>& displayedRepetitions =
            reviewing ? displayed.repetitionHistory : history;
        const chess::GameStatus status =
            chess::gameStatus(displayedPosition, displayedRepetitions);
        std::string historyLabel;
        if (reviewing) {
            historyLabel = "REVIEW  " +
                std::to_string(matchHistory.currentIndex() + 1) + "/" +
                std::to_string(matchHistory.size()) + "  -  GAME PAUSED";
        }

        const Uint32 now = SDL_GetTicks();
        animations.erase(
            std::remove_if(animations.begin(), animations.end(),
                           [now](const PieceAnimation& animation) {
                               return easedAnimationProgress(now, animation) >= 1.0F;
                           }),
            animations.end());
        const bool animating = !animations.empty();
        ui.drawGame(displayedPosition, cursor, reviewing ? -1 : selected,
                    reviewing ? std::vector<chess::Move>{} : selectedMoves,
                    status, displayed.lastMove, displayed.lastMoveFrom,
                    displayed.lastMoveTo, !reviewing && choosingPromotion,
                    promotionChoice, botThinking, reviewing
                        ? std::vector<PieceAnimation>{} : animations,
                    historyLabel, difficulty);

        const InputAction action = pollInput();
        if (action == InputAction::Quit) return false;

        if (action == InputAction::Cancel) {
            if (!reviewing && choosingPromotion) {
                choosingPromotion = false;
            } else if (!reviewing && selected >= 0) {
                selected = -1;
                selectedMoves.clear();
            } else {
                return true;
            }
        } else if (action == InputAction::Previous) {
            if (matchHistory.previous()) {
                selected = -1;
                selectedMoves.clear();
                choosingPromotion = false;
            }
        } else if (action == InputAction::Next) {
            if (matchHistory.next()) {
                selected = -1;
                selectedMoves.clear();
                choosingPromotion = false;
            }
        }

        if (action == InputAction::Cancel || action == InputAction::Previous ||
            action == InputAction::Next) {
            paceFrame(frameStartedAt);
            continue;
        }
        if (animating || reviewing) {
            paceFrame(frameStartedAt);
            continue;
        }
        if (status.result != chess::Result::Ongoing) {
            if (action == InputAction::Confirm) return true;
            paceFrame(frameStartedAt);
            continue;
        }

        if (position.sideToMove == chess::Color::Black) {
            botThinking = true;
            ui.drawGame(position, cursor, -1, {}, status, lastMove,
                        lastMoveFrom, lastMoveTo, false, 0, true, {},
                        historyLabel, difficulty);
            const std::optional<chess::Move> botMove =
                chess::chooseMove(position, searchDepth(difficulty));
            botThinking = false;
            if (botMove) {
                commitMove(position, *botMove, history, lastMove, lastMoveFrom,
                           lastMoveTo, audio, matchHistory, animations);
            }
            paceFrame(frameStartedAt);
            continue;
        }

        if (choosingPromotion) {
            if (action == InputAction::Left || action == InputAction::Up) {
                promotionChoice = (promotionChoice + 3) % 4;
            } else if (action == InputAction::Right || action == InputAction::Down) {
                promotionChoice = (promotionChoice + 1) % 4;
            } else if (action == InputAction::Cancel) {
                choosingPromotion = false;
            } else if (action == InputAction::Confirm) {
                const auto move = std::find_if(
                    selectedMoves.begin(), selectedMoves.end(),
                    [cursor, promotionChoice](const chess::Move& candidate) {
                        return candidate.to == cursor &&
                               candidate.promotion == promotionTypes[promotionChoice];
                    });
                if (move != selectedMoves.end()) {
                    commitMove(position, *move, history, lastMove, lastMoveFrom,
                               lastMoveTo, audio, matchHistory, animations);
                    selected = -1;
                    selectedMoves.clear();
                    choosingPromotion = false;
                }
            }
        } else if (action == InputAction::Up || action == InputAction::Down ||
                   action == InputAction::Left || action == InputAction::Right) {
            cursor = moveCursor(cursor, action);
        } else if (action == InputAction::Confirm) {
            if (selected < 0) {
                const chess::Piece piece = position.squares[cursor];
                if (piece.type != chess::PieceType::Empty &&
                    piece.color == chess::Color::White &&
                    position.sideToMove == chess::Color::White) {
                    selected = cursor;
                    selectedMoves = chess::legalMovesFrom(position, selected);
                    if (selectedMoves.empty()) audio.play(AudioCue::Notify);
                }
            } else {
                std::vector<chess::Move> destinationMoves;
                for (const chess::Move& move : selectedMoves) {
                    if (move.to == cursor) destinationMoves.push_back(move);
                }
                if (!destinationMoves.empty()) {
                    if (destinationMoves.front().promotion != chess::PieceType::Empty) {
                        choosingPromotion = true;
                        promotionChoice = 0;
                    } else {
                        commitMove(position, destinationMoves.front(), history, lastMove,
                                   lastMoveFrom, lastMoveTo, audio, matchHistory,
                                   animations);
                        selected = -1;
                        selectedMoves.clear();
                    }
                } else {
                    const chess::Piece piece = position.squares[cursor];
                    if (piece.type != chess::PieceType::Empty &&
                        piece.color == chess::Color::White) {
                        selected = cursor;
                        selectedMoves = chess::legalMovesFrom(position, selected);
                    } else {
                        selected = -1;
                        selectedMoves.clear();
                    }
                }
            }
        }

        paceFrame(frameStartedAt);
    }
}

}  // namespace

int main(int, char**) {
#ifdef CHESS_NX_SWITCH
    if (R_FAILED(romfsInit())) {
        std::cerr << "Unable to initialize the bundled game assets.\n";
        return 1;
    }
    const bool switchNetworkingReady =
        R_SUCCEEDED(socketInitializeDefault());
#endif

    ChessUI ui;
    std::string error;
    if (!ui.initialize("assets", false, error)) {
        std::cerr << "Unable to initialize the graphical interface: " << error << '\n';
#ifdef CHESS_NX_SWITCH
        romfsExit();
#endif
        return 1;
    }

    initializeInput();
    AudioPlayer audio;
    std::string notice;
    std::string audioError;
    if (!audio.initialize("assets", audioError)) {
        notice = "SOUND OFF: " + audioError;
    }

#ifdef CHESS_NX_SWITCH
    const std::string textureDirectory = "sdmc:/switch/ChessSkins";
    const std::string preferenceFile =
        "sdmc:/switch/ChessNX/active_texture_pack.txt";
    const std::string lichessTokenFile =
        "sdmc:/switch/ChessNX/lichess_token.txt";
#else
    char* preferenceDirectory = SDL_GetPrefPath("DanyBOMB", "ChessNX");
    const std::string userPreferenceDirectory = preferenceDirectory != nullptr
        ? preferenceDirectory : "ChessNX/";
    SDL_free(preferenceDirectory);
    const std::string textureDirectory =
        userPreferenceDirectory + "ChessSkins";
    const std::string preferenceFile =
        userPreferenceDirectory + "active_texture_pack.txt";
    const std::string lichessTokenFile =
        userPreferenceDirectory + "lichess_token.txt";
#endif
    TexturePackManager texturePacks(textureDirectory, preferenceFile);
    std::string textureError;
    std::string textureWarning;
    if (!texturePacks.initialize(textureError, textureWarning)) {
        notice = textureError;
    } else {
        std::string applyWarning;
        if (!ui.applyTexturePack(texturePacks, applyWarning, textureError)) {
            notice = "TEXTURE PACK ERROR: " + textureError;
        } else if (!applyWarning.empty()) {
            textureWarning = applyWarning;
        }
        if (audio.available()) {
            applyWarning.clear();
            if (!audio.applyTexturePack(texturePacks, applyWarning, textureError)) {
                notice = "AUDIO ERROR: " + textureError;
            } else if (!applyWarning.empty()) {
                textureWarning = applyWarning;
            }
        }
        if (!textureWarning.empty()) notice = textureWarning;
    }

    lichess::LichessClient lichessClient(lichessTokenFile);
    std::string lichessNotice;
    std::string tokenLoginNotice;
    std::string switchTokenInput;
    bool desktopTokenInputActive = false;
#ifdef CHESS_NX_SWITCH
    if (!switchNetworkingReady) {
        lichessNotice = "SWITCH NETWORK INITIALIZATION FAILED.";
    } else
#endif
    if (!lichessClient.initialize(error)) {
        lichessNotice = "LICHESS UNAVAILABLE: " + error;
    }

    bool running = true;
    int selectedMenuItem = 0;
    int selectedDifficulty = 1;
    int selectedPack = texturePacks.packs().empty() ? -1 : 0;
    int texturePage = 0;
    std::string textureNotice;
    int lichessPage = 0;
    int selectedLichess = 0;
    int selectedQuickControl = 0;
    int challengePage = 0;
    std::string challengeUsername;
    bool challengeTextActive = false;
    OnlineGameState onlineGame;
    std::vector<PieceAnimation> onlineAnimations;
    AppState appState;
    while (running) {
        const Uint32 frameStartedAt = SDL_GetTicks();
        lichessClient.update();
        for (const lichess::Event& event : lichessClient.takeEvents()) {
            if (event.type == lichess::EventType::Account) {
                if (lichessPage == 4) {
                    if (desktopTokenInputActive) endTextInput();
                    desktopTokenInputActive = false;
                    std::fill(switchTokenInput.begin(), switchTokenInput.end(), '\0');
                    switchTokenInput.clear();
                    lichessPage = 0;
                    selectedLichess = 0;
                    lichessNotice = "CONNECTED TO LICHESS: " + event.username;
                    tokenLoginNotice.clear();
                }
            } else if (event.type == lichess::EventType::Error &&
                       lichessPage == 4) {
                tokenLoginNotice = event.message;
            }
            if (event.type == lichess::EventType::Account ||
                event.type == lichess::EventType::Status ||
                event.type == lichess::EventType::ChallengeChanged ||
                event.type == lichess::EventType::OperationSucceeded ||
                event.type == lichess::EventType::Error) {
                lichessNotice = event.message;
                if (event.type == lichess::EventType::Error &&
                    appState.screen() == AppScreen::OnlinePlaying) {
                    onlineGame.pendingMove = false;
                }
            }
            if (event.type == lichess::EventType::GameStarted) {
                onlineGame = OnlineGameState{};
                onlineAnimations.clear();
                onlineGame.id = event.id;
                onlineGame.player = lichessClient.username();
                onlineGame.clockUpdatedAt = SDL_GetTicks();
                lichess::JsonValue gameEvent;
                std::string parseError;
                if (lichess::parseJson(event.json, gameEvent, parseError)) {
                    const lichess::JsonValue* game = gameEvent.find("game");
                    if (game != nullptr) {
                        const std::string color = jsonString(*game, "color");
                        if (color == "black") {
                            onlineGame.playerColor = chess::Color::Black;
                            onlineGame.cursor = 52;
                        }
                    }
                }
                if (appState.screen() == AppScreen::MainMenu) {
                    appState.openLichessMenu(1);
                }
                if (appState.screen() == AppScreen::LichessMenu) {
                    appState.startOnlineGame();
                }
            } else if (event.type == lichess::EventType::GameFull ||
                       event.type == lichess::EventType::GameState) {
                if (event.id.empty() || onlineGame.id == event.id) {
                    lichess::JsonValue gameEvent;
                    std::string parseError;
                    if (lichess::parseJson(event.json, gameEvent, parseError)) {
                        const std::string type = jsonString(gameEvent, "type");
                        if (type == "gameFinish") {
                            if (!onlineGame.finishedSoundPlayed) {
                                audio.play(AudioCue::GameEnd);
                                onlineGame.finishedSoundPlayed = true;
                            }
                            onlineGame.finished = true;
                            const lichess::JsonValue* game =
                                gameEvent.find("game");
                            if (game != nullptr) {
                                onlineGame.winner = jsonString(*game, "winner");
                                const std::string finalFen =
                                    jsonString(*game, "fen");
                                if (!finalFen.empty()) {
                                    try {
                                        onlineGame.position =
                                            chess::positionFromFen(finalFen);
                                    } catch (const std::exception&) {
                                        lichessNotice =
                                            "Lichess sent an invalid final position.";
                                    }
                                }
                                onlineGame.lastMove =
                                    jsonString(*game, "lastMove");
                                chess::Move finalMove;
                                if (parseUciMove(onlineGame.lastMove, finalMove)) {
                                    onlineGame.lastMoveFrom = finalMove.from;
                                    onlineGame.lastMoveTo = finalMove.to;
                                }
                                const lichess::JsonValue* remoteStatus =
                                    game->find("status");
                                if (remoteStatus != nullptr) {
                                    onlineGame.remoteStatus =
                                        remoteStatus->find("name") != nullptr
                                            ? jsonString(*remoteStatus, "name")
                                            : remoteStatus->stringOr("finished");
                                }
                                if (onlineGame.remoteStatus.empty()) {
                                    onlineGame.remoteStatus = "finished";
                                }
                            }
                            onlineGame.pendingMove = false;
                        } else {
                            const bool fullGame =
                                event.type == lichess::EventType::GameFull;
                            if (fullGame) onlineAnimations.clear();
                            std::string syncError;
                            if (!synchronizeOnlineGame(
                                    onlineGame, gameEvent, fullGame, syncError,
                                    audio, onlineAnimations)) {
                                lichessNotice = syncError;
                            }
                        }
                    }
                }
            } else if (event.type == lichess::EventType::OpponentGone) {
                lichess::JsonValue opponentEvent;
                std::string parseError;
                if (lichess::parseJson(event.json, opponentEvent, parseError) &&
                    opponentEvent.find("gone") != nullptr) {
                    onlineGame.opponentGone =
                        opponentEvent.find("gone")->boolOr(true);
                }
                lichessNotice = event.message;
            }
        }
        const Uint32 animationNow = SDL_GetTicks();
        onlineAnimations.erase(
            std::remove_if(onlineAnimations.begin(), onlineAnimations.end(),
                           [animationNow](const PieceAnimation& animation) {
                               return easedAnimationProgress(
                                          animationNow, animation) >= 1.0F;
                           }),
            onlineAnimations.end());
        switch (appState.screen()) {
        case AppScreen::MainMenu: {
            ui.drawMenu(selectedMenuItem, notice, texturePacks.activePack());
            const InputAction action = pollInput();
            if (action == InputAction::Quit) {
                running = false;
            } else if (action == InputAction::Up) {
                selectedMenuItem = (selectedMenuItem + 4) % 5;
                notice.clear();
            } else if (action == InputAction::Down) {
                selectedMenuItem = (selectedMenuItem + 1) % 5;
                notice.clear();
            } else if (action == InputAction::Confirm &&
                       appState.openDifficultyMenu(selectedMenuItem)) {
                selectedDifficulty = 1;
            } else if (action == InputAction::Confirm &&
                       appState.openLichessMenu(selectedMenuItem)) {
                lichessPage = 0;
                selectedLichess = 0;
                lichessNotice.clear();
            } else if (action == InputAction::Confirm &&
                       appState.openTexturePacks(selectedMenuItem)) {
                texturePage = 0;
                textureNotice.clear();
                const std::string previouslyActive = texturePacks.activePack();
                if (!texturePacks.refresh(textureError)) {
                    textureNotice = textureError;
                } else if (!previouslyActive.empty() &&
                           texturePacks.activePack().empty()) {
                    if (!texturePacks.setActivePack("", textureError)) {
                        textureNotice = textureError;
                    } else {
                        std::string ignoredWarning;
                        if (!ui.applyTexturePack(texturePacks, ignoredWarning,
                                                 textureError)) {
                            textureNotice =
                                "DEFAULT TEXTURE LOAD ERROR: " + textureError;
                        } else if (audio.available() &&
                                   !audio.applyTexturePack(
                                       texturePacks, ignoredWarning, textureError)) {
                            textureNotice = "DEFAULT AUDIO LOAD ERROR: " + textureError;
                        } else {
                            textureNotice =
                                "ACTIVE PACK NOT FOUND; DEFAULTS RESTORED.";
                        }
                    }
                } else {
                    std::string reloadWarning;
                    if (!ui.applyTexturePack(texturePacks, reloadWarning,
                                             textureError)) {
                        textureNotice = "TEXTURE RELOAD ERROR: " + textureError;
                    } else if (audio.available() &&
                               !audio.applyTexturePack(texturePacks, reloadWarning,
                                                       textureError)) {
                        textureNotice = "AUDIO RELOAD ERROR: " + textureError;
                    } else if (!reloadWarning.empty()) {
                        textureNotice = "INVALID CHANGED FILES USE DEFAULTS.";
                    }
                }
                selectedPack = -1;
                for (std::size_t i = 0; i < texturePacks.packs().size(); ++i) {
                    if (texturePacks.packs()[i].name ==
                        texturePacks.activePack()) {
                        selectedPack = static_cast<int>(i);
                        break;
                    }
                }
                if (selectedPack < 0 && !texturePacks.packs().empty()) {
                    selectedPack = 0;
                }
            } else if (action == InputAction::Confirm) {
                notice = "THIS ONLINE SERVICE IS NOT AVAILABLE YET.";
                audio.play(AudioCue::Notify);
            }
            break;
        }
        case AppScreen::DifficultyMenu: {
            ui.drawDifficulty(selectedDifficulty);
            const InputAction action = pollInput();
            if (action == InputAction::Quit) {
                running = false;
            } else if (action == InputAction::Cancel) {
                appState.returnToMenu();
            } else if (action == InputAction::Up ||
                       action == InputAction::Left) {
                selectedDifficulty = (selectedDifficulty + 2) % 3;
            } else if (action == InputAction::Down ||
                       action == InputAction::Right) {
                selectedDifficulty = (selectedDifficulty + 1) % 3;
            } else if (action == InputAction::Confirm) {
                appState.startOfflineGame(
                    static_cast<BotDifficulty>(selectedDifficulty));
            }
            break;
        }
        case AppScreen::TexturePacks: {
            ui.drawTexturePacks(texturePacks.packs(), selectedPack,
                                texturePage, texturePacks.activePack(),
                                texturePacks.textureDirectory(), textureNotice);
            const InputAction action = pollInput();
            if (action == InputAction::Quit) {
                running = false;
            } else if (action == InputAction::Cancel) {
                appState.closeTexturePacks();
                notice.clear();
            } else if (action == InputAction::Previous) {
                texturePage = (texturePage + 3) % 4;
            } else if (action == InputAction::Next) {
                texturePage = (texturePage + 1) % 4;
            } else if (action == InputAction::Up &&
                       !texturePacks.packs().empty()) {
                const int count = static_cast<int>(texturePacks.packs().size());
                selectedPack = selectedPack < 0
                    ? count - 1 : (selectedPack + count - 1) % count;
                textureNotice.clear();
            } else if (action == InputAction::Down &&
                       !texturePacks.packs().empty()) {
                selectedPack = (selectedPack + 1) %
                    static_cast<int>(texturePacks.packs().size());
                textureNotice.clear();
            } else if (action == InputAction::Confirm) {
                if (selectedPack < 0 ||
                    selectedPack >= static_cast<int>(texturePacks.packs().size())) {
                    textureNotice = "CREATE A TEXTURE PACK FOLDER FIRST.";
                } else {
                    const TexturePack& selected =
                        texturePacks.packs()[static_cast<std::size_t>(selectedPack)];
                    const std::string nextActive =
                        selected.name == texturePacks.activePack()
                            ? std::string{} : selected.name;
                    if (!texturePacks.setActivePack(nextActive, textureError)) {
                        textureNotice = textureError;
                    } else {
                        std::string imageWarning;
                        if (!ui.applyTexturePack(texturePacks, imageWarning,
                                                 textureError)) {
                            textureNotice = "TEXTURE LOAD ERROR: " + textureError;
                        } else {
                            std::string audioWarning;
                            if (audio.available() &&
                                !audio.applyTexturePack(texturePacks, audioWarning,
                                                        textureError)) {
                                textureNotice = "AUDIO LOAD ERROR: " + textureError;
                            } else if (!imageWarning.empty() ||
                                       !audioWarning.empty()) {
                                textureNotice =
                                    "PACK ACTIVE; INVALID FILES USE DEFAULTS.";
                            } else if (texturePacks.activePack().empty()) {
                                textureNotice =
                                    "CUSTOM PACK DEACTIVATED; DEFAULTS RESTORED.";
                            } else {
                                textureNotice = "TEXTURE PACK ACTIVATED.";
                            }
                        }
                    }
                }
            }
            break;
        }
        case AppScreen::Playing: {
            const bool returnedToMenu =
                playOffline(ui, audio, appState.difficulty());
            appState.returnToMenu();
            if (!returnedToMenu) running = false;
            break;
        }
        case AppScreen::LichessMenu: {
            if (lichessPage == 4) {
                const bool tokenEntered =
                    desktopTokenInputActive
                        ? !textInputValue().empty()
                        : !switchTokenInput.empty();
                ui.drawLichessTokenLogin(
                    tokenEntered, lichessClient.tokenValidationPending(),
                    tokenLoginNotice.empty()
                        ? (lichessClient.tokenValidationPending()
                               ? "VALIDATING TOKEN WITH LICHESS..."
                               : "CREATE A TOKEN WITH BOARD:PLAY PERMISSION.")
                        : tokenLoginNotice);
                const InputAction loginAction = pollInput();
                if (loginAction == InputAction::Quit) {
                    if (lichessClient.tokenValidationPending()) {
                        lichessClient.cancelTokenValidation();
                    }
                    if (desktopTokenInputActive) endTextInput();
                    desktopTokenInputActive = false;
                    std::fill(switchTokenInput.begin(), switchTokenInput.end(), '\0');
                    switchTokenInput.clear();
                    lichessPage = 0;
                    running = false;
                } else if (loginAction == InputAction::Cancel) {
                    if (lichessClient.tokenValidationPending()) {
                        lichessClient.cancelTokenValidation();
                    }
                    if (desktopTokenInputActive) endTextInput();
                    desktopTokenInputActive = false;
                    std::fill(switchTokenInput.begin(), switchTokenInput.end(), '\0');
                    switchTokenInput.clear();
                    lichessPage = 0;
                    selectedLichess = 0;
                } else if (loginAction == InputAction::Confirm &&
                           !lichessClient.tokenValidationPending()) {
                    std::string candidate;
#ifdef CHESS_NX_SWITCH
                    if (switchTokenInput.empty()) {
                        if (!promptSwitchPersonalToken(switchTokenInput)) {
                            tokenLoginNotice = "TOKEN ENTRY CANCELLED.";
                        } else {
                            tokenLoginNotice.clear();
                        }
                    } else {
                        candidate.swap(switchTokenInput);
                    }
#else
                    candidate = takeTextInputValue();
#endif
                    if (!candidate.empty()) {
                        std::string loginError;
                        if (!lichessClient.connectWithPersonalToken(
                                candidate, loginError)) {
                            tokenLoginNotice = loginError;
                        } else {
                            tokenLoginNotice = "VALIDATING TOKEN WITH LICHESS...";
                        }
                        std::fill(candidate.begin(), candidate.end(), '\0');
                        candidate.clear();
                    } else if (desktopTokenInputActive &&
                               textInputValue().empty() &&
                               tokenLoginNotice.empty()) {
                        tokenLoginNotice = "ENTER OR PASTE YOUR TOKEN FIRST.";
                    }
                }
                break;
            }

            std::vector<std::string> options;
            std::string detail;
            const bool connected = lichessClient.authenticated();
            const bool activeOnlineGame =
                connected && !onlineGame.id.empty() && !onlineGame.finished;
            const int activeGameIndex = activeOnlineGame ? 4 : -1;
            const int logoutIndex = activeOnlineGame ? 5 : 4;
            const int backIndex = activeOnlineGame ? 6 : 5;
            if (lichessPage == 0) {
                if (connected) {
                    options = {
                        "ACCOUNT: " + lichessClient.username(),
                        "QUICK MATCH",
                        "CHALLENGE A FRIEND",
                        "INCOMING CHALLENGES: " +
                            std::to_string(lichessClient.incomingChallenges().size())};
                    if (activeOnlineGame) {
                        options.push_back("RETURN TO ACTIVE GAME");
                    }
                    options.push_back("DISCONNECT ACCOUNT");
                    options.push_back("BACK TO MAIN MENU");
                    detail = "BOARD API PLAY ONLY. ENGINE ASSISTANCE IS NEVER USED ONLINE.";
                } else {
                    options = {"CONNECT TO LICHESS", "BACK TO MAIN MENU"};
                    detail = "PERSONAL TOKEN LOGIN. ENABLE BOARD:PLAY PERMISSION.";
                }
            } else if (lichessPage == 1) {
                options = {"RAPID  10+0", "CLASSICAL  30+0",
                           "CORRESPONDENCE  1 DAY", "CANCEL SEARCH", "BACK"};
                detail = lichessClient.searching()
                    ? "SEARCHING FOR AN OPPONENT. GAME STARTS ONLY AFTER LICHESS CONFIRMS."
                    : "SELECT A LICHESS BOARD API TIME CONTROL.";
                if (selectedLichess == 2) {
                    detail = "CORRESPONDENCE SEEKS CANNOT BE REMOVED FROM THE LICHESS LOBBY.";
                }
            } else if (lichessPage == 2) {
                const auto& challenges = lichessClient.incomingChallenges();
                if (challenges.empty()) {
                    challengePage = 0;
                } else if (static_cast<std::size_t>(challengePage * 2) >=
                           challenges.size()) {
                    challengePage = static_cast<int>((challenges.size() - 1) / 2);
                }
                const std::size_t first = static_cast<std::size_t>(challengePage) * 2;
                const std::size_t last = std::min(first + 2, challenges.size());
                for (std::size_t i = first; i < last; ++i) {
                    options.push_back("ACCEPT: " + challenges[i].username +
                                      "  " + challenges[i].timeControl);
                    options.push_back("DECLINE: " + challenges[i].username);
                }
                if (options.empty()) options.push_back("NO INCOMING CHALLENGES");
                if (challengePage > 0) options.push_back("PREVIOUS PAGE");
                if (last < challenges.size()) options.push_back("NEXT PAGE");
                options.push_back("BACK");
                detail = "CHALLENGE ACCEPTANCE AND DECLINE USE THE OFFICIAL BOARD API.";
            } else {
                options = {"LICHESS USERNAME: " + textInputValue()};
                detail = "TYPE A USERNAME. PRESS A/ENTER TO SEND A RAPID 10+0 CHALLENGE.";
            }

            ui.drawLichessMenu(options, selectedLichess,
                               connected ? lichessClient.username() : "",
                               detail, lichessNotice);
            const InputAction action = pollInput();
            if (action == InputAction::Quit) {
                if (challengeTextActive) {
                    endTextInput();
                    challengeTextActive = false;
                }
                running = false;
            } else if (lichessPage == 3) {
                if (action == InputAction::Cancel) {
                    endTextInput();
                    challengeTextActive = false;
                    lichessPage = 0;
                    selectedLichess = 2;
                    lichessNotice.clear();
                } else if (action == InputAction::Confirm) {
                    challengeUsername = textInputValue();
                    endTextInput();
                    challengeTextActive = false;
                    lichessPage = 0;
                    selectedLichess = 2;
                    if (challengeUsername.empty()) {
                        lichessNotice = "ENTER A LICHESS USERNAME FIRST.";
                    } else {
                        lichessClient.createChallenge(
                            challengeUsername, lichess::TimeControl::Rapid);
                        lichessNotice = "SENDING LICHESS CHALLENGE...";
                    }
                }
            } else if (action == InputAction::Cancel) {
                if (lichessPage == 0) {
                    appState.returnToMenu();
                    lichessNotice.clear();
                } else if (lichessPage == 1) {
                    if (lichessClient.searching()) {
                        lichessClient.cancelQuickMatch();
                    }
                    lichessPage = 0;
                    selectedLichess = 1;
                } else {
                    lichessPage = 0;
                    selectedLichess = 3;
                }
            } else if (action == InputAction::Up ||
                       action == InputAction::Down) {
                if (action == InputAction::Up) {
                    selectedLichess = (selectedLichess +
                        static_cast<int>(options.size()) - 1) %
                        static_cast<int>(options.size());
                } else {
                    selectedLichess = (selectedLichess + 1) %
                        static_cast<int>(options.size());
                }
                lichessNotice.clear();
            } else if (action == InputAction::Previous ||
                       action == InputAction::Next) {
                if (lichessPage == 2) {
                    if (action == InputAction::Previous && challengePage > 0) {
                        --challengePage;
                    } else if (action == InputAction::Next &&
                               static_cast<std::size_t>((challengePage + 1) * 2) <
                                   lichessClient.incomingChallenges().size()) {
                        ++challengePage;
                    }
                    selectedLichess = 0;
                }
            } else if (action == InputAction::Confirm) {
                if (lichessPage == 0) {
                    if (!connected && selectedLichess == 0) {
#ifdef CHESS_NX_SWITCH
                        if (promptSwitchPersonalToken(switchTokenInput)) {
                            lichessPage = 4;
                            selectedLichess = 0;
                            tokenLoginNotice.clear();
                        } else {
                            lichessNotice = "TOKEN ENTRY CANCELLED.";
                        }
#else
                        lichessPage = 4;
                        selectedLichess = 0;
                        tokenLoginNotice.clear();
                        desktopTokenInputActive = true;
                        beginTextInput(512);
#endif
                    } else if (!connected || selectedLichess == backIndex) {
                        appState.returnToMenu();
                        lichessNotice.clear();
                    } else if (selectedLichess == 0) {
                        lichessClient.refreshAccount();
                        lichessNotice = "REFRESHING LICHESS ACCOUNT...";
                    } else if (selectedLichess == 1) {
                        lichessPage = 1;
                        selectedLichess = 0;
                        lichessNotice.clear();
                    } else if (selectedLichess == 2) {
#ifdef CHESS_NX_SWITCH
                        if (promptSwitchUsername(challengeUsername)) {
                            lichessClient.createChallenge(
                                challengeUsername, lichess::TimeControl::Rapid);
                            lichessNotice = "SENDING LICHESS CHALLENGE...";
                        } else {
                            lichessNotice = "USERNAME ENTRY CANCELLED.";
                        }
#else
                        lichessPage = 3;
                        selectedLichess = 0;
                        challengeTextActive = true;
                        beginTextInput();
                        lichessNotice.clear();
#endif
                    } else if (selectedLichess == 3) {
                        lichessPage = 2;
                        selectedLichess = 0;
                        challengePage = 0;
                        lichessNotice.clear();
                    } else if (activeOnlineGame &&
                               selectedLichess == activeGameIndex) {
                        appState.startOnlineGame();
                    } else if (selectedLichess == logoutIndex) {
                        lichessClient.logout();
                        lichessPage = 0;
                        selectedLichess = 0;
                    }
                } else if (lichessPage == 1) {
                    if (selectedLichess >= 0 && selectedLichess <= 2) {
                        const auto control = static_cast<lichess::TimeControl>(
                            selectedLichess);
                        lichessClient.startQuickMatch(control);
                    } else if (selectedLichess == 3) {
                        lichessClient.cancelQuickMatch();
                    } else {
                        lichessPage = 0;
                        selectedLichess = 1;
                    }
                } else if (lichessPage == 2) {
                    const auto& challenges = lichessClient.incomingChallenges();
                    const std::size_t first =
                        static_cast<std::size_t>(challengePage) * 2;
                    const std::size_t visible =
                        std::min<std::size_t>(2, challenges.size() -
                            std::min(first, challenges.size()));
                    const int challengeActionCount =
                        static_cast<int>(visible * 2);
                    if (challenges.empty() && selectedLichess == 0) {
                        lichessNotice = "NO INCOMING CHALLENGES.";
                    } else if (selectedLichess >= 0 &&
                        selectedLichess < challengeActionCount) {
                        const std::size_t challengeIndex =
                            first + static_cast<std::size_t>(selectedLichess / 2);
                        const std::string id = challenges[challengeIndex].id;
                        if (selectedLichess % 2 == 0) {
                            lichessClient.acceptChallenge(id);
                            lichessNotice = "ACCEPTING LICHESS CHALLENGE...";
                        } else {
                            lichessClient.declineChallenge(id);
                            lichessNotice = "DECLINING LICHESS CHALLENGE...";
                        }
                    } else if (selectedLichess == challengeActionCount &&
                               challengePage > 0) {
                        --challengePage;
                        selectedLichess = 0;
                    } else {
                        const int nextIndex = challengeActionCount +
                            (challengePage > 0 ? 1 : 0);
                        if (selectedLichess == nextIndex &&
                            first + visible < challenges.size()) {
                            ++challengePage;
                            selectedLichess = 0;
                        } else {
                            lichessPage = 0;
                            selectedLichess = 3;
                        }
                    }
                }
            }
            break;
        }
        case AppScreen::OnlinePlaying: {
            const Uint32 now = SDL_GetTicks();
            const Uint32 elapsed = now - onlineGame.clockUpdatedAt;
            const bool clockRunning = onlineGame.remoteStatus == "started";
            const bool whiteClockRunning =
                clockRunning && onlineGame.position.sideToMove == chess::Color::White;
            const bool blackClockRunning =
                clockRunning && onlineGame.position.sideToMove == chess::Color::Black;
            const int whiteTime = onlineGame.whiteTimeMs -
                (whiteClockRunning ? static_cast<int>(elapsed) : 0);
            const int blackTime = onlineGame.blackTimeMs -
                (blackClockRunning ? static_cast<int>(elapsed) : 0);
            const bool playerIsWhite =
                onlineGame.playerColor == chess::Color::White;
            GameView view;
            view.online = true;
            view.flipped = !playerIsWhite;
            view.heading = "CHESS NX  /  LICHESS";
            view.opponent = onlineGame.opponent.empty()
                ? "OPPONENT" : onlineGame.opponent;
            view.player = onlineGame.player.empty()
                ? (playerIsWhite ? "YOU / WHITE" : "YOU / BLACK")
                : onlineGame.player;
            view.opponentInfo = onlineGame.opponentInfo + "  TIME " +
                formatClock(playerIsWhite ? blackTime : whiteTime, 0, false);
            view.playerInfo = onlineGame.playerInfo + "  TIME " +
                formatClock(playerIsWhite ? whiteTime : blackTime, 0, false);
            if (onlineGame.opponentGone) view.opponentInfo += "  DISCONNECTED";
            if (onlineGame.pendingMove) view.playerInfo += "  WAITING";
            if (onlineGame.offerDrawWithNextMove) {
                view.playerInfo += "  DRAW OFFER READY";
            }
            chess::GameStatus status = onlineGameStatus(onlineGame);
            if (onlineGame.id.empty()) status.message = "WAITING FOR LICHESS GAME DATA";
            std::string historyLabel;
            if (!onlineGame.lastMove.empty()) {
                historyLabel = "LAST MOVE  " + onlineGame.lastMove;
            }
            ui.drawGame(onlineGame.position, onlineGame.cursor,
                        onlineGame.selected, onlineGame.selectedMoves, status,
                        onlineGame.lastMove, onlineGame.lastMoveFrom,
                        onlineGame.lastMoveTo, onlineGame.choosingPromotion,
                        onlineGame.promotionChoice, false, onlineAnimations,
                        historyLabel, BotDifficulty::Medium, view);
            const InputAction action = pollInput();
            if (action == InputAction::Quit) {
                running = false;
            } else if (action == InputAction::Cancel) {
                if (onlineGame.choosingPromotion) {
                    onlineGame.choosingPromotion = false;
                } else if (onlineGame.selected >= 0) {
                    onlineGame.selected = -1;
                    onlineGame.selectedMoves.clear();
                } else if (onlineGame.finished || onlineGame.confirmLeave) {
                    lichessClient.setActiveGame({});
                    appState.returnToLichessMenu();
                    lichessPage = 0;
                    selectedLichess = 0;
                    onlineGame.confirmLeave = false;
                } else {
                    onlineGame.confirmLeave = true;
                    lichessNotice =
                        "PRESS B AGAIN TO LEAVE THIS LIVE GAME WITHOUT RESIGNING.";
                }
                onlineGame.confirmResign = false;
            } else if (action == InputAction::Resign) {
                if (onlineGame.finished || onlineGame.id.empty()) {
                    lichessNotice = "NO ACTIVE GAME TO RESIGN.";
                } else if (onlineGame.confirmResign) {
                    lichessClient.resign(onlineGame.id);
                    onlineGame.confirmResign = false;
                    lichessNotice = "RESIGNATION SENT TO LICHESS.";
                } else {
                    onlineGame.confirmResign = true;
                    lichessNotice = "PRESS Y AGAIN TO CONFIRM RESIGNATION.";
                }
                onlineGame.confirmLeave = false;
            } else if (action == InputAction::Draw) {
                onlineGame.confirmResign = false;
                onlineGame.confirmLeave = false;
                if (onlineGame.opponentOfferedDraw) {
                    lichessClient.acceptDraw(onlineGame.id, true);
                    lichessNotice = "ACCEPTING THE OPPONENT'S DRAW OFFER.";
                } else if (!onlineGame.finished &&
                           onlineGame.position.sideToMove ==
                               onlineGame.playerColor) {
                    onlineGame.offerDrawWithNextMove =
                        !onlineGame.offerDrawWithNextMove;
                    lichessNotice = onlineGame.offerDrawWithNextMove
                        ? "DRAW WILL BE OFFERED WITH YOUR NEXT MOVE."
                        : "DRAW OFFER REMOVED FROM YOUR NEXT MOVE.";
                } else {
                    lichessNotice = "A DRAW OFFER CAN BE SENT WITH YOUR NEXT MOVE.";
                }
            } else if (action == InputAction::Next &&
                       onlineGame.opponentOfferedDraw) {
                lichessClient.acceptDraw(onlineGame.id, false);
                lichessNotice = "DECLINING THE OPPONENT'S DRAW OFFER.";
            } else if (action == InputAction::Confirm &&
                       onlineGame.finished) {
                lichessClient.setActiveGame({});
                appState.returnToLichessMenu();
                lichessPage = 0;
                selectedLichess = 0;
            } else if (action == InputAction::Confirm &&
                       !onlineGame.id.empty() && !onlineGame.finished &&
                       !onlineGame.pendingMove &&
                       onlineGame.position.sideToMove == onlineGame.playerColor) {
                if (onlineGame.choosingPromotion) {
                    const auto promotion = std::find_if(
                        onlineGame.selectedMoves.begin(),
                        onlineGame.selectedMoves.end(),
                        [&onlineGame](const chess::Move& candidate) {
                            return candidate.to == onlineGame.cursor &&
                                   candidate.promotion ==
                                       promotionTypes[onlineGame.promotionChoice];
                        });
                    if (promotion != onlineGame.selectedMoves.end()) {
                        lichessClient.sendMove(
                            onlineGame.id, uciMoveName(*promotion),
                            onlineGame.offerDrawWithNextMove);
                        onlineGame.pendingMove = true;
                        onlineGame.offerDrawWithNextMove = false;
                        onlineGame.selected = -1;
                        onlineGame.selectedMoves.clear();
                        onlineGame.choosingPromotion = false;
                        lichessNotice =
                            "PROMOTION SENT; WAITING FOR LICHESS CONFIRMATION.";
                    }
                } else if (onlineGame.selected < 0) {
                    const chess::Piece piece =
                        onlineGame.position.squares[onlineGame.cursor];
                    if (piece.type != chess::PieceType::Empty &&
                        piece.color == onlineGame.playerColor) {
                        onlineGame.selected = onlineGame.cursor;
                        onlineGame.selectedMoves = chess::legalMovesFrom(
                            onlineGame.position, onlineGame.selected);
                    }
                } else {
                    const auto move = std::find_if(
                        onlineGame.selectedMoves.begin(),
                        onlineGame.selectedMoves.end(),
                        [&onlineGame](const chess::Move& candidate) {
                            return candidate.to == onlineGame.cursor;
                        });
                    if (move != onlineGame.selectedMoves.end()) {
                        if (move->promotion != chess::PieceType::Empty) {
                            onlineGame.choosingPromotion = true;
                            onlineGame.promotionChoice = 0;
                        } else {
                            lichessClient.sendMove(
                                onlineGame.id, uciMoveName(*move),
                                onlineGame.offerDrawWithNextMove);
                            onlineGame.pendingMove = true;
                            onlineGame.offerDrawWithNextMove = false;
                            onlineGame.selected = -1;
                            onlineGame.selectedMoves.clear();
                            lichessNotice =
                                "MOVE SENT; WAITING FOR LICHESS CONFIRMATION.";
                        }
                    } else {
                        const chess::Piece piece =
                            onlineGame.position.squares[onlineGame.cursor];
                        if (piece.type != chess::PieceType::Empty &&
                            piece.color == onlineGame.playerColor) {
                            onlineGame.selected = onlineGame.cursor;
                            onlineGame.selectedMoves = chess::legalMovesFrom(
                                onlineGame.position, onlineGame.selected);
                        } else {
                            onlineGame.selected = -1;
                            onlineGame.selectedMoves.clear();
                        }
                    }
                }
                onlineGame.confirmLeave = false;
                onlineGame.confirmResign = false;
            } else if (action == InputAction::Up ||
                       action == InputAction::Down ||
                       action == InputAction::Left ||
                       action == InputAction::Right) {
                if (onlineGame.choosingPromotion) {
                    if (action == InputAction::Left || action == InputAction::Up) {
                        onlineGame.promotionChoice =
                            (onlineGame.promotionChoice + 3) % 4;
                    } else {
                        onlineGame.promotionChoice =
                            (onlineGame.promotionChoice + 1) % 4;
                    }
                } else {
                    onlineGame.cursor = moveCursor(
                        onlineGame.cursor, action, !playerIsWhite);
                }
                onlineGame.confirmLeave = false;
                onlineGame.confirmResign = false;
            } else if (action != InputAction::None) {
                onlineGame.confirmLeave = false;
                onlineGame.confirmResign = false;
            }
            break;
        }
        }
        paceFrame(frameStartedAt);
    }

    audio.shutdown();
    lichessClient.shutdown();
    shutdownInput();
    ui.shutdown();
    SDL_Quit();
#ifdef CHESS_NX_SWITCH
    socketExit();
    romfsExit();
#endif
    return 0;
}
