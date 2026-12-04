#pragma once

#include "chess.hpp"

#include <algorithm>
#include <cstdint>

struct PieceAnimation {
    chess::Piece piece;
    int from = -1;
    int to = -1;
    std::uint32_t startedAt = 0;
    std::uint32_t durationMs = 180;
};

inline float easedAnimationProgress(std::uint32_t now,
                                    const PieceAnimation& animation) {
    if (animation.durationMs == 0) return 1.0F;
    const std::uint32_t elapsed = now - animation.startedAt;
    const float progress = std::min(
        1.0F, static_cast<float>(elapsed) / animation.durationMs);
    return progress * progress * (3.0F - 2.0F * progress);
}
