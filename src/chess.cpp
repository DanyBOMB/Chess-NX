#include "chess.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <stdexcept>

namespace chess {
namespace {

constexpr std::uint8_t WhiteKingSide = 1;
constexpr std::uint8_t WhiteQueenSide = 2;
constexpr std::uint8_t BlackKingSide = 4;
constexpr std::uint8_t BlackQueenSide = 8;

bool onBoard(int file, int rank) {
    return file >= 0 && file < 8 && rank >= 0 && rank < 8;
}

int makeSquare(int file, int rank) {
    return rank * 8 + file;
}

Color opposite(Color color) {
    return color == Color::White ? Color::Black : Color::White;
}

PieceType typeFromSymbol(char symbol) {
    switch (static_cast<char>(std::tolower(static_cast<unsigned char>(symbol)))) {
        case 'p': return PieceType::Pawn;
        case 'n': return PieceType::Knight;
        case 'b': return PieceType::Bishop;
        case 'r': return PieceType::Rook;
        case 'q': return PieceType::Queen;
        case 'k': return PieceType::King;
        default: throw std::invalid_argument("Invalid piece in FEN");
    }
}

void addPawnMove(std::vector<Move>& moves, int from, int to, int promotionRank) {
    if (to / 8 == promotionRank) {
        moves.push_back({from, to, PieceType::Queen});
        moves.push_back({from, to, PieceType::Rook});
        moves.push_back({from, to, PieceType::Bishop});
        moves.push_back({from, to, PieceType::Knight});
    } else {
        moves.push_back({from, to, PieceType::Empty});
    }
}

std::vector<Move> pseudoLegalMoves(const Position& position) {
    std::vector<Move> moves;
    const Color side = position.sideToMove;
    const Color enemy = opposite(side);
    const int pawnDirection = side == Color::White ? 1 : -1;
    const int homeRank = side == Color::White ? 0 : 7;
    const int pawnStartRank = side == Color::White ? 1 : 6;
    const int promotionRank = side == Color::White ? 7 : 0;
    const int kingSquare = side == Color::White ? 4 : 60;

    for (int from = 0; from < 64; ++from) {
        const Piece piece = position.squares[from];
        if (piece.type == PieceType::Empty || piece.color != side) continue;

        const int file = from % 8;
        const int rank = from / 8;
        if (piece.type == PieceType::Pawn) {
            const int nextRank = rank + pawnDirection;
            if (onBoard(file, nextRank) && position.squares[makeSquare(file, nextRank)].type == PieceType::Empty) {
                addPawnMove(moves, from, makeSquare(file, nextRank), promotionRank);
                const int doubleRank = rank + 2 * pawnDirection;
                if (rank == pawnStartRank &&
                    position.squares[makeSquare(file, doubleRank)].type == PieceType::Empty) {
                    moves.push_back({from, makeSquare(file, doubleRank), PieceType::Empty});
                }
            }

            for (int fileDelta : {-1, 1}) {
                const int targetFile = file + fileDelta;
                const int targetRank = rank + pawnDirection;
                if (!onBoard(targetFile, targetRank)) continue;
                const int to = makeSquare(targetFile, targetRank);
                const Piece target = position.squares[to];
                if ((target.type != PieceType::Empty && target.color == enemy &&
                     target.type != PieceType::King) ||
                    to == position.enPassantSquare) {
                    addPawnMove(moves, from, to, promotionRank);
                }
            }
            continue;
        }

        if (piece.type == PieceType::Knight || piece.type == PieceType::King) {
            const int knightOffsets[8][2] = {
                {1, 2}, {2, 1}, {2, -1}, {1, -2},
                {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}};
            const int kingOffsets[8][2] = {
                {1, 1}, {1, 0}, {1, -1}, {0, 1},
                {0, -1}, {-1, 1}, {-1, 0}, {-1, -1}};
            const int (*offsets)[2] =
                piece.type == PieceType::Knight ? knightOffsets : kingOffsets;
            for (int i = 0; i < 8; ++i) {
                const int df = offsets[i][0];
                const int dr = offsets[i][1];
                const int targetFile = file + df;
                const int targetRank = rank + dr;
                if (!onBoard(targetFile, targetRank)) continue;
                const Piece target = position.squares[makeSquare(targetFile, targetRank)];
                if (target.type == PieceType::Empty ||
                    (target.color == enemy && target.type != PieceType::King)) {
                    moves.push_back({from, makeSquare(targetFile, targetRank), PieceType::Empty});
                }
            }
            if (piece.type == PieceType::King && rank == homeRank && from == kingSquare &&
                !isSquareAttacked(position, from, enemy)) {
                const std::uint8_t kingSide = side == Color::White ? WhiteKingSide : BlackKingSide;
                const std::uint8_t queenSide = side == Color::White ? WhiteQueenSide : BlackQueenSide;
                const int rookKingSide = kingSquare + 3;
                const int rookQueenSide = kingSquare - 4;
                if ((position.castlingRights & kingSide) &&
                    position.squares[rookKingSide].type == PieceType::Rook &&
                    position.squares[rookKingSide].color == side &&
                    position.squares[kingSquare + 1].type == PieceType::Empty &&
                    position.squares[kingSquare + 2].type == PieceType::Empty &&
                    !isSquareAttacked(position, kingSquare + 1, enemy)) {
                    moves.push_back({from, kingSquare + 2, PieceType::Empty});
                }
                if ((position.castlingRights & queenSide) &&
                    position.squares[rookQueenSide].type == PieceType::Rook &&
                    position.squares[rookQueenSide].color == side &&
                    position.squares[kingSquare - 1].type == PieceType::Empty &&
                    position.squares[kingSquare - 2].type == PieceType::Empty &&
                    position.squares[kingSquare - 3].type == PieceType::Empty &&
                    !isSquareAttacked(position, kingSquare - 1, enemy)) {
                    moves.push_back({from, kingSquare - 2, PieceType::Empty});
                }
            }
            continue;
        }

        const bool diagonal = piece.type == PieceType::Bishop || piece.type == PieceType::Queen;
        const bool straight = piece.type == PieceType::Rook || piece.type == PieceType::Queen;
        for (int df = -1; df <= 1; ++df) {
            for (int dr = -1; dr <= 1; ++dr) {
                if ((df == 0 && dr == 0) || (df != 0 && dr != 0 && !diagonal) ||
                    ((df == 0 || dr == 0) && !straight)) {
                    continue;
                }
                for (int distance = 1; distance < 8; ++distance) {
                    const int targetFile = file + df * distance;
                    const int targetRank = rank + dr * distance;
                    if (!onBoard(targetFile, targetRank)) break;
                    const int to = makeSquare(targetFile, targetRank);
                    const Piece target = position.squares[to];
                    if (target.type == PieceType::Empty) {
                        moves.push_back({from, to, PieceType::Empty});
                    } else {
                        if (target.color == enemy && target.type != PieceType::King) {
                            moves.push_back({from, to, PieceType::Empty});
                        }
                        break;
                    }
                }
            }
        }
    }
    return moves;
}

}  // namespace

bool Move::operator==(const Move& other) const {
    return from == other.from && to == other.to && promotion == other.promotion;
}

Position initialPosition() {
    return positionFromFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
}

Position positionFromFen(const std::string& fen) {
    Position position;
    std::istringstream input(fen);
    std::string board;
    std::string side;
    std::string castling;
    std::string enPassant;
    if (!(input >> board >> side >> castling >> enPassant >>
          position.halfmoveClock >> position.fullmoveNumber)) {
        throw std::invalid_argument("FEN must include all six fields");
    }

    int rank = 7;
    int file = 0;
    for (char symbol : board) {
        if (symbol == '/') {
            if (file != 8 || rank == 0) throw std::invalid_argument("Invalid FEN board");
            --rank;
            file = 0;
        } else if (symbol >= '1' && symbol <= '8') {
            file += symbol - '0';
        } else {
            if (file >= 8 || rank < 0) throw std::invalid_argument("Invalid FEN board");
            position.squares[makeSquare(file++, rank)] = {
                typeFromSymbol(symbol),
                std::isupper(static_cast<unsigned char>(symbol)) ? Color::White : Color::Black};
        }
        if (file > 8) throw std::invalid_argument("Invalid FEN board");
    }
    if (rank != 0 || file != 8) throw std::invalid_argument("Invalid FEN board");

    if (side == "w") position.sideToMove = Color::White;
    else if (side == "b") position.sideToMove = Color::Black;
    else throw std::invalid_argument("Invalid FEN side to move");

    if (castling != "-") {
        for (char right : castling) {
            switch (right) {
                case 'K': position.castlingRights |= WhiteKingSide; break;
                case 'Q': position.castlingRights |= WhiteQueenSide; break;
                case 'k': position.castlingRights |= BlackKingSide; break;
                case 'q': position.castlingRights |= BlackQueenSide; break;
                default: throw std::invalid_argument("Invalid FEN castling rights");
            }
        }
    }
    if (enPassant != "-") {
        if (enPassant.size() != 2 || enPassant[0] < 'a' || enPassant[0] > 'h' ||
            enPassant[1] < '1' || enPassant[1] > '8') {
            throw std::invalid_argument("Invalid FEN en passant square");
        }
        position.enPassantSquare =
            makeSquare(enPassant[0] - 'a', enPassant[1] - '1');
    }
    if (position.halfmoveClock < 0 || position.fullmoveNumber < 1) {
        throw std::invalid_argument("Invalid FEN move counters");
    }

    int whiteKings = 0;
    int blackKings = 0;
    for (const Piece& piece : position.squares) {
        if (piece.type == PieceType::King) {
            if (piece.color == Color::White) ++whiteKings;
            else ++blackKings;
        }
    }
    if (whiteKings != 1 || blackKings != 1) throw std::invalid_argument("FEN must contain both kings");
    return position;
}

bool isSquareAttacked(const Position& position, int square, Color byColor) {
    if (square < 0 || square >= 64) return false;
    const int file = square % 8;
    const int rank = square / 8;

    const int pawnSourceRank = rank + (byColor == Color::White ? -1 : 1);
    for (int df : {-1, 1}) {
        const int sourceFile = file + df;
        if (onBoard(sourceFile, pawnSourceRank)) {
            const Piece piece = position.squares[makeSquare(sourceFile, pawnSourceRank)];
            if (piece.type == PieceType::Pawn && piece.color == byColor) return true;
        }
    }

    const int knightOffsets[8][2] = {
        {1, 2}, {2, 1}, {2, -1}, {1, -2},
        {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}};
    for (const auto& offset : knightOffsets) {
        const int sourceFile = file + offset[0];
        const int sourceRank = rank + offset[1];
        if (onBoard(sourceFile, sourceRank)) {
            const Piece piece = position.squares[makeSquare(sourceFile, sourceRank)];
            if (piece.type == PieceType::Knight && piece.color == byColor) return true;
        }
    }

    for (int df = -1; df <= 1; ++df) {
        for (int dr = -1; dr <= 1; ++dr) {
            if (df == 0 && dr == 0) continue;
            const int sourceFile = file + df;
            const int sourceRank = rank + dr;
            if (onBoard(sourceFile, sourceRank)) {
                const Piece piece = position.squares[makeSquare(sourceFile, sourceRank)];
                if (piece.type == PieceType::King && piece.color == byColor) return true;
            }

            for (int distance = 1; distance < 8; ++distance) {
                const int rayFile = file + df * distance;
                const int rayRank = rank + dr * distance;
                if (!onBoard(rayFile, rayRank)) break;
                const Piece piece = position.squares[makeSquare(rayFile, rayRank)];
                if (piece.type == PieceType::Empty) continue;
                const bool diagonal = df != 0 && dr != 0;
                if (piece.color == byColor &&
                    (piece.type == PieceType::Queen ||
                     (diagonal && piece.type == PieceType::Bishop) ||
                     (!diagonal && piece.type == PieceType::Rook))) {
                    return true;
                }
                break;
            }
        }
    }
    return false;
}

bool isInCheck(const Position& position, Color color) {
    for (int square = 0; square < 64; ++square) {
        const Piece piece = position.squares[square];
        if (piece.type == PieceType::King && piece.color == color) {
            return isSquareAttacked(position, square, opposite(color));
        }
    }
    return false;
}

std::vector<Move> legalMoves(const Position& position) {
    std::vector<Move> legal;
    for (const Move& move : pseudoLegalMoves(position)) {
        Position next = position;
        Undo undo;
        makeMove(next, move, undo);
        if (!isInCheck(next, opposite(next.sideToMove))) legal.push_back(move);
    }
    return legal;
}

std::vector<Move> legalMovesFrom(const Position& position, int square) {
    std::vector<Move> moves;
    for (const Move& move : legalMoves(position)) {
        if (move.from == square) moves.push_back(move);
    }
    return moves;
}

void makeMove(Position& position, const Move& move, Undo& undo) {
    const Piece moving = position.squares[move.from];
    undo.capturedSquare = move.to;
    if (moving.type == PieceType::Pawn && move.to == position.enPassantSquare &&
        position.squares[move.to].type == PieceType::Empty &&
        move.from % 8 != move.to % 8) {
        undo.capturedSquare = move.to + (moving.color == Color::White ? -8 : 8);
    }
    undo.captured = position.squares[undo.capturedSquare];
    undo.castlingRights = position.castlingRights;
    undo.enPassantSquare = position.enPassantSquare;
    undo.halfmoveClock = position.halfmoveClock;
    undo.fullmoveNumber = position.fullmoveNumber;
    undo.sideToMove = position.sideToMove;

    position.squares[move.from] = {};
    position.squares[undo.capturedSquare] = {};
    position.squares[move.to] = {
        move.promotion == PieceType::Empty ? moving.type : move.promotion,
        moving.color};

    if (moving.type == PieceType::King && std::abs(move.to - move.from) == 2) {
        const int rookFrom = move.to > move.from ? move.from + 3 : move.from - 4;
        const int rookTo = move.to > move.from ? move.from + 1 : move.from - 1;
        position.squares[rookTo] = position.squares[rookFrom];
        position.squares[rookFrom] = {};
    }

    if (moving.type == PieceType::King) {
        if (moving.color == Color::White) {
            position.castlingRights &= static_cast<std::uint8_t>(~(WhiteKingSide | WhiteQueenSide));
        } else {
            position.castlingRights &= static_cast<std::uint8_t>(~(BlackKingSide | BlackQueenSide));
        }
    }
    const auto clearRookRight = [&position](int square) {
        switch (square) {
            case 0: position.castlingRights &= static_cast<std::uint8_t>(~WhiteQueenSide); break;
            case 7: position.castlingRights &= static_cast<std::uint8_t>(~WhiteKingSide); break;
            case 56: position.castlingRights &= static_cast<std::uint8_t>(~BlackQueenSide); break;
            case 63: position.castlingRights &= static_cast<std::uint8_t>(~BlackKingSide); break;
            default: break;
        }
    };
    if (moving.type == PieceType::Rook) clearRookRight(move.from);
    if (undo.captured.type == PieceType::Rook) clearRookRight(undo.capturedSquare);

    position.enPassantSquare = -1;
    if (moving.type == PieceType::Pawn && std::abs(move.to - move.from) == 16) {
        position.enPassantSquare = (move.from + move.to) / 2;
    }
    position.halfmoveClock =
        moving.type == PieceType::Pawn || undo.captured.type != PieceType::Empty
            ? 0
            : position.halfmoveClock + 1;
    if (position.sideToMove == Color::Black) ++position.fullmoveNumber;
    position.sideToMove = opposite(position.sideToMove);
}

void unmakeMove(Position& position, const Move& move, const Undo& undo) {
    const Piece moved = position.squares[move.to];
    position.squares[move.from] = {
        move.promotion == PieceType::Empty ? moved.type : PieceType::Pawn,
        undo.sideToMove};
    position.squares[move.to] = {};
    position.squares[undo.capturedSquare] = undo.captured;
    if (moved.type == PieceType::King && std::abs(move.to - move.from) == 2) {
        const int rookFrom = move.to > move.from ? move.from + 3 : move.from - 4;
        const int rookTo = move.to > move.from ? move.from + 1 : move.from - 1;
        position.squares[rookFrom] = position.squares[rookTo];
        position.squares[rookTo] = {};
    }
    position.castlingRights = undo.castlingRights;
    position.enPassantSquare = undo.enPassantSquare;
    position.halfmoveClock = undo.halfmoveClock;
    position.fullmoveNumber = undo.fullmoveNumber;
    position.sideToMove = undo.sideToMove;
}

std::uint64_t perft(Position& position, int depth) {
    if (depth <= 0) return 1;
    std::uint64_t nodes = 0;
    for (const Move& move : legalMoves(position)) {
        Undo undo;
        makeMove(position, move, undo);
        nodes += perft(position, depth - 1);
        unmakeMove(position, move, undo);
    }
    return nodes;
}

std::string positionKey(const Position& position) {
    std::string key;
    key.reserve(70);
    for (const Piece& piece : position.squares) {
        key.push_back(pieceSymbol(piece));
    }
    key.push_back(position.sideToMove == Color::White ? 'w' : 'b');
    key.push_back(static_cast<char>('0' + position.castlingRights));

    int legalEnPassant = -1;
    if (position.enPassantSquare >= 0) {
        const int targetFile = position.enPassantSquare % 8;
        const int targetRank = position.enPassantSquare / 8;
        const int sourceRank = targetRank + (position.sideToMove == Color::White ? -1 : 1);
        for (int df : {-1, 1}) {
            const int sourceFile = targetFile + df;
            if (!onBoard(sourceFile, sourceRank)) continue;
            const int from = makeSquare(sourceFile, sourceRank);
            const Piece piece = position.squares[from];
            if (piece.type != PieceType::Pawn || piece.color != position.sideToMove) continue;
            const Move move{from, position.enPassantSquare, PieceType::Empty};
            Position next = position;
            Undo undo;
            makeMove(next, move, undo);
            if (!isInCheck(next, position.sideToMove)) {
                legalEnPassant = position.enPassantSquare;
                break;
            }
        }
    }
    key += legalEnPassant < 0 ? "-" : squareName(legalEnPassant);
    return key;
}

bool isInsufficientMaterial(const Position& position) {
    int knights = 0;
    int bishops = 0;
    int bishopsSquareColor = -1;
    bool bishopsOnSameColor = true;
    for (int square = 0; square < 64; ++square) {
        const Piece piece = position.squares[square];
        if (piece.type == PieceType::Empty || piece.type == PieceType::King) continue;
        if (piece.type == PieceType::Knight) {
            ++knights;
        } else if (piece.type == PieceType::Bishop) {
            ++bishops;
            const int squareColor = (square % 8 + square / 8) % 2;
            if (bishopsSquareColor == -1) bishopsSquareColor = squareColor;
            else if (bishopsSquareColor != squareColor) bishopsOnSameColor = false;
        } else {
            return false;
        }
    }
    const int minorPieces = knights + bishops;
    if (minorPieces <= 1) return true;
    if (bishops == minorPieces && bishopsOnSameColor) return true;
    if (bishops == 0 && knights == 2 && minorPieces == 2) {
        int whiteKnights = 0;
        int blackKnights = 0;
        for (const Piece& piece : position.squares) {
            if (piece.type == PieceType::Knight) {
                if (piece.color == Color::White) ++whiteKnights;
                else ++blackKnights;
            }
        }
        return whiteKnights == 2 || blackKnights == 2;
    }
    return false;
}

GameStatus gameStatus(const Position& position, const std::vector<std::string>& history) {
    GameStatus status;
    status.inCheck = isInCheck(position, position.sideToMove);
    status.message = position.sideToMove == Color::White ? "White to move" : "Black (Bot) to move";
    const std::vector<Move> moves = legalMoves(position);
    if (moves.empty()) {
        if (status.inCheck) {
            status.result = position.sideToMove == Color::White ? Result::BlackWins : Result::WhiteWins;
            status.message = position.sideToMove == Color::White
                ? "Checkmate - Black wins"
                : "Checkmate - White wins";
        } else {
            status.result = Result::Draw;
            status.message = "Draw - stalemate";
        }
        return status;
    }
    if (isInsufficientMaterial(position)) {
        status.result = Result::Draw;
        status.message = "Draw - insufficient material";
        return status;
    }
    if (position.halfmoveClock >= 100) {
        status.result = Result::Draw;
        status.message = "Draw - 50-move rule";
        return status;
    }
    const std::string current = positionKey(position);
    if (std::count(history.begin(), history.end(), current) >= 3) {
        status.result = Result::Draw;
        status.message = "Draw - threefold repetition";
    }
    return status;
}

std::string squareName(int square) {
    if (square < 0 || square >= 64) throw std::invalid_argument("Invalid square");
    std::string name;
    name.push_back(static_cast<char>('a' + square % 8));
    name.push_back(static_cast<char>('1' + square / 8));
    return name;
}

char pieceSymbol(Piece piece) {
    if (piece.type == PieceType::Empty) return '.';
    char symbol = '?';
    switch (piece.type) {
        case PieceType::Pawn: symbol = 'p'; break;
        case PieceType::Knight: symbol = 'n'; break;
        case PieceType::Bishop: symbol = 'b'; break;
        case PieceType::Rook: symbol = 'r'; break;
        case PieceType::Queen: symbol = 'q'; break;
        case PieceType::King: symbol = 'k'; break;
        case PieceType::Empty: break;
    }
    return piece.color == Color::White ? static_cast<char>(std::toupper(symbol)) : symbol;
}

}  // namespace chess
