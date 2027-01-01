#pragma once

/* Compares the corners with a patch from ops/chamfer/corner_style.h with a second version of the rules in the plan
 * (docs/plans/2026-12-30-chamfers/corner-styles.md), and checks them in exact fractions.
 *
 * Where the rules put an end at a meeting or square to one, the exact point is computed from the planes. The other ends
 * have no exact place. There the point is a nearby fraction that lies exactly on its line. */

#include <functional>

#include "ubertopo/ops/chamfer/corner_style.h"

#include "chamfer_check.h"

namespace chamfer_check {

using Style = ops::CornerPatchStyle;

/* A contact line of a selected edge, in the face before the edge (side 0) or after it (side 1), or a kept edge. */
struct Line {
  int edge = 0, side = 0;
  bool kept = false;
};

/* Line r lies between entry r of the ring and the next one. */
inline std::vector<Line> lines_of(const std::vector<ex::Entry> &ring)
{
  std::vector<Line> out;
  for (size_t r = 0; r < ring.size(); r++) {
    const ex::Entry &next = ring[(r + 1) % ring.size()];
    if (ring[r].chamfer) {
      out.push_back({ring[r].source, 1, false});
    }
    else if (next.chamfer) {
      out.push_back({next.source, 0, false});
    }
    else {
      out.push_back({next.faces.front(), 0, true});
    }
  }
  return out;
}

/* Where a line ends. */
struct End {
  double at = 0; /* in units of the largest distance */
  enum Kind {
    Foot,   /* the point closest to the vertex */
    Meet,   /* where the two lines of face `with` cross */
    Square, /* square to the meeting on line `with` */
    Free,   /* only the number is known */
  } kind = Foot;
  int with = 0;
};

class Rules {
public:
  /* With @p level, all distances are 1. */
  Rules(const ex::Corner &c, bool level = false) : c_(c), ring_(ex::ring_of(c)), lines_(lines_of(ring_)), n_(int(ring_.size()))
  {
    unit_ = largest_distance(c);
    for (const Line &l : lines_) {
      const I3 r = c.ray[size_t(l.edge)];
      const double size = std::sqrt(double(dot(r, r)));
      dirs_.push_back({double(r[0]) / size, double(r[1]) / size, double(r[2]) / size});
      ex::D3 foot{0, 0, 0};
      if (!l.kept) {
        const I3 s = c.square(size_t(l.edge), l.side);
        const double d = (level ? 1 : c.distance(size_t(l.edge), l.side) / unit_) / std::sqrt(double(dot(s, s)));
        foot = {double(s[0]) * d, double(s[1]) * d, double(s[2]) * d};
      }
      feet_.push_back(foot);
    }
    for (int p = 0; p < n_; p++) {
      crossings_.push_back(ring_[size_t(p)].chamfer ? Crossing() : crossing(p));
    }
  }

  const std::vector<ex::Entry> &ring() const
  {
    return ring_;
  }
  const std::vector<Line> &lines() const
  {
    return lines_;
  }
  ex::D3 place(int r, double at) const
  {
    const ex::D3 &f = feet_[size_t(r)], &d = dirs_[size_t(r)];
    return {f[0] + at * d[0], f[1] + at * d[1], f[2] + at * d[2]};
  }

  std::vector<End> ends(Style style) const
  {
    std::vector<End> out(static_cast<size_t>(n_));
    /* kept edges */
    for (int r = 0; r < n_; r++) {
      if (!lines_[size_t(r)].kept) {
        continue;
      }
      bool any = false;
      for (const auto &[face, other] : {std::pair(r, before(r)), std::pair(after(r), after(r))}) {
        const Crossing &x = crossings_[size_t(face)];
        const End e = own(r, face);
        if (!lines_[size_t(other)].kept && x.known && (!any || e.at > out[size_t(r)].at)) {
          out[size_t(r)] = e;
          any = true;
        }
      }
    }
    const std::vector<End> raw = out;
    for (int p = 0; p < n_; p++) {
      const size_t a = size_t(before(p)), b = size_t(p);
      if (lines_[a].kept && lines_[b].kept && raw[a].at < 0 && raw[b].at < 0) {
        out[a] = out[b] = End();
      }
    }
    /* the two contact lines of each chamfer */
    for (int p = 0; p < n_; p++) {
      if (!ring_[size_t(p)].chamfer) {
        continue;
      }
      const int a = before(p), b = p;
      const End at_a = own(a, a), at_b = own(b, after(p));
      if (style == Style::Square) {
        out[size_t(a)] = at_a.at >= at_b.at ? at_a : square(at_b, b);
        out[size_t(b)] = at_a.at >= at_b.at ? square(at_a, a) : at_b;
        continue;
      }
      out[size_t(a)] = go_on(at_a, at_b, b, a, before(a), out);
      out[size_t(b)] = go_on(at_b, at_a, a, after(p), after(p), out);
    }
    return out;
  }

