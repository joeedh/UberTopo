/* revolve: a section turned about the z axis (docs/plans/2026-12-24-barriers-and-power-lines/ops.md).
 *
 * The sines and cosines come from litestl's detmath.h, for angles up to an eighth of a turn, and all others by swapping
 * and changing signs. A radius is rounded without its sign. So the shape is as symmetric as its number of segments
 * allows, to the step. */

#include "ubertopo/shape/sweep/sweep_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/faces/shape_maker.h"
#include "ubertopo/shape/profile/section.h"
#include "ubertopo/shape/units.h"

#include "litestl/math/detmath.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

namespace {

constexpr int kSection = 0, kSegments = 1, kMaterial = 2; /* the inputs */
constexpr int64_t kLeastSegments = 3, kMostSegments = 256;

constexpr double kPi = 3.141592653589793;

/* In steps: the least distance between two neighbouring points of a ring. */
constexpr double kLeastGap = 8;

struct Revolve {
  OpCall &call;
  const Section &section;
  const int segments;

  ShapeMaker maker;
  Vector<int32_t> levels; /* by corner, in steps */
  Vector<int> points;     /* by corner and then by segment; on the axis, all are the same */
  Vector<int> side_of;    /* by face */
  PersistentId space;
  bool outward = false; /* the corners run counter-clockwise, with the axis as
                           the last side */

  bool fail(string message, int input = kSection)
  {
    call.fail(op_says(call) + message, input);
    return false;
  }
  bool on_axis(int corner) const
  {
    return corner == 0 || corner == section.size() - 1;
  }
  int point(int corner, int segment) const
  {
    return points[corner * segments + segment % segments];
  }
  bool check_section();
  bool add_points();
  void add_face(int side, int64_t number, PersistentId id, Hash128 draw_key, Vector<int> loop);
  void add_side(int side);
  void run();
};

} // namespace

/* A distance from the axis times a sine or cosine, in steps. */
static int32_t steps_of(double radius, double part)
{
  const double size = std::floor(std::fabs(radius * part) * 0x1p13 + 0.5);
  return int32_t(part < 0 ? -size : size);
}

/* The sine and cosine of k / n of a turn, 0 <= k < n. Angles are counted in parts of a turn, 8 n of them, so that all
 * comparisons are exact. */
static void part_of_turn(int k, int n, double &sine, double &cosine)
{
  int at = 8 * k;
  const bool below = at > 4 * n;
  at = below ? 8 * n - at : at;
  const bool behind = at > 2 * n;
  at = behind ? 4 * n - at : at;
  const bool steep = at > n;
  at = steep ? 2 * n - at : at;
  if (at == n) {
    sine = cosine = std::sqrt(0.5);
  }
  else {
    litestl::math::detmath::sincos(double(at) * (2 * kPi) / double(8 * n), &sine, &cosine);
  }
  if (steep) {
    std::swap(sine, cosine);
  }
  sine = below ? -sine : sine;
  cosine = behind ? -cosine : cosine;
}

bool Revolve::check_section()
{
  if (section.closed()) {
    return fail("the section is closed, but it has to be a line from the axis to the axis; section.make makes one with "
                "closed = false");
  }
  if (segments < kLeastSegments || segments > kMostSegments) {
    string message = "there are ";
    append_int(message, call.input(kSegments).value().i);
    append(message, " segments, but it takes from 3 to 256");
    return fail(std::move(message), kSegments);
  }
  const int count = section.size();
  if (count < 3) {
    return fail("the section has no corner beside the axis");
  }
  double sine = 0, cosine = 0;
  part_of_turn(1, 2 * segments, sine, cosine);
  const double least = kLeastGap * kStep / (2 * sine);
  for (int i = 0; i < count; i++) {
    const double x = section.x(i);
    if (on_axis(i) ? std::fabs(x) <= kNearly : x >= least) {
      continue;
    }
    string message = "the corner ";
    append_excerpt(message, section.key(i));
    append(message, " is at x = ");
    append_float(message, x);
    if (on_axis(i)) {
      append(message, i == 0 ? ", but the section has to start on the axis, at 0"
                             : ", but the section has to end on the axis, at 0");
    }
    else if (x <= kNearly) {
      append(message, ", but between its ends the section has to be beside the axis, above 0");
    }
    else {
      append(message, ", which is too close to the axis for ");
      append_int(message, segments);
      append(message, " segments: it has to be at least ");
      append_float(message, std::ceil(least * 1e5) / 1e5);
    }
    return fail(std::move(message));
  }
  return true;
}

