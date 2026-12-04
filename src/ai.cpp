#include "ai.hpp"

#include <algorithm>
#include <array>
#include <limits>

namespace chess {
namespace {

constexpr int MateScore = 30000;
constexpr int Infinity = 32000;
constexpr int QuiescenceDepth = 4;

int pieceValue(PieceType type) {
    switch (type) {
        case PieceType::Pawn: return 100;
        case PieceType::Knight: return 320;
        case PieceType::Bishop: return 330;
        case PieceType::Rook: return 500;
        case PieceType::Queen: return 900;
        case PieceType::King: return 20000;
        case PieceType::Empty: return 0;
    }
    return 0;
}

int evaluate(const Position& position) {
    int score = 0;
    for (int square = 0; square < 64; ++square) {
        const Piece piece = position.squares[square];
        if (piece.type == PieceType::Empty) continue;
        const int rank = square / 8;
        const int file = square % 8;
        const int advancement = piece.color == Color::White ? rank : 7 - rank;
        const int centerDistance = std::abs(3 - file) + std::abs(3 - rank);
        int value = pieceValue(piece.type);
        if (piece.type == PieceType::Pawn) value += advancement * 8;
        if (piece.type == PieceType::Knight || piece.type == PieceType::Bishop) {
            value += (6 - centerDistance) * 4;
        }
        score += piece.color == Color::White ? value : -value;
    }
    return position.sideToMove == Color::White ? score : -score;
}

int moveOrderScore(const Position& position, const Move& move) {
    const Piece attacker = position.squares[move.from];
    Piece victim = position.squares[move.to];
    if (victim.type == PieceType::Empty && attacker.type == PieceType::Pawn &&
        move.to == position.enPassantSquare && move.from % 8 != move.to % 8) {
        victim.type = PieceType::Pawn;
    }
    int score = 0;
    if (victim.type != PieceType::Empty) {
        score += 10000 + pieceValue(victim.type) * 10 - pieceValue(attacker.type);
    }
    if (move.promotion != PieceType::Empty) {
        score += 8000 + pieceValue(move.promotion);
    }
    return score;
}

void orderMoves(const Position& position, std::vector<Move>& moves) {
    std::stable_sort(moves.begin(), moves.end(), [&position](const Move& left, const Move& right) {
        return moveOrderScore(position, left) > moveOrderScore(position, right);
    });
}

int quiescence(Position& position, int alpha, int beta, int ply, int remaining) {
    const bool inCheck = isInCheck(position, position.sideToMove);
    if (remaining <= 0) return evaluate(position);

    int best = -Infinity;
    if (!inCheck) {
        best = evaluate(position);
        if (best >= beta) return best;
        alpha = std::max(alpha, best);
    }

    std::vector<Move> moves = legalMoves(position);
    if (moves.empty()) return inCheck ? -MateScore + ply : 0;
    if (!inCheck) {
        moves.erase(std::remove_if(moves.begin(), moves.end(), [&position](const Move& move) {
            return position.squares[move.to].type == PieceType::Empty &&
                   move.promotion == PieceType::Empty;
        }), moves.end());
    }
    orderMoves(position, moves);

    for (const Move& move : moves) {
        Undo undo;
        makeMove(position, move, undo);
        const int score = -quiescence(position, -beta, -alpha, ply + 1, remaining - 1);
        unmakeMove(position, move, undo);
        best = std::max(best, score);
        alpha = std::max(alpha, score);
        if (alpha >= beta) break;
    }
    return best;
}

int search(Position& position, int depth, int alpha, int beta, int ply) {
    if (position.halfmoveClock >= 100 || isInsufficientMaterial(position)) return 0;
    std::vector<Move> moves = legalMoves(position);
    if (moves.empty()) {
        return isInCheck(position, position.sideToMove) ? -MateScore + ply : 0;
    }
    if (depth <= 0) {
        return quiescence(position, alpha, beta, ply, QuiescenceDepth);
    }

    orderMoves(position, moves);
    int best = -Infinity;
    for (const Move& move : moves) {
        Undo undo;
        makeMove(position, move, undo);
        const int score = -search(position, depth - 1, -beta, -alpha, ply + 1);
        unmakeMove(position, move, undo);
        best = std::max(best, score);
        alpha = std::max(alpha, score);
        if (alpha >= beta) break;
    }
    return best;
}

}  // namespace

std::optional<Move> chooseMove(const Position& position, int searchDepth) {
    std::vector<Move> moves = legalMoves(position);
    if (moves.empty()) return std::nullopt;
    orderMoves(position, moves);

    Position working = position;
    Move bestMove = moves.front();
    int bestScore = -Infinity;
    int alpha = -Infinity;
    for (const Move& move : moves) {
        Undo undo;
        makeMove(working, move, undo);
        const int score = -search(working, std::max(0, searchDepth - 1),
                                  -Infinity, -alpha, 1);
        unmakeMove(working, move, undo);
        if (score > bestScore) {
            bestScore = score;
            bestMove = move;
        }
        alpha = std::max(alpha, score);
    }
    return bestMove;
}

}  // namespace chess
