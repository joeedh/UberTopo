/* The land between waters. */

#include "ubertopo/gen/water/river_gaps.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::water {

namespace {

/* The waters in each cell between samples, so that most pairs of nodes needn't be looked at. */
struct Blocks {
  enum : uint16_t { kSeveral = 0xffff };
  static_assert(kMostSources < kSeveral);
  int rows, columns;
  /* 0, a mark or kSeveral */
  Vector<uint16_t> marks;

  Blocks(const Vector<uint16_t> &nodes, int fine_rows, int fine_columns)
      : rows((fine_rows + kFine - 1) / kFine), columns((fine_columns + kFine - 1) / kFine)
  {
    marks.resize(size_t(rows) * size_t(columns));
    std::fill(marks.begin(), marks.end(), uint16_t(0));
    for (int i = 0; i < int(nodes.size()); i++) {
      uint16_t &mark = marks[i / fine_columns / kFine * columns + i % fine_columns / kFine];
      mark = mark == nodes[i] || nodes[i] == 0 ? mark : mark == 0 ? nodes[i] : uint16_t(kSeveral);
    }
  }
};

} // namespace

bool find_close_waters(const Vector<WaterSource> &sources, const JoinedWaters &joined, const Vector<uint16_t> &marks,
                       int fine_columns, CloseWaters &out)
{
  if (!joined.has_rivers) {
    return false;
  }
  /* how many gaps two different waters need, for one with a surface that falls and any other */
  const auto needed = [&](int falling, int other) {
    if (joined.is_level[other - 1]) {
      return kLeastGap;
    }
    const bool a = sources[falling - 1].kind == WaterKind::River, b = sources[other - 1].kind == WaterKind::River;
    if (!a && !b) {
      return 0;
    }
    const JoinedWaters::Contact contact{a ? falling : other, a ? other : falling};
    return a != b && std::find(joined.contacts.begin(), joined.contacts.end(), contact) != joined.contacts.end() ?
               0 :
               kLeastRiverGap;
  };
  const int fine_rows = int(marks.size()) / fine_columns;
  const Blocks blocks(marks, fine_rows, fine_columns);
  constexpr int kReach = kLeastRiverGap / kFine;
  int least = 0; /* how much is missing */
  const auto look = [&](int block, int other_block) {
    const int south = block / blocks.columns * kFine, west = block % blocks.columns * kFine;
    const int other_south = other_block / blocks.columns * kFine, other_west = other_block % blocks.columns * kFine;
    const auto each_node = [&](int row0, int column0, auto &&visit) {
      for (int row = row0; row < std::min(row0 + kFine, fine_rows); row++) {
        for (int column = column0; column < std::min(column0 + kFine, fine_columns); column++) {
          if (const int mark = marks[row * fine_columns + column]) {
            visit(row, column, mark);
          }
        }
      }
    };
    each_node(south, west, [&](int row, int column, int mark) {
      if (joined.is_level[mark - 1]) {
        return;
      }
      each_node(other_south, other_west, [&](int r, int c, int other) {
        if (other == mark) {
          return;
        }
        const int gaps = std::max(std::abs(r - row), std::abs(c - column)), need = needed(mark, other);
        if (need - gaps > least) {
          least = need - gaps;
          out = CloseWaters{mark, other, row * fine_columns + column, gaps, need};
        }
      });
    });
  };
  for (int block = 0; block < int(blocks.marks.size()); block++) {
    const int mark = blocks.marks[block];
    if (mark == 0 || (mark != Blocks::kSeveral && joined.is_level[mark - 1])) {
      continue;
    }
    const int row = block / blocks.columns, column = block % blocks.columns;
    for (int r = std::max(row - kReach, 0); r <= std::min(row + kReach, blocks.rows - 1); r++) {
      for (int c = std::max(column - kReach, 0); c <= std::min(column + kReach, blocks.columns - 1); c++) {
        const int other = blocks.marks[r * blocks.columns + c];
        if (other == 0 || (other == mark && mark != Blocks::kSeveral) ||
            (mark != Blocks::kSeveral && other != Blocks::kSeveral && needed(mark, other) == 0))
        {
          continue;
        }
        look(block, r * blocks.columns + c);
      }
    }
  }
  return out.node >= 0;
}

} // namespace ubertopo::water
