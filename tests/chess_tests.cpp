#include "ai.hpp"
#include "chess.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void requirePerft(const std::string& fen, int depth, std::uint64_t expected,
                  const std::string& name) {
    chess::Position position = chess::positionFromFen(fen);
    const std::uint64_t actual = chess::perft(position, depth);
    if (actual != expected) {
        std::string moves;
        for (const chess::Move& move : chess::legalMoves(position)) {
            if (!moves.empty()) moves += ' ';
            moves += chess::squareName(move.from) + chess::squareName(move.to);
            if (move.promotion != chess::PieceType::Empty) {
                moves += chess::pieceSymbol({move.promotion, chess::Color::White});
            }
        }
        throw std::runtime_error(
            name + " perft(" + std::to_string(depth) + "): expected " +
            std::to_string(expected) + ", got " + std::to_string(actual) +
            "; root moves: " + moves);
    }
}

bool hasMove(const std::vector<chess::Move>& moves, int from, int to,
             chess::PieceType promotion = chess::PieceType::Empty) {
    return std::find(moves.begin(), moves.end(), chess::Move{from, to, promotion}) != moves.end();
}

void testPerft() {
    const std::string start = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
    requirePerft(start, 1, 20, "Starting position");
    requirePerft(start, 2, 400, "Starting position");
    requirePerft(start, 3, 8902, "Starting position");
    requirePerft(start, 4, 197281, "Starting position");

    const std::string kiwipete =
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";
    requirePerft(kiwipete, 1, 48, "Kiwipete");
    requirePerft(kiwipete, 2, 2039, "Kiwipete");
    requirePerft(kiwipete, 3, 97862, "Kiwipete");

    const std::string endgame =
        "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1";
    requirePerft(endgame, 3, 2812, "En passant endgame");

    const std::string promotion =
        "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1";
    requirePerft(promotion, 3, 9467, "Promotion and castling position");
}

void testSpecialMoves() {
    chess::Position castle = chess::positionFromFen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
    const std::vector<chess::Move> castleMoves = chess::legalMoves(castle);
    require(hasMove(castleMoves, 4, 6), "White kingside castling is missing");
    require(hasMove(castleMoves, 4, 2), "White queenside castling is missing");

    chess::Position attackedCastle =
        chess::positionFromFen("4kr2/8/8/8/8/8/8/4K2R w K - 0 1");
    require(!hasMove(chess::legalMoves(attackedCastle), 4, 6),
            "Castling through an attacked square must be illegal");

    chess::Position enPassant =
        chess::positionFromFen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1");
    const std::vector<chess::Move> enPassantMoves = chess::legalMoves(enPassant);
    require(hasMove(enPassantMoves, 36, 43), "En passant capture is missing");
    chess::Undo undo;
    chess::makeMove(enPassant, {36, 43}, undo);
    require(enPassant.squares[35].type == chess::PieceType::Empty,
            "En passant must remove the captured pawn");
    chess::unmakeMove(enPassant, {36, 43}, undo);
    require(enPassant.squares[35].type == chess::PieceType::Pawn &&
                enPassant.squares[36].type == chess::PieceType::Pawn,
            "Undo must restore an en passant capture");

    chess::Position pinnedEnPassant =
        chess::positionFromFen("k3r3/8/8/3pP3/8/8/8/4K3 w - d6 0 1");
    require(!hasMove(chess::legalMoves(pinnedEnPassant), 36, 43),
            "En passant must not expose the king to check");

    chess::Position promotion =
        chess::positionFromFen("4k3/P7/8/8/8/8/8/4K3 w - - 0 1");
    const std::vector<chess::Move> promotionMoves = chess::legalMoves(promotion);
    require(hasMove(promotionMoves, 48, 56, chess::PieceType::Queen), "Queen promotion missing");
    require(hasMove(promotionMoves, 48, 56, chess::PieceType::Rook), "Rook promotion missing");
    require(hasMove(promotionMoves, 48, 56, chess::PieceType::Bishop), "Bishop promotion missing");
    require(hasMove(promotionMoves, 48, 56, chess::PieceType::Knight), "Knight promotion missing");
}

void testStatusAndRepetition() {
    chess::Position mate = chess::positionFromFen("7k/6Q1/6K1/8/8/8/8/8 b - - 0 1");
    require(chess::gameStatus(mate, {}).result == chess::Result::WhiteWins,
            "Checkmate must be reported as a white win");

    chess::Position stalemate = chess::positionFromFen("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1");
    require(chess::gameStatus(stalemate, {}).message == "Draw - stalemate",
            "Stalemate must be reported as a draw");

    chess::Position bareKings = chess::positionFromFen("4k3/8/8/8/8/8/8/4K3 w - - 0 1");
    require(chess::gameStatus(bareKings, {}).result == chess::Result::Draw,
            "Bare kings must be drawn for insufficient material");

    chess::Position fiftyMove =
        chess::positionFromFen("r3k3/8/8/8/8/8/8/4K3 w - - 100 1");
    require(chess::gameStatus(fiftyMove, {}).message == "Draw - 50-move rule",
            "The 50-move draw must be reported");

    chess::Position repeated = chess::initialPosition();
    const std::string key = chess::positionKey(repeated);
    require(chess::gameStatus(repeated, {key, key, key}).result == chess::Result::Draw,
            "Threefold repetition must be reported as a draw");
}

void testBot() {
    chess::Position position =
        chess::positionFromFen("k7/4r3/8/8/4Q3/8/8/4K3 w - - 0 1");
    const std::vector<chess::Move> legal = chess::legalMoves(position);
    const std::optional<chess::Move> chosen = chess::chooseMove(position, 3);
    require(chosen.has_value(), "Bot must choose a move when legal moves exist");
    require(std::find(legal.begin(), legal.end(), *chosen) != legal.end(),
            "Bot must always choose a legal move");
    require(chosen->from == 28 && chosen->to == 52,
            "Bot should take the available rook for material");

    chess::Position finished = chess::positionFromFen("7k/6Q1/6K1/8/8/8/8/8 b - - 0 1");
    require(!chess::chooseMove(finished).has_value(),
            "Bot must not return a move when the game is over");
}

}  // namespace

int main() {
    try {
        testPerft();
        testSpecialMoves();
        testStatusAndRepetition();
        testBot();
    } catch (const std::exception& error) {
        std::cerr << "Chess test failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "All offline chess tests passed.\n";
    return 0;
}
