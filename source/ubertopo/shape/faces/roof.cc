/* roof.pitched: a gable or hip roof on a shape with any outline, or a shed roof on one with a rectangular outline
 * (docs/plans/2026-12-24-simple-building/ops.md, docs/plans/2026-12-30-other-outlines.md).
 *
 * Rectangles along the axes have code of their own, which makes exactly flat slopes. roof_slopes.h has all others. */

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/faces/roof_slopes.h"
#include "ubertopo/shape/faces/shape_maker.h"
#include "ubertopo/shape/faces/shape_ops.h"
#include "ubertopo/shape/profile/profile.h"
#include "ubertopo/shape/skeleton/skeleton.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

namespace {

/* The inputs. */
constexpr int kShape = 0, kKind = 1, kPitch = 2;

constexpr const char *kRoofClass = "roof";
constexpr const char *kGableClass = "gable";

/* The items of the enum roof_kind. */
enum class RoofKind { Gable, Hip, Shed };

/* Sides whose lengths differ by at most so many steps count as equal, and the ridge then runs along x. The ends of
 * equal sides can be rounded so differently, and noise in the outline decides which way. */
constexpr int32_t kEqualSides = 2;

struct Pitched {
  OpCall &call;
  const Shape &s;
  RoofKind kind;
  double pitch;

  /* The face that becomes the attic's floor. */
  int roof = -1;
  /* Its corners, ring by ring, and where each ring starts, with the end behind the last. The inside is on the left. */
  Vector<int> corners, starts;
  Vector<StepPoint> at;
  /* Side i goes from corner i to the corner next[i], and walls[i] is the face below it. */
  Vector<int> next, walls;
  /* Of a rectangle: 0 if the ridge runs along x, and 1 for y. */
  int along = 0;
  int32_t rise = 0;
  /* The values of the new faces, but for what add_face() sets: those of the old roof. */
  FaceValues floor;
  PersistentId attic;

  bool fail(string message, int input = kShape)
  {
    call.fail(op_says(call) + message, input);
    return false;
  }
  bool fail_low();
  bool fail_high();
  bool find_roof();
  void find_outline();
  bool is_rectangle() const;
  bool check_outline_size();
  bool find_walls();
  bool check_pitch();
  bool find_rise();
  bool is_eave(int side) const;

  void add_attic(ShapeMaker &maker);
  void add_face(ShapeMaker &maker, int side, bool slope, Vector<int> loop);
  void finish(ShapeMaker &maker);
  Vector<PersistentId> ridge_ids(const RoofSlopes &slopes);
  void run_rectangle();
  void run_any();
};

} // namespace

/* ---- Finding the roof ---- */

static const StepPoint &corner_of(const Shape &s, int face, int i)
{
  const Loops &loops = *s.loops();
  const int loop = loops.first_loop(face);
  return (*s.places())[loops.points(loop)[i % loops.size(loop)]];
}

static int corner_count(const Shape &s, int face)
{
  return s.loops()->size(s.loops()->first_loop(face));
}

static bool is_level(const Shape &s, int face)
{
  for (int i = 1; i < corner_count(s, face); i++) {
    if (corner_of(s, face, i).z != corner_of(s, face, 0).z) {
      return false;
    }
  }
  return true;
}

/* Neither level nor upright. An upright face has no area in plan, exactly. The sums on the way may wrap around. */
static bool is_sloped(const Shape &s, int face)
{
  uint64_t area = 0;
  const StepPoint &from = corner_of(s, face, 0);
  for (int i = 1; i + 1 < corner_count(s, face); i++) {
    const StepPoint &p = corner_of(s, face, i), &q = corner_of(s, face, i + 1);
    area += uint64_t((int64_t(p.x) - from.x) * (int64_t(q.y) - from.y)) -
            uint64_t((int64_t(p.y) - from.y) * (int64_t(q.x) - from.x));
  }
  return area != 0 && !is_level(s, face);
}

