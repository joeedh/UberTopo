/* The corner solver of ops/chamfer in the middle of a straight edge (plan
 * docs/plans/2026-12-30-chamfers/remaining-corners.md, "Edges in one line"). The expected outlines are computed here, in
 * the plane of each side, and share no code with the solver. */

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "support/chamfer_check.h"
#include "ubertopo/ops/chamfer/corner_log.h"
#include "ubertopo/ops/chamfer/corner_style.h"

using namespace chamfer_check;
using ops::ChamferCorner;
using ops::CornerCode;
using ops::CornerPlane;
using ops::CornerPlaneKind;
using ops::CornerSolution;
using ops::CornerWay;

namespace {

using D3 = std::array<double, 3>;

D3 sum(double a, const D3 &x, double b, const D3 &y)
{
  return {a * x[0] + b * y[0], a * x[1] + b * y[1], a * x[2] + b * y[2]};
}
D3 cross3(const D3 &a, const D3 &b)
{
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
double dot3(const D3 &a, const D3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
double apart(const D3 &a, const D3 &b)
{
  const D3 d = sum(1, a, -1, b);
  return std::sqrt(dot3(d, d));
}

int g_logged = 0;

enum Part { Right, Left };
enum Side { Top, Front };

/* A vertex in the middle of a straight edge. The edge runs along x. The top is the plane z = 0 with y > 0, and the front is
 * at `angle` degrees from it: 270 for the edge of a box, under 180 for the bottom of a ditch. */
struct Line {
  double angle = 270;
  /* by part and side, 0 for a part that isn't selected */
  double distance[2][2] = {{1, 1}, {1, 1}};
  /* The edges inside the two sides: how far each moves in x while it goes 1 away from the straight edge. */
  std::vector<double> slopes[2];
  /* as in ChamferCorner */
  double step = 0, grid = 0, flat = 1e-9;

  bool selected(Part p) const
  {
    return distance[p][Top] > 0;
  }
  double largest() const
  {
    return std::max({distance[0][0], distance[0][1], distance[1][0], distance[1][1]});
  }
  bool equal() const
  {
    return distance[Right][Top] == distance[Left][Top] && distance[Right][Front] == distance[Left][Front];
  }
  bool crosses() const
  {
    return (distance[Right][Top] - distance[Left][Top]) * (distance[Right][Front] - distance[Left][Front]) < 0;
  }
  /* how close an edge has to come to a corner to end there */
  double near() const
  {
    return grid > 0 ? 2 * grid : 2 * std::max(1e-9 * largest(), 16 * step);
  }
};

/* Where the body is: the x axis, and the directions into the two sides. */
struct Frame {
  D3 x{1, 0, 0}, into[2];

  D3 at(int side, const std::array<double, 2> &p) const
  {
    return sum(p[0], x, p[1], into[side]);
  }
};

Frame frame_of(const Line &l)
{
  const double a = l.angle * 3.14159265358979323846 / 180;
  Frame f;
  f.into[Top] = {0, 1, 0};
  f.into[Front] = {0, l.angle == 270 ? 0 : std::cos(a), l.angle == 270 ? -1 : std::sin(a)};
  return f;
}

Frame turned_frame(Frame f, std::mt19937 &rng)
{
  for (int i = 0; i < 3; i++) {
    const double a = between(rng, 0, 6.2), c = std::cos(a), s = std::sin(a);
    const size_t p = size_t(i), q = (p + 1) % 3;
    for (D3 *v : {&f.x, &f.into[0], &f.into[1]}) {
      const double m = (*v)[p], n = (*v)[q];
      (*v)[p] = c * m - s * n;
      (*v)[q] = s * m + c * n;
    }
  }
  return f;
}

/* The slopes of a side from +x to -x. */
std::vector<double> in_order(const Line &l, int side)
{
  std::vector<double> s = l.slopes[side];
  std::sort(s.begin(), s.end(), std::greater<>());
  return s;
}

/* The solver's input. Face 0 is the one on the top beside the right part, and edge 0 is that part. @p off is how far
 * directions are off at random. */
ChamferCorner input_of(const Line &l, const Frame &f, uint32_t seed, double off = 0)
{
  std::mt19937 rng(seed);
  const auto shake = [&](D3 v) {
    for (double &x : v) {
      x += off > 0 ? between(rng, -off, off) : 0;
    }
    return v;
  };
  ChamferCorner c;
  c.vertex = id_of("vertex", 0, seed);
  c.step = l.step;
  c.grid = l.grid;
  c.flat = l.flat;
  const auto add = [&](const D3 &direction, const D3 &normal, int part, int before, int after) {
    ChamferCorner::Edge e;
    ChamferCorner::Face face;
    const int i = int(c.faces.size());
    e.id = id_of("edge", i, seed);
    face.id = id_of("face", i, seed);
    const D3 d = shake(direction), n = shake(normal);
    std::copy(d.begin(), d.end(), e.direction);
    std::copy(n.begin(), n.end(), face.normal);
    if (part >= 0 && l.selected(Part(part))) {
      e.selected = true;
      e.distance[0] = l.distance[part][before];
      e.distance[1] = l.distance[part][after];
    }
    c.faces.append(face);
    c.edges.append(e);
  };
  const D3 back = sum(-1, f.x, 0, f.x), top = cross3(f.x, f.into[Top]), front = cross3(back, f.into[Front]);
  add(f.x, top, Right, Front, Top);
  for (const double s : in_order(l, Top)) {
    add(f.at(Top, {s, 1}), top, -1, 0, 0);
  }
  add(back, front, Left, Top, Front);
  std::vector<double> up = in_order(l, Front);
  std::reverse(up.begin(), up.end());
  for (const double s : up) {
    add(f.at(Front, {s, 1}), front, -1, 0, 0);
  }
  return c;
}

/* What is expected of a side: the points on its border from -x to +x, each with its place along the edge and its distance
 * from it. The faces' outlines are parts of that. */
struct Border {
  std::vector<std::array<double, 2>> at;
  /* where the left part's contact line ends and the right one's starts */
  size_t left = 0, right = 0;
  /* the point where each inner edge ends, in the order of in_order() */
  std::vector<size_t> ends;
};

/* The position of the edge across on the two sides, if both parts have the same distances. Empty if two inner edges are
 * equally near, or one is just at the limit. */
std::optional<std::array<double, 2>> across(const Line &l, double unsure)
{
  std::array<double, 2> best{HUGE_VAL, HUGE_VAL};
  const double limit = 1.01 * l.largest(), band = 2e-6 * l.largest() + unsure;
  for (const int side : {Top, Front}) {
    for (const double s : l.slopes[side]) {
      const double at = s * l.distance[Right][side];
      if (std::fabs(std::fabs(at) - limit) < band) {
        return {};
      }
      if (std::fabs(at) <= limit && std::fabs(at) < std::fabs(best[side])) {
        best[side] = at;
      }
    }
    int near = 0;
    for (const double s : l.slopes[side]) {
      near += std::fabs(s * l.distance[Right][side]) < std::fabs(best[side]) + band;
    }
    if (best[side] < HUGE_VAL && near > 1) {
      return {};
    }
  }
  const double top = best[Top] < HUGE_VAL ? best[Top] : best[Front] < HUGE_VAL ? best[Front] : 0;
  return std::array<double, 2>{top, best[Front] < HUGE_VAL ? best[Front] : top};
}

/* Empty if the case is too close to a limit to say what is right. */
std::optional<Border> border_of(const Line &l, int side, double unsure)
{
  const double hl = l.distance[Left][side], hr = l.distance[Right][side];
  std::vector<std::array<double, 2>> step{{0, hl}};
  if (l.equal()) {
    const auto at = across(l, unsure);
    if (!at) {
      return {};
    }
    step[0][0] = (*at)[size_t(side)];
  }
  if (hl != hr) {
    step.push_back({0, hr});
  }
  /* each inner edge from the outside to the vertex */
  struct End {
    std::array<double, 2> at;
    int corner; /* of the step, or -1 */
  };
  std::vector<End> ends;
  for (const double s : in_order(l, side)) {
    const double len = std::sqrt(1 + s * s);
    /* the contact line that it meets. In x = 0 it comes to the farther one first */
    const double h = l.equal() ? hl : s > 0 ? hr : s < 0 ? hl : std::max(hl, hr);
    End e{{s * h, h}, -1};
    double first = 0;
    for (size_t i = 0; i < step.size(); i++) {
      const double miss = std::fabs(step[i][0] - s * step[i][1]) / len, along = (step[i][0] * s + step[i][1]) / len;
      if (step[i][1] == 0) {
        continue;
      }
      if (std::fabs(miss - l.near()) < 1e-6 * l.near() + unsure) {
        return {};
      }
      if (miss < l.near() && step[i][1] >= h - l.near() && along > first) {
        first = along;
        e = {step[i], int(i)};
      }
    }
    if (h == 0 && e.corner < 0) {
      e.corner = int(step[0][1] == 0 ? 0 : 1);
    }
    ends.push_back(e);
  }
  Border b;
  const auto more = [&](bool left) {
    for (size_t i = ends.size(); i-- > 0;) { /* from -x */
      const bool is_left = ends[i].at[0] < (l.equal() ? step[0][0] : 0);
      if (ends[i].corner >= 0 || is_left != left) {
        continue;
      }
      /* ends as close as this can become one point */
      if (!b.at.empty() && apart({b.at.back()[0], b.at.back()[1], 0}, {ends[i].at[0], ends[i].at[1], 0}) < l.near()) {
        return false;
      }
      b.at.push_back(ends[i].at);
    }
    return true;
  };
  if (!more(true)) {
    return {};
  }
  b.left = b.at.size();
  b.at.insert(b.at.end(), step.begin(), step.end());
  b.right = b.at.size() - 1;
  if (!more(false)) {
    return {};
  }
  for (const End &e : ends) {
    size_t i = e.corner >= 0 ? b.left + size_t(e.corner) : 0;
    while (e.corner < 0 && b.at[i] != e.at) {
      i++;
    }
    b.ends.push_back(i);
  }
  return b;
}

/* The points of a border from @p from to @p to, in this order. */
std::vector<D3> stretch(const Frame &f, const Border &b, int side, size_t from, size_t to)
{
  std::vector<D3> out;
  for (size_t i = from;; i += from < to ? 1 : size_t(-1)) {
    out.push_back(f.at(side, b.at[i]));
    if (i == to) {
      return out;
    }
  }
}

template <typename List> std::vector<D3> places(const CornerWay &w, const List &list)
{
  std::vector<D3> out;
  for (const uint32_t p : list) {
    out.push_back({w.points[p].at[0], w.points[p].at[1], w.points[p].at[2]});
  }
  return out;
}

bool same_places(const std::vector<D3> &a, const std::vector<D3> &b, double off)
{
  return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](const D3 &p, const D3 &q) { return apart(p, q) <= off; });
}

/* What is wrong with the parts of a way that say the same thing twice: outlines, the points' planes and the new edges. */
const char *wrong_lists(const ChamferCorner &c, const CornerWay &w)
{
  std::vector<std::set<CornerPlane>> planes(size_t(w.points.size()));
  std::map<std::pair<uint32_t, uint32_t>, CornerPlane> sides;
  bool twice = false;
  const auto outline = [&](const auto &list, CornerPlane name, bool closed) {
    for (int i = 0; i < int(list.size()); i++) {
      planes[list[i]].insert(name);
      if (closed || i + 1 < int(list.size())) {
        twice = !sides.emplace(std::pair(list[i], list[(i + 1) % int(list.size())]), name).second || twice;
      }
    }
  };
  for (int i = 0; i < int(c.faces.size()); i++) {
    outline(w.faces[i], {c.faces[i].id}, false);
    outline(w.chamfers[i], {c.edges[i].id, CornerPlaneKind::Chamfer}, false);
  }
  outline(w.end, w.end_plane, true);
  if (twice) {
    return "two outlines go along an edge in the same direction";
  }
  for (size_t p = 0; p < planes.size(); p++) {
    const auto &list = w.points[int(p)].planes;
    if (!std::equal(list.begin(), list.end(), planes[p].begin(), planes[p].end())) {
      return "the planes of a point";
    }
  }
  if (size_t(w.new_edges.size()) * 2 != sides.size()) {
    return "the number of new edges";
  }
  for (const CornerWay::Edge &e : w.new_edges) {
    const auto left = sides.find({e.a, e.b}), right = sides.find({e.b, e.a});
    if (left == sides.end() || right == sides.end() || !(left->second == e.left) || !(right->second == e.right)) {
      return "a new edge";
    }
  }
  return nullptr;
}

/* Compares a solution with the expected outlines. */
const char *wrong_line(const Line &l, const Frame &f, const Border (&b)[2], const ChamferCorner &c, const CornerSolution &s,
                       double off)
{
  if (!s.ok() || s.ways.size() != 1 || s.chosen != 0 || s.fell_back) {
    return "not exactly one way";
  }
  const CornerWay &w = s.ways[0];
  if (w.patch.size() != 0 || w.faces.size() != c.faces.size() || w.chamfers.size() != c.edges.size()) {
    return "the number of outlines";
  }
  /* the faces of the top come from +x, those of the front from -x */
  const size_t tops = b[Top].ends.size() + 1, fronts = b[Front].ends.size() + 1;
  for (size_t j = 0; j < tops; j++) {
    const size_t from = j + 1 < tops ? b[Top].ends[j] : 0, to = j > 0 ? b[Top].ends[j - 1] : b[Top].at.size() - 1;
    if (!same_places(places(w, w.faces[int(j)]), stretch(f, b[Top], Top, from, to), off)) {
      return "the outline of a face on top";
    }
  }
  for (size_t j = 0; j < fronts; j++) { /* j counts from +x */
    const size_t from = j > 0 ? b[Front].ends[j - 1] : b[Front].at.size() - 1, to = j + 1 < fronts ? b[Front].ends[j] : 0;
    if (!same_places(places(w, w.faces[int(tops + fronts - 1 - j)]), stretch(f, b[Front], Front, from, to), off)) {
      return "the outline of a face in front";
    }
  }
  const auto joined = [](std::vector<D3> p, const std::vector<D3> &q) {
    p.insert(p.end(), q.begin(), q.end());
    return p;
  };
  for (int i = 0; i < int(c.edges.size()); i++) {
    std::vector<D3> want;
    if (i == 0 && l.selected(Right)) {
      want = joined(stretch(f, b[Top], Top, b[Top].at.size() - 1, b[Top].right),
                    stretch(f, b[Front], Front, b[Front].right, b[Front].at.size() - 1));
    }
    if (i == int(tops) && l.selected(Left)) {
      want = joined(stretch(f, b[Front], Front, 0, b[Front].left), stretch(f, b[Top], Top, b[Top].left, 0));
    }
    if (!same_places(places(w, w.chamfers[i]), want, off)) {
      return "the outline of a chamfer";
    }
  }
  /* the end face, or the edge across */
  std::vector<D3> ring;
  for (const auto &[side, i] : {std::pair(Top, b[Top].left), std::pair(Top, b[Top].right), std::pair(Front, b[Front].right),
                                std::pair(Front, b[Front].left)})
  {
    const D3 p = f.at(side, b[side].at[i]);
    if (ring.empty() || (apart(p, ring.back()) > 1e-12 && apart(p, ring[0]) > 1e-12)) {
      ring.push_back(p);
    }
  }
  double length = 0;
  for (size_t i = 0; i < ring.size(); i++) {
    length += apart(ring[i], ring[(i + 1) % ring.size()]);
  }
  if (l.equal()) {
    length /= 2; /* there and back */
    if (w.end.size() != 0 || w.joined != 1) {
      return "an end face between equal chamfers";
    }
  }
  else {
    std::vector<D3> have = places(w, w.end);
    if (have.size() != ring.size() || w.joined != 0 || !w.end_plane.is_end()) {
      return "the end face";
    }
    D3 area{0, 0, 0};
    for (size_t i = 0; i < have.size(); i++) {
      const D3 &p = have[i];
      area = sum(1, area, 0.5, cross3(p, have[(i + 1) % have.size()]));
      if (std::none_of(ring.begin(), ring.end(), [&](const D3 &q) { return apart(p, q) <= off; })) {
        return "a corner of the end face";
      }
    }
    const D3 n{w.end_normal[0], w.end_normal[1], w.end_normal[2]};
    if (std::fabs(std::fabs(dot3(n, f.x)) - 1) > 1e-6 || dot3(n, area) <= 0) {
      return "the end face's normal";
    }
  }
  if (std::fabs(length - w.length) > 8 * off) {
    return "the length of the new edges";
  }
  return wrong_lists(c, w);
}

void show(const Line &l, const ChamferCorner &c, const CornerSolution &s)
{
  fprintf(stderr, "    angle %.17g, right %.17g %.17g, left %.17g %.17g, step %g, grid %g\n", l.angle, l.distance[0][0],
          l.distance[0][1], l.distance[1][0], l.distance[1][1], l.step, l.grid);
  for (const int side : {Top, Front}) {
    fprintf(stderr, "    %s:", side == Top ? "top" : "front");
    for (const double x : l.slopes[side]) {
      fprintf(stderr, " %.17g", x);
    }
    fprintf(stderr, "\n");
  }
  fprintf(stderr, "    %s, %d ways %s\n", ops::corner_code_name(s.code), int(s.ways.size()), s.message.c_str());
  for (const CornerWay &w : s.ways) {
    for (const CornerWay::Point &p : w.points) {
      fprintf(stderr, "    (%.9g %.9g %.9g)", p.at[0], p.at[1], p.at[2]);
    }
    fprintf(stderr, "\n");
  }
  fprintf(stderr, "    %s\n", ops::write_corner(c, s.code).c_str());
}

/* The chosen way and the solver's other half. */
void same_line(const Line &l, const ChamferCorner &c)
{
  ops::StraightEdge e;
  UT_CHECK(ops::in_straight_edge(c, e));
  const uint32_t tops = uint32_t(l.slopes[Top].size() + 1), all = uint32_t(c.faces.size());
  uint32_t least = 0;
  for (uint32_t i = 0; i < all; i++) {
    least = c.faces[i].id < c.faces[least].id ? i : least;
  }
  const int top = least < tops ? 0 : 1;
  bool good = e.edges[top] == 0 && e.edges[1 - top] == tops && uint32_t(e.faces[top].size()) == tops &&
              uint32_t(e.faces[1 - top].size()) == all - tops;
  for (uint32_t i = 0; good && i < all; i++) {
    good = i < tops ? e.faces[top][i] == i : e.faces[1 - top][i - tops] == i;
  }
  UT_CHECK(good);
  ChamferCorner none = c;
  for (ChamferCorner::Edge &x : none.edges) {
    x.selected = false;
  }
  ops::StraightEdge f;
  UT_CHECK(ops::in_straight_edge(none, f, l.largest()) && f.edges[0] == e.edges[0] && f.edges[1] == e.edges[1]);

  for (const ops::CornerPatchStyle style : {ops::CornerPatchStyle::Flat, ops::CornerPatchStyle::Square}) {
    UT_CHECK(ops::solve_corner_style(c, style).code == CornerCode::EdgesInLine);
  }
}

/* The same corner from another start gives the same bits. */
void other_start(const ChamferCorner &c, const CornerSolution &s, int first)
{
  const int k = int(c.faces.size());
  ChamferCorner t = c;
  for (int i = 0; i < k; i++) {
    t.faces[i] = c.faces[(i + first) % k];
    t.edges[i] = c.edges[(i + first) % k];
  }
  const CornerSolution r = ops::solve_corner(t);
  bool same = r.code == s.code && r.ways.size() == s.ways.size();
  for (int w = 0; same && w < int(s.ways.size()); w++) {
    const CornerWay &x = s.ways[w], &y = r.ways[w];
    for (int i = 0; i < k; i++) {
      same = same && places(x, x.faces[(i + first) % k]) == places(y, y.faces[i]) &&
             places(x, x.chamfers[(i + first) % k]) == places(y, y.chamfers[i]);
    }
    same = same && places(x, x.end).size() == places(y, y.end).size() && x.length == y.length && x.volume == y.volume;
  }
  UT_CHECK(same);
}

/* A mirrored corner gives the mirrored result. */
void mirrored(const ChamferCorner &c, const CornerSolution &s, double off)
{
  const int k = int(c.faces.size());
  ChamferCorner m = c;
  for (int i = 0; i < k; i++) {
    m.faces[i] = c.faces[k - 1 - i];
    m.faces[i].normal[0] *= -1;
    m.edges[i] = c.edges[(k - i) % k];
    m.edges[i].direction[0] *= -1;
    std::swap(m.edges[i].distance[0], m.edges[i].distance[1]);
  }
  const CornerSolution r = ops::solve_corner(m);
  const auto turned_around = [&](std::vector<D3> p) {
    std::reverse(p.begin(), p.end());
    for (D3 &x : p) {
      x[0] *= -1;
    }
    return p;
  };
  bool same = r.code == s.code && r.ways.size() == s.ways.size();
  for (int w = 0; same && w < int(s.ways.size()); w++) {
    const CornerWay &x = s.ways[w], &y = r.ways[w];
    same = x.end.size() == y.end.size();
    for (int i = 0; i < k; i++) {
      same = same && same_places(places(y, y.faces[i]), turned_around(places(x, x.faces[k - 1 - i])), off) &&
             same_places(places(y, y.chamfers[i]), turned_around(places(x, x.chamfers[(k - i) % k])), off);
    }
  }
  UT_CHECK(same);
}

/* Solves a corner and compares everything. False if the case is too close to a limit. */
bool check_line(const Line &l, const Frame &f, uint32_t seed, double shake = 0)
{
  const ChamferCorner c = input_of(l, f, seed, shake);
  const CornerSolution s = ops::solve_corner(c);
  double steep = 1;
  for (const int side : {Top, Front}) {
    for (const double x : l.slopes[side]) {
      steep = std::max(steep, 1 + x * x);
    }
  }
  const double off = (1e-9 + 40 * shake * steep) * l.largest();
  const char *why = nullptr;
  if (l.crosses()) {
    why = s.code == CornerCode::EdgesInLine && s.id == c.vertex && s.ways.isEmpty() ? nullptr : "crossing distances";
  }
  else {
    const double unsure = (1e-9 + 20 * shake) * l.largest();
    const std::optional<Border> top = border_of(l, Top, unsure), front = border_of(l, Front, unsure);
    if (!top || !front) {
      return false;
    }
    const Border b[2] = {*top, *front};
    why = wrong_line(l, f, b, c, s, off);
  }
  if (why) {
    fprintf(stderr, "  seed %u: %s\n", seed, why);
    show(l, c, s);
    UT_CHECK(false);
    return true;
  }
  same_line(l, c);
  other_start(c, s, 1 + int(seed % uint32_t(c.faces.size() - 1)));
  mirrored(c, s, 2 * off);
  return true;
}

/* The three kinds of coordinates as the operator sees them at (4, 0, 5): what a unit is, and how things are rounded. */
struct Coordinates {
  const char *name;
  double unit, step, grid;
};
const Coordinates kCoordinates[] = {
  {"double", 1, std::ldexp(1.0, -51), 0},
  {"float", 1, std::ldexp(1.0, -22), 0},
  {"lattice", 1024, 0, 1},
};

/* The table in the plan, for a box with its front at y = 0, its top at z = 5 and the vertex at (4, 0, 5). A distance pair is
 * (front, top). */
void test_table()
{
  struct Row {
    const char *what;
    std::array<double, 2> left, right; /* front, top */
    std::vector<double> back;          /* where the edges on top reach y = 6 */
    std::vector<double> bottom;        /* where the edges in front reach z = 0 */
    std::vector<D3> points;
    int end;
  };
  const double t = 1.0 / 3;
  const Row rows[] = {
    {"both", {1, 1}, {1, 1}, {}, {}, {{4, 0, 4}, {4, 1, 5}}, 0},
    {"both, top divided square across", {1, 1}, {1, 1}, {4}, {}, {{4, 0, 4}, {4, 1, 5}}, 0},
    {"both, top divided at a slant", {1, 1}, {1, 1}, {6}, {}, {{4 + t, 0, 4}, {4 + t, 1, 5}}, 0},
    {"both, front divided at a slant", {1, 1}, {1, 1}, {}, {2}, {{3.6, 0, 4}, {3.6, 1, 5}}, 0},
    {"both, front and top divided", {1, 1}, {1, 1}, {6}, {2}, {{3.6, 0, 4}, {4 + t, 1, 5}}, 0},
    {"both, top divided three times", {1, 1}, {1, 1}, {2, 4, 6}, {}, {{4, 0, 4}, {4 - t, 1, 5}, {4, 1, 5}, {4 + t, 1, 5}}, 0},
    {"both, divided at 45 degrees", {1, 1}, {1, 1}, {10}, {}, {{5, 0, 4}, {5, 1, 5}}, 0},
    {"both, divided at 45 degrees to the left", {1, 1}, {1, 1}, {-2}, {}, {{3, 0, 4}, {3, 1, 5}}, 0},
    {"both, divided at a sharp angle", {1, 1}, {1, 1}, {16}, {}, {{4, 0, 4}, {4, 1, 5}, {6, 1, 5}}, 0},
    {"both, front divided at a sharp angle, top slanted", {1, 1}, {1, 1}, {6}, {-6}, {{4 + t, 0, 4}, {2, 0, 4}, {4 + t, 1, 5}}, 0},
    {"both, uneven", {1, 2}, {1, 2}, {6}, {}, {{4 + 2 * t, 0, 4}, {4 + 2 * t, 2, 5}}, 0},
    {"left", {1, 1}, {0, 0}, {}, {}, {{4, 0, 4}, {4, 1, 5}, {4, 0, 5}}, 3},
    {"right", {0, 0}, {1, 1}, {}, {}, {{4, 0, 4}, {4, 1, 5}, {4, 0, 5}}, 3},
    {"right, top divided square across", {0, 0}, {1, 1}, {4}, {}, {{4, 0, 4}, {4, 1, 5}, {4, 0, 5}}, 3},
    {"right, top divided on its side", {0, 0}, {1, 1}, {6}, {}, {{4, 0, 4}, {4, 1, 5}, {4 + t, 1, 5}, {4, 0, 5}}, 3},
    {"right, top divided on the other side", {0, 0}, {1, 1}, {2}, {}, {{4, 0, 4}, {4, 1, 5}, {4, 0, 5}}, 3},
    {"1 and 1.5", {1, 1}, {1.5, 1.5}, {}, {}, {{4, 0, 4}, {4, 1, 5}, {4, 0, 3.5}, {4, 1.5, 5}}, 4},
    {"1 and 1.5, top divided square across", {1, 1}, {1.5, 1.5}, {4}, {}, {{4, 0, 4}, {4, 1, 5}, {4, 0, 3.5}, {4, 1.5, 5}}, 4},
    {"1 and 1.5, top divided at a slant", {1, 1}, {1.5, 1.5}, {6}, {},
     {{4, 0, 4}, {4, 1, 5}, {4, 0, 3.5}, {4, 1.5, 5}, {4.5, 1.5, 5}}, 4},
    {"(1, 1) and (1, 1.5)", {1, 1}, {1, 1.5}, {}, {}, {{4, 0, 4}, {4, 1, 5}, {4, 1.5, 5}}, 3},
    {"(1, 1) and (1, 1.5), top divided at a slant", {1, 1}, {1, 1.5}, {2}, {},
     {{4, 0, 4}, {4, 1, 5}, {4, 1.5, 5}, {4 - t, 1, 5}}, 3},
    {"(1, 1.5) and (1.5, 1)", {1, 1.5}, {1.5, 1}, {}, {}, {}, 0},
    {"(1, 1.5) and (1.5, 1), top divided", {1, 1.5}, {1.5, 1}, {6}, {}, {}, 0},
  };
  int checked = 0;
  for (const Coordinates &kind : kCoordinates) {
    for (const Row &row : rows) {
      Line l;
      l.step = kind.step;
      l.grid = kind.grid;
      for (const auto &[part, d] : {std::pair(Left, row.left), std::pair(Right, row.right)}) {
        l.distance[part][Front] = d[0] * kind.unit;
        l.distance[part][Top] = d[1] * kind.unit;
      }
      for (const double x : row.back) {
        l.slopes[Top].push_back((x - 4) / 6);
      }
      for (const double x : row.bottom) {
        l.slopes[Front].push_back((x - 4) / 5);
      }
      for (uint32_t seed = 1; seed < 9; seed++) { /* every seed has the ids in another order */
        const ChamferCorner c = input_of(l, frame_of(l), seed);
        const CornerSolution s = ops::solve_corner(c);
        bool good = s.ok() == !row.points.empty();
        if (s.ok() && good) {
          const CornerWay &w = s.ways[0];
          good = s.ways.size() == 1 && size_t(w.points.size()) == row.points.size() && int(w.end.size()) == row.end;
          for (const D3 &p : row.points) {
            bool found = false;
            for (const CornerWay::Point &q : w.points) {
              const D3 at{4 + q.at[0] / kind.unit, q.at[1] / kind.unit, 5 + q.at[2] / kind.unit};
              found = found || apart(p, at) < 1e-9;
            }
            good = good && found;
          }
        }
        else if (good) {
          good = s.code == CornerCode::EdgesInLine && s.id == c.vertex;
        }
        if (!good) {
          fprintf(stderr, "  %s, %s, seed %u\n", row.what, kind.name, seed);
          show(l, c, s);
          UT_CHECK(false);
        }
        UT_CHECK(check_line(l, frame_of(l), seed));
        checked++;
      }
    }
  }
  printf("  the table: %d corners\n", checked);
}

/* Random angles, distances and inner edges. Half of the edges are within 0.002 of square across. */
void test_random(int count, uint32_t seed = 41)
{
  std::mt19937 rng(seed);
  int checked[3] = {0, 0, 0}, kinds[4] = {0, 0, 0, 0}, unsure = 0;
  for (int i = 0; i < count; i++) {
    const int k = i % 3;
    const Coordinates &kind = kCoordinates[k];
    Line l;
    l.angle = between(rng, 25, 155) + (rng() % 2 ? 180 : 0);
    l.step = kind.step;
    l.grid = kind.grid;
    const auto wide = [&] { return kind.unit * between(rng, 0.1, 2); };
    const double a = wide(), b = rng() % 2 ? a : wide();
    const int what = int(rng() % 4);
    kinds[what]++;
    for (const Part p : {Right, Left}) {
      l.distance[p][Top] = a;
      l.distance[p][Front] = b;
    }
    const Part p = Part(rng() % 2);
    if (what == 1) {
      l.distance[p][Top] = l.distance[p][Front] = 0;
    }
    if (what == 2) {
      l.distance[p][rng() % 2] *= between(rng, 1.05, 2);
    }
    if (what == 3) {
      l.distance[p][Top] *= between(rng, 1.05, 2);
      l.distance[p][Front] *= rng() % 4 ? between(rng, 1.05, 2) : between(rng, 0.5, 0.95);
    }
    for (const int side : {Top, Front}) {
      for (uint32_t n = rng() % 4; n > 0; n--) {
        l.slopes[side].push_back(rng() % 2 ? between(rng, -0.002, 0.002) : std::tan(between(rng, -1.4, 1.4)));
      }
    }
    /* Rounded coordinates turn directions a little. The solver takes 1e-4. */
    const double shake = i % 2 == 0 ? 0 : k == 0 ? 0 : k == 1 ? 1e-7 : 1e-5;
    l.flat = shake > 0 ? 10 * shake : 1e-9;
    if (check_line(l, turned_frame(frame_of(l), rng), rng(), shake)) {
      checked[k]++;
    }
    else {
      unsure++;
    }
  }
  printf("  random: %d with double, %d with float, %d on the lattice, %d too close to a limit; %d equal, %d with one part, "
         "%d with one other distance, %d with two\n",
         checked[0], checked[1], checked[2], unsure, kinds[0], kinds[1], kinds[2], kinds[3]);
  UT_CHECK(unsure < count / 5);
}

/* Two inner edges that end equally far from the middle: the one with the smaller id counts, also in a mirrored corner. */
void test_ties()
{
  int left = 0, right = 0;
  for (uint32_t seed = 1; seed <= 40; seed++) {
    Line l;
    l.slopes[Top] = {-0.3, 0.3};
    const ChamferCorner c = input_of(l, frame_of(l), seed);
    const CornerSolution s = ops::solve_corner(c);
    UT_CHECK(s.ok() && s.ways.size() == 1 && s.ways[0].points.size() == 3);
    if (!s.ok()) {
      continue;
    }
    /* edge 1 is the one on the right */
    const double want = c.edges[1].id < c.edges[2].id ? 0.3 : -0.3;
    (want > 0 ? right : left)++;
    int found = 0;
    for (const CornerWay::Point &p : s.ways[0].points) {
      found += std::fabs(p.at[0] - want) < 1e-9;
    }
    UT_CHECK(found == 2); /* one on top and one in front */
    other_start(c, s, 1 + int(seed % 3));
    mirrored(c, s, 1e-9);
  }
  UT_CHECK(left > 5 && right > 5);
}

/* How far an inner edge is moved to end in a corner. On the lattice this stays 2 steps, even if the operator tries again and
 * makes points one that are up to 16 steps apart. */
void test_reach()
{
  Line l;
  l.grid = 1;
  l.distance[Left][Top] = l.distance[Left][Front] = 1000;
  l.distance[Right][Top] = l.distance[Right][Front] = 1500;
  for (const double step : {0.0, 1.0}) {
    l.step = step;
    const double merge = step > 0 ? 16 : 0;
    for (const double miss : {-30.0, -20.0, -1.5, -0.5, 0.5, 1.5, 20.0, 30.0}) {
      l.slopes[Top] = {miss / (miss > 0 ? 1500 : 1000)};
      const ChamferCorner c = input_of(l, frame_of(l), 3);
      const CornerSolution s = ops::solve_corner(c);
      const bool apart = std::fabs(miss) > std::max(2.0, merge);
      UT_CHECK(s.ok() && int(s.ways[0].points.size()) == (apart ? 5 : 4) && s.ways[0].end.size() == 4);
      UT_CHECK(check_line(l, frame_of(l), 3));
    }
  }
}

/* With ChamferCorner::square, the edge across is at the vertex, whatever edges divide the faces. */
void test_square()
{
  for (const Coordinates &kind : kCoordinates) {
    for (const double slope : {0.8, -0.3, 0.01, 2.0}) {
      for (uint32_t seed = 1; seed < 9; seed++) {
        Line l;
        l.step = kind.step;
        l.grid = kind.grid;
        for (const Part p : {Right, Left}) {
          l.distance[p][Top] = l.distance[p][Front] = kind.unit;
        }
        l.slopes[Top] = {slope};
        l.slopes[Front] = {-slope / 2, slope};
        ChamferCorner c = input_of(l, frame_of(l), seed);
        c.square = true;
        const CornerSolution s = ops::solve_corner(c);
        UT_CHECK(s.ok() && s.ways[0].points.size() == 5 && s.ways[0].end.isEmpty());
        int across = 0;
        for (const CornerWay::Edge &e : s.ok() ? s.ways[0].new_edges : litestl::util::Vector<CornerWay::Edge>()) {
          if (e.left.kind == ops::CornerPlaneKind::Chamfer && e.right.kind == ops::CornerPlaneKind::Chamfer) {
            const double *a = s.ways[0].points[e.a].at, *b = s.ways[0].points[e.b].at;
            across += std::fabs(a[0]) < 1e-9 * kind.unit && std::fabs(b[0]) < 1e-9 * kind.unit;
          }
        }
        UT_CHECK(across == 1);
        other_start(c, s, 2);
      }
    }
  }
}

/* in_straight_edge() where the answer isn't simply yes, and the name of a way. */
void test_calls()
{
  Line l;
  l.slopes[Top] = {0.4, -0.2};
  const ChamferCorner good = input_of(l, frame_of(l), 5);
  ops::StraightEdge e;
  const auto straight = [&](double distance, const auto &change) {
    ChamferCorner c = good;
    change(c);
    return ops::in_straight_edge(c, e, distance);
  };
  UT_CHECK(straight(0, [](ChamferCorner &) {}));
  /* wrong input */
  UT_CHECK(!straight(0, [](ChamferCorner &c) { c.edges.pop_back(); }));
  UT_CHECK(!straight(0, [](ChamferCorner &c) { c.faces[1].id = c.faces[0].id; }));
  UT_CHECK(!straight(0, [](ChamferCorner &c) { c.faces[1].normal[2] = 0; }));
  UT_CHECK(!straight(0, [](ChamferCorner &c) { c.edges[1].selected = true, c.edges[1].distance[0] = 1; }));
  /* all in one plane */
  const auto none = [](ChamferCorner &c) {
    for (ChamferCorner::Edge &x : c.edges) {
      x.selected = false;
    }
  };
  UT_CHECK(!straight(1, [&](ChamferCorner &c) {
    none(c);
    const double up[3] = {0, 0, 1};
    std::copy(up, up + 3, c.faces[3].normal);
  }));
  /* a real corner */
  UT_CHECK(!ops::in_straight_edge(chamfer_check::input_of(*cube_corner(1), 1), e));
  /* A face on top that is tilted by 1e-5. It counts as in one plane if points that are 1.6e-5 apart are one, which depends
   * on the distance. */
  const auto tilted = [&](ChamferCorner &c) {
    none(c);
    c.step = 1e-6;
    /* around the edge between the first two faces */
    const D3 u{0.4, 1, 0};
    const double k = 1e-5 / std::sqrt(dot3(u, u));
    c.faces[0].normal[0] = u[1] * k;
    c.faces[0].normal[1] = -u[0] * k;
    /* edge 0 has to be in this plane, and in the front */
    c.edges[0].direction[2] = -u[1] * k;
    c.edges[0].direction[0] = 1;
  };
  UT_CHECK(straight(1, tilted) && e.faces[0].size() + e.faces[1].size() == 4);
  UT_CHECK(!straight(100, tilted));
  UT_CHECK(!straight(0, tilted));
  /* An edge that is farther out of the plane of its faces than solve_corner() takes, but not farther than faces in one plane
   * can be tilted against each other. */
  ChamferCorner off = good;
  off.edges[1].direction[2] = 5e-4;
  UT_CHECK(!ops::in_straight_edge(off, e));
  off.flat = 1e-3;
  UT_CHECK(ops::in_straight_edge(off, e));
  UT_CHECK(ops::solve_corner(off).code == CornerCode::BadInput);
  /* the name of the only way finds it again, also if the distances have changed */
  const CornerSolution s = ops::solve_corner(good);
  UT_CHECK(s.ok());
  if (s.ok()) {
    ChamferCorner wider = good;
    for (ChamferCorner::Edge &x : wider.edges) {
      x.distance[0] *= 1.5;
      x.distance[1] *= 1.5;
    }
    const CornerSolution t = ops::solve_corner(wider, &s.ways[0].name);
    UT_CHECK(t.ok() && t.chosen == 0 && !t.fell_back);
  }
  /* the operator's text for crossing distances and for the other styles */
  ChamferCorner crossed = good;
  crossed.edges[0].distance[0] = 2;
  crossed.edges[3].distance[0] = 2;
  const CornerSolution no = ops::solve_corner(crossed);
  UT_CHECK(no.code == CornerCode::EdgesInLine && no.id == good.vertex && !no.message.empty());
  const auto flat = ops::solve_corner_style(good, ops::CornerPatchStyle::Flat);
  UT_CHECK(flat.code == CornerCode::EdgesInLine && flat.message == "the vertex is in the middle of a straight edge");
}

} // namespace

int main()
{
  ops::set_corner_log([](std::string_view) { g_logged++; });
  test_table();
  test_ties();
  test_reach();
  test_square();
  test_calls();
  test_random(6000);
  UT_CHECK(g_logged == 0); /* these corners aren't gaps in the solver */
  return ut_test_end();
}
