/* water.crossings */

#include "ubertopo/gen/road/check_number.h"
#include "ubertopo/gen/water/crossings/crossing_keys.h"
#include "ubertopo/gen/water/water_ops.h"
#include "ubertopo/proc/nodes/place/placement.h"
#include "ubertopo/shape/path/measured.h"

namespace ubertopo::water {

using namespace proc;
using road::check_number;
using road::FitFault;
using terrain::Terrain;

/* Inputs. */
constexpr int kTerrain = 0, kWater = 1, kCurve = 2, kLanes = 3, kRoom = 4, kMargin = 5, kRamp = 6, kCut = 7, kFill = 8,
              kVerge = 9, kLimit = 10;

/* The limits of the slopes are those of corridor.fit. */
static bool read_settings(OpCall &call, CrossingSettings &out)
{
  constexpr double kMostRoom = 1000, kMostMargin = 1000, kMostRun = 100;
  out.room = call.number(kRoom);
  out.margin = call.number(kMargin);
  out.ramp = call.number(kRamp);
  out.cut = call.number(kCut);
  out.fill = call.number(kFill);
  out.verge = call.number(kVerge);
  out.limit = call.number(kLimit);
  return check_number(call, kRoom, "the room above the water", 0, kMostRoom, " m") &&
         check_number(call, kMargin, "the margin", 0, kMostMargin, " m") &&
         check_number(call, kRamp, "the length of a ramp", shape::kLeastRamp, shape::kMostRamp, " m") &&
         check_number(call, kCut, "the slope in a cut", 0, kMostRun, " m for each metre of height") &&
         check_number(call, kFill, "the slope of a fill", 0, kMostRun, " m for each metre of height") &&
         check_number(call, kVerge, "the verge", 0.1, 100, " m") &&
         check_number(call, kLimit, "the limit of a slope's width", out.verge, 200, " m");
}

static void give_table(OpCall &call, const Vector<OverWater> &stretches,
                       const Vector<shape::HeightRow> &rows)
{
  const int count = int(stretches.size());
  const Vector<string> keys = crossing_keys(call.object<Water>(kWater), stretches);
  const shape::Measured along(call.object<shape::Path>(kCurve));
  const shape::HeightLine raised(rows);
  Rows ids(count);
  CellsBuilder frames(CellType::Frame, count), names(CellType::String, count), from(CellType::Float, count),
      to(CellType::Float, count), levels(CellType::Float, count), heights(CellType::Float, count);
  for (int i = 0; i < count; i++) {
    const OverWater &it = stretches[i];
    const double middle = (it.from + it.to) / 2;
    Frame frame = along.at_distance(middle);
    frame.at[2] = raised.at(middle);
    ids.add(call.make_id(view(keys[i])), ident::derive(ident::tag::ProcDraw, "crossing", view(keys[i])));
    add_frame(frames, frame);
    names.add_text(view(keys[i]));
    from.add_float(it.from);
    to.add_float(it.to);
    levels.add_float(it.level);
    heights.add_float(it.height);
  }
  string why;
  Collection out(std::move(ids));
  out.set(kFrameColumn, frames.finish(why));
  out.set("from", from.finish(why));
  out.set("to", to.finish(why));
  out.set("level", levels.finish(why));
  out.set("height", heights.finish(why));
  CellsPtr key = names.finish(why);
  if (!key) {
    return call.fail(op_says(call) + why, kWater); /* very long keys */
  }
  out.set("key", std::move(key));
  call.give(0, make_object(std::move(out)));
}

void water_crossings(OpCall &call)
{
  const Terrain &terrain = call.object<Terrain>(kTerrain);
  CrossingSettings settings;
  if (!check_ground(call, kWater, terrain) || !read_settings(call, settings)) {
    return;
  }
  Vector<OverWater> stretches;
  Vector<shape::HeightRow> rows;
  FitFault fault;
  if (!find_over_water(terrain, call.object<Water>(kWater), call.object<shape::Path>(kCurve),
                       call.object<road::Lanes>(kLanes), settings, stretches, rows, fault))
  {
    return call.fail(op_says(call) + fault.text, fault.about == FitFault::About::Lanes ? kLanes : kCurve);
  }
  if (check_row_count(call, int64_t(stretches.size()))) {
    give_table(call, stretches, rows);
  }
}

} // namespace ubertopo::water
