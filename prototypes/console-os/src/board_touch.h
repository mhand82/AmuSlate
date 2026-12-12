#pragma once

#include <optional>

constexpr int kBoardCellWidth = 108;
constexpr int kBoardCellPitch = 116;
constexpr int kBoardLeft = 48;
constexpr int kBoardTop = 104;
constexpr int ticTacToeCellX(unsigned cell) { return kBoardLeft + int(cell % 3) * kBoardCellPitch; }
constexpr int ticTacToeCellY(unsigned cell) { return kBoardTop + int(cell / 3) * kBoardCellPitch; }

constexpr std::optional<unsigned> ticTacToeCellAt(int x, int y) {
    constexpr int halfGap = (kBoardCellPitch - kBoardCellWidth) / 2, cells = 3;
    if (x < kBoardLeft || x >= kBoardLeft + cells * kBoardCellPitch ||
        y < kBoardTop || y >= kBoardTop + cells * kBoardCellPitch)
        return std::nullopt;
    const auto nearest = [](int position) {
        const auto index = (position + halfGap) / kBoardCellPitch;
        return index < cells ? index : cells - 1;
    };
    return unsigned(nearest(y - kBoardTop) * cells + nearest(x - kBoardLeft));
}