/* The roof is the only face with the class roof. It has to be level, with nothing above it. */
bool Pitched::find_roof()
{
  int other = -1, higher = -1;
  int sloped = -1; /* a face of a pitched roof, by its class or by the gables beside it */
  bool gables = false;
  for (int face = 0; face < s.faces().size(); face++) {
    if (s.face_class(face) == kRoofClass) {
      (roof < 0 ? roof : other) = face;
    }
    gables = gables || s.face_class(face) == kGableClass;
  }
  for (int face = 0; sloped < 0 && face < s.faces().size(); face++) {
    if ((gables || s.face_class(face) == kRoofClass) && is_sloped(s, face)) {
      sloped = face;
    }
  }
  const bool found = roof >= 0 && other < 0 && is_level(s, roof);
  for (int face = 0; found && higher < 0 && face < s.faces().size(); face++) {
    for (int i = 0; i < corner_count(s, face); i++) {
      if (corner_of(s, face, i).z > corner_of(s, roof, 0).z) {
        higher = face;
        break;
      }
    }
  }
  if (found && higher < 0) {
    return true;
  }
  string message;
  if (sloped >= 0) {
    append(message, "the shape has a pitched roof already, with ");
    append_face(message, s, sloped);
    append(message, "; leave out one of the two");
  }
  else if (roof < 0) {
    append(message, "no face has the class \"roof\"; if the roof has got another class, change it after this op, or "
                    "give the class back with shape.set_faces");
  }
  else if (other >= 0) {
    append(message, "there are two roofs, ");
    append_face(message, s, roof);
    append(message, " and ");
    append_face(message, s, other);
    append(message, "; give one of them another class with shape.set_faces");
  }
  else if (higher < 0) {
    append_face(message, s, roof);
    append(message, " isn't level; give it another class with shape.set_faces");
  }
  else {
    append_face(message, s, higher);
    append(message, " reaches above ");
    append_face(message, s, roof);
    append(message, "; a pitched roof needs extrude without a parapet, and the class \"roof\" on the highest face");
  }
  return fail(std::move(message));
}

void Pitched::find_outline()
{
  const Loops &loops = *s.loops();
  for (int loop = loops.first_loop(roof); loop < loops.first_loop(roof + 1); loop++) {
    const int first = int(corners.size()), count = loops.size(loop);
    starts.append(first);
    for (int i = 0; i < count; i++) {
      corners.append(loops.points(loop)[i]);
      at.append((*s.places())[corners.last()]);
      next.append(first + (i + 1) % count);
    }
  }
  starts.append(int(corners.size()));
}

/* Each side is along one axis, and so opposite sides are equal. */
bool Pitched::is_rectangle() const
{
  if (starts.size() != 2 || corners.size() != 4) {
    return false;
  }
  const bool x_first = at[0].y == at[1].y;
  for (int i = 0; i < 4; i++) {
    const StepPoint &p = at[i], &q = at[next[i]];
    if ((i % 2 == 0) == x_first ? p.y != q.y : p.x != q.x) {
      return false;
    }
  }
  return true;
}

/* For outlines that aren't a rectangle along the axes. */
bool Pitched::check_outline_size()
{
  string message;
  append_face(message, s, roof);
  if (kind == RoofKind::Shed) {
    append(message, " isn't a rectangle along the axes, as a shed roof needs it; use the kind gable or hip, or "
                    "frame.fit before extrude, which turns a rectangle");
    return fail(std::move(message));
  }
  if (int(corners.size()) > kMaxSkeletonCorners) {
    append(message, " has ");
    append_int(message, int64_t(corners.size()));
    append(message, " corners, and only ");
    append_int(message, kMaxSkeletonCorners);
    append(message, " are allowed; without this op the roof stays flat");
    return fail(std::move(message));
  }
  return true;
}

