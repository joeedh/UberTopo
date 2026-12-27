/* The type `profile`: its corners as a collection, the checks, and the TypeFns. */

#include "ubertopo/shape/profile/profile.h"

#include "ubertopo/proc/value/bytes.h"
#include "ubertopo/shape/profile/corner_checks.h"
#include "ubertopo/shape/units.h"

#include <algorithm>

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

static Vector<KeyedCorner> keyed(const Vector<Corner> &corners)
{
  Vector<KeyedCorner> out;
  for (const Corner &c : corners) {
    out.append(KeyedCorner{view(c.key), c.x, c.y});
  }
  return out;
}

ObjectPtr make_profile(Vector<Corner> corners, string &why)
{
  for (Corner &c : corners) {
    c.x = plain_coordinate(c.x);
    c.y = plain_coordinate(c.y);
  }
  if (!check_keys(keyed(corners), kMaxCorners, why)) {
    return ObjectPtr();
  }
  const Outline outline = outline_of(corners);
  /* 5.01 - 5.0 is a little less than 0.01, and is meant to be 1 cm */
  const OutlineFault fault = check_outline(outline, kLeastLength - kNearly);
  if (fault.kind != OutlineFault::None) {
    why = outline_fault_text(fault, keyed(corners), outline);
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
    if (!is_plain_coordinate(c.x) || !is_plain_coordinate(c.y)) {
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
  if (!table || !read_corners(static_cast<const Collection &>(*table), corners, why) ||
      !check_keys(keyed(corners), kMaxCorners, why))
  {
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
    why = outline_fault_text(fault, keyed(corners), outline);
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