bool Revolve::add_points()
{
  constexpr double kMost = double(kMaxSteps) * kStep;
  const int count = section.size();
  Vector<double> sines, cosines;
  for (int k = 0; k < segments; k++) {
    double sine = 0, cosine = 0;
    part_of_turn(k, segments, sine, cosine);
    sines.append(sine);
    cosines.append(cosine);
  }
  for (int i = 0; i < count; i++) {
    if (!(section.x(i) <= kMost && std::fabs(section.y(i)) <= kMost)) {
      string message = "the corner ";
      append_excerpt(message, section.key(i));
      append(message, " is more than 8192 m from the origin");
      return fail(std::move(message));
    }
    levels.append(int32_t(to_steps(section.y(i))));
    if (on_axis(i)) {
      const int at = maker.point(call.make_id("point", section.id(i)), StepPoint{0, 0, levels[i]});
      for (int k = 0; k < segments; k++) {
        points.append(at);
      }
      continue;
    }
    for (int k = 0; k < segments; k++) {
      const StepPoint at{steps_of(section.x(i), cosines[k]), steps_of(section.x(i), sines[k]), levels[i]};
      points.append(maker.point(call.make_id("point", section.id(i), k), at));
    }
  }
  return true;
}

void Revolve::add_face(int side, int64_t number, PersistentId id, Hash128 draw_key, Vector<int> loop)
{
  FaceValues values;
  values.name = make_string(section.name(side));
  values.material = make_string(view(call.input(kMaterial).value().s));
  values.number = number;
  values.side[1] = space;
  if (!outward) {
    std::reverse(loop.begin(), loop.end());
  }
  maker.add_face(id, draw_key, std::move(values), one_loop(std::move(loop)));
  side_of.append(side);
}

void Revolve::add_side(int side)
{
  const bool from_axis = on_axis(side), to_axis = on_axis(side + 1);
  if ((from_axis || to_axis) && levels[side] == levels[side + 1]) {
    /* a flat end; the corner beside the axis goes round it */
    Vector<int> loop;
    for (int k = 0; k < segments; k++) {
      loop.append(from_axis ? point(side + 1, segments - 1 - k) : point(side, k));
    }
    return add_face(side, 0, call.make_id("end", section.id(side)),
                    ident::derive(ident::tag::ProcDraw, "revolve", section.draw_key(side)), std::move(loop));
  }
  for (int k = 0; k < segments; k++) {
    Vector<int> loop{point(side, k)};
    if (!from_axis) {
      loop.append(point(side, k + 1));
    }
    loop.append(point(side + 1, k + 1));
    if (!to_axis) {
      loop.append(point(side + 1, k));
    }
    add_face(side, k, call.make_id("side", section.id(side), k),
             ident::derive(ident::tag::ProcDraw, "revolve", section.draw_key(side), k), std::move(loop));
  }
}

void Revolve::run()
{
  space = call.make_id("space");
  SpaceValues values;
  values.name = "solid";
  maker.add_space(space, ident::derive(ident::tag::ProcDraw, "revolve space"), std::move(values));
  outward = runs_left(section);
  for (int side = 0; side < section.sides(); side++) {
    add_side(side);
  }
  string why;
  CellsBuilder sides(CellType::String, int(side_of.size()));
  for (const int side : side_of) {
    sides.add_text(section.key(side));
  }
  CellsPtr keys = sides.finish(why);
  const ObjectPtr made = keys ? maker.finish(why) : ObjectPtr();
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, make_object(with_column(static_cast<const Shape &>(*made), kSideColumn, std::move(keys))));
}

void revolve(OpCall &call)
{
  const int64_t segments = call.input(kSegments).value().i;
  /* any other number is refused, whatever it is */
  Revolve r{call, call.object<Section>(kSection), segments < 0 || segments > kMostSegments ? 0 : int(segments)};
  if (r.check_section() && check_row_count(call, 2 * int64_t(r.segments) * r.section.size() + 1) && r.add_points()) {
    r.run();
  }
}

} // namespace ubertopo::shape
