#include "audio.hpp"
#include "ai.hpp"
#include "app_state.hpp"
#include "chess.hpp"
#include "input.hpp"
#include "match_history.hpp"
#include "move_presentation.hpp"
#include "piece_animation.hpp"
#include "texture_packs.hpp"
#include "ui.hpp"

#include <SDL.h>
#include <SDL_image.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void pushKey(SDL_Keycode key) {
    SDL_Event event{};
    event.type = SDL_KEYDOWN;
    event.key.type = SDL_KEYDOWN;
    event.key.state = SDL_PRESSED;
    event.key.keysym.sym = key;
    require(SDL_PushEvent(&event) == 1, "Unable to enqueue a desktop control event");
}

void testGraphicalAssetsAndScreens() {
    ChessUI ui;
    std::string error;
    require(ui.initialize("assets", true, error),
            "Unable to load supplied textures or initialize the graphical UI: " + error);
    SDL_Surface* defaultBoard = IMG_Load("assets/images/board.png");
    require(defaultBoard != nullptr && defaultBoard->w == 1600 &&
                defaultBoard->h == 1600,
            "The bundled GreenChess board does not have the required dimensions");
    SDL_FreeSurface(defaultBoard);
    for (const char* piece : {"bb.png", "bq.png", "bk.png", "bp.png", "bn.png",
                              "br.png", "wb.png", "wq.png", "wk.png", "wp.png",
                              "wn.png", "wr.png"}) {
        const std::string path = std::string("assets/images/pieces/") + piece;
        SDL_Surface* image = IMG_Load(path.c_str());
        require(image != nullptr && image->w == 300 && image->h == 300,
                "A bundled GreenChess piece does not have the required dimensions: " +
                    path);
        SDL_FreeSurface(image);
    }

    ui.drawMenu(0);
    ui.drawMenu(1, "ONLINE PLAY IS NOT AVAILABLE.");
    ui.drawMenu(2);
    ui.drawMenu(3);
    ui.drawMenu(4, {}, "CoolSkins1");
    ui.drawLichessMenu({"CONNECT TO LICHESS", "BACK TO MAIN MENU"}, 0,
                       {}, "PERSONAL TOKEN LOGIN");
    ui.drawLichessTokenLogin(false, false,
                             "CREATE A TOKEN WITH BOARD:PLAY PERMISSION.");
    ui.drawLichessTokenLogin(true, true, "VALIDATING TOKEN WITH LICHESS...");
    ui.drawLichessTokenLogin(true, false, "CONNECTED TO LICHESS.");
    ui.drawLichessMenu({"NO INCOMING CHALLENGES", "BACK"}, 0,
                       "ChessNXUser", "Lichess Board API challenges");
    ui.drawDifficulty(0);
    ui.drawDifficulty(1);
    ui.drawDifficulty(2);
    TexturePack samplePack;
    samplePack.name = "InvalidPack";
    samplePack.assets = {{"board.png", PackAssetState::Invalid},
                         {"Pieces/wk.png", PackAssetState::Missing},
                         {"Audio/move-self.wav", PackAssetState::Valid}};
    samplePack.validAssetCount = 1;
    const std::vector<TexturePack> samplePacks{samplePack};
    for (int page = 0; page < 4; ++page) {
        ui.drawTexturePacks(samplePacks, 0, page, "InvalidPack",
                            "sdmc:/switch/ChessSkins");
    }
    ui.drawTexturePacks({}, -1, 0, {}, "sdmc:/switch/ChessSkins",
                        "NO TEXTURE PACKS FOUND.");

    chess::Position position = chess::initialPosition();
    const chess::GameStatus status = chess::gameStatus(
        position, {chess::positionKey(position)});
    const std::vector<chess::Move> legal = chess::legalMovesFrom(position, 12);
    ui.drawGame(position, 12, 12, legal, status, "", -1, -1,
                false, 0, false);
    const std::vector<PieceAnimation> animations{
        {{chess::PieceType::Pawn, chess::Color::White}, 12, 28, 0, 180}};
    ui.drawGame(position, 28, -1, {}, status, "e2-e4", 12, 28,
                false, 0, false, animations,
                "REVIEW  1/2  -  GAME PAUSED", BotDifficulty::Hard);

    chess::Position promotion =
        chess::positionFromFen("4k3/P7/8/8/8/8/8/4K3 w - - 0 1");
    const std::vector<chess::Move> promotionMoves =
        chess::legalMovesFrom(promotion, 48);
    ui.drawGame(promotion, 56, 48, promotionMoves,
                chess::gameStatus(promotion, {}), "a7-a8=Q", 48, 56,
                true, 0, false);
    GameView onlineView;
    onlineView.online = true;
    onlineView.flipped = true;
    onlineView.player = "ChessNXUser";
    onlineView.opponent = "Opponent";
    onlineView.heading = "CHESS NX / LICHESS";
    ui.drawGame(promotion, 56, 48, promotionMoves,
                chess::gameStatus(promotion, {}), "a7a8", 48, 56,
                true, 2, false, {}, {}, BotDifficulty::Medium, onlineView);

    chess::Position mate =
        chess::positionFromFen("7k/6Q1/6K1/8/8/8/8/8 b - - 0 1");
    ui.drawGame(mate, 62, -1, {}, chess::gameStatus(mate, {}),
                "g7-g8", 54, 62, false, 0, false);
    ui.shutdown();
}

