/* The type `profile`: its corners as a collection, the checks, and the TypeFns. */

#include "ubertopo/shape/profile.h"

#include "ubertopo/proc/bytes.h"
#include "ubertopo/shape/units.h"

#include "litestl/util/set.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

Hash128 corner_draw_key(std::string_view key)
{
  return ident::derive(ident::tag::ProcDraw, "corner", key);
}

/* ---- The value ---- */

static Collection corner_table(const Vector<Corner> &corners)
{
  const int size = int(corners.size());
  Rows rows(size);
  CellsBuilder key(CellType::String, size), ring(CellType::Int, size);
  CellsBuilder x(CellType::Float, size), y(CellType::Float, size);
  for (const Corner &c : corners) {
    rows.add(c.id, corner_draw_key(view(c.key)));
    key.add_text(view(c.key));
    ring.add_int(c.ring);
    x.add_float(c.x);
    y.add_float(c.y);
  }
  string why;
  Collection out(std::move(rows));
  out.set("key", key.finish(why));
  out.set("ring", ring.finish(why));
  out.set("x", x.finish(why));
  out.set("y", y.finish(why));
  return out;
}

Profile::Profile(const Vector<Corner> &corners)
    : corners_(corner_table(corners)), key_(corners_.find("key")), ring_(corners_.find("ring")),
      x_(corners_.find("x")), y_(corners_.find("y"))
{
  for (int i = 0; i < int(corners.size()); i++) {
    if (i == 0 || corners[i].ring != corners[i - 1].ring) {
      starts_.append(i);
    }
  }
  starts_.append(int(corners.size()));
}

int64_t Profile::bytes() const
{
  /* the collection says what its own block would take, but it is part of this one */
  return corners_.bytes() + int64_t(sizeof(Profile) - sizeof(Collection)) + heap_bytes(starts_);
}

/* ---- The checks ---- */

static Outline outline_of(const Vector<Corner> &corners)
{
  Outline out;
  for (int i = 0; i < int(corners.size()); i++) {
    if (i == 0 || corners[i].ring != corners[i - 1].ring) {
      out.starts.append(i);
    }
    out.points.append(OutlinePoint(corners[i].x, corners[i].y, 0));
  }
  out.starts.append(int(corners.size()));
  return out;
}

static void append_key(string &out, const Corner &c)
{
  append_excerpt(out, view(c.key));
}