/* The face that shares a side of the roof runs through it the other way round. */
bool Pitched::find_walls()
{
  Vector<int> side_from; /* by point: the side that starts there, or -1 */
  side_from.resize(size_t(s.places()->size()));
  std::fill(side_from.begin(), side_from.end(), -1);
  for (int side = 0; side < int(corners.size()); side++) {
    side_from[corners[side]] = side;
  }
  walls.resize(corners.size());
  std::fill(walls.begin(), walls.end(), -1);
  const Loops &loops = *s.loops();
  for (int face = 0; face < loops.faces(); face++) {
    const int loop = loops.first_loop(face), count = loops.size(loop);
    const int *points = loops.points(loop);
    for (int i = 0; face != roof && i < count; i++) {
      const int side = side_from[points[i + 1 < count ? i + 1 : 0]];
      if (side >= 0 && points[i] == corners[next[side]]) {
        walls[side] = face;
      }
    }
  }
  if (*std::min_element(walls.begin(), walls.end()) < 0) {
    string message;
    append_face(message, s, roof);
    append(message, " has an edge without a wall below it");
    return fail(std::move(message));
  }
  return true;
}

static string pitch_says(double pitch)
{
  string out = "the pitch ";
  append_float(out, pitch);
  return out;
}

bool Pitched::check_pitch()
{
  return pitch > 0 || fail(pitch_says(pitch) + " isn't above 0; it is the rise over the run, and without this op the "
                                               "roof stays flat",
                           kPitch);
}

bool Pitched::fail_high()
{
  return fail(pitch_says(pitch) + " puts the ridge more than 8192 m above 0; give a flatter one", kPitch);
}

bool Pitched::fail_low()
{
  return fail(pitch_says(pitch) + " puts the ridge less than 0.01 m above the eaves; give a steeper one", kPitch);
}

/* Of a rectangle, with the direction of the ridge. */
bool Pitched::find_rise()
{
  const int32_t x = std::abs(at[2].x - at[0].x), y = std::abs(at[2].y - at[0].y);
  along = y - x > kEqualSides ? 1 : 0;
  const double across = along == 0 ? y : x;
  const double exact = pitch * (kind == RoofKind::Shed ? across : across / 2);
  if (!(exact + at[0].z <= double(kMaxSteps))) {
    return fail_high();
  }
  rise = int32_t(std::floor(exact + 0.5));
  return rise * kStep >= kLeastLength || fail_low();
}

/* ---- Making it ---- */

/* Of a rectangle: whether a slope starts at this side, and not an upright face. The eave of a shed roof is the long
 * side with the smaller y, or the smaller x if the ridge runs along y. */
bool Pitched::is_eave(int side) const
{
  const StepPoint &p = at[side], &q = at[(side + 1) % 4], &opposite = at[(side + 2) % 4];
  const bool is_long = along == 0 ? p.y == q.y : p.x == q.x;
  switch (kind) {
  case RoofKind::Gable:
    return is_long;
  case RoofKind::Hip:
    return true;
  case RoofKind::Shed:
    return is_long && (along == 0 ? p.y < opposite.y : p.x < opposite.x);
  }
  return false;
}

void Pitched::add_attic(ShapeMaker &maker)
{
  attic = call.make_id("attic");
  floor = maker.values(roof);
  SpaceValues space;
  space.name = "attic";
  space.storey = floor.storey;
  space.number = floor.number;
  maker.add_space(attic, ident::derive(ident::tag::ProcDraw, "attic"), std::move(space));
}

/* The face above a side. An upright one is made like the wall below it. */
void Pitched::add_face(ShapeMaker &maker, int side, bool slope, Vector<int> loop)
{
  FaceValues v = floor; /* the storey and its number, and for a slope the material and the thickness */
  v.name = slope ? kRoofClass : kGableClass;
  const FaceValues wall = maker.values(walls[side]);
  if (!slope) {
    v.material = wall.material;
    v.thickness = wall.thickness;
  }
  v.corner = wall.corner;
  v.side[0] = PersistentId();
  v.side[1] = attic;
  const char *what = slope ? "slope" : "gable";
  const Hash128 draw_key = ident::derive(ident::tag::ProcDraw, what, corner_draw_key(view(wall.corner)));
  const PersistentId from = (*s.point_ids())[corners[side]];
  maker.add_face(call.make_id(what, from), draw_key, std::move(v), one_loop(std::move(loop)));
}

