#pragma once

/* For the tests of shape/: a table with the ops on profiles, and a bench that reads their results. */

#include "proc_building.h"

#include "ubertopo/shape/profile/profile.h"
#include "ubertopo/shape/units.h"

namespace ubertopo::test {

using shape::Profile;

/** building_table() with the ops on profiles, and feedback for the type. */
inline const OpTable &shape_table()
{
  static const OpTable table = [] {
    OpTable t = building_table();
    string why;
    UT_CHECK(shape::add_profile_ops(t, why) && t.add_feedback(t.find_type(shape::kProfileType), why) >= 0);
    return t;
  }();
  return table;
}

struct CornerEntry {
  std::string key;
  double x, y;
  int64_t ring = 0;
};
inline Value corner_list(const std::vector<CornerEntry> &corners)
{
  const OpTable &t = shape_table();
  const TypeId type = t.find_type(shape::kCornerType);
  ListBuilder b(t.type(type)->list);
  for (const CornerEntry &c : corners) {
    const Value v[4] = {text_value(c.key.c_str()), number(c.x), number(c.y), whole(c.ring)};
    b.append(v);
  }
  return list_value(type, b.finish());
}

struct ShapeBench : CollBench {
  ShapeBench()
  {
    table = &shape_table();
  }
  explicit ShapeBench(const DefMaker &root) : ShapeBench()
  {
    use_defs(*this, {&root});
  }
  const Profile &profile(int output) const
  {
    UT_CHECK(r.outputs[output].type() == table->find_type(shape::kProfileType));
    return static_cast<const Profile &>(*r.outputs[output].object());
  }
  const Frame &frame(int output) const
  {
    UT_CHECK(r.outputs[output].type() == table->find_type(kFrameType));
    return static_cast<const FrameValue &>(*r.outputs[output].object()).frame;
  }
};

/** `a 0,0 b 4,0 c 4,3 | d 1,1 ...`: the corners by ring. */
inline std::string corners_text(const Profile &p)
{
  string out;
  for (int i = 0; i < p.size(); i++) {
    append(out, i == 0 ? "" : i == p.start(p.ring(i)) ? " | " : " ");
    append(out, p.key(i));
    append(out, " ");
    append_float(out, p.x(i));
    append(out, ",");
    append_float(out, p.y(i));
  }
  return out.c_str();
}

} // namespace ubertopo::test
