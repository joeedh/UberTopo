/* The type `section`: its corners as a collection, the checks, and the TypeFns. */

#include "ubertopo/shape/profile/section.h"

#include "ubertopo/shape/units.h"

#include <algorithm>

namespace ubertopo::shape {

using namespace proc;

Hash128 section_corner_draw_key(std::string_view key)
{
  return ident::derive(ident::tag::ProcDraw, "section corner", key);
}

/* ---- The value ---- */

static Collection corner_table(const Vector<SectionCorner> &corners, bool closed)
{
  const int size = int(corners.size());
  Rows rows(size);
  CellsBuilder key(CellType::String, size), side(CellType::Bool, size), name(CellType::String, size);
  CellsBuilder x(CellType::Float, size), y(CellType::Float, size);
  for (int i = 0; i < size; i++) {
    const SectionCorner &c = corners[i];
    rows.add(c.id, section_corner_draw_key(view(c.key)));
    key.add_text(view(c.key));
    side.add_bool(closed || i + 1 < size);
    x.add_float(c.x);
    y.add_float(c.y);
    name.add_text(view(c.name));
  }
  string why;
  Collection out(std::move(rows));
  out.set("key", key.finish(why));
  out.set("side", side.finish(why));
  out.set("x", x.finish(why));
  out.set("y", y.finish(why));
  out.set("class", name.finish(why));
  return out;
}

Section::Section(const Vector<SectionCorner> &corners, bool closed)
    : corners_(corner_table(corners, closed)), key_(corners_.find("key")), side_(corners_.find("side")),
      x_(corners_.find("x")), y_(corners_.find("y")), name_(corners_.find("class"))
{
}

int64_t Section::bytes() const
{
  /* the collection says what its own block would take, but it is part of this one */
  return corners_.bytes() + int64_t(sizeof(Section) - sizeof(Collection));
}

/* ---- The checks ---- */

ObjectPtr make_section(Vector<SectionCorner> corners, bool closed, string &why)
{
  const int size = int(corners.size());
  if (size < (closed ? 3 : 2)) {
    why = closed ? "a closed section needs at least three corners" : "a section needs at least two corners";
    return ObjectPtr();
  }
  Vector<KeyedCorner> keyed;
  Outline outline;
  for (SectionCorner &c : corners) {
    c.x = plain_coordinate(c.x);
    c.y = plain_coordinate(c.y);
    keyed.append(KeyedCorner{view(c.key), c.x, c.y});
    outline.points.append(OutlinePoint(c.x, c.y, 0));
  }
  if (!check_keys(keyed, kMaxSectionCorners, why)) {
    return ObjectPtr();
  }
  outline.starts.append(0);
  outline.starts.append(size);
  outline.closed = closed;
  /* 5.01 - 5.0 is a little less than 0.01, and is meant to be 1 cm */
  const OutlineFault fault = check_outline(outline, kLeastLength - kNearly);
  if (fault.kind != OutlineFault::None) {
    why = outline_fault_text(fault, keyed, outline);
    return ObjectPtr();
  }
  return make_object(Section(corners, closed));
}

bool runs_left(const Section &section)
{
  Outline outline;
  for (int i = 0; i < section.size(); i++) {
    outline.points.append(OutlinePoint(section.x(i), section.y(i), 0));
  }
  outline.starts.append(0);
  outline.starts.append(section.size());
  return runs_left(outline, 0);
}

/* ---- The functions ---- */

static const Section &as_section(const Object &v)
{
  return static_cast<const Section &>(v);
}

/* The corners of a table that has the form of corner_table(). */
static bool read_corners(const Collection &table, Vector<SectionCorner> &out, bool &closed, string &why)
{
  const Cells *key = table.find("key"), *side = table.find("side"), *name = table.find("class");
  const Cells *x = table.find("x"), *y = table.find("y");
  const auto has = [](const Cells *c, CellType type) { return c && c->type() == type; };
  if (table.columns().size() != 5 || !has(key, CellType::String) || !has(side, CellType::Bool) ||
      !has(name, CellType::String) || !has(x, CellType::Float) || !has(y, CellType::Float))
  {
    why = "a section has other columns than class, key, side, x and y";
    return false;
  }
  const int size = table.size();
  for (int i = 0; i < size; i++) {
    SectionCorner c{make_string(key->text(i)), (*table.ids())[i], x->number(i), y->number(i),
                    make_string(name->text(i))};
    if (!side->boolean(i) && i + 1 < size) {
      why = "a section has no side after the corner ";
      append_excerpt(why, view(c.key));
      append(why, ", which isn't its last one");
      return false;
    }
    if (!((*table.draw_keys())[i] == section_corner_draw_key(view(c.key)))) {
      why = "the draw key of a corner doesn't follow from its key";
      return false;
    }
    if (!is_plain_coordinate(c.x) || !is_plain_coordinate(c.y)) {
      why = "a coordinate isn't in its one form";
      return false;
    }
    closed = side->boolean(i);
    out.append(std::move(c));
  }
  return true;
}

static ObjectPtr read_section(const ReadContext &from, std::string_view bytes, string &why)
{
  const ObjectPtr table = coll_fns().read(from, bytes, why);
  Vector<SectionCorner> corners;
  bool closed = false;
  if (!table || !read_corners(static_cast<const Collection &>(*table), corners, closed, why)) {
    return ObjectPtr();
  }
  return make_section(std::move(corners), closed, why);
}

static ObjectPtr rename_section(const Object &v, const IdMap &map, string &)
{
  const Section &s = as_section(v);
  Vector<SectionCorner> corners;
  for (int i = 0; i < s.size(); i++) {
    corners.append(SectionCorner{make_string(s.key(i)), map(s.id(i)), s.x(i), s.y(i), make_string(s.name(i))});
  }
  return make_object(Section(corners, s.closed()));
}

/* Everything in a section is in its table of corners. */
TypeFns section_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) { coll_fns().hash(as_section(v).corners(), h); };
  f.ids = [](const Object &v, IdList &out) { coll_fns().ids(as_section(v).corners(), out); };
  f.rename = rename_section;
  f.write = [](const Object &v, string &out) { coll_fns().write(as_section(v).corners(), out); };
  f.read = read_section;
  f.bytes = [](const Object &v) { return as_section(v).bytes(); };
  f.parts = [](const Object &v, Vector<Part> &out) { coll_fns().parts(as_section(v).corners(), out); };
  return f;
}

} // namespace ubertopo::shape
