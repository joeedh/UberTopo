#pragma once

/* For the tests of place.twist and place.bend: tables of parts, changed with the same values as a shape. */

#include "shape_deforms.h"

#include "ubertopo/shape/deform/place_ops.h"

namespace ubertopo::test {

/** placement_table() with both ops. */
inline const OpTable &follow_table()
{
  static const OpTable table = [] {
    OpTable t = placement_table();
    string why;
    UT_CHECK(shape::add_place_deform_ops(t, why));
    return t;
  }();
  return table;
}

inline shape::BandMotion motion_of(bool bends)
{
  return bends ? shape::kBend : shape::kTwist;
}
/** What the ops make of the inputs. The extent has to be given. */
inline shape::Bands bands_of(const Deform &t)
{
  shape::Bands out;
  if (t.z != Vec{0, 0, 0}) {
    UT_CHECK(frame_from_directions(t.at.data(), t.x.data(), t.z.data(), out.axis) == DirectionFault::None);
  }
  out.length = t.extent;
  out.count = t.bands ? int(t.bands) : int(shape::automatic_bands(t.degrees));
  out.degrees = t.degrees;
  return out;
}

inline std::string add_follow(DefMaker &d, bool bends, const std::string &items, const Deform &t)
{
  std::map<std::string, From> given = {
      {"items", items}, {"angle", number(t.degrees)}, {"extent", number(t.extent)}, {"bands", whole(t.bands)}};
  if (t.z != Vec{0, 0, 0}) {
    given.emplace("axis", d.add("frame.make", {{"at", vec(t.at)}, {"x", vec(t.x)}, {"z", vec(t.z)}}));
  }
  return d.add(bends ? "place.bend" : "place.twist", given);
}

/** Only a table: before (the output 0), after (1), and the frame `end` (2). */
struct FollowBench : PlaceBench {
  using Items = std::function<std::string(DefMaker &)>;

  FollowBench(bool bends, const Items &make, const Deform &t)
  {
    table = &follow_table();
    DefMaker d(*table, "d1");
    const std::string from = make(d), changed = add_follow(d, bends, from, t);
    d.out("coll", from);
    d.out("coll", changed);
    d.out("frame", other_output(changed, "end"));
    use_defs(*this, {&d});
  }
  FollowBench(bool bends, const std::vector<Station> &stations, const Deform &t)
      : FollowBench(bends, [&](DefMaker &d) { return add_stations(d, stations); }, t)
  {
  }
  const Frame &end() const
  {
    return static_cast<const FrameValue &>(*r.outputs[2].object()).frame;
  }
};

} // namespace ubertopo::test
