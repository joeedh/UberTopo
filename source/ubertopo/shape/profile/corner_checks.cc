#include "ubertopo/shape/profile/corner_checks.h"

#include "ubertopo/ident/id.h"

#include "litestl/util/set.h"

#include <cmath>

namespace ubertopo::shape {

using namespace proc;

double plain_coordinate(double v)
{
  geom::CoordTraits<double>::to_input(v);
  return v + 0.0;
}

bool is_plain_coordinate(double v)
{
  return plain_coordinate(v) == v && !(v == 0 && std::signbit(v));
}

static void append_key(string &out, const KeyedCorner &c)
{
  append_excerpt(out, c.key);
}

bool check_keys(const Vector<KeyedCorner> &corners, int most, string &why)
{
  if (int(corners.size()) > most) {
    why = "it has more than ";
    append_int(why, most);
    append(why, " corners");
    return false;
  }
  litestl::util::Set<ident::PersistentId> keys;
  for (const KeyedCorner &c : corners) {
    if (c.key.size() == 0) {
      why = "a corner has an empty key";
      return false;
    }
    if (!keys.add(ident::derive(ident::tag::ProcKey, c.key))) {
      why = "two corners have the key ";
      append_key(why, c);
      return false;
    }
    if (!(std::fabs(c.x) <= kMaxCoordinate && std::fabs(c.y) <= kMaxCoordinate)) {
      why = "the corner ";
      append_key(why, c);
      append(why, " is more than 67108864 m from the origin");
      return false;
    }
  }
  return true;
}

string outline_fault_text(const OutlineFault &fault, const Vector<KeyedCorner> &corners, const Outline &outline)
{
  /* the side that starts at a corner */
  const auto side = [&](string &out, int from) {
    int ring = 0;
    while (outline.starts[ring + 1] <= from) {
      ring++;
    }
    append(out, "the side from ");
    append_key(out, corners[from]);
    append(out, " to ");
    append_key(out, corners[from + 1 < outline.starts[ring + 1] ? from + 1 : outline.starts[ring]]);
  };
  const auto hole = [&](string &out, int ring) {
    append(out, "the hole with the corner ");
    append_key(out, corners[outline.starts[ring]]);
  };
  const auto metres = [&](string &out) {
    append_float(out, fault.distance);
    append(out, " m");
  };
  string out;
  switch (fault.kind) {
  case OutlineFault::None:
    break;
  case OutlineFault::FewCorners:
    if (fault.a == 0) {
      append(out, "the outer ring");
    }
    else {
      hole(out, fault.a);
    }
    append(out, " has fewer than three corners");
    break;
  case OutlineFault::ShortSide:
    side(out, fault.a);
    append(out, " is ");
    metres(out);
    append(out, " long, which is less than 1 cm");
    break;
  case OutlineFault::Crossing:
    side(out, fault.a);
    append(out, " and ");
    side(out, fault.b);
    append(out, " cross or touch");
    break;
  case OutlineFault::Close:
    append(out, "the corner ");
    append_key(out, corners[fault.a]);
    append(out, " is ");
    metres(out);
    append(out, " from ");
    side(out, fault.b);
    append(out, ", which is less than 1 cm");
    break;
  case OutlineFault::HoleOutside:
    hole(out, fault.a);
    append(out, " isn't inside the outer ring");
    break;
  case OutlineFault::HoleInHole:
    hole(out, fault.a);
    append(out, " is inside ");
    hole(out, fault.b);
    break;
  }
  return out;
}

} // namespace ubertopo::shape
