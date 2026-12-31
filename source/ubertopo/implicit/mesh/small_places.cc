#include "ubertopo/implicit/mesh/small_places.h"

#include <algorithm>
#include <atomic>
#include <limits>

namespace ubertopo::implicit {

namespace {

constexpr int kHalf = kBlockCells / 2; /* the parts of a block are cubes of 2 cells */
constexpr int kSteps = 4;              /* samples along a cell */
constexpr int kSide = kHalf * kSteps + 1;

/** What a cube has given. */
struct SearchedCube {
  int64_t number; /* in Crossings::kept_cubes */
  int32_t sampled;
  util::Vector<uint64_t> found; /* keys of cells whose sign changes */
};

/** Searches cubes. Each thread has one. */
class SmallSearch {
public:
  SmallSearch(const MeshInput &input, const Crossings &crossings, const BlockMap &map)
      : grid_(input.grid), crossings_(crossings), map_(map), divider_(input.model, input.space, input.grid)
  {
  }

  void cube(int64_t index, SearchedCube &result)
  {
    result_ = &result;
    divider_.cube(index, [&](const int32_t(&first)[3], const Graph &graph, bool) {
      block(first, graph);
      return true;
    });
  }

private:
  void block(const int32_t (&first)[3], const Graph &graph);
  void part(const int32_t (&first)[3], const Graph &graph, const bool (&searched)[8]);