  /* Holds the exact point (or a point exactly on the line). */
  ex::Point point(int r, const End &e) const
  {
    const Line &l = lines_[size_t(r)];
    const I3 ray = c_.ray[size_t(l.edge)];
    const ex::Point foot(foot_of(l), ex::big(1));
    switch (e.kind) {
    case End::Foot:
      return foot;
    case End::Meet:
      return meeting(e.with);
    case End::Square: {
      const ex::Point p = meeting(crossed_face(e.with));
      return along(foot, ray, dot(p.x, ex::big(ray)), p.w * ex::big(dot(ray, ray)));
    }
    case End::Free:
      break;
    }
    const double steps = std::ldexp(e.at * unit_ / std::sqrt(double(dot(ray, ray))), ex::kFine + 20);
    return along(foot, ray, ex::big(std::llround(steps)), ex::big(1 << 20));
  }

private:
  const ex::Corner &c_;
  std::vector<ex::Entry> ring_;
  std::vector<Line> lines_;
  int n_;
  double unit_ = 1;
  std::vector<ex::D3> dirs_, feet_;

  /* where the lines before and after a face cross */
  struct Crossing {
    bool known = false;
    double before = 0, after = 0;
    double weight = 1;
  };
  std::vector<Crossing> crossings_;

  int before(int i) const
  {
    return (i + n_ - 1) % n_;
  }
  int after(int i) const
  {
    return (i + 1) % n_;
  }

  Crossing crossing(int p) const
  {
    const size_t a = size_t(before(p)), b = size_t(p);
    const I3 ra = c_.ray[size_t(lines_[a].edge)], rb = c_.ray[size_t(lines_[b].edge)];
    if (ex::cross(ra, rb) == I3{0, 0, 0}) {
      return {};
    }
    const ex::D3 n = ex::about(ring_[b].plane), u = dirs_[a], v = dirs_[b];
    const ex::D3 w{feet_[b][0] - feet_[a][0], feet_[b][1] - feet_[a][1], feet_[b][2] - feet_[a][2]};
    const auto det = [&](const ex::D3 &x, const ex::D3 &y) {
      const ex::D3 z = ex::cross(x, y);
      return z[0] * n[0] + z[1] * n[1] + z[2] * n[2];
    };
    Crossing x;
    x.known = true;
    x.before = det(w, v) / det(u, v);
    x.after = det(w, u) / det(u, v);
    if (x.before <= 0 || x.after <= 0) {
      const double far = std::max(std::fabs(x.before), std::fabs(x.after));
      x.weight = far <= 5 ? 1 : far >= 10 ? 0 : (10 - far) / 5;
      x.before *= x.weight;
      x.after *= x.weight;
    }
    return x;
  }

  /* the end of line r at the meeting on a face beside it */
  End own(int r, int face) const
  {
    const Crossing &x = crossings_[size_t(face)];
    if (!x.known || x.weight == 0) {
      return {};
    }
    return {r == face ? x.after : x.before, x.weight == 1 ? End::Meet : End::Free, face};
  }
  End square(const End &e, int line) const
  {
    return e.kind == End::Meet ? End{e.at, End::Square, line} : e;
  }
  /* Rule 4 for a line that would end at @p mine on @p face, whose other line is @p edge. The chamfer's other border is line
   * @p partner, and would end at @p other. */
  End go_on(const End &mine, const End &other, int partner, int face, int edge, const std::vector<End> &out) const
  {
    const Crossing &x = crossings_[size_t(face)];
    if (!lines_[size_t(edge)].kept || !x.known) {
      return mine;
    }
    const double beyond = out[size_t(edge)].at - (edge == face ? x.after : x.before);
    if (beyond < 1e-9 || other.at < mine.at + 1e-9) {
      return mine;
    }
    return mine.at + beyond > other.at - 1e-9 ? square(other, partner) : End{mine.at + beyond, End::Free, 0};
  }

