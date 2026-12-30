/* The slopes are the faces of the straight skeleton. Most of this file is about rounding them to the grid. */

#include "ubertopo/shape/faces/roof_slopes.h"

#include "ubertopo/geom/cdt/cdt.h"
#include "ubertopo/shape/skeleton/regular_outline.h"
#include "ubertopo/shape/skeleton/skeleton.h"
#include "ubertopo/shape/units.h"
#include "ubertopo/topo/face_geom.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

/* Points of the ridges that are closer together become one. The widths are tried one after the other. */
constexpr double kJoinWidths[] = {0.001, 0, 0.003, 0.01, 0.03};
/* Points that are joined over a larger distance go to their middle. */
constexpr double kJoinInPlace = 0.001;
/* How far a point may be beside the plane of a slope. */
constexpr double kMostOffSlope = 0.005;
/* The neighbours of a gable run back from it, at most 20 degrees from parallel. This is minus the cosine. */
constexpr double kNearlyOpposite = -0.94;
/* They are at least half as long as the gable, or this much less. Many outlines have a neighbour that is exactly half
 * as long, and then rounding must not decide. */
constexpr double kHalfMargin = 0.01;

namespace {

/* A roof in metres around the first corner. The nodes are those of the skeleton, and some have been joined. */
struct Draft {
  Vector<SkeletonNode> nodes;
  Vector<Vector<int>> faces;
  Vector<char> gable;
};

class RoofMaker {
public:
  RoofMaker(const Vector<StepPoint> &corners, const Vector<int> &starts, bool gables, double pitch);
  RoofSlopes run();

private:
  /* The outline as it is, or a regular one, with its skeletons by tolerance. They are made when they are needed. */
  struct Source {
    Outline outline;
    enum State : uint8_t { Unknown, Bad, Good };
    State states[std::size(kSkeletonTolerances)] = {};
    Skeleton skeletons[std::size(kSkeletonTolerances)];
  };

  const Skeleton *skeleton(Source &source, int tolerance) const;
  Draft join_nodes(const Skeleton &s, double width) const;
  void choose_gables(const Skeleton &s, Draft &draft) const;
  bool make_gable(const Skeleton &s, int side, int top, Draft &draft) const;
  bool is_near_slopes(const Skeleton &s, const Draft &draft) const;
  RoofSlopes round(const Draft &draft) const;
  StepPoint step_point(const SkeletonNode &node) const;
  bool is_good_slope(const Vector<StepPoint> &points, const Vector<int> &face) const;

  const Vector<StepPoint> &corners_;
  const int count_;
  const bool gables_;
  const double pitch_;
  Vector<int> before_, after_;
  Source sources_[2];
};

} // namespace

RoofMaker::RoofMaker(const Vector<StepPoint> &corners, const Vector<int> &starts, bool gables, double pitch)
    : corners_(corners), count_(int(corners.size())), gables_(gables), pitch_(pitch)
{
  Outline exact;
  exact.starts = starts;
  for (const StepPoint &p : corners) {
    exact.points.append(OutlinePoint((int64_t(p.x) - corners[0].x) * kStep, (int64_t(p.y) - corners[0].y) * kStep, 0));
  }
  for (int ring = 0; ring < exact.rings(); ring++) {
    const int first = starts[ring], size = exact.ring_size(ring);
    for (int i = 0; i < size; i++) {
      before_.append(first + (i + size - 1) % size);
      after_.append(first + (i + 1) % size);
    }
  }
  sources_[0].outline = regular_outline(exact);
  sources_[1].outline = std::move(exact);
}

const Skeleton *RoofMaker::skeleton(Source &source, int tolerance) const
{
  Skeleton &s = source.skeletons[tolerance];
  if (source.states[tolerance] == Source::Unknown) {
    const char *why = nullptr;
    const bool good = make_skeleton(source.outline, SkeletonOptions{kSkeletonTolerances[tolerance]}, s, why);
    source.states[tolerance] = good ? Source::Good : Source::Bad;
  }
  return source.states[tolerance] == Source::Good ? &s : nullptr;
}

/* ---- Points that are close together ---- */

/* Joins the points of the ridges that are at most @p width apart, or at one place on the grid. The first one stands for
 * all of them. The corners of the outline stay as they are. */
