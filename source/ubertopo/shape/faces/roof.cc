/* roof.pitched: a gable, hip or shed roof on a shape with a rectangular plan
 * (docs/plans/2026-12-24-simple-building/ops.md). */

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/faces/shape_maker.h"
#include "ubertopo/shape/faces/shape_ops.h"
#include "ubertopo/shape/profile/profile.h"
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

  /* The face that becomes the attic's floor, and its corners: counter-clockwise from above, along the axes. Side i
   * goes from corner i to the next one, and walls[i] is the face below it. */
  int roof = -1;
  int corners[4] = {}, walls[4] = {};
  StepPoint at[4];
  /* 0 if the ridge runs along x, and 1 for y */
  int along = 0;
  int32_t rise = 0;

  bool fail(string message, int input = kShape)
  {
    call.fail(op_says(call) + message, input);
    return false;
  }
  bool find_roof();
  bool find_rectangle();
  bool find_walls();
  bool find_rise();
  bool is_eave(int side) const;
  void run();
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

bool Pitched::find_rectangle()
{
  string message;
  append_face(message, s, roof);
  const int count = corner_count(s, roof);
  constexpr const char *kNeeds = ", but a pitched roof needs a rectangle; leave this op out, and the roof stays flat";
  if (s.loops()->loops_of(roof) > 1) {
    append(message, " has a courtyard");
    append(message, kNeeds);
    return fail(std::move(message));
  }
  if (count != 4) {
    append(message, " has ");
    append_int(message, count);
    append(message, " corners");
    append(message, kNeeds);
    return fail(std::move(message));
  }
  for (int i = 0; i < 4; i++) {
    corners[i] = s.loops()->points(s.loops()->first_loop(roof))[i];
    at[i] = corner_of(s, roof, i);
  }
  /* opposite sides are equal, and each side is along one axis */
  const bool x_first = at[0].y == at[1].y;
  for (int i = 0; i < 4; i++) {
    const StepPoint &p = at[i], &q = at[(i + 1) % 4];
    if ((i % 2 == 0) == x_first ? p.y != q.y : p.x != q.x) {
      append(message, " isn't a rectangle along the axes, as a pitched roof needs it; frame.fit before extrude turns a "
                      "rectangle, and without this op the roof stays flat");
      return fail(std::move(message));
    }
  }
  const int32_t x = std::abs(at[2].x - at[0].x), y = std::abs(at[2].y - at[0].y);
  along = y - x > kEqualSides ? 1 : 0;
  return true;
}

/* The face that shares side i of the roof runs through it the other way round. */
bool Pitched::find_walls()
{
  std::fill(walls, walls + 4, -1);
  const Loops &loops = *s.loops();
  for (int face = 0; face < loops.faces(); face++) {
    const int loop = loops.first_loop(face), count = loops.size(loop);
    const int *points = loops.points(loop);
    for (int i = 0; face != roof && i < count; i++) {
      for (int side = 0; side < 4; side++) {
        if (points[i] == corners[(side + 1) % 4] && points[i + 1 < count ? i + 1 : 0] == corners[side]) {
          walls[side] = face;
        }
      }
    }
  }
  if (*std::min_element(walls, walls + 4) < 0) {
    string message;
    append_face(message, s, roof);
    append(message, " has an edge without a wall below it");
    return fail(std::move(message));
  }
  return true;
}

bool Pitched::find_rise()
{
  string message = "the pitch ";
  append_float(message, pitch);
  if (!(pitch > 0)) {
    append(message, " isn't above 0; it is the rise over the run, and without this op the roof stays flat");
    return fail(std::move(message), kPitch);
  }
  const double across = along == 0 ? std::abs(at[2].y - at[0].y) : std::abs(at[2].x - at[0].x);
  const double exact = pitch * (kind == RoofKind::Shed ? across : across / 2);
  if (!(exact + at[0].z <= double(kMaxSteps))) {
    append(message, " puts the ridge more than 8192 m above 0; give a flatter one");
    return fail(std::move(message), kPitch);
  }
  rise = int32_t(std::floor(exact + 0.5));
  if (rise * kStep < kLeastLength) {
    append(message, " puts the ridge less than 0.01 m above the eaves; give a steeper one");
    return fail(std::move(message), kPitch);
  }
  return true;
}

/* ---- Making it ---- */

/* Whether a slope starts at this side, and not an upright face. The eave of a shed roof is the long side with the
 * smaller y, or the smaller x if the ridge runs along y. */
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

/* Every slope has a level eave along an axis, and either a level edge above that is parallel to it, or a single point.
 * So it is exactly flat, wherever the ridge was rounded to. */
void Pitched::run()
{
  ShapeMaker maker(s);
  const PersistentId attic = call.make_id("attic");
  FaceValues floor = maker.values(roof);
  SpaceValues space;
  space.name = "attic";
  space.storey = floor.storey;
  space.number = floor.number;
  maker.add_space(attic, ident::derive(ident::tag::ProcDraw, "attic"), std::move(space));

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
    FaceValues v = floor; /* the storey and its number, and for a slope the material and the thickness */
    v.name = slope ? kRoofClass : kGableClass;
    const FaceValues wall = maker.values(walls[i]);
    if (!slope) {
      v.material = wall.material;
      v.thickness = wall.thickness;
    }
    v.corner = wall.corner;
    v.side[0] = PersistentId();
    v.side[1] = attic;
    const char *what = slope ? "slope" : "gable";
    const Hash128 draw_key = ident::derive(ident::tag::ProcDraw, what, corner_draw_key(view(wall.corner)));
    FaceLoops loops;
    loops.append(std::move(loop));
    maker.add_face(call.make_id(what, id_of(i)), draw_key, std::move(v), std::move(loops));
  }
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

void roof_pitched(OpCall &call)
{
  const Shape &s = call.object<Shape>(kShape);
  Pitched p{call, s, RoofKind(call.input(kKind).value().i), call.number(kPitch)};
  /* at most four faces, four points and the attic */
  if (check_row_count(call, int64_t(s.places()->size()) + s.faces().size() + s.spaces().size() + 9) && p.find_roof() &&
      p.find_rectangle() && p.find_walls() && p.find_rise())
  {
    p.run();
  }
}

} // namespace ubertopo::shape