  const Grid &grid_;
  const Crossings &crossings_;
  const BlockMap &map_;
  Divider divider_;
  Graph graph_;
  SearchedCube *result_ = nullptr;
  double x_[kSide * kSide * kSide], y_[kSide * kSide * kSide], z_[kSide * kSide * kSide], value_[kSide * kSide * kSide];
};

/** Ors each entry with its two neighbors along one axis. */
void spread(uint8_t (&near)[6][6][6], int axis)
{
  uint8_t from[6][6][6];
  std::copy(&near[0][0][0], &near[0][0][0] + 216, &from[0][0][0]);
  const int step[3] = {axis == 0, axis == 1, axis == 2};
  for (int x = step[0]; x < 6; x++) {
    for (int y = step[1]; y < 6; y++) {
      for (int z = step[2]; z < 6; z++) {
        near[x][y][z] |= from[x - step[0]][y - step[1]][z - step[2]];
        near[x - step[0]][y - step[1]][z - step[2]] |= from[x][y][z];
      }
    }
  }
}

/** One block that may hold surface. */
void SmallSearch::block(const int32_t (&first)[3], const Graph &graph)
{
  /* Entry 0 on each axis is the cell before the block. */
  uint8_t near[6][6][6];
  Surroundings around(map_, first);
  for (int x = 0; x < 6; x++) {
    for (int y = 0; y < 6; y++) {
      for (int z = 0; z < 6; z++) {
        const CellPlace p = around.cell(x - 1, y - 1, z - 1);
        const int signs = p.block < 0 ? 0 : crossings_.blocks[p.block].signs[p.cell];
        near[x][y][z] = signs != 0 && signs != 255;
      }
    }
  }
  for (int axis = 0; axis < 3; axis++) {
    spread(near, axis);
  }
  for (int i = 0; i < 8; i++) {
    const int at[3] = {(i >> 2) * kHalf, (i >> 1 & 1) * kHalf, (i & 1) * kHalf};
    bool searched[8], any = false;
    for (int c = 0; c < 8; c++) {
      searched[c] = !near[at[0] + (c >> 2) + 1][at[1] + (c >> 1 & 1) + 1][at[2] + (c & 1) + 1];
      any |= searched[c];
    }
    if (any) {
      part({first[0] + at[0], first[1] + at[1], first[2] + at[2]}, graph, searched);
    }
  }
}

/** A cube of 2 cells. @p searched: for each cell, x first. */
void SmallSearch::part(const int32_t (&first)[3], const Graph &graph, const bool (&searched)[8])
{
  ClosedModel &closed = divider_.closed;
  const auto bound = closed.bound(graph, cube_box(grid_.origin, grid_.cell, first, kHalf, 0));
  if (!bound.may_hold_surface) {
    return;
  }
  closed.shorten(graph_);
  bool wanted[kSide][kSide][kSide] = {}, sampled[8] = {};
  int count = 0;
  for (int c = 0; c < 8; c++) {
    const int32_t cell[3] = {first[0] + (c >> 2), first[1] + (c >> 1 & 1), first[2] + (c & 1)};
    if (!searched[c] || !closed.bound(graph_, cube_box(grid_.origin, grid_.cell, cell, 1, 0)).may_hold_surface) {
      continue;
    }
    sampled[c] = true;
    result_->sampled++;
    for (int i = 0; i <= kSteps; i++) {
      for (int j = 0; j <= kSteps; j++) {
        for (int k = 0; k <= kSteps; k++) {
          wanted[(c >> 2) * kSteps + i][(c >> 1 & 1) * kSteps + j][(c & 1) * kSteps + k] = true;
        }
      }
    }
  }
  /* Cells share the samples between them. */
  for (int i = 0; i < kSide; i++) {
    for (int j = 0; j < kSide; j++) {
      for (int k = 0; k < kSide; k++) {
        if (wanted[i][j][k]) {
          x_[count] = grid_.origin[0] + (first[0] + double(i) / kSteps) * grid_.cell;
          y_[count] = grid_.origin[1] + (first[1] + double(j) / kSteps) * grid_.cell;
          z_[count++] = grid_.origin[2] + (first[2] + double(k) / kSteps) * grid_.cell;
        }
      }
    }
  }
  if (!count) {
    return;
  }
  /* A sample that isn't a number counts as outside. The mesh is right without it. */
  closed.values(graph_, bound.needs_space, x_, y_, z_, count, value_);
  bool inside[kSide][kSide][kSide] = {};
  bool any = false, all = true;
  count = 0;
  for (int i = 0; i < kSide; i++) {
    for (int j = 0; j < kSide; j++) {
      for (int k = 0; k < kSide; k++) {
        if (wanted[i][j][k]) {
          inside[i][j][k] = value_[count++] < 0;
          any |= inside[i][j][k];
          all &= inside[i][j][k];
        }
      }
    }
  }
  if (!any || all) {
    return;
  }
  for (int c = 0; c < 8; c++) {
    int found = 0;
    for (int i = 0; i <= kSteps; i++) {
      for (int j = 0; j <= kSteps; j++) {
        for (int k = 0; k <= kSteps; k++) {
          found |= inside[(c >> 2) * kSteps + i][(c >> 1 & 1) * kSteps + j][(c & 1) * kSteps + k] ? 1 : 2;
        }
      }
    }
    if (sampled[c] && found == 3) {
      result_->found.append(cell_key(first[0] + (c >> 2), first[1] + (c >> 1 & 1), first[2] + (c & 1)));
    }
  }
}

/** Cells that touch each other. */
struct CellGroup {
  int32_t count = 0;
  uint64_t first; /* the smallest key */
  int32_t lo[3], hi[3];
};

/** @p cells: sorted keys. The groups come in the order of their first cells. */
util::Vector<CellGroup> group_cells(const util::Vector<uint64_t> &cells)
{
  util::Vector<CellGroup> groups;
  util::Vector<uint8_t> done;
  done.resize(cells.size());
  std::fill(done.begin(), done.end(), uint8_t(0));
  util::Vector<int64_t> open;
  for (int64_t i = 0; i < int64_t(cells.size()); i++) {
    if (done[i]) {
      continue;
    }
    CellGroup group;
    group.first = cells[i];
    std::fill_n(group.lo, 3, std::numeric_limits<int32_t>::max());
    std::fill_n(group.hi, 3, 0);
    done[i] = 1;
    open.append(i);
    while (open.size()) {
      const uint64_t key = cells[open.pop_back()];
      const int32_t at[3] = {int32_t(key >> 40), int32_t(key >> 20 & 0xfffff), int32_t(key & 0xfffff)};
      group.count++;
      for (int a = 0; a < 3; a++) {
        group.lo[a] = std::min(group.lo[a], at[a]);
        group.hi[a] = std::max(group.hi[a], at[a] + 1);
      }
      /* The three cells along z are neighbors in the list. */
      for (int side = 0; side < 9; side++) {
        const int32_t x = at[0] + side / 3 - 1, y = at[1] + side % 3 - 1;
        if (x < 0 || y < 0 || y >= kMostCells) {
          continue;
        }
        const uint64_t from = cell_key(x, y, std::max(at[2] - 1, 0)), to = cell_key(x, y, at[2]) + 1;
        const uint64_t *begin = cells.data(), *end = begin + cells.size();
        for (const uint64_t *c = std::lower_bound(begin, end, from); c != end && *c <= to; c++) {
          if (!done[c - begin]) {
            done[c - begin] = 1;
            open.append(c - begin);
          }
        }
      }
    }
    groups.append(group);
  }
  return groups;
}

} // namespace

void find_small_places(const MeshInput &input, const Crossings &crossings, int64_t most_cells, SmallPlaces &out)
{
  const BlockMap map(crossings.blocks);
  const int64_t cubes = int64_t(crossings.kept_cubes.size());
  util::Vector<util::Vector<SearchedCube>> searched; /* by each thread */
  searched.resize(size_t(input.threads));
  std::atomic<int64_t> next = 0, sampled = 0;
  on_threads(input.threads, [&](int thread) {
    SmallSearch search(input, crossings, map);
    /* The cubes are taken in their order, and those that were taken are finished. So none is left out before the end. */
    while (sampled <= most_cells) {
      const int64_t number = next++;
      if (number >= cubes) {
        break;
      }
      SearchedCube result{number, 0, {}};
      search.cube(crossings.kept_cubes[number], result);
      if (result.sampled) {
        sampled += result.sampled;
        searched[thread].append(std::move(result));
      }
    }
  });

  util::Vector<const SearchedCube *> order;
  for (const auto &s : searched) {
    for (const SearchedCube &c : s) {
      order.append(&c);
    }
  }
  std::sort(order.begin(), order.end(),
            [](const SearchedCube *a, const SearchedCube *b) { return a->number < b->number; });
  util::Vector<uint64_t> cells;
  int64_t count = 0;
  for (const SearchedCube *cube : order) {
    for (const uint64_t cell : cube->found) {
      cells.append(cell);
    }
    count += cube->sampled;
    if (count > most_cells) {
      out.searched_all = false;
      break; /* what the threads found after this depends on their speed */
    }
  }
  std::sort(cells.begin(), cells.end());

  util::Vector<CellGroup> groups = group_cells(cells);
  std::sort(groups.begin(), groups.end(), [](const CellGroup &a, const CellGroup &b) {
    return a.count != b.count ? a.count > b.count : a.first < b.first;
  });
  out.count = int64_t(groups.size());
  for (int64_t i = 0; i < std::min(out.count, int64_t(SmallPlaces::kMostListed)); i++) {
    SmallPlaces::Place place;
    for (int a = 0; a < 3; a++) {
      place.lo[a] = larger(input.grid.coordinate(a, groups[i].lo[a]), input.space.lo[a]);
      place.hi[a] = smaller(input.grid.coordinate(a, groups[i].hi[a]), input.space.hi[a]);
    }
    out.largest.append(place);
  }
}

} // namespace ubertopo::implicit
