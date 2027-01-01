/* corridor.culvert: the part of a dam above a river that goes through it, in a gap of the road. Cut across, seen along the
 * road:
 *
 *            left edge            right edge
 *                +------ lanes ------+
 *    top  +-+  /                       \  +-+
 *         | |/           slopes          \| |    the slopes end at the backs of the head walls
 *         | |                             | |
 *         +-+-----------------------------+-+    the roof, at the height in `roofs`
 *
 * The rows of points are at straight_cuts(), so straight pieces between them follow lanes and slopes. A row more at each
 * end is inside the dam, where the surface is below that of the dam. The walls of the gap are the sides of the opening.
 *
 * The order of the operations is part of the result, so a change of it changes hashes. */

#include "ubertopo/gen/road/bridge/bridge_gaps.h"
#include "ubertopo/gen/road/bridge/bridge_ops.h"
#include "ubertopo/gen/road/bridge/head_wall.h"
#include "ubertopo/gen/road/check_number.h"
#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/shape/faces/shape_maker.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::road {

using namespace proc;
using terrain::append_metres;

/* Inputs. */
constexpr int kCorridor = 0, kGaps = 1, kRoofs = 2, kWallHeight = 3, kWidthLimit = 4, kMaterial = 5;

namespace {

constexpr double kMetre = terrain::kSteps;
/* How much lower the surface is at the ends inside the dam. */
constexpr double kLower = 0.035 * kMetre;
/* How much higher than the top of the earth at a head wall the lanes have to be. */
constexpr double kLanesAbove = 0.05 * kMetre;

struct Culvert {
  BridgeGap gap;
  /* in steps */
  double roof = 0;
  HeadWall walls[kSides];
};

/* The corners of a head wall at one end. */
enum WallPoint : int { kLowFront, kTopFront, kTopBack, kWallPoints };
constexpr const char *kWallPointNames[kWallPoints] = {"wall low front", "wall top front", "wall top back"};

/* The points of a cut from the back of the right wall to that of the left one: the slope there, the borders of the
 * lanes, and the other slope. */
Vector<SectionPoint> surface_at(const Corridor &corridor, const RoadFrame &frame, const HeadWall (&walls)[kSides],
                                double s)
{
  const Vector<SectionPoint> section = cross_section(corridor, frame, s);
  const LineSample line = frame.at(s);
  const auto back = [&](int side) {
    const double offset = walls[side].offset(line, false);
    const Place at = line.beside(offset);
    return SectionPoint{offset, at.x, at.y, slope_height(corridor, section, side, offset)};
  };
  Vector<SectionPoint> out;
  out.append(back(kRight));
  for (int i = corridor.edge(kRight); i <= corridor.edge(kLeft); i++) {
    out.append(section[i]);
  }
  out.append(back(kLeft));
  return out;
}

class CulvertMaker {
public:
  CulvertMaker(OpCall &call, const Corridor &corridor, const RoadFrame &frame)
      : call_(call), corridor_(corridor), frame_(frame), material_(call.input(kMaterial).value().s)
  {
  }

  /* False if a point is too far from the origin. */
  bool add(const Culvert &it)
  {
    it_ = &it;
    key_ = view(it.gap.gap.key);
    shape::SpaceValues solid;
    solid.name = "solid";
    solid.number = it.gap.number;
    space_ = call_.make_id("space", key_);
    maker_.add_space(space_, ident::derive(ident::tag::ProcDraw, "culvert space", key_), std::move(solid));
    const auto surface = [&](double s) { return surface_at(corridor_, frame_, it.walls, s); };
    const Gap &gap = it.gap.gap;
    const double ends[2] = {gap.from - kCulvertInside, gap.to + kCulvertInside};
    const Vector<double> cuts = straight_cuts(gap, surface, kMetre / 2);
    Vector<Vector<int>> rows;
    rows.append(add_row(0, surface(ends[0]), kLower));
    for (int i = 0; i < int(cuts.size()); i++) {
      rows.append(add_row(i + 1, surface(cuts[i]), 0));
    }
    rows.append(add_row(int(cuts.size()) + 1, surface(ends[1]), kLower));
    int walls[2][kSides][kWallPoints];
    for (int end = 0; end < 2; end++) {
      const LineSample line = frame_.at(ends[end]);
      for (int side = 0; side < kSides; side++) {
        add_wall_points(end, side, line, walls[end][side]);
      }
    }
    if (too_far_) {
      return false;
    }
    for (int i = 0; i + 1 < int(rows.size()); i++) {
      add_surface(i, rows[i], rows[i + 1]);
    }
    for (int side = 0; side < kSides; side++) {
      add_wall(side, walls[0][side], walls[1][side], rows);
    }
    add_face("roof", "roof", "", 0, material_,
             {walls[0][kLeft][kLowFront], walls[1][kLeft][kLowFront], walls[1][kRight][kLowFront],
              walls[0][kRight][kLowFront]});
    add_end(0, walls[0], rows[0]);
    add_end(1, walls[1], rows[int(rows.size()) - 1]);
    return true;
  }

