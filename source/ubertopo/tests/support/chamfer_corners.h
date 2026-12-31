#pragma once

/* Corners for the tests of ops/chamfer: random ones and those of usual bodies. */

#include <algorithm>
#include <cmath>
#include <optional>
#include <random>
#include <vector>

#include "chamfer_exact.h"

namespace chamfer_check {

namespace ex = chamfer_exact;
using ex::dot;
using ex::I3;

inline double between(std::mt19937 &rng, double a, double b)
{
  return a + (b - a) * double(rng()) / 4294967296.0;
}
inline int whole(std::mt19937 &rng, int a, int b)
{
  return a + int(rng() % uint32_t(b - a + 1));
}

/* the distances of a corner's selected edges: equal ones, or up to 2.7 times apart */
inline void random_distances(std::mt19937 &rng, ex::Corner &c, int kind)
{
  c.foot.assign(c.size(), {1, 1});
  for (size_t i = 0; i < c.size(); i++) {
    const double d = between(rng, 10, 27);
    c.set_distance(i, 0, kind == 0 ? 16 : d);
    c.set_distance(i, 1, kind == 0 ? 16 : kind == 1 ? d : between(rng, 10, 27));
  }
}

/* what kind of corner to look for */
struct Wanted {
  int faces = 3;
  int most_planes = 9;
  bool hidden = false; /* not visible as a whole from any one direction */
  bool splits = false; /* with faces that are divided in their plane, flat sectors and sectors over 180 degrees */
};

inline bool visible(const ex::Corner &c)
{
  /* the directions between any two normals' planes, and the normals' sum */
  const size_t k = c.size();
  std::vector<std::array<double, 3>> n;
  for (const I3 &v : c.normal) {
    const double l = std::sqrt(double(dot(v, v)));
    n.push_back({double(v[0]) / l, double(v[1]) / l, double(v[2]) / l});
  }
  const auto good = [&](const std::array<double, 3> &d) {
    return std::all_of(n.begin(), n.end(),
                       [&](const auto &m) { return m[0] * d[0] + m[1] * d[1] + m[2] * d[2] > 1e-9; });
  };
  std::array<double, 3> d{0, 0, 0};
  for (size_t i = 0; i < k; i++) {
    for (size_t x = 0; x < 3; x++) {
      d[x] += n[i][x];
    }
  }
  for (int step = 0; step < 2000; step++) {
    if (good(d)) {
      return true;
    }
    size_t worst = 0;
    double low = 1e9;
    for (size_t i = 0; i < k; i++) {
      const double h = n[i][0] * d[0] + n[i][1] * d[1] + n[i][2] * d[2];
      if (h < low) {
        low = h;
        worst = i;
      }
    }
    for (size_t x = 0; x < 3; x++) {
      d[x] += 0.2 * n[worst][x];
    }
  }
  return false;
}

/* A random corner whose faces don't cross. */
inline ex::Corner random_corner(std::mt19937 &rng, const Wanted &want)
{
  for (;;) {
    ex::Corner c;
    const int k = want.faces;
    for (int i = 0; i < k; i++) {
      c.ray.push_back({whole(rng, -9, 9), whole(rng, -9, 9), whole(rng, -9, 9)});
      if (want.splits && i > 0 && rng() % 6 == 0) {
        c.ray.back() = ex::neg(c.ray[size_t(i - 1)]);
      }
      if (c.ray.back() == I3{0, 0, 0}) {
        c.ray.back() = {1, 0, 0};
      }
    }
    if (!want.hidden && !want.splits) {
      /* around the z axis */
      for (I3 &r : c.ray) {
        r[2] = whole(rng, -5, 5);
      }
      std::stable_sort(c.ray.begin(), c.ray.end(), [](const I3 &a, const I3 &b) {
        return std::atan2(double(a[1]), double(a[0])) < std::atan2(double(b[1]), double(b[0]));
      });
    }
    const auto len = [](I3 v) { return std::sqrt(double(dot(v, v))); };
    bool good = true;
    for (int i = 0; i < k && good; i++) {
      const I3 a = c.ray[size_t(i)], b = c.ray[size_t((i + 1) % k)];
      I3 n = ex::cross(a, b);
      if (n == I3{0, 0, 0}) {
        good = want.splits && dot(a, b) < 0;
        n = ex::cross(a, {whole(rng, -9, 9), whole(rng, -9, 9), whole(rng, -9, 9)});
        good = good && n != I3{0, 0, 0};
      }
      else {
        good = len(n) > 0.2 * len(a) * len(b);
        if (want.splits && rng() % 5 == 0) {
          n = ex::neg(n);
        }
      }
      c.normal.push_back(ex::small(n));
    }
    for (int i = 0; i < k && good; i++) {
      const I3 a = c.normal[size_t((i + k - 1) % k)], b = c.normal[size_t(i)];
      good = len(ex::cross(a, b)) > 0.12 * len(a) * len(b);
    }
    if (!good) {
      continue;
    }
    c.selected.assign(size_t(k), false);
    c.foot.assign(size_t(k), {1, 1});
    if (!ex::original_valid(c) || visible(c) == want.hidden) {
      if (!want.splits) {
        continue;
      }
      if (!ex::original_valid(c)) {
        continue;
      }
    }
    if (want.splits) {
      /* edges inside faces */
      ex::Corner d;
      for (size_t i = 0; i < size_t(k); i++) {
        d.ray.push_back(c.ray[i]);
        d.normal.push_back(c.normal[i]);
        if (rng() % 3 == 0) {
          std::vector<I3> dirs;
          ex::sweep(c.normal[i], c.ray[i], c.ray[(i + 1) % size_t(k)], dirs);
          if (dirs.empty()) {
            const I3 a = c.ray[i], b = c.ray[(i + 1) % size_t(k)];
            dirs.push_back(ex::add(ex::add(a, a), b));
            if (rng() % 2) {
              dirs.push_back(ex::add(a, ex::add(b, b)));
            }
          }
          for (const I3 &r : dirs) {
            d.ray.push_back(ex::small(r));
            d.normal.push_back(c.normal[i]);
          }
        }
      }
      d.selected.assign(d.size(), false);
      d.foot.assign(d.size(), {1, 1});
      c = d;
    }
    std::vector<size_t> can;
    for (size_t i = 0; i < c.size(); i++) {
      if (c.bend(i) != 0) {
        can.push_back(i);
      }
    }
    for (size_t i = can.size(); i > 1; i--) { /* std::shuffle isn't the same everywhere */
      std::swap(can[i - 1], can[rng() % i]);
    }
    const int most = std::min(int(can.size()), want.most_planes - k);
    if (most < 1) {
      continue;
    }
    can.resize(size_t(whole(rng, 1, most)));
    for (const size_t i : can) {
      c.selected[i] = true;
    }
    random_distances(rng, c, int(rng() % 3));
    return c;
  }
}

/* The corner of a body made of unit cubes: @p full says which of the eight octants around the vertex are filled, octant
 * x + 2 y + 4 z being on the positive side of an axis if its bit is set. Empty unless the faces form one fan. The edges
 * between faces in one plane are there too. */
inline std::optional<ex::Corner> cube_corner(uint32_t full)
{
  struct Quad {
    I3 from, to, n;
  };
  std::vector<Quad> quads;
  for (size_t a = 0; a < 3; a++) {
    const size_t u = (a + 1) % 3, v = (a + 2) % 3;
    for (const int su : {0, 1}) {
      for (const int sv : {0, 1}) {
        const uint32_t base = uint32_t(su) << u | uint32_t(sv) << v;
        const bool above = full >> (base | 1u << a) & 1, below = full >> base & 1;
        if (above == below) {
          continue;
        }
        Quad q{};
        q.n[a] = above ? -1 : 1;
        q.from[u] = su ? 1 : -1;
        q.to[v] = sv ? 1 : -1;
        if (dot(ex::cross(q.from, q.to), q.n) < 0) {
          std::swap(q.from, q.to);
        }
        quads.push_back(q);
      }
    }
  }
  if (quads.empty()) {
    return {};
  }
  ex::Corner c;
  size_t at = 0;
  do {
    c.ray.push_back(quads[at].from);
    c.normal.push_back(quads[at].n);
    size_t next = quads.size();
    for (size_t i = 0; i < quads.size(); i++) {
      if (quads[i].from == quads[at].to) {
        if (next < quads.size()) {
          return {}; /* two faces start at one edge */
        }
        next = i;
      }
    }
    if (next == quads.size()) {
      return {};
    }
    at = next;
  } while (at != 0 && c.size() <= quads.size());
  if (c.size() != quads.size()) {
    return {};
  }
  c.selected.assign(c.size(), false);
  c.foot.assign(c.size(), {1, 1});
  return c;
}

/* The same without the edges between faces in one plane. */
inline ex::Corner without_flat_edges(const ex::Corner &c)
{
  ex::Corner d;
  for (size_t i = 0; i < c.size(); i++) {
    if (c.bend(i) != 0) {
      d.ray.push_back(c.ray[i]);
      d.normal.push_back(c.normal[i]);
      d.selected.push_back(c.selected[i]);
      d.foot.push_back(c.foot[i]);
    }
  }
  return d;
}

/* Turned by a random whole-number matrix that is a multiple of a rotation, so nothing lies along an axis. */
inline ex::Corner turned(std::mt19937 &rng, const ex::Corner &c)
{
  const int64_t a = whole(rng, 1, 3), b = whole(rng, -2, 3), p = whole(rng, 1, 3), q = whole(rng, -3, 2);
  const I3 m[3] = {{a * a + b * b - p * p - q * q, 2 * (b * p - a * q), 2 * (b * q + a * p)},
                   {2 * (b * p + a * q), a * a - b * b + p * p - q * q, 2 * (p * q - a * b)},
                   {2 * (b * q - a * p), 2 * (p * q + a * b), a * a - b * b - p * p + q * q}};
  const auto turn = [&](I3 v) { return ex::small({dot(m[0], v), dot(m[1], v), dot(m[2], v)}); };
  ex::Corner d = c;
  for (size_t i = 0; i < c.size(); i++) {
    d.ray[i] = turn(c.ray[i]);
    d.normal[i] = turn(c.normal[i]);
  }
  for (size_t i = 0; i < c.size(); i++) {
    for (int s = 0; s < 2; s++) {
      d.set_distance(i, s, c.distance(i, s));
    }
  }
  return d;
}

/* Edges and faces in the 26 directions of a cube's corners, edges and faces, as buildings have them. Many have a straight
 * edge, or faces in one plane. Empty if the random choice isn't a corner. */
inline std::optional<ex::Corner> plain_corner(std::mt19937 &rng, int faces)
{
  const size_t k = size_t(faces);
  const auto direction = [&]() {
    for (;;) {
      const I3 d{whole(rng, -1, 1), whole(rng, -1, 1), whole(rng, -1, 1)};
      if (d != I3{0, 0, 0}) {
        return d;
      }
    }
  };
  ex::Corner c;
  for (size_t i = 0; i < k; i++) {
    c.ray.push_back(direction());
  }
  if (rng() % 2) {
    c.ray[1] = ex::neg(c.ray[0]);
  }
  for (size_t i = 0; i < k; i++) {
    for (size_t j = 0; j < i; j++) {
      if (c.ray[i] == c.ray[j]) {
        return {};
      }
    }
  }
  for (size_t i = 0; i < k; i++) {
    I3 n = ex::cross(c.ray[i], c.ray[(i + 1) % k]);
    if (n == I3{0, 0, 0}) {
      n = ex::cross(c.ray[i], direction());
    }
    else if (rng() % 8 == 0) {
      n = ex::neg(n);
    }
    if (n == I3{0, 0, 0}) {
      return {};
    }
    c.normal.push_back(ex::small(n));
  }
  c.selected.assign(k, false);
  c.foot.assign(k, {1, 1});
  for (size_t i = 0; i < k; i++) {
    if (c.bend(i) == 0 || ex::cross(c.normal[i], c.normal[(i + k - 1) % k]) == I3{0, 0, 0}) {
      return {};
    }
  }
  return ex::original_valid(c) ? std::optional(c) : std::nullopt;
}

/* A plain corner with a straight edge that is then bent by one part in 10 to 100. */
inline std::optional<ex::Corner> bent_corner(std::mt19937 &rng, int faces)
{
  std::optional<ex::Corner> c = plain_corner(rng, faces);
  if (!c || c->ray[1] != ex::neg(c->ray[0])) {
    return {};
  }
  const size_t k = c->size();
  const int64_t much = whole(rng, 10, 100);
  I3 &r = c->ray[1];
  r = {r[0] * much + whole(rng, -1, 1), r[1] * much + whole(rng, -1, 1), r[2] * much + whole(rng, -1, 1)};
  for (const size_t i : {size_t(0), size_t(1)}) {
    I3 n = ex::cross(c->ray[i], c->ray[i + 1]);
    if (n == I3{0, 0, 0}) {
      return {};
    }
    c->normal[i] = ex::small(dot(n, c->normal[i]) < 0 ? ex::neg(n) : n);
  }
  for (size_t i = 0; i < k; i++) {
    if (c->bend(i) == 0 || ex::cross(c->normal[i], c->normal[(i + k - 1) % k]) == I3{0, 0, 0}) {
      return {};
    }
  }
  return ex::original_valid(*c) ? c : std::nullopt;
}

/* Three faces in the plane z = 0, and between each two of them a ridge or a ditch with two faces. */
inline ex::Corner star_corner(std::mt19937 &rng)
{
  const I3 ends[6] = {{3, 0, 0}, {2, 3, 0}, {-1, 3, 0}, {-3, 1, 0}, {-2, -3, 0}, {1, -3, 0}};
  ex::Corner c;
  for (size_t i = 0; i < 6; i += 2) {
    const I3 a = ends[i], b = ends[i + 1], next = ends[(i + 2) % 6];
    I3 middle = ex::add(b, next);
    middle[2] = whole(rng, 1, 3) * (rng() % 2 ? 1 : -1);
    c.ray.insert(c.ray.end(), {a, b, middle});
    c.normal.insert(c.normal.end(), {I3{0, 0, 1}, ex::small(ex::cross(b, middle)), ex::small(ex::cross(middle, next))});
  }
  c.selected.assign(9, false);
  c.foot.assign(9, {1, 1});
  return c;
}

/* The top edge of a wall, with a flat roof on one side of the vertex and a pitched one on the other, and a gable between
 * them. The faces are the wall, the flat roof, the gable and the pitched roof. */
inline ex::Corner roof_corner()
{
  ex::Corner c;
  c.ray = {{-1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 1, -1}};
  c.normal = {{0, -1, 0}, {0, 0, 1}, {-1, 0, 0}, {0, 1, 1}};
  c.selected.assign(4, false);
  c.foot.assign(4, {1, 1});
  return c;
}

/* A corner with convex and concave edges, not necessarily visible from any one direction. A third of its faces, or more,
 * have over 180 degrees. */
inline ex::Corner mixed_corner(std::mt19937 &rng, int faces)
{
  const size_t k = size_t(faces);
  for (;;) {
    ex::Corner c;
    const bool around = rng() % 2 && k > 3;
    for (size_t i = 0; i < k; i++) {
      const I3 r{whole(rng, -9, 9), whole(rng, -9, 9), whole(rng, -9, 9)};
      c.ray.push_back(r == I3{0, 0, 0} ? I3{1, 0, 0} : r);
    }
    if (around) {
      std::stable_sort(c.ray.begin(), c.ray.end(), [](const I3 &a, const I3 &b) {
        return std::atan2(double(a[1]), double(a[0])) < std::atan2(double(b[1]), double(b[0]));
      });
    }
    /* not nearly parallel */
    const auto apart = [](I3 a, I3 b, double sine) {
      const I3 n = ex::cross(a, b);
      return n != I3{0, 0, 0} && double(dot(n, n)) > sine * sine * double(dot(a, a)) * double(dot(b, b));
    };
    bool good = true;
    for (size_t i = 0; i < k && good; i++) {
      const I3 a = c.ray[i], b = c.ray[(i + 1) % k], n = ex::cross(a, b);
      good = apart(a, b, 0.2);
      c.normal.push_back(ex::small(rng() % 3 == 0 ? ex::neg(n) : n));
    }
    if (!good) {
      continue;
    }
    c.selected.assign(k, false);
    c.foot.assign(k, {1, 1});
    int convex = 0;
    for (size_t i = 0; i < k; i++) {
      good = good && apart(c.normal[(i + k - 1) % k], c.normal[i], 0.12);
      convex += c.bend(i) > 0;
    }
    if (good && convex > 0 && convex < faces && ex::original_valid(c)) {
      return c;
    }
  }
}

/* Selects all edges but the flat ones, or some of them, and at least two. The distances are at most three times apart. */
inline void select_edges(std::mt19937 &rng, ex::Corner &c, bool all, int distances)
{
  std::vector<size_t> can;
  for (size_t i = 0; i < c.size(); i++) {
    if (c.bend(i) != 0) {
      can.push_back(i);
    }
  }
  size_t count;
  do {
    count = 0;
    for (const size_t i : can) {
      c.selected[i] = all || rng() % 2;
      count += c.selected[i];
    }
  } while (count < 2 || (!all && count == can.size() && count > 2));
  c.foot.assign(c.size(), {1, 1});
  for (size_t i = 0; i < c.size(); i++) {
    const double d = between(rng, 10, 30), e = between(rng, 10, 30);
    c.set_distance(i, 0, distances == 0 ? 16 : d);
    c.set_distance(i, 1, distances == 0 ? 16 : distances == 1 ? d : e);
  }
}

/* selected edges are both convex and concave */
inline bool is_mixed(const ex::Corner &c)
{
  bool up = false, down = false;
  for (size_t i = 0; i < c.size(); i++) {
    up = up || (c.selected[i] && c.bend(i) > 0);
    down = down || (c.selected[i] && c.bend(i) < 0);
  }
  return up && down;
}

/* A corner from its edges, for faces of less than 180 degrees. */
inline ex::Corner corner_of(std::vector<I3> rays)
{
  ex::Corner c;
  c.ray = std::move(rays);
  const size_t k = c.size();
  for (size_t i = 0; i < k; i++) {
    c.normal.push_back(ex::small(ex::cross(c.ray[i], c.ray[(i + 1) % k])));
  }
  c.selected.assign(k, false);
  c.foot.assign(k, {1, 1});
  return c;
}

} // namespace chamfer_check
