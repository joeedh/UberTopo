/* corridor.apron: the piece that closes the gap between a drive and the road. It is a net of rows and columns: row 0 is
 * at the end of the drive's body, the last but one at the edge of the lane and a few millimetres higher, and the last one
 * inside the lane, below its surface.
 *
 * The order of the operations is part of the result, so a change of it changes hashes. */

#include "ubertopo/gen/road/mouth/corridor_apron.h"

#include "ubertopo/gen/road/check_number.h"
#include "ubertopo/gen/road/corridor.h"
#include "ubertopo/gen/road/fit/road_frame.h"
#include "ubertopo/gen/road/mouth/apron_surface.h"
#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/shape/faces/shape_maker.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::road {

using namespace proc;
using terrain::append_metres;

/* ---- The edge of the lane in the corridor ---- */

/* The outer border of a lane, or -1. The strip `i + 1` between the borders `i + 1` and `i + 2` is lane `i`. */
static int outer_border(const Corridor &corridor, int side, const string &lane)
{
  for (int i = 0; i < int(corridor.lanes.size()); i++) {
    const bool is_right = i + 1 < corridor.middle;
    if (is_right == (side == kRight) && corridor.lanes[i].key == lane) {
      return is_right ? i + 1 : i + 2;
    }
  }
  return -1;
}

/* Whether the road isn't left out anywhere between two places along it, in steps, where a drive meets it. */
static bool check_beside_gaps(OpCall &call, int input, const Corridor &corridor, double from, double to)
{
  for (const Gap &gap : corridor.gaps()) {
    if (gap.from >= to || gap.to <= from) {
      continue;
    }
    string message = op_says(call) + "the drive meets the road from ";
    append_metres(message, corridor.distance(from));
    append(message, " to ");
    append_metres(message, corridor.distance(to));
    append(message, " along its line, but the gap ");
    append_excerpt(message, view(gap.key));
    append(message, " leaves the road out from ");
    append_metres(message, corridor.distance(gap.from));
    append(message, " to ");
    append_metres(message, corridor.distance(gap.to));
    call.fail(std::move(message), input);
    return false;
  }
  return true;
}

/* Whether the lane's edge is where the mouth has it, and isn't left out there. */
static bool check_edge(OpCall &call, int input, const Corridor &corridor, const Mouth &mouth)
{
  /* In metres. Both were calculated from the same line and widths, so more than a rounding error is a mistake. */
  constexpr double kMostOff = 0.005;
  constexpr const char *kTake = ". The corridor has to be made with the lanes that road.mouth gives, and with the line "
                                "that road.mouth got as road";
  const auto refuse = [&](string message) {
    append(message, kTake);
    call.fail(op_says(call) + message, input);
    return false;
  };
  const int border = outer_border(corridor, mouth.side, mouth.lane);
  if (border < 0) {
    string message = "the corridor has no lane ";
    append_excerpt(message, mouth.lane);
    append(message, mouth.side == kLeft ? " on its left side" : " on its right side");
    return refuse(std::move(message));
  }
  const auto in_steps = [](const MouthPoint &p) { return Place{p.x * terrain::kSteps, p.y * terrain::kSteps}; };
  const curves::Fn1D &offset = corridor.borders[border].offset, &height = corridor.borders[border].height;
  const RoadFrame frame(corridor.line);
  const LineSamples line(frame, std::max(offset.lo(), 0.0), std::min(offset.hi(), corridor.line.length()));
  const Place middle = in_steps(mouth.middle());
  double nearest = HUGE_VAL, start = 0;
  for (int i = 0; i < line.size(); i++) {
    const double away = distance_of(line.line[i].at, middle);
    if (away < nearest) {
      nearest = away;
      start = line.s(i);
    }
  }
  double most = 0, most_up = 0, from = HUGE_VAL, to = -HUGE_VAL;
  for (const MouthPoint &p : mouth.edge) {
    double s = start, t = 0;
    if (!frame.locate(in_steps(p), s, t) || !(s >= offset.lo() && s <= offset.hi())) {
      return refuse("the mouth isn't beside the corridor");
    }
    from = std::min(from, s);
    to = std::max(to, s);
    const double up = height.eval(s) / terrain::kSteps - p.z;
    most = std::max(most, std::fabs(offset.eval(s) - t) / terrain::kSteps);
    most_up = std::fabs(up) > std::fabs(most_up) ? up : most_up;
  }
  if (most <= kMostOff && std::fabs(most_up) <= kMostOff) {
    return check_beside_gaps(call, input, corridor, from, to);
  }
  string message = "the edge of the lane ";
  append_excerpt(message, mouth.lane);
  append(message, " is up to ");
  if (most > kMostOff) {
    append_metres(message, most);
    append(message, " away from where the mouth has it");
  }
  else {
    append_metres(message, std::fabs(most_up));
    append(message, most_up > 0 ? " higher than the mouth has it" : " lower than the mouth has it");
  }
  return refuse(std::move(message));
}

/* ---- The slab ---- */

