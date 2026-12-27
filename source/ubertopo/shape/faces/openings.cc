/* face.openings: holes in the walls of a shape, with panes and reveals
 * (docs/plans/2026-12-24-simple-building/ops.md). openings_check.cc has the comparisons. */

#include "ubertopo/shape/faces/openings.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/faces/shape_maker.h"
#include "ubertopo/shape/faces/shape_ops.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

namespace {

/* The inputs. */
constexpr int kShape = 0, kOpenings = 1, kDepth = 2;

/* The sides of an opening, seen from the front, in the order of its corners: side i goes from corner i to the next. The
 * ids and draw keys of the reveals are made from these names. */
constexpr const char *kSides[4] = {"bottom", "right", "top", "left"};

/* What an open opening does to the spaces: those that it joins become one. */
class Rooms {
public:
  explicit Rooms(const IdArray &spaces) : spaces_(spaces)
  {
    into_.append(0); /* the outside; space i of the table has the number i + 1 */
    for (int i = 0; i < spaces.size(); i++) {
      into_.append(i + 1);
      number_.add(spaces[i], i + 1);
    }
  }
  /* The outside takes the place of all spaces that it is joined with, and otherwise the first one in the table does.
   * So the result doesn't depend on the order of the openings. */
  void join(PersistentId a, PersistentId b)
  {
    const int x = root(number(a)), y = root(number(b));
    into_[std::max(x, y)] = std::min(x, y);
  }
  PersistentId now(PersistentId space) const
  {
    const int at = root(number(space));
    return at == 0 ? PersistentId() : spaces_[at - 1];
  }

private:
  int number(PersistentId space) const
  {
    const int *at = number_.lookup_ptr(space);
    return at ? *at : 0;
  }
  int root(int at) const
  {
    while (into_[at] != at) {
      at = into_[at];
    }
    return at;
  }
  const IdArray &spaces_;
  litestl::util::Map<PersistentId, int> number_;
  Vector<int> into_;
};

struct Cut {
  OpCall &call;
  const Shape &s;
  const Collection &table;
  /* the table's columns; the last three may be missing */
  const Cells *wall = nullptr, *x = nullptr, *y = nullptr, *width = nullptr, *height = nullptr;
  const Cells *name = nullptr, *material = nullptr, *open = nullptr;
  double depth = 0; /* in steps */
  Vector<WallFrame> walls;
  Vector<Opening> openings; /* by row */

  string says(int row) const;
  void fail(string message, int input = kOpenings)
  {
    call.fail(std::move(message), input);
  }
  bool read_depth();
  bool read_columns();
  bool read_row(int row, int wall_number, bool check);
  bool read_rows(bool check);
  bool place(int row);
  bool check_distances();
  bool is_open(int row) const
  {
    return open && open->boolean(row);
  }
  void cut_one(ShapeMaker &maker, int row, FaceLoops &wall_loops);
  void open_rooms(ShapeMaker &maker) const;
  void run();
};

} // namespace

bool find_wall(const Shape &s, int face, WallFrame &out)
{
  const Loops &loops = *s.loops();
  const int loop = loops.first_loop(face);
  if (loops.size(loop) != 4) {
    return false;
  }
  for (int i = 0; i < 4; i++) {
    const auto corner = [&](int c) { return (*s.places())[loops.points(loop)[(i + c) % 4]]; };
    const StepPoint a = corner(0), b = corner(1), c = corner(2), d = corner(3);
    if (a.z == b.z && c.z == d.z && a.z < d.z && a.x == d.x && a.y == d.y && b.x == c.x && b.y == c.y) {
      const double x = double(b.x) - a.x, y = double(b.y) - a.y;
      out.face = face;
      out.x = a.x;
      out.y = a.y;
      out.low = a.z;
      out.high = d.z;
      out.length = std::sqrt(x * x + y * y);
      if (out.length == 0) {
        return false;
      }
      out.along[0] = x / out.length;
      out.along[1] = y / out.length;
      out.inward[0] = -out.along[1];
      out.inward[1] = out.along[0];
      return true;
    }
  }
  return false;
}

