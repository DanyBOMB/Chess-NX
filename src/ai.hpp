#pragma once

#include "chess.hpp"

#include <optional>

namespace chess {

std::optional<Move> chooseMove(const Position& position, int searchDepth = 3);

}  // namespace chess
