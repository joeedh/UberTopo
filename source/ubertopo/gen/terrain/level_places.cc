#include "ubertopo/gen/terrain/level_places.h"

#include <cmath>

namespace ubertopo::terrain {

using namespace proc;

const Cells *keys_of(const Collection &items)
{
  const Cells *keys = items.find("key");
  return keys && keys->type() == CellType::String ? keys : nullptr;
}

void LevelPlaces::append_name(string &out, int place) const
{
  const Cells *keys = keys_of(*rows.items);
  keys ? append_excerpt(out, keys->text(place)) : append_row(out, *rows.items->ids(), place);
}

/* A frame that leans by more than this isn't level. The angle is a tenth of a second of arc. */
constexpr double kLevel = 5e-7;

bool read_places(OpCall &call, int input, const SampleGrid *grid, LevelPlaces &out)
{
  out.rows = read_placements(call, input, PlacementRows::FramesOnly);
  if (!out.rows) {
    return false;
  }
  const IdArray &ids = *out.rows.items->ids();
  const Cells *sizes[2];
  RowMap at[2];
  for (int i = 0; i < 2; i++) {
    const int column = input + 1 + i;
    if (!needs_numbers(call, column) || !match_column(call, ids, input, column, false, at[i])) {
      return false;
    }
    sizes[i] = &call.object<ColumnValues>(column).cells();
  }
  const double half_x = grid ? (grid->columns - 1) / 2.0 * grid->spacing : HUGE_VAL,
               half_y = grid ? (grid->rows - 1) / 2.0 * grid->spacing : HUGE_VAL;
  for (int row = 0; row < out.rows.size(); row++) {
    const auto refuse = [&](std::string_view what, int blamed) {
      string message = op_says(call) + "the place ";
      out.append_name(message, row);
      append(message, what);
      call.fail(std::move(message), blamed);
      return false;
    };
    double half[2];
    for (int i = 0; i < 2; i++) {
      const double size = sizes[i]->as_float(at[i][row]);
      if (!(size > 0)) {
        string what(i == 0 ? " has the width " : " has the depth ");
        append_float(what, size);
        append(what, ", but it has to be more than 0");
        return refuse(view(what), input + 1 + i);
      }
      half[i] = size / 2;
    }
    const Frame frame = out.rows.frame(row);
    const FrameMatrix m = matrix_of(frame);
    if (!(m.m[2][2] > 0 && std::fabs(m.m[2][0]) < kLevel && std::fabs(m.m[2][1]) < kLevel)) {
      return refuse(" isn't level: its frame leans", input);
    }
    const double x = m.m[0][0], y = m.m[1][0], length = std::sqrt(x * x + y * y);
    const LevelPlace place{{frame.at[0], frame.at[1], x / length, y / length, half[0], half[1]}, frame.at[2]};
    if (grid && box_distance(place.area, 0, 0, half_x, half_y) > 0) {
      string what(" is outside the samples of the terrain, which go to ");
      append_float(what, half_x);
      append(what, " and ");
      append_float(what, half_y);
      append(what, " m on both sides of the middle");
      return refuse(view(what), input);
    }
    out.all.append(place);
  }
  return true;
}

} // namespace ubertopo::terrain