/* ---- Messages ---- */

/* A length for people, in tenths of a millimetre. */
static void append_metres(string &out, double metres)
{
  append_float(out, std::floor(metres * 10000 + 0.5) / 10000);
  append(out, " m");
}

/* `face.openings: the opening in row 3 (id 0123…) of the face "wall" at the corner "a" of storey 2 (row 7) ` */
string Cut::says(int row) const
{
  string out = op_says(call) + "the opening in ";
  append_row(out, *table.ids(), row);
  append(out, " of ");
  append_face(out, s, walls[openings[row].wall].face);
  append(out, " ");
  return out;
}

/* ---- Reading ---- */

bool Cut::read_depth()
{
  const double metres = call.number(kDepth);
  if (metres != 0 && !(metres >= kLeastLength)) {
    string message = op_says(call) + "the depth is ";
    append_float(message, metres);
    append(message, " m, but it has to be at least 0.01 m, or 0 for panes in the plane of the wall");
    fail(std::move(message), kDepth);
    return false;
  }
  depth = metres * 0x1p13;
  return true;
}

bool Cut::read_columns()
{
  wall = typed_column(call, kOpenings, "wall", CellType::Ref);
  const auto numbers = [&](const char *column, const Cells *&out) {
    out = number_column(call, kOpenings, column);
    return out != nullptr;
  };
  if (!wall || !numbers("x", x) || !numbers("y", y) || !numbers("width", width) || !numbers("height", height)) {
    return false;
  }
  const auto maybe = [&](const char *column, CellType type, const Cells *&out) {
    if (table.find(column)) {
      out = typed_column(call, kOpenings, column, type);
      return out != nullptr;
    }
    return true;
  };
  return maybe("class", CellType::String, name) && maybe("material", CellType::String, material) &&
         maybe("open", CellType::Bool, open);
}

/* The corners on the grid. False if one is too far away for a shape. */
bool Cut::place(int row)
{
  Opening &o = openings[row];
  const WallFrame &w = walls[o.wall];
  const double along[4] = {o.left, o.right, o.right, o.left}, in[4] = {0, 0, depth, depth};
  for (int c = 0; c < 4; c++) {
    const double at[2] = {std::floor(w.x + w.along[0] * along[c] + w.inward[0] * in[c] + 0.5),
                          std::floor(w.y + w.along[1] * along[c] + w.inward[1] * in[c] + 0.5)};
    for (const double v : at) {
      if (!(v >= -double(kMaxSteps) && v <= double(kMaxSteps))) {
        return false;
      }
    }
    o.x[c] = int32_t(at[0]);
    o.y[c] = int32_t(at[1]);
  }
  o.bottom = int32_t(std::floor(w.low + o.low + 0.5));
  o.top = int32_t(std::floor(w.low + o.high + 0.5));
  return true;
}

bool Cut::read_row(int row, int wall_number, bool check)
{
  const double w = width->as_float(row), h = height->as_float(row);
  Opening o;
  o.wall = wall_number;
  o.left = (x->as_float(row) - w / 2) * 0x1p13;
  o.right = (x->as_float(row) + w / 2) * 0x1p13;
  o.low = y->as_float(row) * 0x1p13;
  o.high = (y->as_float(row) + h) * 0x1p13;
  openings.append(o);
  for (const bool is_width : {true, false}) {
    const double size = is_width ? w : h;
    if (!(size >= kLeastLength)) {
      string message = says(row) + (is_width ? "has the width " : "has the height ");
      append_float(message, size);
      append(message, ", but it has to be at least 0.01 m");
      fail(std::move(message));
      return false;
    }
  }
  const WallFrame &frame = walls[wall_number];
  const double gaps[4] = {o.low, frame.length - o.right, double(frame.high) - frame.low - o.high, o.left};
  for (int side = 0; check && side < 4; side++) {
    if (!(gaps[side] >= kLeastGap * 0x1p13 - kGapSlack)) {
      string message = says(row);
      append(message, gaps[side] < 0 ? "reaches over the " : "is too close to the ");
      append(message, kSides[side]);
      append(message, " edge: ");
      append_metres(message, std::fabs(gaps[side]) * kStep);
      append(message, gaps[side] < 0 ? " beyond it, but it has to stay 0.02 m inside"
                                     : ", but it has to be at least 0.02 m away");
      fail(std::move(message));
      return false;
    }
  }
  if (!place(row)) {
    string message = says(row) + "has a pane more than 8192 m from the origin, with the depth ";
    append_metres(message, depth * kStep);
    fail(std::move(message), kDepth);
    return false;
  }
  return true;
}

