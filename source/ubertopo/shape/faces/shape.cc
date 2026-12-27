/* The type `shape`: its parts, the checks, and the TypeFns. */

#include "ubertopo/shape/faces/shape.h"

#include "ubertopo/proc/value/bytes.h"

#include "litestl/io/bytes.h"
#include "litestl/util/set.h"

namespace ubertopo::shape {

using namespace proc;
using litestl::io::ByteReader;
using litestl::io::ByteWriter;

/* ---- The parts ---- */

Places::Places(Vector<StepPoint, 1> points) : points_(std::move(points))
{
  Hasher128 h(ident::tag::ProcColumn);
  h.u64(points_.size());
  for (const StepPoint &p : points_) {
    h.u64(uint64_t(uint32_t(p.x)) << 32 | uint32_t(p.y)).u64(uint32_t(p.z));
  }
  hash_ = h.finish();
}

int64_t Places::bytes() const
{
  return kBlockBytes + int64_t(sizeof(Places)) + heap_bytes(points_);
}

Loops::Loops()
{
  starts_.append(0);
  faces_.append(0);
}

void Loops::add_face()
{
  faces_.append(loops());
}

void Loops::add_loop(const int *points, int count)
{
  for (int i = 0; i < count; i++) {
    corners_.append(points[i]);
  }
  starts_.append(corners());
  faces_.last()++;
}

void Loops::finish()
{
  Hasher128 h(ident::tag::ProcColumn);
  for (const Vector<int, 1> *list : {&corners_, &starts_, &faces_}) {
    h.u64(list->size());
    for (const int v : *list) {
      h.u64(uint64_t(v));
    }
  }
  hash_ = h.finish();
}

int64_t Loops::bytes() const
{
  return kBlockBytes + int64_t(sizeof(Loops)) + heap_bytes(corners_) + heap_bytes(starts_) + heap_bytes(faces_);
}

/* ---- The value ---- */

template <int kCount>
static void find_columns(const Collection &table, const AgreedColumn (&columns)[kCount], const Cells *(&out)[kCount])
{
  for (int i = 0; i < kCount; i++) {
    const Cells *cells = table.find(columns[i].name);
    out[i] = cells && cells->type() == columns[i].type ? cells : nullptr;
  }
}

Shape::Shape(IdArrayPtr point_ids, PlacesPtr places, LoopsPtr loops, Collection faces, Collection spaces)
    : point_ids_(std::move(point_ids)), places_(std::move(places)), loops_(std::move(loops)),
      faces_(std::move(faces)), spaces_(std::move(spaces))
{
  find_columns(faces_, kFaceColumns, face_cells_);
  find_columns(spaces_, kSpaceColumns, space_cells_);
}

int64_t Shape::bytes() const
{
  /* each table says what its own block would take, but they are parts of this one */
  return faces_.bytes() + spaces_.bytes() - kBlockBytes + int64_t(sizeof(Shape)) - 2 * int64_t(sizeof(Collection));
}

/* ---- Messages ---- */

static void append_storey(string &out, PersistentId storey, int64_t number)
{
  if (!(storey == ident::kNoId)) {
    append(out, " of storey ");
    append_int(out, number);
  }
}

void append_face(string &out, const Shape &s, int face)
{
  append(out, "the face ");
  if (s.face_class(face).size() > 0) {
    append_excerpt(out, s.face_class(face));
    append(out, " ");
  }
  if (s.corner(face).size() > 0) {
    append(out, "at the corner ");
    append_excerpt(out, s.corner(face));
    append(out, " ");
  }
  const Cells *side = s.faces().find(kSideColumn);
  if (side && side->type() == CellType::String && side->text(face).size() > 0) {
    append(out, "of the side ");
    append_excerpt(out, side->text(face));
    append(out, " ");
  }
  out = make_string(view(out).substr(0, out.size() - 1));
  append_storey(out, (*s.face_cells(FaceColumn::Storey)->refs())[face], s.number(face));
  append(out, " (row ");
  append_int(out, face);
  append(out, ")");
}

void append_space(string &out, const Shape &s, int space)
{
  const std::string_view name = s.space_cells(SpaceColumn::Class)->text(space);
  append(out, "the space");
  if (name != "storey") {
    append(out, " ");
    append_excerpt(out, name);
  }
  append_storey(out, (*s.space_cells(SpaceColumn::Storey)->refs())[space],
                s.space_cells(SpaceColumn::Number)->whole(space));
}

Shape with_column(const Shape &s, std::string_view name, CellsPtr cells)
{
  Collection faces = s.faces();
  faces.set(name, std::move(cells));
  return Shape(s.point_ids(), s.places(), s.loops(), std::move(faces), s.spaces());
}

/* ---- The checks ---- */

template <int kCount>
static bool has_columns(const Cells *const (&cells)[kCount], const AgreedColumn (&columns)[kCount], const char *table,
                        string &why)
{
  for (int i = 0; i < kCount; i++) {
    if (!cells[i]) {
      why = string("the table of ") + table + " has no column ";
      append_excerpt(why, columns[i].name);
      append(why, " with values of the type ");
      append(why, cell_type_name(columns[i].type));
      return false;
    }
  }
  return true;
}

static bool check_points(const Shape &s, string &why)
{
  const Places &places = *s.places();
  if (s.point_ids()->size() != places.size()) {
    why = "a shape has another number of points than of their ids";
    return false;
  }
  Vector<uint8_t, 1> used;
  used.resize(size_t(places.size()));
  std::fill(used.begin(), used.end(), uint8_t(0));
  for (int loop = 0; loop < s.loops()->loops(); loop++) {
    for (int i = 0; i < s.loops()->size(loop); i++) {
      const int point = s.loops()->points(loop)[i];
      if (point < 0 || point >= places.size()) {
        why = "a loop has a point that isn't there";
        return false;
      }
      used[point] = 1;
    }
  }
  litestl::util::Set<Hash128> seen;
  seen.reserve(size_t(places.size()));
  for (int i = 0; i < places.size(); i++) {
    const StepPoint &p = places[i];
    if (!used[i]) {
      why = "a shape has a point that no face uses";
      return false;
    }
    for (const int64_t v : {int64_t(p.x), int64_t(p.y), int64_t(p.z)}) {
      if (v > kMaxSteps || v < -kMaxSteps) {
        why = "a point is more than 8192 m from the origin";
        return false;
      }
    }
    if (!seen.add(ident::derive(ident::tag::ProcKey, p.x, p.y, p.z))) {
      why = "two points of a shape are at one place";
      return false;
    }
  }
  return true;
}

static bool check_faces(const Shape &s, string &why)
{
  const Loops &loops = *s.loops();
  if (loops.faces() != s.faces().size()) {
    why = "a shape has another number of faces than its table has rows";
    return false;
  }
  litestl::util::Set<PersistentId> spaces;
  for (const PersistentId &id : s.spaces().ids()->all()) {
    spaces.add(id);
  }
  for (int face = 0; face < loops.faces(); face++) {
    bool good = loops.loops_of(face) > 0;
    for (int i = 0; i < loops.loops_of(face); i++) {
      good = good && loops.size(loops.first_loop(face) + i) >= 3;
    }
    if (!good) {
      append_face(why, s, face);
      append(why, loops.loops_of(face) > 0 ? " has a loop with fewer than three points" : " has no loop");
      return false;
    }
    for (const int side : {0, 1}) {
      if (!(s.side(face, side) == ident::kNoId) && !spaces.contains(s.side(face, side))) {
        append_face(why, s, face);
        append(why, side == 0 ? " has in front" : " has behind it");
        append(why, " a space that the shape doesn't have");
        return false;
      }
    }
  }
  return true;
}

bool check_shape(const Shape &s, string &why)
{
  why = "";
  const Cells *faces[kFaceColumnCount], *spaces[kSpaceColumnCount];
  find_columns(s.faces(), kFaceColumns, faces);
  find_columns(s.spaces(), kSpaceColumns, spaces);
  return has_columns(faces, kFaceColumns, "faces", why) && has_columns(spaces, kSpaceColumns, "spaces", why) &&
         check_points(s, why) && check_faces(s, why);
}

/* ---- The functions ---- */

static const Shape &as_shape(const Object &v)
{
  return static_cast<const Shape &>(v);
}

/* The points: their number, their ids, their coordinates. The loops: the number of faces, and for each of them that of
 * its loops, and for each loop that of its corners and the corners. Then both tables, each as a string of bytes. */
static void write_shape(const Object &v, string &out)
{
  const Shape &s = as_shape(v);
  const Loops &loops = *s.loops();
  ByteWriter w;
  w.u64(uint64_t(s.places()->size()));
  w.put(s.point_ids()->all().data(), size_t(s.point_ids()->size()) * sizeof(PersistentId));
  for (int i = 0; i < s.places()->size(); i++) {
    const StepPoint &p = (*s.places())[i];
    for (const int32_t c : {p.x, p.y, p.z}) {
      w.u32(uint32_t(c));
    }
  }
  w.u64(uint64_t(loops.faces()));
  for (int face = 0; face < loops.faces(); face++) {
    w.u32(uint32_t(loops.loops_of(face)));
    for (int loop = loops.first_loop(face); loop < loops.first_loop(face + 1); loop++) {
      w.u32(uint32_t(loops.size(loop)));
      for (int i = 0; i < loops.size(loop); i++) {
        w.u32(uint32_t(loops.points(loop)[i]));
      }
    }
  }
  for (const Collection *table : {&s.faces(), &s.spaces()}) {
    string bytes;
    coll_fns().write(*table, bytes);
    w.str(view(bytes));
  }
  append(out, std::string_view(reinterpret_cast<const char *>(w.data()), w.size()));
}

/* Whether the bytes that are left are enough for @p count things that take at least @p each, so that no more is
 * allocated than the bytes could be worth. */
static bool is_count(const ByteReader &r, uint64_t count, size_t each, string &why)
{
  if (r.failed() || count > uint64_t(kMaxRows) || count > r.remaining() / each) {
    why = "a shape has fewer bytes than its points and loops need";
    return false;
  }
  return true;
}

static bool read_points(ByteReader &r, IdArrayPtr &ids, PlacesPtr &places, string &why)
{
  const uint64_t count = r.u64();
  if (!is_count(r, count, sizeof(PersistentId) + 3 * 4, why)) {
    return false;
  }
  Vector<PersistentId, 1> names;
  names.reserve_exact(size_t(count));
  for (uint64_t i = 0; i < count; i++) {
    PersistentId id;
    r.get(&id, sizeof(id));
    names.append(id);
  }
  Vector<StepPoint, 1> points;
  points.reserve_exact(size_t(count));
  for (uint64_t i = 0; i < count; i++) {
    StepPoint p;
    p.x = int32_t(r.u32());
    p.y = int32_t(r.u32());
    p.z = int32_t(r.u32());
    points.append(p);
  }
  ids = make_ids(std::move(names));
  places = PlacesPtr(litestl::alloc::New<Places>("proc object", std::move(points)));
  return true;
}

static bool read_loops(ByteReader &r, LoopsPtr &out, string &why)
{
  const uint64_t faces = r.u64();
  if (!is_count(r, faces, 4, why)) {
    return false;
  }
  Loops loops;
  for (uint64_t face = 0; face < faces; face++) {
    const uint32_t count = r.u32();
    if (!is_count(r, count, 4, why)) {
      return false;
    }
    loops.add_face();
    for (uint32_t loop = 0; loop < count; loop++) {
      const uint32_t size = r.u32();
      if (!is_count(r, size, 4, why)) {
        return false;
      }
      Vector<int> points;
      for (uint32_t i = 0; i < size; i++) {
        points.append(int(r.u32())); /* check_shape() refuses a number that no point has */
      }
      loops.add_loop(points.data(), int(size));
    }
  }
  loops.finish();
  out = LoopsPtr(litestl::alloc::New<Loops>("proc object", std::move(loops)));
  return true;
}

static ObjectPtr read_shape(const ReadContext &from, std::string_view bytes, string &why)
{
  ByteReader r(bytes.data(), bytes.size());
  IdArrayPtr ids;
  PlacesPtr places;
  LoopsPtr loops;
  if (!read_points(r, ids, places, why) || !read_loops(r, loops, why)) {
    return ObjectPtr();
  }
  ObjectPtr tables[2];
  for (ObjectPtr &table : tables) {
    const std::string_view text = r.str();
    if (r.failed()) {
      why = "a table of a shape goes beyond the end";
      return ObjectPtr();
    }
    table = coll_fns().read(from, text, why);
    if (!table) {
      return ObjectPtr();
    }
  }
  if (!r.at_end()) {
    why = "bytes are left over";
    return ObjectPtr();
  }
  Shape s(std::move(ids), std::move(places), std::move(loops), static_cast<const Collection &>(*tables[0]),
          static_cast<const Collection &>(*tables[1]));
  litestl::util::Set<PersistentId> seen;
  for (const IdArrayPtr &list : {s.point_ids(), s.faces().ids(), s.spaces().ids()}) {
    for (const PersistentId &id : list->all()) {
      if (id == ident::kNoId || !seen.add(id)) {
        why = id == ident::kNoId ? "a point of a shape has no id" : "two elements of a shape have one id";
        return ObjectPtr();
      }
    }
  }
  return check_shape(s, why) ? make_object(std::move(s)) : ObjectPtr();
}

static ObjectPtr rename_shape(const Object &v, const IdMap &map, string &why)
{
  const Shape &s = as_shape(v);
  Vector<PersistentId, 1> ids;
  ids.reserve_exact(size_t(s.point_ids()->size()));
  for (const PersistentId &id : s.point_ids()->all()) {
    ids.append(map(id));
  }
  const ObjectPtr faces = coll_fns().rename(s.faces(), map, why);
  const ObjectPtr spaces = faces ? coll_fns().rename(s.spaces(), map, why) : ObjectPtr();
  if (!spaces) {
    return ObjectPtr();
  }
  return make_object(Shape(make_ids(std::move(ids)), s.places(), s.loops(), static_cast<const Collection &>(*faces),
                           static_cast<const Collection &>(*spaces)));
}

template <typename T> static Part part_of(const T &object)
{
  return Part{&object, [](const Object &v) { return static_cast<const T &>(v).bytes(); }};
}

TypeFns shape_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) {
    const Shape &s = as_shape(v);
    h.h128(s.point_ids()->hash()).h128(s.places()->hash()).h128(s.loops()->hash());
    coll_fns().hash(s.faces(), h);
    coll_fns().hash(s.spaces(), h);
  };
  f.ids = [](const Object &v, IdList &out) {
    const Shape &s = as_shape(v);
    for (const PersistentId &id : s.point_ids()->all()) {
      out.element(id);
    }
    coll_fns().ids(s.faces(), out);
    coll_fns().ids(s.spaces(), out);
  };
  f.rename = rename_shape;
  f.write = write_shape;
  f.read = read_shape;
  f.bytes = [](const Object &v) { return as_shape(v).bytes(); };
  f.parts = [](const Object &v, Vector<Part> &out) {
    const Shape &s = as_shape(v);
    out.append(part_of(*s.point_ids()));
    out.append(part_of(*s.places()));
    out.append(part_of(*s.loops()));
    coll_fns().parts(s.faces(), out);
    coll_fns().parts(s.spaces(), out);
  };
  return f;
}

} // namespace ubertopo::shape
