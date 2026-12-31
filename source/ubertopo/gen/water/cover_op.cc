/* The op water.cover. */

#include "ubertopo/gen/water/fine_grid.h"
#include "ubertopo/gen/water/joined.h"
#include "ubertopo/gen/water/water_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::water {

using namespace proc;
using terrain::kSteps;
using terrain::Terrain;

/* In steps: no node in the water stays farther than this below its surface. It is 1 mm. */
constexpr double kMostBelow = kSteps / 1000;
/* Two to four were enough for all grounds that were tried, with banks of up to 3 m for each metre. */
constexpr int kMostRounds = 40;

namespace {

/* Raises the samples until the smooth surface through them is nowhere below the water.
 *
 * It isn't enough that each sample has the higher one of ground and water. The smooth surface dips before it rises, so a
 * steep bank pulls it below the water beside the shore, by up to 7% of the bank's height. Where that happens,
 * the four samples around the place go up by as much as is missing. They have all the weight there and a little more, as
 * the samples beyond them have weights below 0. What a sample takes from the cells beside its own is made up for in the
 * next round. */
class Cover {
public:
  Cover(const Terrain &terrain, const Water &water)
      : water_(water), joined_(joined_waters(water.sources(), water.marks(), water.fine_columns())),
        columns_(water.columns())
  {
    const curves::Heightfield &ground = terrain.field();
    for (int i = 0; i < int(ground.z.size()); i++) {
      heights_.append(ground.z[i]);
    }
    if (joined_.has_rivers) {
      falling_ = FineGround(water.surface()).heights();
    }
    fill();
  }

  /* False if the rounds are over before every place is high enough. */
  bool raise(const curves::Heightfield &like, string &why)
  {
    for (int round = 0; round < kMostRounds; round++) {
      Vector<double> z = heights_;
      curves::Heightfield field;
      if (const char *error = curves::Heightfield::make(like.x0, like.y0, like.h, like.nx, like.ny, std::move(z), field))
      {
        why = error;
        return false;
      }
      if (!raise_once(FineGround(field).heights())) {
        return true;
      }
    }
    why = "the banks are too steep for a smooth surface over the water";
    return false;
  }
  const Vector<double> &heights() const
  {
    return heights_;
  }

private:
  /* The height of the water at a node, in steps. */
  double level(int mark, int row, int column) const
  {
    return joined_.is_level[mark - 1] ? water_.sources()[mark - 1].level * kSteps :
                                        falling_[size_t(row) * size_t(water_.fine_columns()) + size_t(column)];
  }
  template <typename Visit> void each_wet_cell(const Visit &visit) const
  {
    for (int row = 0; row + 1 < water_.fine_rows(); row++) {
      for (int column = 0; column + 1 < water_.fine_columns(); column++) {
        if (const int mark = water_.cell(row, column)) {
          visit(mark, row, column);
        }
      }
    }
  }

  /* A wet sample gets the height of its water. So does a dry one at a corner of a cell with water, if it is lower: it
   * lies behind a bank that is narrower than the cell. Of two waters, the higher one counts for it. */
  void fill()
  {
    each_wet_cell([&](int mark, int row, int column) {
      for (int corner = 0; corner < 4; corner++) {
        const int r = row / kFine + corner / 2, c = column / kFine + corner % 2;
        const int own = water_.node(r * kFine, c * kFine);
        double &height = heights_[r * columns_ + c];
        height = std::max(height, level(own ? own : mark, r * kFine, c * kFine));
      }
    });
  }

  /* Whether something was too low. */
  bool raise_once(const Vector<double> &now)
  {
    Vector<double> more;
    more.resize(heights_.size());
    std::fill(more.begin(), more.end(), 0.0);
    bool found = false;
    each_wet_cell([&](int mark, int row, int column) {
      double missing = 0;
      for (int corner = 0; corner < 4; corner++) {
        const int r = row + corner / 2, c = column + corner % 2;
        missing = std::max(missing, level(mark, r, c) - now[size_t(r) * size_t(water_.fine_columns()) + size_t(c)]);
      }
      if (!(missing > kMostBelow)) {
        return;
      }
      found = true;
      for (int corner = 0; corner < 4; corner++) {
        double &it = more[(row / kFine + corner / 2) * columns_ + column / kFine + corner % 2];
        it = std::max(it, missing);
      }
    });
    for (int i = 0; i < int(more.size()); i++) {
      heights_[i] += more[i];
    }
    return found;
  }

  const Water &water_;
  JoinedWaters joined_;
  int columns_ = 0;
  /* in steps: of the samples, and of water that isn't level at the nodes of the fine grid */
  Vector<double> heights_, falling_;
};

} // namespace

void water_cover(OpCall &call)
{
  constexpr int kTerrain = 0, kWater = 1;
  const Terrain &terrain = call.object<Terrain>(kTerrain);
  if (!check_ground(call, kWater, terrain)) {
    return;
  }
  Cover cover(terrain, call.object<Water>(kWater));
  string why;
  if (!cover.raise(terrain.field(), why)) {
    return call.fail(op_says(call) + why, kTerrain);
  }
  Vector<double> heights;
  for (const double height : cover.heights()) {
    heights.append(height / kSteps);
  }
  ObjectPtr made =
      terrain::make_terrain(terrain.rows(), terrain.columns(), heights.data(), terrain.spacing(), terrain.margin(), why);
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

} // namespace ubertopo::water