  ObjectPtr finish(string &why)
  {
    return maker_.finish(why);
  }

private:
  OpCall &call_;
  const Corridor &corridor_;
  const RoadFrame &frame_;
  const string material_;
  shape::ShapeMaker maker_;
  bool too_far_ = false;
  /* the culvert that is being made */
  const Culvert *it_ = nullptr;
  std::string_view key_;
  PersistentId space_;

  /* @p x, @p y and @p z are in steps. */
  int add_point(const char *what, int row, int number, double x, double y, double z)
  {
    if (!(std::max({std::fabs(x), std::fabs(y), std::fabs(z)}) <= double(shape::kMaxSteps))) {
      too_far_ = true;
      return 0;
    }
    const auto whole = [](double v) { return int32_t(shape::to_steps(v * shape::kStep)); };
    return maker_.point(call_.make_id("point", what, key_, row, number), {whole(x), whole(y), whole(z)});
  }

  /* A row of points on the surface, from the right to the left, @p lower below it. */
  Vector<int> add_row(int row, const Vector<SectionPoint> &surface, double lower)
  {
    Vector<int> out;
    const int last = int(surface.size()) - 1;
    for (int i = 0; i <= last; i++) {
      const SectionPoint &p = surface[i];
      const bool at_wall = i == 0 || i == last;
      /* a border counts from the road's line, so it stays when a lane is added at the outside */
      const int number = at_wall ? (i == 0 ? kRight : kLeft) : i + corridor_.edge(kRight) - 1 - corridor_.middle;
      out.append(add_point(at_wall ? "slope" : "lane", row, number, p.x, p.y, p.z - lower));
    }
    return out;
  }

  void add_wall_points(int end, int side, const LineSample &line, int (&out)[kWallPoints])
  {
    const HeadWall &wall = it_->walls[side];
    const Place front = line.beside(wall.offset(line, true)), back = line.beside(wall.offset(line, false));
    const auto add = [&](WallPoint which, Place at, double z) {
      out[which] = add_point(kWallPointNames[which], end, side, at.x, at.y, z);
    };
    add(kLowFront, front, it_->roof);
    add(kTopFront, front, wall.top);
    add(kTopBack, back, wall.top);
  }

  /* @p part and @p of name the face within its culvert, together with its number. */
  void add_face(const char *face_class, const char *part, std::string_view of, int number, const string &material,
                Vector<int> points)
  {
    shape::FaceValues values;
    values.name = face_class;
    values.material = material;
    values.number = number;
    values.side[1] = space_;
    maker_.add_face(call_.make_id(part, key_, of, number),
                    ident::derive(ident::tag::ProcDraw, "culvert", part, key_, of, number), std::move(values),
                    shape::one_loop(std::move(points)));
  }

  /* The lanes and slopes between two rows. */
  void add_surface(int row, const Vector<int> &a, const Vector<int> &b)
  {
    const auto add = [&](const char *face_class, const char *part, std::string_view of, const string &material, int i) {
      add_face(face_class, part, of, row, material, {a[i], b[i], b[i + 1], a[i + 1]});
    };
    const int lanes = int(corridor_.lanes.size());
    add("slope", "slope", kSideNames[kRight], corridor_.slope_material, 0);
    for (int i = 0; i < lanes; i++) {
      const StripLane &lane = corridor_.lanes[i];
      add("top", i + 1 < corridor_.middle ? "right lane" : "left lane", view(lane.key), lane.material, i + 1);
    }
    add("slope", "slope", kSideNames[kLeft], corridor_.slope_material, lanes + 1);
  }