Draft RoofMaker::join_nodes(const Skeleton &s, double width) const
{
  Draft out;
  out.nodes = s.nodes;
  const int size = int(s.nodes.size());
  const auto same_step = [](PlaneVector a, PlaneVector b) {
    return to_steps(a.x) == to_steps(b.x) && to_steps(a.y) == to_steps(b.y);
  };
  Vector<int> joined, members;
  joined.resize(size_t(size));
  members.resize(size_t(size));
  std::fill(members.begin(), members.end(), 0);
  for (int i = 0; i < size; i++) {
    joined[i] = i;
    for (int j = count_; j < i; j++) {
      if (joined[j] == j &&
          (length(s.nodes[i].at - s.nodes[j].at) <= width || same_step(s.nodes[i].at, s.nodes[j].at))) {
        joined[i] = j;
        break;
      }
    }
    members[joined[i]]++;
  }
  if (width > kJoinInPlace) {
    for (int i = count_; i < size; i++) {
      SkeletonNode &sum = out.nodes[joined[i]];
      if (joined[i] != i) {
        sum.at = sum.at + s.nodes[i].at;
        sum.distance += s.nodes[i].distance;
      }
    }
    for (int i = count_; i < size; i++) {
      if (members[i] > 1) {
        out.nodes[i].at = out.nodes[i].at * (1.0 / members[i]);
        out.nodes[i].distance /= members[i];
      }
    }
  }
  for (int side = 0; side < count_; side++) {
    Vector<int> face;
    for (const int node : s.face(side)) {
      if (face.size() == 0 || face.last() != joined[node]) {
        face.append(joined[node]);
      }
    }
    while (face.size() > 1 && face.last() == face[0]) {
      face.pop_back();
    }
    out.faces.append(std::move(face));
    out.gable.append(char(0));
  }
  return out;
}

/* ---- Gables ---- */

/* Moves the tip of a triangular slope into the wall below it, along the ridge. There the slopes on both sides have the
 * same height. False if that isn't within the wall. */
bool RoofMaker::make_gable(const Skeleton &s, int side, int top, Draft &draft) const
{
  const PlaneVector from = s.nodes[side].at, to = s.nodes[after_[side]].at;
  const int left = before_[side], right = after_[side];
  const double left_from = s.distance_to(left, from), left_to = s.distance_to(left, to);
  const double right_from = s.distance_to(right, from), right_to = s.distance_to(right, to);
  const double t = (right_from - left_from) / ((left_to - left_from) - (right_to - right_from));
  if (!(t > 0.01 && t < 0.99)) {
    return false;
  }
  draft.nodes[top] = SkeletonNode{from + (to - from) * t, left_from + (left_to - left_from) * t};
  draft.gable[side] = true;
  return true;
}

/* The ends of wings become gables, the shortest first. */
void RoofMaker::choose_gables(const Skeleton &s, Draft &draft) const
{
  Vector<int> uses, order;
  uses.resize(draft.nodes.size());
  std::fill(uses.begin(), uses.end(), 0);
  Vector<double> lengths;
  for (int side = 0; side < count_; side++) {
    order.append(side);
    lengths.append(length(s.nodes[after_[side]].at - s.nodes[side].at));
    for (const int node : draft.faces[side]) {
      uses[node]++;
    }
  }
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return lengths[a] < lengths[b]; });
  for (const int side : order) {
    const int left = before_[side], right = after_[side];
    const Vector<int> &face = draft.faces[side];
    if (face.size() != 3 || uses[face[2]] != 3 || draft.gable[left] || draft.gable[right]) {
      continue;
    }
    const PlaneVector along = s.directions[side];
    if (cross(s.directions[left], along) > 0 && cross(along, s.directions[right]) > 0 &&
        dot(s.directions[left], s.directions[right]) <= kNearlyOpposite &&
        std::min(lengths[left], lengths[right]) >= lengths[side] / 2 - kHalfMargin)
    {
      make_gable(s, side, face[2], draft);
    }
  }
}

/* ---- Rounding ---- */

/* Whether every point is close to the planes of its slopes. Joining points moves them away. */
bool RoofMaker::is_near_slopes(const Skeleton &s, const Draft &draft) const
{
  /* from a height to the distance to the plane */
  const double lean = pitch_ / std::sqrt(1 + pitch_ * pitch_);
  for (int side = 0; side < count_; side++) {
    for (const int node : draft.faces[side]) {
      const SkeletonNode &n = draft.nodes[node];
      if (!draft.gable[side] && node >= count_ &&
          std::fabs(s.distance_to(side, n.at) - n.distance) * lean > kMostOffSlope) {
        return false;
      }
    }
  }
  return true;
}