  ex::B3 foot_of(const Line &l) const
  {
    if (l.kept) {
      return ex::big(I3{0, 0, 0});
    }
    const ex::B3 s = ex::big(c_.square(size_t(l.edge), l.side));
    const ex::Big f = ex::big(c_.foot[size_t(l.edge)][size_t(l.side)]);
    return {s[0] * f, s[1] * f, s[2] * f};
  }
  /* foot + ray * a / b */
  static ex::Point along(const ex::Point &foot, I3 ray, const ex::Big &a, const ex::Big &b)
  {
    ex::B3 x;
    for (size_t i = 0; i < 3; i++) {
      x[i] = foot.x[i] * b + ex::big(ray[i]) * a;
    }
    return ex::Point(x, b);
  }
  /* the face at which contact line r has its meeting */
  int crossed_face(int r) const
  {
    return ring_[size_t(r)].chamfer ? after(r) : r;
  }
  ex::Point meeting(int face) const
  {
    const size_t a = size_t(before(face)), b = size_t(face), next = size_t(after(face));
    ex::Point p(ex::big(I3{0, 0, 0}), ex::big(1));
    if (!lines_[a].kept && !lines_[b].kept) {
      meet(ring_[a].plane, ring_[b].plane, ring_[next].plane, p);
    }
    else if (lines_[a].kept != lines_[b].kept) {
      const I3 ray = c_.ray[size_t(lines_[lines_[a].kept ? a : b].edge)];
      const ex::Plane &chamfer = ring_[lines_[a].kept ? next : a].plane;
      p = along(p, ray, chamfer.d, ex::big(dot(chamfer.n, ray)));
    }
    return p;
  }
};

/* The plane of a patch's face, and triangles that cover it if it isn't exactly flat. */
inline bool exact_parts(const ex::World &w, const std::vector<int> &at, std::vector<ex::WideFace> &out)
{
  const int m = int(at.size());
  const auto triangle = [&](int a, int b, int c) {
    return ex::WideFace{ex::WidePlane(w[at[size_t(a)]], w[at[size_t(b)]], w[at[size_t(c)]]),
                        {at[size_t(a)], at[size_t(b)], at[size_t(c)]}};
  };
  /* its normal: that of the largest triangle at the first corner, with the way round of the whole */
  ex::D3 sum{0, 0, 0};
  std::optional<ex::WideFace> best;
  double size = 0;
  for (int i = 1; i + 1 < m; i++) {
    for (int j = i + 1; j < m; j++) {
      ex::D3 u, v;
      for (size_t x = 0; x < 3; x++) {
        u[x] = w[at[size_t(i)]].f[x] - w[at[0]].f[x];
        v[x] = w[at[size_t(j)]].f[x] - w[at[0]].f[x];
      }
      const ex::D3 n = ex::cross(u, v);
      if (j == i + 1) {
        sum = {sum[0] + n[0], sum[1] + n[1], sum[2] + n[2]};
      }
      if (ex::length(n) > size) {
        size = ex::length(n);
        best = triangle(0, i, j);
      }
    }
  }
  if (!best) {
    return false;
  }
  const ex::D3 n = ex::about(best->plane);
  if (n[0] * sum[0] + n[1] * sum[1] + n[2] * sum[2] < 0) {
    best = triangle(0, int(std::find(at.begin(), at.end(), best->at[2]) - at.begin()),
                    int(std::find(at.begin(), at.end(), best->at[1]) - at.begin()));
  }
  if (std::all_of(at.begin(), at.end(), [&](int p) { return side(best->plane, w[p]) == 0; })) {
    best->at = at;
    out.push_back(*best);
    return true;
  }
  /* triangles with an area that turn the right way */
  const ex::View s(ex::about(best->plane));
  const std::function<bool(int, int)> divide = [&](int a, int b) {
    if (b - a < 2) {
      return true;
    }
    const size_t had = out.size();
    for (int c = a + 1; c < b; c++) {
      if (turn(s, w[at[size_t(a)]], w[at[size_t(c)]], w[at[size_t(b)]]) <= 0) {
        continue;
      }
      out.push_back(triangle(a, c, b));
      if (divide(a, c) && divide(c, b)) {
        return true;
      }
      out.resize(had);
    }
    return false;
  };
  return divide(0, m - 1);
}

/* The faces and chamfers of a corner whose lines end where the rules say, and what is wrong with them. */
struct Expected {
  Rules rules;
  std::vector<End> ends;
  ex::World w;
  std::vector<int> point; /* of each line */
  std::vector<ex::Face> faces;
  std::vector<int> patch; /* its polygon, with fewer than three points if there is none */
  ops::CornerMisfit misfit = ops::CornerMisfit::None;
  double shortest = 0; /* the length of the diagonals, with all distances equal */
  /* where each point of the patch would be then */
  std::map<int, ex::D3> level;

