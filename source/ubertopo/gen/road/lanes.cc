/* The type `lanes` and the op road.lane. */

#include "ubertopo/gen/road/lanes.h"

#include "ubertopo/gen/road/saved_form.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/value/bytes.h"
#include "ubertopo/shape/profile/corner_checks.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::road {

using namespace proc;

/* ---- The checks ---- */

const Lane *Lanes::find(std::string_view key) const
{
  for (const Vector<Lane> &lanes : side) {
    for (const Lane &lane : lanes) {
      if (view(lane.key) == key) {
        return &lane;
      }
    }
  }
  return nullptr;
}

static bool check_widths(const Lane &lane, string &why)
{
  if (lane.widths.size() == 0) {
    append(why, " has no width; at least one is needed");
    return false;
  }
  for (int i = 0; i < int(lane.widths.size()); i++) {
    const LaneWidth &w = lane.widths[i];
    if (!(w.width >= kLeastWidth && w.width <= kMostWidth)) {
      append(why, " is ");
      append_float(why, w.width);
      append(why, " m wide at the distance ");
      append_float(why, w.distance);
      append(why, " m, and only 0.1 to 100 m are possible");
      return false;
    }
    if (!(std::fabs(w.distance) <= shape::kMaxCoordinate)) {
      append(why, " has a width at the distance ");
      append_float(why, w.distance);
      append(why, " m, which is more than 67108864 m away");
      return false;
    }
    if (i > 0 && !(w.distance - lane.widths[i - 1].distance >= shape::kLeastLength - shape::kNearly)) {
      append(why, " has a width at the distance ");
      append_float(why, w.distance);
      append(why, " m after one at ");
      append_float(why, lane.widths[i - 1].distance);
      append(why, " m, but the distances have to increase, by at least 1 cm");
      return false;
    }
  }
  return true;
}

bool check_lane(const Lanes &others, const Lane &lane, string &why)
{
  if (lane.key.size() == 0) {
    why = "the lane has no key, and the names of its faces are made from that";
    return false;
  }
  why = "the lane ";
  append_excerpt(why, view(lane.key));
  if (others.find(view(lane.key))) {
    append(why, " is there twice; each lane of a road needs a key of its own");
    return false;
  }
  if (others.size() >= kMostLanes) {
    append(why, " is one too many, as a road can have 60 lanes");
    return false;
  }
  if (!(std::fabs(lane.crossfall) <= kMostCrossfall)) {
    append(why, " has the crossfall ");
    append_float(why, lane.crossfall);
    append(why, ", and only -1 to 1 is possible");
    return false;
  }
  return check_widths(lane, why);
}

/* ---- road.lane ---- */

void road_lane(OpCall &call)
{
  constexpr int kBefore = 0, kKey = 1, kCrossfall = 2, kClass = 3, kMaterial = 4, kWidthsBefore = 5;
  constexpr int kSide = 0, kWidths = 1;              /* the parameters */
  constexpr int kDistanceField = 1, kWidthField = 2; /* of a width */
  const Records rows = call.records(kWidths, kWidthsBefore);
  if (!rows) {
    return;
  }
  Lane lane;
  lane.key = call.input(kKey).value().s;
  lane.lane_class = call.input(kClass).value().s;
  lane.material = call.input(kMaterial).value().s;
  lane.crossfall = call.number(kCrossfall) + 0.0; /* no -0 */
  for (int i = 0; i < rows.size(); i++) {
    lane.widths.append({rows.list->number(i, kDistanceField) + 0.0, rows.list->number(i, kWidthField)});
  }
  Lanes lanes = call.given(kBefore) ? call.object<Lanes>(kBefore) : Lanes();
  string why;
  if (!check_lane(lanes, lane, why)) {
    return call.fail(op_says(call) + why);
  }
  lanes.side[call.param(kSide).i].append(std::move(lane));
  call.give(0, make_object(std::move(lanes)));
}

/* ---- The functions of the type ---- */

static const Lanes &as_lanes(const Object &v)
{
  return static_cast<const Lanes &>(v);
}

/* For each side the number of lanes and then the lanes, from the line outwards. */
static void write_lanes(const Lanes &v, ByteWriter &w)
{
  for (const Vector<Lane> &lanes : v.side) {
    w.u32(uint32_t(lanes.size()));
    for (const Lane &lane : lanes) {
      w.str(view(lane.key));
      w.str(view(lane.lane_class));
      w.str(view(lane.material));
      put_number(w, lane.crossfall);
      w.u32(uint32_t(lane.widths.size()));
      for (const LaneWidth &width : lane.widths) {
        put_number(w, width.distance);
        put_number(w, width.width);
      }
    }
  }
}

static ObjectPtr read_lanes(const ReadContext &, std::string_view bytes, string &why)
{
  ByteReader r(bytes.data(), bytes.size());
  constexpr size_t kLeastLane = 3 * sizeof(uint64_t) + sizeof(double) + sizeof(uint32_t);
  Lanes out;
  for (Vector<Lane> &lanes : out.side) {
    const int count = read_count(r, kLeastLane);
    for (int i = 0; i < count; i++) {
      Lane lane;
      lane.key = make_string(r.str());
      lane.lane_class = make_string(r.str());
      lane.material = make_string(r.str());
      lane.crossfall = read_number(r);
      const int widths = read_count(r, 2 * sizeof(double));
      for (int j = 0; j < widths; j++) {
        LaneWidth width;
        width.distance = read_number(r);
        width.width = read_number(r);
        lane.widths.append(width);
      }
      if (r.failed()) {
        break;
      }
      if (!is_plain(lane.crossfall) ||
          !std::all_of(lane.widths.begin(), lane.widths.end(),
                       [](const LaneWidth &w) { return is_plain(w.distance) && is_plain(w.width); }))
      {
        why = "a number of a lane isn't in its one form";
        return ObjectPtr();
      }
      if (!check_lane(out, lane, why)) {
        return ObjectPtr();
      }
      lanes.append(std::move(lane));
    }
  }
  if (r.failed() || r.remaining() > 0 || out.size() == 0) {
    why = "the lanes of a road are cut off, or there is something behind them";
    return ObjectPtr();
  }
  return make_object(std::move(out));
}

TypeFns lanes_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) { hash_written(as_lanes(v), write_lanes, h); };
  f.ids = [](const Object &, IdList &) {};
  f.rename = [](const Object &v, const IdMap &, string &) { return make_object(Lanes(as_lanes(v))); };
  f.write = [](const Object &v, string &out) { append_written(as_lanes(v), write_lanes, out); };
  f.read = read_lanes;
  f.bytes = [](const Object &v) {
    int64_t sum = kBlockBytes + int64_t(sizeof(Lanes));
    for (const Vector<Lane> &lanes : as_lanes(v).side) {
      sum += heap_bytes(lanes);
      for (const Lane &lane : lanes) {
        sum += heap_bytes(lane.key) + heap_bytes(lane.lane_class) + heap_bytes(lane.material) + heap_bytes(lane.widths);
      }
    }
    return sum;
  };
  return f;
}

} // namespace ubertopo::road
