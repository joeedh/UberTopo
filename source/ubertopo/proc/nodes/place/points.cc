#include "ubertopo/proc/nodes/place/points.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/frame.h"

#include "litestl/math/detmath.h"

#include <cmath>

namespace ubertopo::proc {

/* The fields of an entry. */
constexpr int kKey = 0, kX = 1, kY = 2, kDirection = 3;

/* At the origin with z up. The quarter turns are taken out of the angle first, which is exact, and put back as whole
 * numbers. So 90 degrees are a quarter turn, and 45 and 135 degrees differ by one. */
static Frame turned_by(double degrees)
{
  constexpr double kHalfDegree = 3.141592653589793 / 360;
  const double angle = std::fmod(degrees, 360);
  const int quarters = int(std::floor(angle / 90 + 0.5));
  double s, c;
  litestl::math::detmath::sincos((angle - quarters * 90) * kHalfDegree, &s, &c);
  /* a multiple of cosine and sine of half of 0, 1, 2 and 3 quarter turns */
  constexpr int kTurns[4][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}};
  const int *q = kTurns[(quarters + 8) % 4];
  return level_turn(q[0] * c - q[1] * s, q[0] * s + q[1] * c);
}

static void place_points(OpCall &call)
{
  const Records records = call.records(0, 0);
  if (!records) {
    return;
  }
  const List &points = *records.list;
  Rows rows(points.size());
  CellsBuilder keys(CellType::String, points.size()), frames(CellType::Frame, points.size());
  for (int i = 0; i < points.size(); i++) {
    /* the name and not the text of the key, which two entries without one share */
    const PersistentId &name = records.names[i];
    rows.add(call.make_id(name), ident::derive(ident::tag::ProcDraw, "point", name));
    keys.add_text(view(points.text(i, kKey)));
    Frame f = turned_by(points.number(i, kDirection));
    f.at[0] = points.number(i, kX) + 0.0; /* no -0 */
    f.at[1] = points.number(i, kY) + 0.0;
    add_frame(frames, f);
  }
  string why;
  CellsPtr texts = keys.finish(why);
  if (!texts) {
    return call.fail(op_says(call) + why);
  }
  Collection out(std::move(rows));
  out.set("key", std::move(texts));
  out.set("frame", frames.finish(why)); /* the numbers of a list are finite */
  call.give(0, make_object(std::move(out)));
}

bool add_place_points(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType);
  if (coll == kNoType || table.find_type(kFrameType) == kNoType) {
    why = "place.points needs the types coll and frame in the table first";
    return false;
  }
  ListDef list;
  list.name = kPlacePointType;
  list.fields.append(FieldDef{"key", kString, Value()});
  for (const char *number : {"x", "y", "direction"}) {
    list.fields.append(FieldDef{number, kFloat, Value()});
  }
  list.key = "key";
  const TypeId points = table.add_list(std::move(list), why);
  if (points < 0) {
    return false;
  }
  OpDef op;
  op.name = "place.points";
  op.inputs.append(InputDef{"before", points, true, Value()});
  op.outputs.append(OutputDef{"items", coll});
  op.params.append(ParamDef{"points", points, false, Value()});
  op.fn = place_points;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::proc
