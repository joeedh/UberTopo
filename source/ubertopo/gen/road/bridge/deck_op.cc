/* corridor.deck: a slab in each gap, with the lanes on top and a raised edge on both sides. Cut across, seen along the road:
 *
 *      left edge                            right edge
 *       +--+                                  +--+    edge_height above the lane
 *       |  +---------- lanes -----------------+  |
 *       |                                        |
 *       +--+----------------------------------+--+    thickness below the lanes
 *
 * The rows of points are at deck_cuts(), so straight pieces between them follow the road. A row more at each end is
 * inside the abutment, where the lanes of the slab are below those of the road.
 *
 * The order of the operations is part of the result, so a change of it changes hashes. */

#include "ubertopo/gen/road/bridge/bridge_gaps.h"
#include "ubertopo/gen/road/bridge/bridge_ops.h"
#include "ubertopo/gen/road/check_number.h"
#include "ubertopo/shape/faces/shape_maker.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::road {

using namespace proc;

namespace {

/* How far the slab goes into the abutment, and how much lower its lanes are there. In metres. */
constexpr double kInside = 0.05, kLower = 0.02;

struct DeckSize {
  /* in metres */
  double thickness = 0, edge_width = 0, edge_height = 0;
};

/* The points of a raised edge: at the lane and outside, on its top, and the lower one outside. */
enum EdgePoint : int { kTopInside, kTopOutside, kUnderOutside, kEdgePoints };
constexpr const char *kEdgePointNames[kEdgePoints] = {"edge top inside", "edge top outside", "edge under outside"};

/* A row of points across the slab, as their numbers in the shape. From the right to the left. */
struct DeckRow {
  Vector<int> lanes, under;
  int edge[kSides][kEdgePoints] = {};
};

class DeckMaker {
public:
  DeckMaker(OpCall &call, const Corridor &corridor, const RoadFrame &frame, const DeckSize &size)
      : call_(call), corridor_(corridor), frame_(frame), size_(size), material_(call.input(kMaterial).value().s)
  {
  }

  static constexpr int kMaterial = 4;

