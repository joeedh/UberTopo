/* shape/: the tube that stands for a wire in a picture (shape/wire/wire_tube.h), against a catenary that the test finds
 * from its equations with libm (ReferenceWire).
 *
 *   test_shape_wire_tube            all tests
 *   test_shape_wire_tube --hashes   prints the kept hashes. If the triangles change, raise kWireTubeVersion too */

#include "support/shape_random.h"
#include "support/shape_wires.h"

#include "ubertopo/proc/text/text.h"
#include "ubertopo/shape/wire/wire_tube.h"

#include <cstring>
#include <map>
#include <set>

using namespace ubertopo;
using namespace ubertopo::test;
using shape::TubeMesh;
using shape::TubeShape;

namespace {

constexpr double kStep = shape::kStep;
using Point = std::array<double, 3>;

Point minus(const Point &a, const Point &b)
{
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
double dot(const Point &a, const Point &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
Point cross(const Point &a, const Point &b)
{
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
double length(const Point &a)
{
  return std::sqrt(dot(a, a));
}
Point point_of(const Vector<float> &numbers, uint32_t v)
{
  return {numbers[3 * v], numbers[3 * v + 1], numbers[3 * v + 2]};
}

/** A wire of the reference, turned about the vertical by `turn`. All lengths are in metres. */
struct Hanging {
  ReferenceWire wire;
  double radius, x, y;

  Hanging(double along, double up, double sag, double radius, double turn = 0)
      : wire(along, up, sag), radius(radius), x(std::cos(turn)), y(std::sin(turn))
  {
  }
  TubeShape shape() const
  {
    return {{wire.along * x / kStep, wire.along * y / kStep, wire.up / kStep}, wire.a / kStep, radius};
  }
  /** At @p along in plan. */
  Point at(double along) const
  {
    return {along * x, along * y, wire.height(along)};
  }
  /** The direction there, of length 1. */
  Point ahead(double along) const
  {
    const double slope = std::sinh((along - wire.lowest()) / wire.a), size = std::sqrt(1 + slope * slope);
    return {x / size, y / size, slope / size};
  }
};

/** What was measured of a tube, in metres, and whether everything else about it is right. */
struct Measured {
  bool good = true;
  int pieces = 0;
  /** The farthest that a point of the wire is from the tube's middle line. */
  double off = 0;
  double volume = 0, length = 0;
};

/** Each edge of a triangle has one triangle on its other side, which goes along it the other way. */
bool is_closed(const TubeMesh &m)
{
  std::map<std::pair<Point, Point>, int> edges;
  for (size_t t = 0; t < m.indices.size(); t += 3) {
    for (int k = 0; k < 3; k++) {
      const Point a = point_of(m.positions, m.indices[t + k]), b = point_of(m.positions, m.indices[t + (k + 1) % 3]);
      if (a == b) {
        return false;
      }
      edges[{a, b}]++;
    }
  }
  return std::all_of(edges.begin(), edges.end(), [&](const auto &edge) {
    const auto back = edges.find({edge.first.second, edge.first.first});
    return edge.second == 1 && back != edges.end() && back->second == 1;
  });
}

/** The tube of @p h. @p rounding is how far a float may move a point. */
Measured measure(const Hanging &h, const TubeMesh &m, double rounding)
{
  Measured out;
  const uint32_t vertices = m.vertex_count();
  const int n = out.pieces = int(vertices / 6) - 3;
  out.good = n >= 1 && vertices == uint32_t(6 * (n + 1) + 12) && m.normals.size() == m.positions.size() &&
             m.indices.size() == size_t(3 * (12 * n + 8)) && is_closed(m);
  if (!out.good) {
    return out;
  }
  std::vector<Point> middle;
  for (int i = 0; i <= n; i++) {
    /* the ring stands square to the wire, around the wire's own point */
    const double along = h.wire.along * i / n;
    const Point want = h.at(along), ahead = h.ahead(along);
    Point sum = {0, 0, 0};
    for (int side = 0; side < 6; side++) {
      const uint32_t v = uint32_t(6 * i + side);
      const Point corner = minus(point_of(m.positions, v), want), normal = point_of(m.normals, v);
      const Point next = minus(point_of(m.positions, uint32_t(6 * i + (side + 1) % 6)), want);
      out.good = out.good && std::fabs(length(corner) - h.radius) <= rounding &&
                 std::fabs(dot(corner, ahead)) <= rounding &&
                 std::fabs(length(minus(next, corner)) - h.radius) <= rounding;
      out.good = out.good && std::fabs(length(normal) - 1) < 1e-6 &&
                 std::fabs(dot(corner, normal) - h.radius) <= rounding;
      for (int c = 0; c < 3; c++) {
        sum[c] += (want[c] + corner[c]) / 6;
      }
    }
    out.good = out.good && length(minus(sum, want)) <= rounding;
    middle.push_back(sum);
  }
  for (int i = 0; i < n; i++) {
    const Point piece = minus(middle[size_t(i) + 1], middle[size_t(i)]);
    out.length += length(piece);
    for (int k = 0; k <= 32; k++) {
      const Point from = minus(h.at(h.wire.along * (i + k / 32.0) / n), middle[size_t(i)]);
      const double part = std::clamp(dot(from, piece) / dot(piece, piece), 0.0, 1.0);
      out.off = std::max(out.off, length(minus(from, {part * piece[0], part * piece[1], part * piece[2]})));
    }
  }
  /* the ends are flat, and look away from the wire */
  for (int end = 0; end < 2; end++) {
    const Point ahead = h.ahead(end * h.wire.along);
    for (int side = 0; side < 6; side++) {
      const uint32_t v = uint32_t(6 * (n + 1 + end) + side), on_side = uint32_t(6 * (end ? n : 0) + side);
      out.good = out.good && point_of(m.positions, v) == point_of(m.positions, on_side) &&
                 std::fabs(dot(point_of(m.normals, v), ahead) - (end ? 1 : -1)) < 1e-6;
    }
  }
  for (size_t t = 0; t < m.indices.size(); t += 3) {
    const Point p[3] = {point_of(m.positions, m.indices[t]), point_of(m.positions, m.indices[t + 1]),
                        point_of(m.positions, m.indices[t + 2])};
    const Point n2 = cross(minus(p[1], p[0]), minus(p[2], p[0])); /* twice the area long */
    out.volume += dot(p[0], n2) / 6;
  }
  return out;
}

/** All corners are inside @p box, and one touches each side. */
bool is_box_of(const spatial::Box &box, const TubeMesh &m)
{
  spatial::Box want;
  for (uint32_t v = 0; v < m.vertex_count(); v++) {
    want.add(point_of(m.positions, v).data());
  }
  return box.contains(want) && want.contains(box);
}

/* ---- Ordinary wires ---- */

void test_ordinary()
{
  const struct {
    double along, up, sag, radius, turn;
    int pieces;
  } cases[] = {
      /* d / sqrt(4 a r) by hand, with a = d^2 / (8 sag): sqrt(2 sag / r), rounded up */
      {40, 0, 0.9, 0.01, 0, 14}, {40, 0, 0.9, 0.02, 1, 10},     {40, 3, 0.5, 0.01, 2, 10},
      {80, -7, 4, 0.01, -1, 29}, {20, 0, 0.001, 0.01, 0.3, 1}, {400, 60, 12, 0.015, 3, 40},
  };
  for (const auto &c : cases) {
    const Hanging h(c.along, c.up, c.sag, c.radius, c.turn);
    TubeMesh m;
    UT_CHECK(make_tube(h.shape(), m));
    const Measured got = measure(h, m, 1e-6 * (1 + c.along / 10));
    const double hexagon = 1.5 * std::sqrt(3.0) * c.radius * c.radius;
    const bool good = got.good && got.pieces == c.pieces && got.off <= 1.01 * c.radius / 2 &&
                      std::fabs(got.volume / (hexagon * got.length) - 1) < 5e-3;
    if (!good) {
      fprintf(stderr, "%g m along, %g m up, sag %g m, radius %g m: %s, %d pieces, %g radii off, volume %g for %g\n",
              c.along, c.up, c.sag, c.radius, got.good ? "sound" : "not sound", got.pieces, got.off / c.radius,
              got.volume, hexagon * got.length);
    }
    UT_CHECK(good);
    /* triangles that look the way of their corners' normals */
    int wrong = 0;
    for (size_t t = 0; t < m.indices.size(); t += 3) {
      const Point p = point_of(m.positions, m.indices[t]);
      const Point n = cross(minus(point_of(m.positions, m.indices[t + 1]), p),
                            minus(point_of(m.positions, m.indices[t + 2]), p));
      for (int k = 0; k < 3; k++) {
        wrong += dot(n, point_of(m.normals, m.indices[t + k])) < 0.85 * length(n);
      }
    }
    spatial::Box box;
    UT_CHECK(wrong == 0 && tube_box(h.shape(), box) && is_box_of(box, m));
  }
}

/* ---- Random wires ---- */

void test_random()
{
  ShapeRandom rng(20261226);
  int bent = 0, deep = 0, wrong = 0;
  double worst_shallow = 0, worst = 0;
  TubeMesh m;
  for (int i = 0; i < 1000; i++) {
    const double along = std::pow(10, rng.in(-0.5, 2.7)), up = along * rng.in(-2, 2) * rng.unit();
    const double span = std::sqrt(along * along + up * up), sag = span * std::pow(10, rng.in(-4, 0));
    const Hanging h(along, up, sag, std::pow(10, rng.in(-2.7, -1)), rng.in(0, 6.28));
    if (!make_tube(h.shape(), m)) {
      wrong++;
      continue;
    }
    spatial::Box box;
    const Measured got = measure(h, m, 1e-6 * (1 + span / 4));
    wrong += !got.good || !tube_box(h.shape(), box) || !is_box_of(box, m);
    if (h.wire.a < 4 * h.radius || got.pieces == shape::kMostTubePieces) {
      bent++;
      continue;
    }
    const double off = got.off / (h.radius / 2);
    worst = std::max(worst, off);
    if (sag < span / 10 && std::fabs(up) < along) {
      worst_shallow = std::max(worst_shallow, off);
    }
    deep += sag > span / 2;
  }
  printf("random wires: at most %.3f of the allowed error, %.3f with little sag; %d deep, %d left out\n", worst,
         worst_shallow, deep, bent);
  UT_CHECK(wrong == 0 && worst <= 1.4 && worst_shallow <= 1.02 && deep > 30 && bent < 100);
  UT_CHECK(worst > 0.5); /* no more pieces than are needed */
}

/* ---- Keys, limits, and wires that can't be ---- */

void test_keys()
{
  const TubeShape one = Hanging(40, 1, 0.9, 0.01).shape();
  const auto key = [](TubeShape s, auto &&change) {
    change(s);
    return tube_key(s);
  };
  const auto same = tube_key(one);
  UT_CHECK(key(one, [](TubeShape &) {}) == same && !(same == PersistentId()));
  std::set<PersistentId> keys;
  const auto add = [&](const PersistentId &id) { keys.insert(id); };
  add(same);
  for (int c = 0; c < 3; c++) {
    add(key(one, [c](TubeShape &s) { s.to[c] += 1; }));
  }
  add(key(one, [](TubeShape &s) { s.a = std::nextafter(s.a, INFINITY); }));
  add(key(one, [](TubeShape &s) { s.radius *= 2; }));
  UT_CHECK(keys.size() == 6);
}

void test_limits()
{
  TubeMesh m;
  spatial::Box box;
  /* 8 km with a sag of 800 m would need sqrt(2 * 800 / 0.01) = 400 pieces */
  const Hanging longest(7999, 0, 800, 0.01);
  UT_CHECK(make_tube(longest.shape(), m) && measure(longest, m, 1e-3).pieces == shape::kMostTubePieces);
  /* a thick, short wire has at least one piece */
  const Hanging thick(0.01, 0, 0.001, 0.5);
  UT_CHECK(make_tube(thick.shape(), m) && measure(thick, m, 1e-6).good && m.indices.size() == 3 * 20);

  const TubeShape good = Hanging(40, 1, 0.9, 0.01).shape();
  const auto refused = [&](auto &&change) {
    TubeShape s = good;
    change(s);
    UT_CHECK(make_tube(good, m) && tube_box(good, box)); /* so that there is something to clear */
    return !make_tube(s, m) && m.positions.size() == 0 && m.normals.size() == 0 && m.indices.size() == 0 &&
           !tube_box(s, box) && box.empty();
  };
  for (const double bad : {0.0, -0.01, double(NAN), double(INFINITY), 1e39}) {
    UT_CHECK(refused([bad](TubeShape &s) { s.radius = bad; }));
  }
  for (const double bad : {0.0, -1.0, double(NAN), 1.0}) { /* 1 step is far too little for 40 m */
    UT_CHECK(refused([bad](TubeShape &s) { s.a = bad; }));
  }
  UT_CHECK(refused([](TubeShape &s) { s.to[0] = s.to[1] = 0; }));
  UT_CHECK(refused([](TubeShape &s) { s.to[2] = NAN; }));
}

/* ---- Kept hashes ---- */

/* The shapes are whole numbers, so that no libm is in them. */
std::vector<std::string> all_hashes()
{
  std::vector<std::string> out;
  const TubeShape shapes[] = {{{40 * 8192, 0, 0}, 222 * 8192, 0.01},
                              {{-24 * 8192, 32 * 8192, 4096}, 100 * 8192, 0.0125},
                              {{1000, 3, -8192 * 90}, 30 * 8192, 0.02},
                              {{8192, 0, 0}, 1024, 0.25}};
  for (const TubeShape &s : shapes) {
    TubeMesh m;
    UT_CHECK(make_tube(s, m));
    ident::Hasher128 h(ident::tag::TestOnly);
    h.h128(tube_key(s));
    for (const auto *numbers : {&m.positions, &m.normals}) {
      for (const float v : *numbers) {
        h.f32_bits(v);
      }
    }
    for (const uint32_t v : m.indices) {
      h.u32(v);
    }
    string text;
    append_hash(text, h.finish());
    out.push_back(text.c_str());
  }
  return out;
}
const char *const kHashes[] = {
    "fb83eb3bc6205fa3121df78eedd4f549",
    "fd0305cafc18171a72dd6daa62c4f1a2",
    "6b07ef03805e97e0f08bcadf9d7333cc",
    "3dd7e5969a99e2974443ffa568c702d3",
};
void test_hashes()
{
  const std::vector<std::string> got = all_hashes();
  bool same = got.size() == std::size(kHashes);
  for (size_t i = 0; i < got.size() && same; i++) {
    same = is_text(got[i], kHashes[i]);
  }
  if (!same) {
    fprintf(stderr, "Hosts keep tubes by their key. If the triangles were meant to change, raise kWireTubeVersion in "
                    "shape/wire/wire_tube.h, and then take the hashes that --hashes prints.\n");
  }
  UT_CHECK(same);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &h : all_hashes()) {
      printf("    \"%s\",\n", h.c_str());
    }
    return ut_test_end();
  }
  test_ordinary();
  test_random();
  test_keys();
  test_limits();
  test_hashes();
  return ut_test_end();
}
