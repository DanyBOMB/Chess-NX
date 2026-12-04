#pragma once

#include "chess.hpp"

#include <cstddef>
#include <string>
#include <vector>

struct MatchSnapshot {
    chess::Position position;
    std::vector<std::string> repetitionHistory;
    std::string lastMove;
    int lastMoveFrom = -1;
    int lastMoveTo = -1;
};

class MatchHistory {
public:
    explicit MatchHistory(const chess::Position& initialPosition) {
        snapshots_.push_back(
            {initialPosition, {chess::positionKey(initialPosition)}, {}, -1, -1});
    }

    void record(const chess::Position& position,
                const std::vector<std::string>& repetitionHistory,
                const std::string& lastMove, int lastMoveFrom, int lastMoveTo) {
        snapshots_.push_back(
            {position, repetitionHistory, lastMove, lastMoveFrom, lastMoveTo});
        current_ = snapshots_.size() - 1;
    }

    bool previous() {
        if (current_ == 0) return false;
        --current_;
        return true;
    }

    bool next() {
        if (current_ + 1 >= snapshots_.size()) return false;
        ++current_;
        return true;
    }

    bool viewingOlderPosition() const {
        return current_ + 1 < snapshots_.size();
    }

    const MatchSnapshot& current() const {
        return snapshots_[current_];
    }

    std::size_t currentIndex() const {
        return current_;
    }

    std::size_t size() const {
        return snapshots_.size();
    }

private:
    std::vector<MatchSnapshot> snapshots_;
    std::size_t current_ = 0;
};