  /* False if a point is too far from the origin. */
  bool add_deck(const BridgeGap &it)
  {
    key_ = view(it.gap.key);
    shape::SpaceValues solid;
    solid.name = "solid";
    solid.number = it.number;
    space_ = call_.make_id("space", key_);
    maker_.add_space(space_, ident::derive(ident::tag::ProcDraw, "deck space", key_), std::move(solid));
    constexpr double kIn = kInside * terrain::kSteps;
    const Vector<double> cuts = deck_cuts(corridor_, frame_, it.gap);
    Vector<DeckRow> rows;
    rows.append(add_row(0, it.gap.from - kIn, kLower));
    for (int i = 0; i < int(cuts.size()); i++) {
      rows.append(add_row(i + 1, cuts[i], 0));
    }
    rows.append(add_row(int(cuts.size()) + 1, it.gap.to + kIn, kLower));
    if (too_far_) {
      return false;
    }
    for (int i = 0; i + 1 < int(rows.size()); i++) {
      add_piece(i, rows[i], rows[i + 1]);
    }
    add_end(0, rows[0]);
    add_end(1, rows[int(rows.size()) - 1]);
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
  const DeckSize size_;
  const string material_;
  shape::ShapeMaker maker_;
  bool too_far_ = false;
  /* of the deck that is being made */
  std::string_view key_;
  PersistentId space_;

  /* @p border counts from the road's line, so it stays when a lane is added at the outside. */
  int add_point(const char *what, int row, int border, double x, double y, double z)
  {
    constexpr double kMost = double(shape::kMaxSteps) * shape::kStep;
    if (!(std::max({std::fabs(x), std::fabs(y), std::fabs(z)}) <= kMost)) {
      too_far_ = true;
      return 0;
    }
    return maker_.point(call_.make_id("point", what, key_, row, border),
                        {int32_t(shape::to_steps(x)), int32_t(shape::to_steps(y)), int32_t(shape::to_steps(z))});
  }

  /* The points at @p s along the line, in steps. The lanes are @p lower metres below those of the road. */
  DeckRow add_row(int row, double s, double lower)
  {
    constexpr double kMetre = terrain::kSteps;
    const Vector<SectionPoint> section = cross_section(corridor_, frame_, s);
    DeckRow out;
    for (int i = corridor_.edge(kRight); i <= corridor_.edge(kLeft); i++) {
      const SectionPoint &p = section[i];
      const double x = p.x / kMetre, y = p.y / kMetre, z = p.z / kMetre;
      out.lanes.append(add_point("lane", row, i - corridor_.middle, x, y, z - lower));
      out.under.append(add_point("under", row, i - corridor_.middle, x, y, z - size_.thickness));
    }
    const LineSample line = frame_.at(s);
    for (int side = 0; side < kSides; side++) {
      const SectionPoint &p = section[corridor_.edge(side)];
      const Place outside = line.beside(p.offset + sign_of(side) * size_.edge_width * kMetre);
      const double x = outside.x / kMetre, y = outside.y / kMetre, z = p.z / kMetre;
      const auto add = [&](EdgePoint which, double px, double py, double pz) {
        out.edge[side][which] = add_point(kEdgePointNames[which], row, side, px, py, pz);
      };
      add(kTopInside, p.x / kMetre, p.y / kMetre, z + size_.edge_height);
      add(kTopOutside, x, y, z + size_.edge_height);
      add(kUnderOutside, x, y, z - size_.thickness);
    }
    return out;
  }

  /* @p part and @p of name the face within its deck, together with its row. */
  void add_face(const char *face_class, const char *part, std::string_view of, int row, const string &material,
                Vector<int> points)
  {
    shape::FaceValues values;
    values.name = face_class;
    values.material = material;
    values.number = row;
    values.side[1] = space_;
    maker_.add_face(call_.make_id(part, key_, of, row), ident::derive(ident::tag::ProcDraw, "deck", part, key_, of, row),
                    std::move(values), shape::one_loop(std::move(points)));
  }

  /* The faces between two rows. All of them run along the slab from @p a to @p b, on a line that is on the right, seen
   * from outside, and back on one that is on the left. */
  void add_piece(int row, const DeckRow &a, const DeckRow &b)
  {
    const auto add = [&](const char *face_class, const char *part, std::string_view of, const string &material,
                         int a_right, int b_right, int a_left, int b_left) {
      add_face(face_class, part, of, row, material, Vector<int>{a_right, b_right, b_left, a_left});
    };
    const int lanes = int(corridor_.lanes.size());
    for (int i = 0; i < lanes; i++) {
      const StripLane &lane = corridor_.lanes[i];
      const bool is_right = i + 1 < corridor_.middle;
      add("top", is_right ? "right lane" : "left lane", view(lane.key), lane.material, a.lanes[i], b.lanes[i],
          a.lanes[i + 1], b.lanes[i + 1]);
      add("bottom", is_right ? "under right lane" : "under left lane", view(lane.key), material_, a.under[i + 1],
          b.under[i + 1], a.under[i], b.under[i]);
    }
    const int *ar = a.edge[kRight], *br = b.edge[kRight], *al = a.edge[kLeft], *bl = b.edge[kLeft];
    const std::string_view right = kSideNames[kRight], left = kSideNames[kLeft];
    add("edge", "edge inside", right, material_, ar[kTopInside], br[kTopInside], a.lanes[0], b.lanes[0]);
    add("edge", "edge inside", left, material_, a.lanes[lanes], b.lanes[lanes], al[kTopInside], bl[kTopInside]);
    add("edge", "edge top", right, material_, ar[kTopOutside], br[kTopOutside], ar[kTopInside], br[kTopInside]);
    add("edge", "edge top", left, material_, al[kTopInside], bl[kTopInside], al[kTopOutside], bl[kTopOutside]);
    add("side", "side", right, material_, ar[kUnderOutside], br[kUnderOutside], ar[kTopOutside], br[kTopOutside]);
    add("side", "side", left, material_, al[kTopOutside], bl[kTopOutside], al[kUnderOutside], bl[kUnderOutside]);
    add("bottom", "under edge", right, material_, a.under[0], b.under[0], ar[kUnderOutside], br[kUnderOutside]);
    add("bottom", "under edge", left, material_, al[kUnderOutside], bl[kUnderOutside], a.under[lanes], b.under[lanes]);
  }

  /* The face at the start (0) or at the end (1) of the slab, inside the abutment. */
  void add_end(int end, const DeckRow &row)
  {
    /* counter-clockwise as somebody sees it who looks back from the end, with the right side of the road at the left */
    Vector<int> points;
    points.append(row.edge[kRight][kUnderOutside]);
    for (const int p : row.under) {
      points.append(p);
    }
    points.append(row.edge[kLeft][kUnderOutside]);
    points.append(row.edge[kLeft][kTopOutside]);
    points.append(row.edge[kLeft][kTopInside]);
    for (int i = int(row.lanes.size()) - 1; i >= 0; i--) {
      points.append(row.lanes[i]);
    }
    points.append(row.edge[kRight][kTopInside]);
    points.append(row.edge[kRight][kTopOutside]);
    if (end == 0) {
      std::reverse(points.begin(), points.end());
    }
    add_face("end", "end", "", end, material_, std::move(points));
  }
};

} // namespace

void corridor_deck(OpCall &call)
{
  constexpr int kCorridor = 0, kThickness = 1, kEdgeWidth = 2, kEdgeHeight = 3, kGap = 5;
  if (!check_number(call, kThickness, "the thickness", 0.1, 10, " m") ||
      !check_number(call, kEdgeWidth, "the width of the raised edges", 0.05, 10, " m") ||
      !check_number(call, kEdgeHeight, "the height of the raised edges", 0.02, 10, " m"))
  {
    return;
  }
  const Corridor &corridor = call.object<Corridor>(kCorridor);
  const DeckSize size{call.number(kThickness), call.number(kEdgeWidth), call.number(kEdgeHeight)};
  Vector<BridgeGap> gaps;
  if (!find_bridge_gaps(call, kGap, corridor, gaps)) {
    return;
  }
  const RoadFrame frame(corridor.line);
  DeckMaker maker(call, corridor, frame, size);
  for (const BridgeGap &it : gaps) {
    for (int side = 0; side < kSides; side++) {
      if (!check_beside_lanes(call, kEdgeWidth, "the outside of the raised edge", corridor, frame, it.gap, side,
                              size.edge_width))
      {
        return;
      }
    }
    if (!maker.add_deck(it)) {
      string message = op_says(call) + "the deck in the gap ";
      append_excerpt(message, view(it.gap.key));
      append(message, " has a point more than 8192 m from the origin");
      return call.fail(std::move(message), kCorridor);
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
