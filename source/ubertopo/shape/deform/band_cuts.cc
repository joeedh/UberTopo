#include "ubertopo/shape/deform/band_cuts.h"

#include "ubertopo/ops/bands_find.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <tuple>

namespace ubertopo::shape {

using namespace proc;
using ops::bands_detail::Found;

static_assert(kOnCut == 8 * kStep);

void FlatLoops::set(const Vector<BandCuts::Point, 1> &points, const FaceLoops &loops)
{
  places.clear();
  starts.clear();
  numbers.clear();
  starts.append(0);
  for (const Vector<int> &loop : loops) {
    for (const int point : loop) {
      places.append(points[point].place);
      numbers.append(point);
    }
    starts.append(uint32_t(places.size()));
  }
}

BandCuts::BandCuts(OpCall &call, const Shape &s, const Bands &bands)
    : call_(call), s_(s), bands_(bands), frame_(matrix_of(bands.axis))
{
}

/* The bands are wider than twice kOnCut, so a height is near one cut at most. */
uint32_t Bands::level_of(double height) const
{
  int low = 0, high = count + 1; /* how many cuts are below the height, and not near it */
  while (low < high) {
    const int middle = (low + high) / 2;
    if (cut_at(middle) < height - kOnCut) {
      low = middle + 1;
    }
    else {
      high = middle;
    }
  }
  return uint32_t(2 * low) + (low <= count && cut_at(low) <= height + kOnCut ? 1 : 0);
}

double3 local_place(const FrameMatrix &axis, const double3 &metres)
{
  const double3 from(metres[0] - axis.m[0][3], metres[1] - axis.m[1][3], metres[2] - axis.m[2][3]);
  double3 out;
  for (int c = 0; c < 3; c++) {
    out[c] = from[0] * axis.m[0][c] + from[1] * axis.m[1][c] + from[2] * axis.m[2][c];
  }
  return out;
}

/* Appends the new points of an edge in the direction from one end to the other. It makes them the first time.
 *
 * Another shape with the same edge has to get the same places, to the last bit. So they are calculated from the end
 * whose place comes first by x, y and z: the numbers of the points differ between shapes. */
void BandCuts::append_cuts(Vector<int> &loop, int from, int to)
{
  const uint32_t low = std::min(points_[from].level, points_[to].level);
  const uint32_t high = std::max(points_[from].level, points_[to].level);
  const int first = int(low + 1) / 2, count = int(high) / 2 - first;
  if (count <= 0) {
    return;
  }
  const uint64_t edge = uint64_t(std::min(from, to)) << 32 | uint32_t(std::max(from, to));
  const int *known = first_cut_.lookup_ptr(edge);
  const int start = known ? *known : int(points_.size());
  if (!known) {
    first_cut_.add(edge, start);
    const auto place = [&](int point) {
      const StepPoint &p = (*s_.places())[point];
      return std::tie(p.x, p.y, p.z);
    };
    const bool turned = place(to) < place(from);
    const Point a = points_[turned ? to : from], b = points_[turned ? from : to];
    const auto [id, other_id] = std::minmax(a.id, b.id);
    for (int cut = first; cut < first + count; cut++) {
      const double part = (cut_at(cut) - a.local[2]) / (b.local[2] - a.local[2]);
      Point p;
      p.id = call_.make_id("cut", id, other_id, cut);
      for (int c = 0; c < 3; c++) {
        p.place[c] = a.place[c] + part * (b.place[c] - a.place[c]);
        p.local[c] = a.local[c] + part * (b.local[c] - a.local[c]);
      }
      p.local[2] = cut_at(cut);
      p.level = uint32_t(2 * cut + 1);
      points_.append(p);
    }
  }
  const bool up = points_[from].level < points_[to].level;
  for (int i = 0; i < count; i++) {
    loop.append(start + (up ? i : count - 1 - i));
  }
}

/* Both halves of some loops that are cut along the path that PathFinder found: from the outline through holes to the
 * outline. The first half follows it, and the second one goes back. */
static void divide(const FlatLoops &flat, const FaceLoops &loops, const std::vector<uint32_t> &path, FaceLoops (&out)[2])
{
  Vector<int> loop_of; /* by corner */
  for (int loop = 0; loop < int(loops.size()); loop++) {
    for (size_t i = 0; i < loops[loop].size(); i++) {
      loop_of.append(loop);
    }
  }
  Vector<uint8_t> is_open; /* by loop: the path goes through it */
  is_open.resize(loops.size());
  std::fill(is_open.begin(), is_open.end(), uint8_t(0));
  Vector<int> half[2];
  Vector<double3> places; /* of the first half */
  const auto follow = [&](int side, uint32_t from, uint32_t to) {
    const int loop = loop_of[from];
    is_open[loop] = 1;
    for (uint32_t i = from;; i = i + 1 < flat.starts[loop + 1] ? i + 1 : flat.starts[loop]) {
      half[side].append(flat.numbers[i]);
      if (side == 0) {
        places.append(flat.places[i]);
      }
      if (i == to) {
        return;
      }
    }
  };
  const size_t last = path.size() - 1;
  follow(0, path[last], path[0]);
  for (size_t i = 1; i < last; i += 2) {
    follow(0, path[i], path[i + 1]);
  }
  follow(1, path[0], path[last]);
  for (size_t i = last - 1; i > 0; i -= 2) {
    follow(1, path[i], path[i - 1]);
  }
  out[0].append(std::move(half[0]));
  out[1].append(std::move(half[1]));

  /* the holes that the path leaves alone */
  const uint32_t ends[2] = {0, uint32_t(places.size())};
  const geom::PolyView<double> first{std::span<const double3>(places.data(), places.size()), ends};
  const int axis = geom::project_axis_canonical<double>(first);
  for (int loop = 0; loop < int(loops.size()); loop++) {
    if (is_open[loop]) {
      continue;
    }
    geom::PointClass at = geom::PointClass::Boundary;
    for (uint32_t i = flat.starts[loop]; i < flat.starts[loop + 1] && at == geom::PointClass::Boundary; i++) {
      at = geom::point_in_poly_proj<double>(flat.places[i], first, axis);
    }
    out[at == geom::PointClass::Outside ? 1 : 0].append(loops[loop]);
  }
}

int BandCuts::band_of(const FaceLoops &loops) const
{
  uint32_t low = UINT32_MAX, high = 0;
  for (const Vector<int> &loop : loops) {
    for (const int point : loop) {
      if (points_[point].level % 2 == 0) {
        return int(points_[point].level / 2) - 1;
      }
      low = std::min(low, points_[point].level);
      high = std::max(high, points_[point].level);
    }
  }
  return low < high ? int(low / 2) : std::min(int(low / 2), bands_.count - 1);
}

bool BandCuts::cut_face(int face)
{
  const Loops &all = *s_.loops();
  FaceLoops loops;
  for (int loop = all.first_loop(face); loop < all.first_loop(face + 1); loop++) {
    const int *corners = all.points(loop);
    const int count = all.size(loop);
    Vector<int> with_cuts;
    for (int i = 0; i < count; i++) {
      with_cuts.append(corners[i]);
      append_cuts(with_cuts, corners[i], corners[i + 1 < count ? i + 1 : 0]);
    }
    loops.append(std::move(with_cuts));
  }
  const double3 along(frame_.m[0][2], frame_.m[1][2], frame_.m[2][2]);
  /* a list, not a recursion: a face can have a thousand bands */
  Vector<FaceLoops, 1> work;
  work.append(std::move(loops));
  FlatLoops flat;
  Vector<uint32_t> levels;
  Vector<PersistentId> ids;
  std::vector<uint32_t> path;
  for (size_t at = 0; at < work.size(); at++) {
    flat.set(points_, work[at]);
    levels.clear();
    ids.clear();
    for (const int point : flat.numbers) {
      levels.append(points_[point].level);
      ids.append(points_[point].id);
    }
    const ops::bands_detail::FaceView<double> view{
        {std::span<const double3>(flat.places.data(), flat.places.size()),
         std::span<const uint32_t>(flat.starts.data(), flat.starts.size())},
        std::span<const uint32_t>(levels.data(), levels.size()),
        std::span<const PersistentId>(ids.data(), ids.size())};
    switch (ops::bands_detail::PathFinder<double>(view, along).find(path)) {
    case Found::Nothing: {
      const int band = band_of(work[at]);
      pieces_.append(Piece{face, band, std::move(work[at])});
      break;
    }
    case Found::Path: {
      FaceLoops halves[2];
      divide(flat, work[at], path, halves);
      work[at] = FaceLoops();
      work.append(std::move(halves[0]));
      work.append(std::move(halves[1]));
      break;
    }
    case Found::Stuck: {
      string message = op_says(call_) + "no way was found to cut ";
      append_face(message, s_, face);
      append(message, " into bands");
      call_.fail(std::move(message));
      return false;
    }
    }
  }
  return true;
}

bool BandCuts::run()
{
  const int count = s_.places()->size();
  points_.reserve_exact(size_t(count));
  for (int i = 0; i < count; i++) {
    const StepPoint &p = (*s_.places())[i];
    Point out;
    out.id = (*s_.point_ids())[i];
    out.place = double3(p.x * kStep, p.y * kStep, p.z * kStep);
    out.local = local_place(frame_, out.place);
    out.level = bands_.level_of(out.local[2]);
    points_.append(out);
  }
  for (int face = 0; face < s_.faces().size(); face++) {
    if (!cut_face(face) || !check_row_count(call_, int64_t(points_.size() + pieces_.size()))) {
      return false;
    }
  }
  return true;
}

} // namespace ubertopo::shape