  Expected(const ex::Corner &c, Style style) : rules(c), ends(rules.ends(style))
  {
    const int n = int(ends.size());
    for (int r = 0; r < n; r++) {
      point.push_back(w.add(rules.point(r, ends[size_t(r)])));
    }
    const int finite = int(w.points.size());
    for (int p = 0; p < n; p++) {
      const ex::Entry &e = rules.ring()[size_t(p)];
      ex::Face f{e.plane, {}};
      for (const ex::Point &x : e.far) {
        f.at.push_back(w.add(x));
      }
      f.at.push_back(point[size_t(p)]);
      f.at.push_back(point[size_t((p + n - 1) % n)]);
      ex::World::drop_repeats(f.at);
      faces.push_back(f);
    }
    patch = point;
    ex::World::drop_repeats(patch);
    const Rules even(c, true);
    const std::vector<End> even_ends = even.ends(style);
    for (const int p : patch) {
      ex::D3 sum{0, 0, 0};
      double many = 0;
      for (int r = 0; r < n; r++) {
        if (point[size_t(r)] == p) {
          const ex::D3 x = even.place(r, even_ends[size_t(r)].at);
          sum = {sum[0] + x[0], sum[1] + x[1], sum[2] + x[2]};
          many++;
        }
      }
      level[p] = {sum[0] / many, sum[1] / many, sum[2] / many};
    }
    misfit = find_misfit(finite);
  }

  double diagonal(int p, int q) const
  {
    const ex::D3 &a = level.at(p), &b = level.at(q);
    return ex::length({a[0] - b[0], a[1] - b[1], a[2] - b[2]});
  }

private:
  ops::CornerMisfit find_misfit(int finite)
  {
    for (const ex::Face &f : faces) {
      if (!w.simple(f)) {
        return ops::CornerMisfit::FaceNotSimple;
      }
    }
    for (size_t i = 0; i < faces.size(); i++) {
      for (size_t j = 0; j < i; j++) {
        if (w.cross_each_other(faces[i], faces[j])) {
          return ops::CornerMisfit::FacesCross;
        }
      }
    }
    std::vector<std::vector<int>> outlines = ex::World::outlines_of(faces);
    if (patch.size() > 2) {
      if (std::set<int>(patch.begin(), patch.end()).size() != patch.size() || !divide()) {
        return ops::CornerMisfit::PatchCrosses;
      }
      outlines.push_back(patch);
    }
    std::vector<bool> is_finite(w.points.size(), false);
    std::fill(is_finite.begin(), is_finite.begin() + finite, true);
    return ex::World::one_fan_each(outlines, is_finite) ? ops::CornerMisfit::None : ops::CornerMisfit::NoFan;
  }