namespace {

/* At the edge the piece is so much higher than the lane, in metres. The gravel of the shoulder rises to the lane, and
 * what is drawn can be some millimetres higher than what was calculated. Without the lip it showed along the edge. */
constexpr double kLip = 0.008;
/* How the piece goes on inside the lane: so far, and so much below its surface at the end. It goes under the lane about
 * 14 mm behind the edge, where both are asphalt. In a tight bend the drawn lane is up to 18 mm lower there. */
constexpr double kUnder = 0.05, kUnderDepth = 0.02;

/* Rows of the visible part. They depend on nothing but the length: 0.5 m each, or more in a piece that is longer than
 * 20 m, whose surface bends less. */
int rows_of(double length)
{
  return std::clamp(int(std::ceil(length * 2 - 1e-6)), 2, 40);
}

struct Slab {
  OpCall &call;
  const ApronSurface &surface;
  const string material;
  const double thickness;
  /* the hidden row included */
  const int rows, columns;
  shape::ShapeMaker maker;
  PersistentId space;
  Vector<int> top, bottom;

  int at(const Vector<int> &points, int row, int column) const
  {
    return points[row * (columns + 1) + column];
  }

  bool add_points()
  {
    for (int row = 0; row <= rows; row++) {
      for (int column = 0; column <= columns; column++) {
        const bool hidden = row == rows;
        const double off = surface.offset(column), edge = surface.edge(column);
        const double u = hidden ? edge + kUnder : row == rows - 1 ? edge : edge * row / (rows - 1);
        const ApronSurface::Point p = surface.place(off, u);
        /* it grows from 0 at the drive, without a bend at either end */
        const double part = hidden ? 1 : u / edge, lip = kLip * (part * part * (3 - 2 * part));
        const double z = surface.height(off, u) + (hidden ? -kUnderDepth : lip);
        constexpr double kMost = double(shape::kMaxSteps) * shape::kStep;
        if (!(std::max({std::fabs(p.x), std::fabs(p.y), std::fabs(z), std::fabs(z - thickness)}) <= kMost)) {
          return false;
        }
        const auto add = [&](const char *name, double height) {
          return maker.point(call.make_id(name, row, column),
                             {int32_t(shape::to_steps(p.x)), int32_t(shape::to_steps(p.y)),
                              int32_t(shape::to_steps(height))});
        };
        top.append(add("top point", z));
        bottom.append(add("bottom point", z - thickness));
      }
    }
    return true;
  }

  /* @p part names the face, together with its row and column. The number of a face is its row. */
  void add_face(const char *face_class, const char *part, int row, int column, std::initializer_list<int> points)
  {
    shape::FaceValues values;
    values.name = face_class;
    values.material = material;
    values.number = row;
    values.side[1] = space;
    Vector<int> loop;
    for (const int p : points) {
      loop.append(p);
    }
    maker.add_face(call.make_id(part, row, column), ident::derive(ident::tag::ProcDraw, "apron", part, row, column),
                   std::move(values), shape::one_loop(std::move(loop)));
  }

  /* The outline of a face runs counter-clockwise, seen from outside. */
  void add_faces()
  {
    shape::SpaceValues values;
    values.name = "solid";
    space = call.make_id("space");
    maker.add_space(space, ident::derive(ident::tag::ProcDraw, "apron space"), std::move(values));
    for (int r = 0; r < rows; r++) {
      for (int c = 0; c < columns; c++) {
        add_face("top", "top", r, c, {at(top, r, c), at(top, r + 1, c), at(top, r + 1, c + 1), at(top, r, c + 1)});
        add_face("bottom", "bottom", r, c,
                 {at(bottom, r, c), at(bottom, r, c + 1), at(bottom, r + 1, c + 1), at(bottom, r + 1, c)});
      }
      const int left = columns;
      add_face("side", "right side", r, 0, {at(bottom, r, 0), at(bottom, r + 1, 0), at(top, r + 1, 0), at(top, r, 0)});
      add_face("side", "left side", r, 0,
               {at(bottom, r + 1, left), at(bottom, r, left), at(top, r, left), at(top, r + 1, left)});
    }
    for (int c = 0; c < columns; c++) {
      add_face("side", "drive side", 0, c, {at(bottom, 0, c + 1), at(bottom, 0, c), at(top, 0, c), at(top, 0, c + 1)});
      add_face("side", "road side", rows, c,
               {at(bottom, rows, c), at(bottom, rows, c + 1), at(top, rows, c + 1), at(top, rows, c)});
    }
  }
};

} // namespace

/* ---- The op ---- */

void corridor_apron(OpCall &call)
{
  constexpr int kCorridor = 0, kMouth = 1, kDrive = 2, kThickness = 3, kMaterial = 4;
  constexpr double kLeastThickness = 0.05, kMostThickness = 10;
  if (!check_number(call, kThickness, "the thickness", kLeastThickness, kMostThickness, " m")) {
    return;
  }
  const Mouth &mouth = call.object<Mouth>(kMouth);
  ApronSurface surface;
  string why;
  if (!ApronSurface::make(mouth, call.object<shape::Path>(kDrive), surface, why)) {
    return call.fail(op_says(call) + why, kDrive);
  }
  if (!check_edge(call, kCorridor, call.object<Corridor>(kCorridor), mouth)) {
    return;
  }
  Slab slab{call, surface, make_string(view(call.input(kMaterial).value().s)), call.number(kThickness),
            rows_of(mouth.apron_length) + 1, surface.columns()};
  if (!slab.add_points()) {
    return call.fail(op_says(call) + "a point of the piece is more than 8192 m from the origin", kDrive);
  }
  slab.add_faces();
  ObjectPtr made = slab.maker.finish(why);
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

} // namespace ubertopo::road