  /* The front, the top and the back of a head wall, each in one piece. The back goes down to the slope. */
  void add_wall(int side, const int (&a)[kWallPoints], const int (&b)[kWallPoints], const Vector<Vector<int>> &rows)
  {
    const std::string_view of = kSideNames[side];
    const bool is_left = side == kLeft;
    /* counter-clockwise from outside for the right wall, and the other way around for the left one */
    const auto add = [&](const char *part, Vector<int> points) {
      if (is_left) {
        std::reverse(points.begin(), points.end());
      }
      add_face("head wall", part, of, 0, material_, std::move(points));
    };
    add("wall front", {a[kLowFront], b[kLowFront], b[kTopFront], a[kTopFront]});
    add("wall top", {a[kTopFront], b[kTopFront], b[kTopBack], a[kTopBack]});
    Vector<int> back{a[kTopBack], b[kTopBack]};
    for (int i = int(rows.size()) - 1; i >= 0; i--) {
      back.append(rows[i][is_left ? int(rows[i].size()) - 1 : 0]);
    }
    add("wall back", std::move(back));
  }

  /* The face at the start (0) or at the end (1), inside the dam. */
  void add_end(int end, const int (&walls)[kSides][kWallPoints], const Vector<int> &row)
  {
    /* counter-clockwise as somebody sees it who looks back from the end, with the right side of the road at the left */
    Vector<int> points{walls[kRight][kLowFront], walls[kLeft][kLowFront], walls[kLeft][kTopFront],
                       walls[kLeft][kTopBack]};
    for (int i = int(row.size()) - 1; i >= 0; i--) {
      points.append(row[i]);
    }
    points.append(walls[kRight][kTopBack]);
    points.append(walls[kRight][kTopFront]);
    if (end == 0) {
      std::reverse(points.begin(), points.end());
    }
    add_face("end", "end", "", end, material_, std::move(points));
  }
};

string culvert_says(const OpCall &call, const Gap &gap)
{
  string out = op_says(call) + "the culvert ";
  append_excerpt(out, view(gap.key));
  return out;
}

/* The lowest place of the lanes in a gap, in steps. */
double lowest_lane(const Corridor &corridor, const Gap &gap, double &at)
{
  const int pieces = std::max(4, int(std::ceil((gap.to - gap.from) / LineSamples::kGap)));
  double lowest = HUGE_VAL;
  for (int i = 0; i <= pieces; i++) {
    const double s = i == pieces ? gap.to : gap.from + (gap.to - gap.from) * i / pieces;
    for (int b = corridor.edge(kRight); b <= corridor.edge(kLeft); b++) {
      const double z = corridor.borders[b].height.eval(s);
      if (z < lowest) {
        lowest = z;
        at = s;
      }
    }
  }
  return lowest;
}

void fail_too_low(OpCall &call, const Corridor &corridor, const Culvert &it, double missing, double at, const char *why)
{
  string message = culvert_says(call, it.gap.gap) + ": the road is too low for a roof at ";
  append_metres(message, it.roof / kMetre);
  append(message, ". It has to be ");
  /* rounded up, so that this is enough */
  append_metres(message, std::ceil(missing / kMetre * 100) / 100);
  append(message, " higher at ");
  append_metres(message, corridor.distance(at));
  append(message, " along the road");
  append(message, why);
  call.fail(std::move(message), kRoofs);
}

/* Finds the head walls. False if the call has failed, as there can't be a culvert. */
bool prepare(OpCall &call, const Corridor &corridor, const RoadFrame &frame, double wall_height, double most_width,
             Culvert &it)
{
  const Gap &gap = it.gap.gap;
  const double width = it.gap.length() / kMetre;
  if (width > most_width + 1e-6) {
    string message = culvert_says(call, gap) + " is ";
    append_metres(message, width);
    append(message, " wide, and `most_width` allows ");
    append_metres(message, most_width);
    append(message, ". Use a bridge there, or lead the river under the road at a right angle, where it needs less room");
    call.fail(std::move(message), kWidthLimit);
    return false;
  }
  double at = 0;
  const double missing = it.roof + wall_height * kMetre + kLanesAbove - lowest_lane(corridor, gap, at);
  if (missing > 1) {
    fail_too_low(call, corridor, it, missing, at, "");
    return false;
  }
  for (int side = 0; side < kSides; side++) {
    const HeadWallFault fault = find_head_wall(corridor, frame, gap, side, it.roof, wall_height * kMetre,
                                               it.walls[side]);
    if (fault.kind == HeadWallFault::Kind::TooLow) {
      fail_too_low(call, corridor, it, fault.missing, fault.at,
                   side == kLeft ? ", or the head wall on its left side has no room beside the lanes" :
                                   ", or the head wall on its right side has no room beside the lanes");
      return false;
    }
    if (fault.kind == HeadWallFault::Kind::TooBent) {
      string message = culvert_says(call, gap) + ": the road bends too much for a straight head wall on its ";
      append(message, kSideNames[side]);
      append(message, " side at ");
      append_metres(message, corridor.distance(fault.at));
      call.fail(std::move(message), kCorridor);
      return false;
    }
  }
  return true;
}

/* A culvert for each row of the table, in its order. False if the call has failed. */
bool read_culverts(OpCall &call, const Corridor &corridor, Vector<Culvert> &out)
{
  const Collection &items = call.object<Collection>(kGaps);
  const Cells *keys = typed_column(call, kGaps, "key", CellType::String);
  RowMap roof_at;
  if (!keys || !needs_numbers(call, kRoofs) || !match_column(call, *items.ids(), kGaps, kRoofs, false, roof_at)) {
    return false;
  }
  const Cells &roofs = call.object<ColumnValues>(kRoofs).cells();
  const Vector<Gap> gaps = corridor.gaps();
  Vector<bool> used;
  for (int i = 0; i < int(gaps.size()); i++) {
    used.append(false);
  }
  for (int row = 0; row < items.size(); row++) {
    int number = 0;
    while (number < int(gaps.size()) && view(gaps[number].key) != keys->text(row)) {
      number++;
    }
    if (number == int(gaps.size())) {
      fail_no_gap(call, kGaps, gaps, keys->text(row));
      return false;
    }
    if (used[number]) {
      string what = "is another culvert in the gap ";
      append_excerpt(what, keys->text(row));
      fail_row(call, *items.ids(), row, view(what), kGaps);
      return false;
    }
    used[number] = true;
    const double roof = roofs.as_float(roof_at[row]);
    if (!(std::fabs(roof) <= double(shape::kMaxSteps) * shape::kStep)) {
      fail_row(call, *items.ids(), row, "has a roof that isn't within 8192 m of the height 0", kRoofs);
      return false;
    }
    Culvert it;
    it.gap = BridgeGap{gaps[number], number};
    it.roof = roof * kMetre;
    out.append(std::move(it));
  }
  return true;
}

} // namespace

void corridor_culvert(OpCall &call)
{
  if (!check_number(call, kWallHeight, "the height of the head walls", 0.05, 10, " m") ||
      !check_number(call, kWidthLimit, "the greatest width", 0.5, 1000, " m"))
  {
    return;
  }
  const Corridor &corridor = call.object<Corridor>(kCorridor);
  Vector<Culvert> culverts;
  if (!read_culverts(call, corridor, culverts)) {
    return;
  }
  const RoadFrame frame(corridor.line);
  CulvertMaker maker(call, corridor, frame);
  for (Culvert &it : culverts) {
    if (!prepare(call, corridor, frame, call.number(kWallHeight), call.number(kWidthLimit), it)) {
      return;
    }
    if (!maker.add(it)) {
      return call.fail(culvert_says(call, it.gap.gap) + " has a point more than 8192 m from the origin", kCorridor);
    }
  }
  string why;
  ObjectPtr made = maker.finish(why);
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

} // namespace ubertopo::road