  /* All divisions into triangles that don't cross a face, and of which no two with a common side lie on each other. The
   * shortest one must not cross itself. */
  bool divide()
  {
    const int m = int(patch.size());
    const auto usable = [&](const ex::WideFace &f) {
      return f.plane.good() && w.simple(f) &&
             std::none_of(faces.begin(), faces.end(), [&](const ex::Face &g) { return w.cross_each_other(f, g); });
    };
    /* a flat one stays whole */
    std::vector<ex::WideFace> whole;
    if (m > 3 && flat() && exact_parts(w, patch, whole)) {
      const bool good = std::all_of(whole.begin(), whole.end(), usable);
      if (!good) {
        return false;
      }
      return true;
    }
    std::map<std::array<int, 3>, std::optional<ex::WideFace>> known;
    const auto triangle = [&](int a, int b, int c) -> const std::optional<ex::WideFace> & {
      auto it = known.find({a, b, c});
      if (it == known.end()) {
        const std::vector<int> at{patch[size_t(a)], patch[size_t(b)], patch[size_t(c)]};
        const ex::WideFace f{ex::WidePlane(w[at[0]], w[at[1]], w[at[2]]), at};
        it = known.emplace(std::array<int, 3>{a, b, c}, usable(f) ? std::optional(f) : std::nullopt).first;
      }
      return it->second;
    };
    const auto folded = [&](const ex::WideFace &f, const ex::WideFace &g) {
      const auto common = std::count_if(f.at.begin(), f.at.end(), [&](int p) { return std::find(g.at.begin(), g.at.end(), p) != g.at.end(); });
      return common == 2 && ex::parallel(f.plane, g.plane) && w.cross_each_other(f, g);
    };
    double best = HUGE_VAL;
    std::vector<ex::WideFace> now, chosen;
    std::vector<std::array<int, 2>> todo{{0, m - 1}};
    const std::function<void(double)> rec = [&](double length) {
      if (length > best) {
        return;
      }
      if (todo.empty()) {
        best = length;
        chosen = now;
        return;
      }
      const auto [a, b] = todo.back();
      todo.pop_back();
      if (b - a < 2) {
        rec(length);
      }
      for (int c = a + 1; c < b; c++) {
        const std::optional<ex::WideFace> &f = triangle(a, c, b);
        if (!f || std::any_of(now.begin(), now.end(), [&](const ex::WideFace &g) { return folded(*f, g); })) {
          continue;
        }
        now.push_back(*f);
        todo.push_back({a, c});
        todo.push_back({c, b});
        rec(length + (c - a > 1 ? diagonal(patch[size_t(a)], patch[size_t(c)]) : 0) +
            (b - c > 1 ? diagonal(patch[size_t(c)], patch[size_t(b)]) : 0));
        todo.resize(todo.size() - 2);
        now.pop_back();
      }
      todo.push_back({a, b});
    };
    rec(0);
    shortest = best;
    for (size_t i = 0; i < chosen.size(); i++) {
      for (size_t j = 0; j < i; j++) {
        if (w.cross_each_other(chosen[i], chosen[j])) {
          return false;
        }
      }
    }
    return !chosen.empty();
  }

public:
  /* all points of the patch are in one plane, up to rounding */
  bool flat() const
  {
    std::vector<ex::WideFace> parts;
    if (patch.size() < 4 || !exact_parts(w, patch, parts)) {
      return false;
    }
    const ex::D3 n = ex::about(parts[0].plane);
    double most = 0, size = 0;
    for (const int p : patch) {
      const double *x = w[p].f;
      most = std::max(most, std::fabs(n[0] * x[0] + n[1] * x[1] + n[2] * x[2] - parts[0].plane.dd));
      size = std::max({size, std::fabs(x[0]), std::fabs(x[1]), std::fabs(x[2])});
    }
    return most <= 1e-9 * size * ex::length(n);
  }
};

/* What a random test of the styles found. */
struct StyleTally {
  int corners = 0, fits = 0, no_patch = 0, flat = 0, free_ends = 0;
  std::map<ops::CornerMisfit, int> why;