bool Cut::read_rows(bool check)
{
  const RowMap face_of = match_rows(*wall->refs(), *s.faces().ids());
  if (face_of.missing >= 0) {
    fail_row(call, *table.ids(), face_of.missing, "of the openings has a wall that isn't a face of the shape",
             kOpenings);
    return false;
  }
  Vector<int, 1> wall_of; /* by face, or -1 */
  wall_of.resize(size_t(s.faces().size()));
  std::fill(wall_of.begin(), wall_of.end(), -1);
  for (int row = 0; row < table.size(); row++) {
    const int face = face_of[row];
    if (wall_of[face] < 0) {
      WallFrame frame;
      if (!find_wall(s, face, frame)) {
        string message = op_says(call) + "the opening in ";
        append_row(message, *table.ids(), row);
        append(message, " is in ");
        append_face(message, s, face);
        append(message, ", which isn't an upright rectangle");
        fail(std::move(message));
        return false;
      }
      wall_of[face] = int(walls.size());
      walls.append(frame);
    }
    if (!read_row(row, wall_of[face], check)) {
      return false;
    }
  }
  return true;
}

/* ---- The checks between openings and with the shape ---- */

bool Cut::check_distances()
{
  OpeningClash clash;
  if (find_close(s, walls, openings, clash)) {
    string message = says(clash.opening);
    if (clash.distance == 0) {
      append(message, "overlaps ");
    }
    else {
      append(message, "is only ");
      append_metres(message, clash.distance * kStep);
      append(message, " from ");
    }
    if (clash.other >= 0) {
      append(message, "the one in ");
      append_row(message, *table.ids(), clash.other);
    }
    else {
      append(message, "a hole that the wall has already");
    }
    append(message, "; there have to be 0.02 m between them");
    fail(std::move(message));
    return false;
  }
  if (find_meeting(s, walls, openings, clash)) {
    string message = says(clash.opening) + "has a pane or reveals that meet ";
    if (clash.other >= 0) {
      append(message, "those of the opening in ");
      append_row(message, *table.ids(), clash.other);
      append(message, " of ");
      append_face(message, s, walls[openings[clash.other].wall].face);
    }
    else {
      append_face(message, s, clash.face);
    }
    append(message, ", with the depth ");
    append_metres(message, depth * kStep);
    fail(std::move(message));
    return false;
  }
  return true;
}

/* ---- Cutting ---- */

/* The hole runs the other way round than the outer loop of the wall, and the pane the same way. A reveal's front is
 * towards the inside of the hole, so it has the same spaces in front and behind as the wall. */
