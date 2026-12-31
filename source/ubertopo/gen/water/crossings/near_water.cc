#include "ubertopo/gen/water/crossings/near_water.h"

#include "ubertopo/gen/terrain/follow.h"

namespace ubertopo::water {

using road::Place;
using terrain::kSteps;

constexpr double kLookGap = 0.25 * kSteps;

NearWater::NearWater(const terrain::Terrain &terrain, const Water &water, const Shore &shore)
    : shore_(&shore), tile_(terrain::half_tile_steps(terrain).x, terrain::half_tile_steps(terrain).y),
      x0_(terrain.field().x0), y0_(terrain.field().y0), gap_(terrain.field().h / kFine), rows_(water.fine_rows() - 1),
      columns_(water.fine_columns() - 1)
{
  possible_.resize(size_t(rows_) * columns_);
  std::fill(possible_.begin(), possible_.end(), uint8_t(0));
  /* the water ends in a cell with a wet node or in one beside it (shore.h) */
  for (int row = 0; row <= rows_; row++) {
    for (int column = 0; column <= columns_; column++) {
      if (!water.node(row, column)) {
        continue;
      }
      for (int r = std::max(row - 2, 0); r <= std::min(row + 1, rows_ - 1); r++) {
        for (int c = std::max(column - 2, 0); c <= std::min(column + 1, columns_ - 1); c++) {
          possible_[size_t(r) * columns_ + c] = 1;
        }
      }
    }
  }
}

bool NearWater::is_possible(Place p) const
{
  if (!tile_.holds(p)) {
    return false;
  }
  const int row = std::clamp(int(std::floor((p.y - y0_) / gap_)), 0, rows_ - 1);
  const int column = std::clamp(int(std::floor((p.x - x0_) / gap_)), 0, columns_ - 1);
  return possible_[size_t(row) * columns_ + column];
}

WaterOnLine NearWater::between(Place a, Place b) const
{
  WaterOnLine out;
  const int looks = std::max(int(std::ceil(distance_of(a, b) / std::min(kLookGap, gap_ / 4))), 1);
  for (int i = 0; i <= looks; i++) {
    const double part = double(i) / looks;
    const Place p{a.x + (b.x - a.x) * part, a.y + (b.y - a.y) * part};
    if (!is_possible(p)) {
      continue;
    }
    const WaterPlace found = shore_->at(p.x, p.y);
    if (found.source == 0) {
      continue;
    }
    out.level = std::max(out.level, found.surface);
    if (std::find(out.sources.begin(), out.sources.end(), found.source) == out.sources.end()) {
      out.sources.append(found.source);
    }
  }
  return out;
}

} // namespace ubertopo::water