StepPoint RoofMaker::step_point(const SkeletonNode &node) const
{
  const StepPoint &origin = corners_[0];
  return StepPoint{int32_t(origin.x + to_steps(node.at.x)), int32_t(origin.y + to_steps(node.at.y)),
                   int32_t(origin.z + to_steps(node.distance * pitch_))};
}

/* Whether the triangles of a slope run counter-clockwise from above, without crossing each other. They are the ones
 * that its body will have. A slope isn't quite flat after rounding, and a steep one is divided as seen from the side.
 * Then a triangle can lie the wrong way round, and on the next slope. */
bool RoofMaker::is_good_slope(const Vector<StepPoint> &points, const Vector<int> &face) const
{
  using Point = geom::Point<geom::Lattice>;
  if (face.size() < 3) {
    return false;
  }
  Vector<Point> loop;
  for (const int i : face) {
    const StepPoint &p = points[i];
    loop.append(Point(geom::Lattice(int64_t(p.x)), geom::Lattice(int64_t(p.y)), geom::Lattice(int64_t(p.z))));
  }
  const uint32_t ends[2] = {0, uint32_t(loop.size())};
  const geom::PolyView<geom::Lattice> view{std::span<const Point>(loop.data(), loop.size()),
                                           std::span<const uint32_t>(ends)};
  constexpr int kFromAbove = 2;
  int8_t axis = -1;
  Vector<geom::Triangle> triangles;
  if (topo::classify_face<geom::Lattice>(view, true, axis, triangles) != topo::FaceGeom::Ok) {
    return false;
  }
  /* an exactly flat one has no triangles yet, and any will do */
  if (axis < 0 && geom::triangulate_poly<geom::Lattice>(view, kFromAbove, triangles) != geom::CdtStatus::Ok) {
    return false;
  }
  return std::all_of(triangles.begin(), triangles.end(), [&](const geom::Triangle &t) {
    return geom::orient2d_proj<geom::Lattice>(loop[t[0]], loop[t[1]], loop[t[2]], kFromAbove) > 0;
  });
}

RoofSlopes RoofMaker::round(const Draft &draft) const
{
  RoofSlopes out;
  double highest = 0;
  for (const Vector<int> &face : draft.faces) {
    for (const int node : face) {
      highest = std::max(highest, draft.nodes[node].distance * pitch_);
    }
  }
  if (!(highest / kStep + corners_[0].z <= double(kMaxSteps))) {
    out.fault = RoofSlopes::TooHigh;
    return out;
  }
  if (to_steps(highest) * kStep < kLeastLength) {
    out.fault = RoofSlopes::TooLow;
    return out;
  }

  out.points = corners_;
  out.gable = draft.gable;
  Vector<int> numbers; /* of the draft's nodes, in the result */
  numbers.resize(draft.nodes.size());
  for (int i = 0; i < int(numbers.size()); i++) {
    numbers[i] = i < count_ ? i : -1;
  }
  out.fault = RoofSlopes::NoResult;
  for (const Vector<int> &face : draft.faces) {
    Vector<int> loop;
    for (const int node : face) {
      if (numbers[node] < 0) {
        numbers[node] = int(out.points.size());
        out.points.append(step_point(draft.nodes[node]));
        if (out.points.last().z <= corners_[0].z) {
          return out; /* its slopes would lie on the floor */
        }
      }
      loop.append(numbers[node]);
    }
    out.faces.append(std::move(loop));
  }
  for (int side = 0; side < count_; side++) {
    if (!out.gable[side] && !is_good_slope(out.points, out.faces[side])) {
      return out;
    }
  }
  out.fault = RoofSlopes::None;
  return out;
}

RoofSlopes RoofMaker::run()
{
  for (Source &source : sources_) {
    for (const double width : kJoinWidths) {
      for (int tolerance = 0; tolerance < int(std::size(kSkeletonTolerances)); tolerance++) {
        const Skeleton *s = skeleton(source, tolerance);
        if (!s) {
          continue;
        }
        Draft draft = join_nodes(*s, width);
        if (gables_) {
          choose_gables(*s, draft);
        }
        if (!is_near_slopes(*s, draft)) {
          continue;
        }
        RoofSlopes out = round(draft);
        if (out.fault != RoofSlopes::NoResult) {
          return out;
        }
      }
    }
  }
  RoofSlopes none;
  none.fault = RoofSlopes::NoResult;
  return none;
}

RoofSlopes make_roof_slopes(const Vector<StepPoint> &corners, const Vector<int> &starts, bool gables, double pitch)
{
  return RoofMaker(corners, starts, gables, pitch).run();
}

} // namespace ubertopo::shape