void Cut::cut_one(ShapeMaker &maker, int row, FaceLoops &wall_loops)
{
  const Opening &o = openings[row];
  const PersistentId id = (*table.ids())[row];
  const Hash128 draw_key = (*table.draw_keys())[row];
  constexpr int kPlan[4] = {0, 1, 1, 0}; /* by corner: left or right */
  int front[4], back[4];
  for (int c = 0; c < 4; c++) {
    const int32_t z = c < 2 ? o.bottom : o.top;
    const int near = kPlan[c], far = 3 - near;
    front[c] = maker.point(call.make_id("front", id, c), StepPoint{o.x[near], o.y[near], z});
    back[c] = depth == 0 ? front[c] : maker.point(call.make_id("back", id, c), StepPoint{o.x[far], o.y[far], z});
  }
  const auto loop_of = [](int a, int b, int c, int d) {
    Vector<int> loop;
    for (const int point : {a, b, c, d}) {
      loop.append(point);
    }
    return loop;
  };
  wall_loops.append(loop_of(front[0], front[3], front[2], front[1]));

  const int face = walls[o.wall].face;
  const auto add = [&](PersistentId face_id, Hash128 key, FaceValues values, Vector<int> loop) {
    FaceLoops loops;
    loops.append(std::move(loop));
    maker.add_face(face_id, key, std::move(values), std::move(loops));
  };
  FaceValues values = maker.values(face); /* the storey, its number, the corner and the spaces stay */
  values.thickness = 0;
  if (!is_open(row)) {
    FaceValues pane = values;
    pane.name = name && name->text(row).size() > 0 ? make_string(name->text(row)) : string("pane");
    pane.material = material ? make_string(material->text(row)) : string();
    pane.fills = true;
    add(call.make_id("pane", id), ident::derive(ident::tag::ProcDraw, "pane", draw_key), std::move(pane),
        loop_of(back[0], back[1], back[2], back[3]));
  }
  values.name = "reveal";
  values.fills = false;
  for (int side = 0; depth > 0 && side < 4; side++) {
    const int next = (side + 1) % 4;
    add(call.make_id("reveal", id, kSides[side]), ident::derive(ident::tag::ProcDraw, "reveal", draw_key, kSides[side]),
        values, loop_of(front[side], front[next], back[next], back[side]));
  }
}

/* An opening without a pane joins the space behind its wall with the one in front. */
void Cut::open_rooms(ShapeMaker &maker) const
{
  Rooms rooms(*s.spaces().ids());
  bool any = false;
  for (int row = 0; row < table.size(); row++) {
    const int face = walls[openings[row].wall].face;
    if (is_open(row)) {
      rooms.join(s.side(face, 0), s.side(face, 1));
      any = true;
    }
  }
  if (!any) {
    return;
  }
  for (int face = 0; face < maker.faces(); face++) {
    FaceValues values = maker.values(face);
    const PersistentId now[2] = {rooms.now(values.side[0]), rooms.now(values.side[1])};
    if (!(now[0] == values.side[0]) || !(now[1] == values.side[1])) {
      values.side[0] = now[0];
      values.side[1] = now[1];
      maker.set_values(face, std::move(values));
    }
  }
  for (const PersistentId &space : s.spaces().ids()->all()) {
    if (!(rooms.now(space) == space)) {
      maker.remove_space(space);
    }
  }
}

void Cut::run()
{
  ShapeMaker maker(s);
  Vector<FaceLoops> loops;
  for (const WallFrame &frame : walls) {
    loops.append(maker.loops(frame.face));
  }
  for (int row = 0; row < table.size(); row++) {
    cut_one(maker, row, loops[openings[row].wall]);
  }
  for (int i = 0; i < int(walls.size()); i++) {
    maker.set_loops(walls[i].face, std::move(loops[i]));
  }
  open_rooms(maker);
  string why;
  ObjectPtr made = maker.finish(why);
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

static void cut_openings(OpCall &call, bool check)
{
  Cut cut{call, call.object<Shape>(kShape), call.object<Collection>(kOpenings)};
  if (!cut.read_depth() || !cut.read_columns()) {
    return;
  }
  if (cut.table.size() == 0) {
    return call.give(0, call.input(kShape).shared_object());
  }
  /* eight points, a pane and four reveals for each */
  const int64_t before = int64_t(cut.s.places()->size()) + cut.s.faces().size() + cut.s.spaces().size();
  if (!check_row_count(call, before + 13 * int64_t(cut.table.size())) || !cut.read_rows(check) ||
      (check && !cut.check_distances()))
  {
    return;
  }
  cut.run();
}

void face_openings(OpCall &call)
{
  cut_openings(call, true);
}

void face_openings_unchecked(OpCall &call)
{
  cut_openings(call, false);
}

} // namespace ubertopo::shape