static string fault_text(const OutlineFault &fault, const Vector<Corner> &corners, const Outline &outline)
{
  /* the side that starts at a corner */
  const auto side = [&](string &out, int from) {
    const int ring = int(corners[from].ring);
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

/* Keys and coordinates. */
static bool check_corners(const Vector<Corner> &corners, string &why)
{
  if (int(corners.size()) > kMaxCorners) {
    why = "it has more than 4096 corners";
    return false;
  }
  litestl::util::Set<Hash128> keys;
  for (const Corner &c : corners) {
    if (c.key.size() == 0) {
      why = "a corner has an empty key";
      return false;
    }
    if (!keys.add(corner_draw_key(view(c.key)))) {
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

/* A coordinate in the one form that a profile has: a size that the predicates take, and no -0. */
static double plain(double v)
{
  geom::CoordTraits<double>::to_input(v);
  return v + 0.0;
}

ObjectPtr make_profile(Vector<Corner> corners, string &why)
{
  for (Corner &c : corners) {
    c.x = plain(c.x);
    c.y = plain(c.y);
  }
  if (!check_corners(corners, why)) {
    return ObjectPtr();
  }
  const Outline outline = outline_of(corners);
  /* 5.01 - 5.0 is a little less than 0.01, and is meant to be 1 cm */
  const OutlineFault fault = check_outline(outline, kLeastLength - kNearly);
  if (fault.kind != OutlineFault::None) {
    why = fault_text(fault, corners, outline);
    return ObjectPtr();
  }
  for (int ring = 0; ring < outline.rings(); ring++) {
    if (runs_left(outline, ring) != (ring == 0)) {
      std::reverse(corners.begin() + outline.starts[ring] + 1, corners.begin() + outline.starts[ring + 1]);
    }
  }
  return make_object(Profile(corners));
}

/* ---- The functions ---- */

static const Profile &as_profile(const Object &v)
{
  return static_cast<const Profile &>(v);
}

/* The corners of a table that has the form of corner_table(). */
static bool read_corners(const Collection &table, Vector<Corner> &out, string &why)
{
  const Cells *key = table.find("key"), *ring = table.find("ring"), *x = table.find("x"), *y = table.find("y");
  if (table.columns().size() != 4 || !key || key->type() != CellType::String || !ring ||
      ring->type() != CellType::Int || !x || x->type() != CellType::Float || !y || y->type() != CellType::Float)
  {
    why = "a profile has other columns than key, ring, x and y";
    return false;
  }
  for (int i = 0; i < table.size(); i++) {
    Corner c{make_string(key->text(i)), (*table.ids())[i], x->number(i), y->number(i), ring->whole(i)};
    const int64_t last = i > 0 ? out.last().ring : -1;
    if (c.ring != last + 1 && (i == 0 || c.ring != last)) {
      why = "the rings of a profile aren't numbered one after the other";
      return false;
    }
    if (!((*table.draw_keys())[i] == corner_draw_key(view(c.key)))) {
      why = "the draw key of a corner doesn't follow from its key";
      return false;
    }
    const double v[2] = {c.x, c.y};
    if (std::any_of(v, v + 2, [](double n) { return plain(n) != n || (n == 0 && std::signbit(n)); })) {
      why = "a coordinate isn't in its one form";
      return false;
    }
    out.append(std::move(c));
  }
  return true;
}

static ObjectPtr read_profile(const ReadContext &from, std::string_view bytes, string &why)
{
  const ObjectPtr table = coll_fns().read(from, bytes, why);
  Vector<Corner> corners;
  if (!table || !read_corners(static_cast<const Collection &>(*table), corners, why) || !check_corners(corners, why)) {
    return ObjectPtr();
  }
  if (corners.size() == 0) {
    why = "a profile has no corners";
    return ObjectPtr();
  }
  /* half of what profile.make asks for, as frame.fit moves corners by a tenth of a step */
  const Outline outline = outline_of(corners);
  const OutlineFault fault = check_outline(outline, kLeastLength / 2);
  if (fault.kind != OutlineFault::None) {
    why = fault_text(fault, corners, outline);
    return ObjectPtr();
  }
  for (int ring = 0; ring < outline.rings(); ring++) {
    if (runs_left(outline, ring) != (ring == 0)) {
      why = "a ring of a profile runs the wrong way";
      return ObjectPtr();
    }
  }
  return make_object(Profile(corners));
}

static ObjectPtr rename_profile(const Object &v, const IdMap &map, string &)
{
  const Profile &p = as_profile(v);
  Vector<Corner> corners;
  for (int i = 0; i < p.size(); i++) {
    corners.append(Corner{make_string(p.key(i)), map(p.id(i)), p.x(i), p.y(i), p.ring(i)});
  }
  return make_object(Profile(corners));
}

/* Everything in a profile is in its table of corners. */
TypeFns profile_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) { coll_fns().hash(as_profile(v).corners(), h); };
  f.ids = [](const Object &v, IdList &out) { coll_fns().ids(as_profile(v).corners(), out); };
  f.rename = rename_profile;
  f.write = [](const Object &v, string &out) { coll_fns().write(as_profile(v).corners(), out); };
  f.read = read_profile;
  f.bytes = [](const Object &v) { return as_profile(v).bytes(); };
  f.parts = [](const Object &v, Vector<Part> &out) { coll_fns().parts(as_profile(v).corners(), out); };
  return f;
}

} // namespace ubertopo::shape
