#include "ubertopo/implicit/mesh/cycles.h"

namespace ubertopo::implicit {

/** Sets of sides, joined step by step. */
class SideSets {
public:
  SideSets()
  {
    for (int i = 0; i < 12; i++) {
      parent_[i] = i;
    }
  }
  int root(int side) const
  {
    while (parent_[side] != side) {
      side = parent_[side];
    }
    return side;
  }
  void join(int a, int b)
  {
    parent_[root(a)] = root(b);
  }

private:
  int parent_[12];
};

static CellCycles make_cycles(int signs, int joined)
{
  SideSets sets;
  int twice[6][2]; /* a side of each of the two lines on a face */
  int faces_with_two = 0;
  for (int face = 0; face < 6; face++) {
    const int axis = face / 2, u = (axis + 1) % 3, v = (axis + 2) % 3;
    const int base = (face & 1) << axis;
    const int ring[4] = {base, base | 1 << u, base | 1 << u | 1 << v, base | 1 << v};
    int side[4]; /* side i goes from ring[i] to ring[i + 1] */
    bool inside[4];
    for (int i = 0; i < 4; i++) {
      const int along = i % 2 ? v : u, low = ring[i] & ring[(i + 1) % 4];
      side[i] = cell_side(along, low >> (along + 1) % 3 & 1, low >> (along + 2) % 3 & 1);
      inside[i] = signs >> ring[i] & 1;
    }
    int crossed[4], count = 0;
    for (int i = 0; i < 4; i++) {
      if (inside[i] != inside[(i + 1) % 4]) {
        crossed[count++] = side[i];
      }
    }
    if (count == 2) {
      sets.join(crossed[0], crossed[1]);
    }
    else if (count == 4) {
      /* Two opposite corners are cut off, each by a line between the sides that meet there. */
      const bool cut_off = !(joined >> face & 1);
      const int i = inside[0] == cut_off ? 0 : 1;
      sets.join(side[(i + 3) % 4], side[i]);
      sets.join(side[i + 1], side[i + 2]);
      twice[face][0] = side[i];
      twice[face][1] = side[i + 1];
      faces_with_two |= 1 << face;
    }
  }

  CellCycles found;
  found.count = 0;
  found.passed_twice = 0;
  int root_of[kMostCycles];
  for (int i = 0; i < 12; i++) {
    const CellSide side = kCellSides[i];
    found.cycle[i] = -1;
    if ((signs >> side.corner & 1) == (signs >> (side.corner | 1 << side.axis) & 1)) {
      continue;
    }
    const int root = sets.root(i);
    int c = 0;
    while (c < found.count && root_of[c] != root) {
      c++;
    }
    if (c == found.count) {
      root_of[found.count++] = root;
    }
    found.cycle[i] = int8_t(c);
  }
  for (int face = 0; face < 6; face++) {
    if (faces_with_two >> face & 1 && found.cycle[twice[face][0]] == found.cycle[twice[face][1]]) {
      found.passed_twice |= uint8_t(1 << face);
    }
  }
  return found;
}

const CellCycles &cell_cycles(uint8_t signs, uint8_t joined)
{
  struct Table {
    CellCycles cases[256 * 64];

    Table()
    {
      for (int i = 0; i < 256 * 64; i++) {
        cases[i] = make_cycles(i / 64, i % 64);
      }
    }
  };
  static const Table table;
  return table.cases[signs * 64 + joined];
}

void join_faces(util::Vector<Block> &blocks, const BlockMap &map)
{
  const auto passed_twice = [&](CellPlace c) {
    return cell_cycles(blocks[c.block].signs[c.cell], blocks[c.block].joined[c.cell]).passed_twice;
  };
  util::Vector<CellPlace> open; /* the only cells that can change, since both cells at a face have to pass it twice */
  for (int32_t b = 0; b < int32_t(blocks.size()); b++) {
    for (int32_t c = 0; c < kCellsInBlock; c++) {
      blocks[b].joined[c] = 0;
      if (passed_twice({b, c})) {
        open.append({b, c});
      }
    }
  }
  for (bool changed = true; changed;) {
    changed = false;
    for (const CellPlace &place : open) {
      const int twice = passed_twice(place);
      for (int axis = 0; axis < 3; axis++) {
        const int upper = 2 * axis + 1, lower = 2 * axis;
        if (!(twice >> upper & 1)) {
          continue;
        }
        const int at[3] = {place.cell / 16 + (axis == 0), place.cell / 4 % 4 + (axis == 1),
                           place.cell % 4 + (axis == 2)};
        const CellPlace next = Surroundings(map, blocks[place.block].first).cell(at[0], at[1], at[2]);
        if (passed_twice(next) >> lower & 1) {
          blocks[place.block].joined[place.cell] |= uint8_t(1 << upper);
          blocks[next.block].joined[next.cell] |= uint8_t(1 << lower);
          changed = true;
        }
      }
    }
  }
}

int32_t number_vertices(util::Vector<Block> &blocks)
{
  int32_t count = 0;
  for (Block &block : blocks) {
    int in_block = 0;
    block.first_vertex = count;
    for (int c = 0; c < kCellsInBlock; c++) {
      block.vertex[c] = uint8_t(in_block);
      in_block += cell_cycles(block.signs[c], block.joined[c]).count;
    }
    count += in_block;
  }
  return count;
}

} // namespace ubertopo::implicit
