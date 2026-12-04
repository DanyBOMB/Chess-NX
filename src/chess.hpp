#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace chess {

enum class Color : std::uint8_t { White, Black };
enum class PieceType : std::uint8_t { Empty, Pawn, Knight, Bishop, Rook, Queen, King };

struct Piece {
    PieceType type = PieceType::Empty;
    Color color = Color::White;
};

struct Move {
    int from = -1;
    int to = -1;
    PieceType promotion = PieceType::Empty;

    bool operator==(const Move& other) const;
};

struct Position {
    std::array<Piece, 64> squares{};
    Color sideToMove = Color::White;
    std::uint8_t castlingRights = 0;
    int enPassantSquare = -1;
    int halfmoveClock = 0;
    int fullmoveNumber = 1;
};

struct Undo {
    Piece captured;
    int capturedSquare = -1;
    std::uint8_t castlingRights = 0;
    int enPassantSquare = -1;
    int halfmoveClock = 0;
    int fullmoveNumber = 1;
    Color sideToMove = Color::White;
};

enum class Result { Ongoing, WhiteWins, BlackWins, Draw };

struct GameStatus {
    Result result = Result::Ongoing;
    bool inCheck = false;
    std::string message;
};

Position initialPosition();
Position positionFromFen(const std::string& fen);
std::vector<Move> legalMoves(const Position& position);
std::vector<Move> legalMovesFrom(const Position& position, int square);
bool isSquareAttacked(const Position& position, int square, Color byColor);
bool isInCheck(const Position& position, Color color);
void makeMove(Position& position, const Move& move, Undo& undo);
void unmakeMove(Position& position, const Move& move, const Undo& undo);
std::uint64_t perft(Position& position, int depth);
std::string positionKey(const Position& position);
bool isInsufficientMaterial(const Position& position);
GameStatus gameStatus(const Position& position, const std::vector<std::string>& history);
std::string squareName(int square);
char pieceSymbol(Piece piece);

}  // namespace chess