  double share() const
  {
    return corners ? double(fits) / corners : 1;
  }
};

/* A corner in one style: null if the solver has the right answer, or what is wrong. */
inline const char *wrong_style(const ex::Corner &c, const ops::ChamferCorner &in, Style style, const ops::CornerStyleSolution &s,
                               StyleTally *tally = nullptr)
{
  if (!s.ok()) {
    return "refused";
  }
  const Expected want(c, style);
  const int n = int(want.ends.size()), k = int(c.size());
  if (tally) {
    tally->corners++;
    tally->fits += s.fits();
    tally->no_patch += s.fits() && s.way.patch.size() == 0;
    tally->flat += s.way.patch.size() == 1;
    tally->free_ends += std::any_of(want.ends.begin(), want.ends.end(), [](const End &e) { return e.kind == End::Free; });
    tally->why[s.misfit]++;
  }
  if (s.misfit != want.misfit) {
    fprintf(stderr, "  %s instead of %s\n", ops::corner_misfit_name(s.misfit), ops::corner_misfit_name(want.misfit));
    return "whether it fits";
  }
  const ops::CornerWay &way = s.way;
  if (!s.fits()) {
    return way.points.size() || way.patch.size() || way.faces.size() ? "a way although it doesn't fit" : nullptr;
  }

  /* Where each old edge and contact line ends. */
  const auto face_name = [&](int i) { return ops::CornerPlane{in.faces[(i + k) % k].id}; };
  const auto pair = [](ops::CornerPlane a, ops::CornerPlane b) {
    return a < b ? ops::CornerPlanePair{a, b} : ops::CornerPlanePair{b, a};
  };
  size_t listed = 0;
  const auto end_of = [&](const ops::CornerPlanePair &name) {
    int at = -1;
    for (int q = 0; q < int(way.points.size()); q++) {
      if (std::count(way.points[q].rays.begin(), way.points[q].rays.end(), name)) {
        at = at < 0 ? q : -2;
      }
    }
    listed++;
    return at;
  };
  const double large = std::ldexp(largest_distance(c), ex::kFine);
  const auto close = [&](int q, const ex::Point &x) {
    const double size = std::max({std::fabs(x.f[0]), std::fabs(x.f[1]), std::fabs(x.f[2])});
    for (int i = 0; i < 3; i++) {
      if (std::fabs(x.f[i] - std::ldexp(way.points[q].at[i], ex::kFine)) > 1e-8 * size + 2e-9 * large) {
        return false;
      }
    }
    return true;
  };
  std::vector<std::optional<ex::Point>> at(way.points.size());
  std::map<int, int> back; /* from the expected points */
  for (int r = 0; r < n; r++) {
    const Line &l = want.rules.lines()[size_t(r)];
    const ops::CornerPlane chamfer{in.edges[l.edge].id, ops::CornerPlaneKind::Chamfer};
    const int q = end_of(l.kept        ? pair(face_name(l.edge - 1), face_name(l.edge))
                         : l.side == 0 ? pair(face_name(l.edge - 1), chamfer)
                                       : pair(chamfer, face_name(l.edge)));
    if (q < 0) {
      return "a line doesn't end at one point";
    }
    const int p = want.point[size_t(r)];
    if (!close(q, want.w[p])) {
      return "a line ends at another place";
    }
    if (back.emplace(p, q).first->second != q) {
      return "one point is there twice";
    }
    if (at[size_t(q)] && !(*at[size_t(q)] == want.w[p])) {
      return "two points are one";
    }
    at[size_t(q)] = want.w[p];
  }

  /* The edges between faces in one plane end on their old lines: at the vertex, or on a side of the face that both were. */
  const Entries entries(c);
  for (int i = 0; i < k; i++) {
    if (c.bend(size_t(i)) != 0) {
      continue;
    }
    const int q = end_of(pair(face_name(i - 1), face_name(i)));
    if (q < 0) {
      return "an edge between faces in one plane doesn't end at one point";
    }
    if (at[size_t(q)]) {
      continue;
    }
    const I3 ray = c.ray[size_t(i)];
    const int p = int(entries.of_face[size_t(i)] - entries.ring.data());
    std::vector<ex::Point> tries{ex::Point(ex::big(I3{0, 0, 0}), ex::big(1))};
    const auto on_plane = [&](const ex::B3 &normal, const ex::Big &d) {
      const ex::Big down = dot(normal, ex::big(ray));
      if (down.sign() != 0) {
        tries.push_back(ex::Point({ex::big(ray[0]) * d, ex::big(ray[1]) * d, ex::big(ray[2]) * d}, down));
      }
    };
    for (const int o : {(p + 1) % n, (p + n - 1) % n}) {
      if (entries.ring[size_t(o)].chamfer) {
        on_plane(ex::big(entries.ring[size_t(o)].plane.n), entries.ring[size_t(o)].plane.d);
      }
    }
    /* the plane through the face's new side, square to the face */
    const ex::Point &a = want.w[want.point[size_t(p)]], &b = want.w[want.point[size_t((p + n - 1) % n)]];
    ex::B3 u;
    for (size_t x = 0; x < 3; x++) {
      u[x] = b.x[x] * a.w - a.x[x] * b.w;
    }
    const ex::B3 across = ex::cross(u, ex::big(entries.ring[size_t(p)].plane.n));
    const ex::Big d = dot(across, a.x);
    on_plane({across[0] * a.w, across[1] * a.w, across[2] * a.w}, d);
    for (const ex::Point &x : tries) {
      if (!at[size_t(q)] && close(q, x)) {
        at[size_t(q)] = x;
      }
    }
    if (!at[size_t(q)]) {
      return "an edge between faces in one plane ends somewhere else";
    }
  }
  for (const ops::CornerWay::Point &p : way.points) {
    listed -= p.rays.size();
  }
  if (listed != 0) {
    return "a point has an unknown line";
  }

  ex::World w;
  double reach = 0;
  for (size_t q = 0; q < at.size(); q++) {
    if (!at[q]) {
      return "a point where no line ends";
    }
    if (w.add(*at[q]) != int(q)) {
      return "two points at one place";
    }
  }
  for (const int p : want.point) { /* edges between faces in one plane don't count */
    const double *x = want.w[p].f;
    reach = std::max(reach, std::ldexp(ex::length({x[0], x[1], x[2]}), -ex::kFine));
  }
  if (std::fabs(reach - way.reach) > 1e-8 * reach) {
    return "the reach";
  }

  /* the patch */
  std::vector<Closing<ex::WidePlane>> closing;
  double length = 0;
  for (int i = 0; i < int(way.patch.size()); i++) {
    const ops::CornerWay::PatchFace &f = way.patch[i];
    Closing<ex::WidePlane> x{{ident::kNoId, ops::CornerPlaneKind::Patch, uint32_t(i)}, {f.outline.begin(), f.outline.end()}, {}};
    if (std::any_of(x.at.begin(), x.at.end(), [&](int p) { return p >= int(at.size()); }) || !exact_parts(w, x.at, x.parts)) {
      return "the outline of a patch";
    }
    for (const ex::WideFace &part : x.parts) {
      const ex::D3 normal = ex::about(part.plane);
      const double cosine = normal[0] * f.normal[0] + normal[1] * f.normal[1] + normal[2] * f.normal[2];
      if (cosine < (1 - 1e-6) * ex::length(normal)) {
        return "the normal of a patch";
      }
    }
    closing.push_back(x);
  }
  std::map<int, int> expected; /* from the way's points */
  for (const auto &[p, q] : back) {
    expected[q] = p;
  }
  for (const ops::CornerWay::Edge &e : way.new_edges) {
    if (e.left.is_patch() && e.right.is_patch()) {
      length += want.diagonal(expected.at(int(e.a)), expected.at(int(e.b)));
    }
  }
  Polygons polygons;
  if (const char *why = wrong_outlines(c, entries, in, way, w, closing, polygons)) {
    return why;
  }
  if (std::fabs(length - want.shortest) > 1e-5) {
    return "the diagonals aren't the shortest ones";
  }
  if (want.patch.size() > 3 && want.flat() != (way.patch.size() == 1)) {
    return "whether the patch is one face";
  }
  if (way.name.size() || way.length != 0 || way.volume != 0 || way.joined != 0 || way.end.size()) {
    return "something that a patch doesn't have";
  }
  return nullptr;
}

/* Solves a corner in one style and compares everything. */
inline bool same_style(const ex::Corner &c, uint32_t seed, Style style, const char *what, StyleTally *tally = nullptr)
{
  const ops::ChamferCorner in = input_of(c, seed);
  const ops::CornerStyleSolution s = ops::solve_corner_style(in, style);
  const char *why = wrong_style(c, in, style, s, tally);
  if (why) {
    fprintf(stderr, "  %s, %s, ids %u: %s (%s)\n", what, style == Style::Flat ? "flat" : "square", seed, why,
            s.message.c_str());
    print(c);
    UT_CHECK(false);
  }
  return !why;
}

} // namespace chamfer_check
