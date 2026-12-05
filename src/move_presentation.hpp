#pragma once

#include "audio.hpp"
#include "piece_animation.hpp"

#include <cstdlib>
#include <cstddef>
#include <cstdint>
#include <vector>

inline void startMoveAnimation(const chess::Position& before,
                               const chess::Move& move,
                               std::uint32_t startedAt,
                               std::vector<PieceAnimation>& animations) {
    const chess::Piece movingPiece = before.squares[move.from];
    chess::Piece animatedPiece = movingPiece;
    if (move.promotion != chess::PieceType::Empty) {
        animatedPiece.type = move.promotion;
    }

    animations.clear();
    animations.push_back({animatedPiece, move.from, move.to, startedAt, 180});
    const bool castle = movingPiece.type == chess::PieceType::King &&
                        std::abs(move.to - move.from) == 2;
    if (castle) {
        const int rookFrom = move.to > move.from ? move.from + 3 : move.from - 4;
        const int rookTo = move.to > move.from ? move.from + 1 : move.from - 1;
        animations.push_back(
            {before.squares[rookFrom], rookFrom, rookTo, startedAt, 180});
    }
}

inline AudioCue moveAudioCue(const chess::Position& before,
                             const chess::Move& move) {
    if (move.promotion != chess::PieceType::Empty) return AudioCue::Promotion;
    if (before.squares[move.from].type == chess::PieceType::King &&
        std::abs(move.to - move.from) == 2) {
        return AudioCue::Castle;
    }
    if (before.squares[move.to].type != chess::PieceType::Empty ||
        (before.squares[move.from].type == chess::PieceType::Pawn &&
         move.to == before.enPassantSquare &&
         move.from % 8 != move.to % 8)) {
        return AudioCue::Capture;
    }
    return AudioCue::Move;
}

inline bool shouldAnimateOnlineMove(bool stateInitialized, bool fullGame,
                                    std::size_t previousMoveCount,
                                    std::size_t currentMoveCount) {
    return stateInitialized && !fullGame &&
           currentMoveCount > previousMoveCount;
}