void testDesktopInput() {
    require(initializeInput(), "Unable to initialize the desktop input mapper");
    pushKey(SDLK_DOWN);
    require(pollInput() == InputAction::Down, "Down key did not move the selection");

    pushKey(SDLK_RETURN);
    require(pollInput() == InputAction::Confirm, "Enter did not confirm a selection");

    pushKey(SDLK_ESCAPE);
    require(pollInput() == InputAction::Cancel, "Escape did not cancel");
    pushKey(SDLK_x);
    require(pollInput() == InputAction::Draw, "X did not offer or respond to a draw");
    pushKey(SDLK_y);
    require(pollInput() == InputAction::Resign, "Y did not request resignation");

    const auto pushControllerButton = [](Uint8 button) {
        SDL_Event event{};
        event.type = SDL_CONTROLLERBUTTONDOWN;
        event.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
        event.cbutton.button = button;
        require(SDL_PushEvent(&event) == 1,
                "Unable to enqueue a controller button event");
    };
    pushControllerButton(SDL_CONTROLLER_BUTTON_A);
    require(pollInput() == InputAction::Cancel,
            "The SDL A position (Switch B) did not cancel");
    pushControllerButton(SDL_CONTROLLER_BUTTON_B);
    require(pollInput() == InputAction::Confirm,
            "The SDL B position (Switch A) did not confirm");
    pushControllerButton(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
    require(pollInput() == InputAction::Previous,
            "The L shoulder did not navigate to the previous position");
    pushControllerButton(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
    require(pollInput() == InputAction::Next,
            "The R shoulder did not navigate to the next position");
    pushControllerButton(SDL_CONTROLLER_BUTTON_X);
    require(pollInput() == InputAction::Draw,
            "The controller X button did not offer or respond to a draw");
    pushControllerButton(SDL_CONTROLLER_BUTTON_Y);
    require(pollInput() == InputAction::Resign,
            "The controller Y button did not request resignation");

    const auto pushJoystickButton = [](Uint8 button) {
        SDL_Event event{};
        event.type = SDL_JOYBUTTONDOWN;
        event.jbutton.type = SDL_JOYBUTTONDOWN;
        event.jbutton.button = button;
        require(SDL_PushEvent(&event) == 1,
                "Unable to enqueue a raw joystick button event");
    };
    pushJoystickButton(0);
    require(pollInput() == InputAction::Cancel,
            "The raw joystick B button did not cancel");
    pushJoystickButton(1);
    require(pollInput() == InputAction::Confirm,
            "The raw joystick A button did not confirm");
    pushJoystickButton(4);
    require(pollInput() == InputAction::Previous,
            "The raw joystick L shoulder did not navigate backward");
    pushJoystickButton(5);
    require(pollInput() == InputAction::Next,
            "The raw joystick R shoulder did not navigate forward");

    SDL_Event controllerConfirm{};
    controllerConfirm.type = SDL_CONTROLLERBUTTONDOWN;
    controllerConfirm.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
    controllerConfirm.cbutton.button = SDL_CONTROLLER_BUTTON_B;
    SDL_Event duplicateConfirm{};
    duplicateConfirm.type = SDL_CONTROLLERBUTTONDOWN;
    duplicateConfirm.cbutton.type = SDL_CONTROLLERBUTTONDOWN;
    duplicateConfirm.cbutton.button = SDL_CONTROLLER_BUTTON_B;
    require(SDL_PushEvent(&controllerConfirm) == 1 &&
                SDL_PushEvent(&duplicateConfirm) == 1,
            "Unable to enqueue duplicate controller input events");
    require(pollInput() == InputAction::Confirm,
            "A controller confirm event was not handled");
    require(pollInput() == InputAction::None,
            "A queued duplicate confirm event reached the next input frame");
    shutdownInput();
}

void testApplicationState() {
    AppState state;
    require(state.screen() == AppScreen::MainMenu,
            "The application did not start in the main menu");
    require(!state.openDifficultyMenu(1),
            "A disabled online entry started a game");
    require(state.openDifficultyMenu(0),
            "Selecting offline play did not open difficulty selection");
    require(state.screen() == AppScreen::DifficultyMenu,
            "The difficulty screen did not become active");
    require(state.startOfflineGame(BotDifficulty::Medium),
            "Difficulty selection did not transition to gameplay");
    state.returnToMenu();
    require(state.openDifficultyMenu(0),
            "Returning to the main menu did not allow a new match");
    require(state.startOfflineGame(BotDifficulty::Hard),
            "Selecting a difficulty did not start a match");
    require(state.screen() == AppScreen::Playing,
            "Starting offline play did not activate gameplay");
    require(!state.openDifficultyMenu(0),
            "Gameplay input reopened the difficulty screen");
    require(!state.startOfflineGame(BotDifficulty::Easy),
            "Gameplay input started another game");
    require(state.difficulty() == BotDifficulty::Hard,
            "The selected difficulty did not persist during gameplay");

    state.returnToMenu();
    require(state.screen() == AppScreen::MainMenu,
            "Returning from gameplay did not activate the main menu");
    require(state.openDifficultyMenu(0) &&
                state.startOfflineGame(BotDifficulty::Easy),
            "Selecting a difficulty after returning did not start a new match");
    require(state.difficulty() == BotDifficulty::Easy,
            "The second match did not retain its selected difficulty");
    require(searchDepth(BotDifficulty::Easy) < searchDepth(BotDifficulty::Medium) &&
                searchDepth(BotDifficulty::Medium) < searchDepth(BotDifficulty::Hard),
            "Difficulty levels do not use progressively deeper searches");
    state.returnToMenu();
    require(state.openTexturePacks(4) &&
                state.screen() == AppScreen::TexturePacks,
            "The ChessSkins menu did not open from the main menu");
    require(!state.openDifficultyMenu(0),
            "Opening ChessSkins also activated the difficulty screen");
    require(state.closeTexturePacks() &&
                state.screen() == AppScreen::MainMenu,
            "The ChessSkins screen did not return to the main menu");
}

void testTexturePackManager() {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() /
        ("chessnx-pack-tests-" + std::to_string(SDL_GetTicks()));
    const std::filesystem::path textureDirectory = root / "ChessSkins";
    const std::filesystem::path preferenceFile =
        root / "settings" / "active-pack.txt";
    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);

    TexturePackManager packs(textureDirectory.string(), preferenceFile.string());
    std::string error;
    std::string warning;
    require(packs.initialize(error, warning),
            "Unable to initialize the texture-pack folder: " + error);
    require(std::filesystem::is_directory(textureDirectory) &&
                std::filesystem::directory_iterator(textureDirectory) ==
                    std::filesystem::directory_iterator(),
            "A newly created ChessSkins directory was not empty");

    const std::filesystem::path incomplete = textureDirectory / "PartialPack";
    std::filesystem::create_directories(incomplete / "Audio");
    std::filesystem::create_directories(incomplete / "Pieces");
    {
        std::ofstream invalidBoard(incomplete / "board.png", std::ios::binary);
        invalidBoard << "not a PNG";
    }
    require(packs.refresh(error), "Unable to scan texture packs: " + error);
    require(packs.packs().size() == 1 &&
                packs.packs()[0].missingCount() == 20 &&
                packs.packs()[0].invalidCount() == 1 &&
                !packs.packs()[0].usable(),
            "Missing and invalid files were not reported correctly");
    require(!packs.setActivePack("PartialPack", error),
            "A completely unusable texture pack was activated");

    const std::filesystem::path defaultMoveAudio =
        std::filesystem::current_path() / "assets" / "audio" / "move-self.wav";
    std::filesystem::copy_file(
        defaultMoveAudio, incomplete / "Audio" / "capture.wav",
        std::filesystem::copy_options::overwrite_existing);
    {
        std::ofstream invalidAudio(incomplete / "Audio" / "promote.wav",
                                   std::ios::binary);
        invalidAudio << "not a WAV";
    }
    const std::filesystem::path defaultImages =
        std::filesystem::current_path() / "assets" / "images";
    std::filesystem::copy_file(
        defaultImages / "board.png", incomplete / "board.png",
        std::filesystem::copy_options::overwrite_existing);
    for (const char* piece : {"bb.png", "bq.png", "bk.png", "bp.png", "bn.png",
                              "br.png", "wb.png", "wq.png", "wk.png", "wp.png",
                              "wn.png", "wr.png"}) {
        std::filesystem::copy_file(
            defaultImages / "pieces" / piece, incomplete / "Pieces" / piece,
            std::filesystem::copy_options::overwrite_existing);
    }
    require(packs.refresh(error), "Unable to rescan a partial pack: " + error);
    const TexturePack& partial = packs.packs()[0];
    require(partial.usable() && partial.validAssetCount == 14 &&
                partial.missingCount() == 6 && partial.invalidCount() == 1,
            "Valid PNG/WAV, missing files, or invalid audio were not classified correctly");
    require(packs.setActivePack("PartialPack", error),
            "A partially usable texture pack could not be activated: " + error);
    const std::string activeWav = packs.activeAssetPath("Audio/capture.wav");
    require(std::filesystem::path(activeWav) ==
                incomplete / "Audio" / "capture.wav",
            "The active pack did not resolve its custom WAV file: [" +
                activeWav + "]");
    require(packs.activeAssetPath("Audio/promote.wav").empty(),
            "An invalid custom WAV was selected instead of the default fallback");

    ChessUI ui;
    require(ui.initialize("assets", true, error),
            "Unable to initialize the UI for pack reload tests: " + error);
    std::string applyWarning;
    require(ui.applyTexturePack(packs, applyWarning, error),
            "Unable to apply custom board and piece textures: " + error);
    AudioPlayer audio;
    require(audio.initialize("assets", error),
            "Unable to initialize audio for pack reload tests: " + error);
    require(audio.applyTexturePack(packs, applyWarning, error),
            "Unable to apply custom sound effects: " + error);
    require(audio.play(AudioCue::Capture) &&
                !audio.play(AudioCue::Move) &&
                !audio.play(AudioCue::Promotion),
            "Audio cues did not use only available custom-pack WAV files");

    TexturePackManager restored(textureDirectory.string(), preferenceFile.string());
    require(restored.initialize(error, warning) &&
                restored.activePack() == "PartialPack",
            "The active texture pack was not restored from persistent settings");

    const std::filesystem::path second = textureDirectory / "OtherPack";
    std::filesystem::create_directories(second / "Audio");
    std::filesystem::copy_file(
        defaultMoveAudio, second / "Audio" / "notify.wav",
        std::filesystem::copy_options::overwrite_existing);
    require(packs.refresh(error) && packs.packs().size() == 2,
            "The manager did not detect multiple independent texture packs");
    require(packs.setActivePack("OtherPack", error) &&
                packs.activePack() == "OtherPack",
            "Activating a second pack did not replace the first active pack");
    require(ui.applyTexturePack(packs, applyWarning, error) &&
                audio.applyTexturePack(packs, applyWarning, error),
            "Switching texture packs did not reload both graphics and audio");
    require(!audio.play(AudioCue::Capture) && audio.play(AudioCue::Notify),
            "Switching packs did not replace sounds with the new pack's WAV files");
    require(packs.setActivePack("", error) && packs.activePack().empty(),
            "Deactivating a texture pack did not restore the default selection");
    require(ui.applyTexturePack(packs, applyWarning, error) &&
                audio.applyTexturePack(packs, applyWarning, error),
            "Deactivating a pack did not restore default graphics and clear audio");
    for (AudioCue cue : {AudioCue::Move, AudioCue::Capture, AudioCue::Castle,
                         AudioCue::Check, AudioCue::Promotion,
                         AudioCue::GameStart, AudioCue::GameEnd, AudioCue::Notify}) {
        require(!audio.play(cue),
                "A built-in audio cue played without an active texture pack");
    }
    audio.shutdown();
    ui.shutdown();
    require(std::filesystem::directory_iterator(textureDirectory) !=
                std::filesystem::directory_iterator(),
            "Texture-pack preferences were written inside the user pack folder");
    std::filesystem::remove_all(root, cleanupError);
}

void testMatchHistory() {
    chess::Position live = chess::initialPosition();
    std::vector<std::string> repetitions{chess::positionKey(live)};
    MatchHistory history(live);

    chess::Move move{};
    for (const chess::Move& candidate : chess::legalMoves(live)) {
        if (chess::squareName(candidate.from) == "e2" &&
            chess::squareName(candidate.to) == "e4") {
            move = candidate;
            break;
        }
    }
    require(move.from >= 0, "Unable to find the test e2-e4 move");
    chess::Undo undo;
    chess::makeMove(live, move, undo);
    repetitions.push_back(chess::positionKey(live));
    history.record(live, repetitions, "e2-e4", move.from, move.to);

    const std::string liveAfterMoveKey = chess::positionKey(live);
    require(history.size() == 2 && history.currentIndex() == 1,
            "The move was not recorded in the match timeline");
    require(history.current().position.sideToMove == chess::Color::Black &&
                history.current().position.enPassantSquare == live.enPassantSquare &&
                history.current().position.castlingRights == live.castlingRights &&
                history.current().repetitionHistory.size() == 2,
            "The snapshot omitted game state needed to restore the position");
    require(history.previous() && history.viewingOlderPosition(),
            "L navigation did not select the previous position");
    require(history.current().position.sideToMove == chess::Color::White &&
                history.current().position.castlingRights ==
                    chess::initialPosition().castlingRights &&
                history.current().repetitionHistory.size() == 1,
            "The initial position or its turn/state was not preserved");
    require(history.next() && !history.viewingOlderPosition(),
            "R navigation did not return to the live position");
    require(history.current().position.sideToMove == chess::Color::Black &&
                chess::positionKey(live) == liveAfterMoveKey,
            "Review navigation modified the live game");
    require(!history.next(), "History advanced past the live position");
}

void testMoveAnimationAndDifficultyMoves() {
    const PieceAnimation animation{{chess::PieceType::Pawn, chess::Color::White},
                                   12, 28, 100, 180};
    require(easedAnimationProgress(100, animation) == 0.0F,
            "A move animation did not begin at its source square");
    const float midpoint = easedAnimationProgress(190, animation);
    require(midpoint > 0.0F && midpoint < 1.0F,
            "A move animation did not interpolate between squares");
    require(easedAnimationProgress(280, animation) == 1.0F,
            "A move animation did not finish at its destination square");

    const chess::Position position = chess::initialPosition();
    const std::vector<chess::Move> legal = chess::legalMoves(position);
    for (BotDifficulty difficulty : {BotDifficulty::Easy,
                                     BotDifficulty::Medium,
                                     BotDifficulty::Hard}) {
        const auto move = chess::chooseMove(position, searchDepth(difficulty));
        require(move.has_value() &&
                    std::find(legal.begin(), legal.end(), *move) != legal.end(),
                "A bot difficulty did not produce a legal move");
    }
}

void testMovePresentation() {
    require(!shouldAnimateOnlineMove(false, false, 0, 1) &&
                !shouldAnimateOnlineMove(true, true, 1, 2) &&
                !shouldAnimateOnlineMove(true, false, 2, 2) &&
                shouldAnimateOnlineMove(true, false, 2, 3),
            "Online animations were not limited to new, synchronized game moves");

    const chess::Position initial = chess::initialPosition();
    std::vector<PieceAnimation> animations;
    startMoveAnimation(initial, chess::Move{12, 28}, 123, animations);
    require(animations.size() == 1 && animations[0].from == 12 &&
                animations[0].to == 28 && animations[0].startedAt == 123 &&
                moveAudioCue(initial, chess::Move{12, 28}) == AudioCue::Move,
            "A normal move did not use the shared animation and sound mapping");

    chess::Position capture = initial;
    capture.squares[28] = {chess::PieceType::Pawn, chess::Color::Black};
    require(moveAudioCue(capture, chess::Move{12, 28}) == AudioCue::Capture,
            "A regular capture did not use the capture sound");

    const chess::Position castle =
        chess::positionFromFen("4k3/8/8/8/8/8/8/4K2R w K - 0 1");
    const chess::Move castleMove{4, 6};
    startMoveAnimation(castle, castleMove, 456, animations);
    require(animations.size() == 2 && animations[0].from == 4 &&
                animations[0].to == 6 && animations[1].from == 7 &&
                animations[1].to == 5 &&
                moveAudioCue(castle, castleMove) == AudioCue::Castle,
            "Castling did not animate and sound both pieces");

    const chess::Position promotion =
        chess::positionFromFen("4k3/P7/8/8/8/8/8/4K3 w - - 0 1");
    const chess::Move promotionMove{48, 56, chess::PieceType::Queen};
    startMoveAnimation(promotion, promotionMove, 789, animations);
    require(animations.size() == 1 &&
                animations[0].piece.type == chess::PieceType::Queen &&
                moveAudioCue(promotion, promotionMove) == AudioCue::Promotion,
            "Promotion did not animate the promoted piece and use its sound");

    const chess::Position enPassant =
        chess::positionFromFen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1");
    const chess::Move enPassantMove{36, 43};
    require(moveAudioCue(enPassant, enPassantMove) == AudioCue::Capture,
            "En passant did not use the capture sound");
}

void testWavPlayback() {
    AudioPlayer audio;
    std::string error;
    require(audio.initialize("assets", error),
            "Unable to initialize SDL audio: " + error);
    for (AudioCue cue : {AudioCue::Move, AudioCue::Capture, AudioCue::Castle,
                         AudioCue::Check, AudioCue::Promotion,
                         AudioCue::GameStart, AudioCue::GameEnd, AudioCue::Notify}) {
        require(!audio.play(cue),
                "A default sound played before a texture pack was activated");
    }
    audio.shutdown();
}

}  // namespace

int main(int, char**) {
    try {
        testGraphicalAssetsAndScreens();
        testDesktopInput();
        testApplicationState();
        testTexturePackManager();
        testMatchHistory();
        testMoveAnimationAndDifficultyMoves();
        testMovePresentation();
        testWavPlayback();
    } catch (const std::exception& error) {
        std::cerr << "Graphical UI test failed: " << error.what() << '\n';
        SDL_Quit();
        return 1;
    }
    SDL_Quit();
    std::cout << "Graphical UI, input, and audio tests passed.\n";
    return 0;
}