void Pitched::finish(ShapeMaker &maker)
{
  floor.name = "floor";
  floor.side[0] = attic;
  maker.set_values(roof, std::move(floor));
  string why;
  ObjectPtr made = maker.finish(why);
  if (!made) {
    fail(std::move(why));
    return;
  }
  call.give(0, std::move(made));
}

/* ---- On a rectangle along the axes ---- */

/* Every slope has a level eave along an axis, and either a level edge above that is parallel to it, or a single point.
 * So it is exactly flat, wherever the ridge was rounded to. */
void Pitched::run_rectangle()
{
  ShapeMaker maker(s);
  add_attic(maker);

  /* The point that the roof reaches above each corner: the ridge's end on that side, or, for a shed roof, the corner of
   * the high edge. A corner at the eave of a shed roof has itself. */
  int top[4];
  const auto id_of = [&](int corner) { return (*s.point_ids())[corners[corner]]; };
  const int32_t z = at[0].z + rise;
  if (kind == RoofKind::Shed) {
    for (int i = 0; i < 4; i++) {
      const bool low = is_eave(i) || is_eave((i + 3) % 4);
      top[i] = low ? corners[i] : maker.point(call.make_id("high", id_of(i)), StepPoint{at[i].x, at[i].y, z});
    }
  }
  else {
    const auto place = [&](int32_t v, int32_t w) { return along == 0 ? StepPoint{v, w, z} : StepPoint{w, v, z}; };
    const auto on = [&](int axis, int corner) { return axis == 0 ? at[corner].x : at[corner].y; };
    const int32_t low = std::min(on(along, 0), on(along, 2)), high = std::max(on(along, 0), on(along, 2));
    const int32_t side = std::min(on(1 - along, 0), on(1 - along, 2));
    const int32_t half = std::abs(on(1 - along, 2) - on(1 - along, 0)) / 2;
    const int32_t inset = kind == RoofKind::Hip ? half : 0;
    const bool pyramid = (high - low - 2 * inset) * kStep < kLeastLength;
    for (int i = 0; i < 4; i++) {
      if (pyramid) {
        top[i] = maker.point(call.make_id("apex"), place(low + (high - low) / 2, side + half));
        continue;
      }
      /* the short side at this end starts at the corner i, or at the one before */
      const int start = on(along, i) == on(along, (i + 1) % 4) ? i : (i + 3) % 4;
      const int32_t v = on(along, i) == low ? low + inset : high - inset;
      top[i] = maker.point(call.make_id("ridge", id_of(start)), place(v, side + half));
    }
  }

  for (int i = 0; i < 4; i++) {
    const int next = (i + 1) % 4;
    const bool slope = is_eave(i);
    /* the slope of a shed roof ends above the opposite side */
    const bool across = slope && kind == RoofKind::Shed;
    Vector<int> loop;
    loop.append(corners[i]);
    loop.append(corners[next]);
    for (const int point : {top[across ? (i + 2) % 4 : next], top[across ? (i + 3) % 4 : i]}) {
      if (point != loop.last() && point != loop[0]) {
        loop.append(point);
      }
    }
    add_face(maker, i, slope, std::move(loop));
  }
  finish(maker);
}

/* ---- On any other outline ---- */

/* The id of a point above the corners comes from the sides that meet there. Two points can have the same sides, for
 * example around a courtyard. Then they are numbered along the side with the smallest id. */
Vector<PersistentId> Pitched::ridge_ids(const RoofSlopes &slopes)
{
  struct Ridge {
    Vector<int> sides;
    Hash128 key;
    int64_t along = 0, across = 0;
  };
  const int count = int(corners.size());
  const auto id_of = [&](int side) { return (*s.point_ids())[corners[side]]; };
  Vector<Ridge> ridges;
  ridges.resize(slopes.points.size() - corners.size());
  for (int side = 0; side < count; side++) {
    for (const int point : slopes.faces[side]) {
      if (point >= count) {
        ridges[point - count].sides.append(side);
      }
    }
  }
  Vector<int> order;
  for (int i = 0; i < int(ridges.size()); i++) {
    Ridge &r = ridges[i];
    std::sort(r.sides.begin(), r.sides.end(), [&](int a, int b) { return id_of(a) < id_of(b); });
    ident::Hasher128 hasher(ident::tag::ProcKey);
    for (const int side : r.sides) {
      hasher.h128(id_of(side));
    }
    r.key = hasher.finish();
    const StepPoint &from = at[r.sides[0]], &to = at[next[r.sides[0]]], &p = slopes.points[count + i];
    const int64_t x = int64_t(p.x) - from.x, y = int64_t(p.y) - from.y;
    const int64_t dx = int64_t(to.x) - from.x, dy = int64_t(to.y) - from.y;
    r.along = x * dx + y * dy;
    r.across = dx * y - dy * x;
    order.append(i);
  }
  std::sort(order.begin(), order.end(), [&](int a, int b) {
    const Ridge &p = ridges[a], &q = ridges[b];
    return p.key != q.key ? p.key < q.key : p.along != q.along ? p.along < q.along : p.across < q.across;
  });
  Vector<PersistentId> ids;
  ids.resize(ridges.size());
  int64_t number = 1;
  for (int i = 0; i < int(order.size()); i++) {
    const Hash128 &key = ridges[order[i]].key;
    number = i > 0 && ridges[order[i - 1]].key == key ? number + 1 : 1;
    ids[order[i]] = number == 1 ? call.make_id("ridge", key) : call.make_id("ridge", key, number);
  }
  return ids;
}

void Pitched::run_any()
{
  const RoofSlopes slopes = make_roof_slopes(at, starts, kind == RoofKind::Gable, pitch);
  switch (slopes.fault) {
  case RoofSlopes::None:
    break;
  case RoofSlopes::TooLow:
    fail_low();
    return;
  case RoofSlopes::TooHigh:
    fail_high();
    return;
  case RoofSlopes::NoResult: {
    string message = "no roof without faults was found for ";
    append_face(message, s, roof);
    append(message, "; give round parts of the outline fewer sides, or use another pitch. Without this op the roof "
                    "stays flat");
    fail(std::move(message));
    return;
  }
  }
  const int count = int(corners.size()), ridges = int(slopes.points.size()) - count;
  /* a face for each side, and the attic */
  if (!check_row_count(call, int64_t(s.places()->size()) + ridges + s.faces().size() + count + s.spaces().size() + 1)) {
    return;
  }
  ShapeMaker maker(s);
  add_attic(maker);
  Vector<int> numbers = corners; /* of the points, in the shape */
  const Vector<PersistentId> ids = ridge_ids(slopes);
  for (int i = 0; i < ridges; i++) {
    numbers.append(maker.point(ids[i], slopes.points[count + i]));
  }
  for (int side = 0; side < count; side++) {
    Vector<int> loop;
    for (const int point : slopes.faces[side]) {
      loop.append(numbers[point]);
    }
    add_face(maker, side, !slopes.gable[side], std::move(loop));
  }
  finish(maker);
}

void roof_pitched(OpCall &call)
{
  const Shape &s = call.object<Shape>(kShape);
  Pitched p{call, s, RoofKind(call.input(kKind).value().i), call.number(kPitch)};
  if (!p.find_roof()) {
    return;
  }
  p.find_outline();
  if (!p.is_rectangle()) {
    if (p.check_outline_size() && p.find_walls() && p.check_pitch()) {
      p.run_any();
    }
  }
  /* at most four faces, four points and the attic */
  else if (check_row_count(call, int64_t(s.places()->size()) + s.faces().size() + s.spaces().size() + 9) &&
           p.find_walls() && p.check_pitch() && p.find_rise())
  {
    p.run_rectangle();
  }
}

} // namespace ubertopo::shape
