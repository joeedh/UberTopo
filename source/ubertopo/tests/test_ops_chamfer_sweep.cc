/* ops::chamfer on many bodies: every set of edges at a vertex, then random sets of edges, with all three coordinate
 * types and all corner styles. Some of the bodies are open: faces are missing. Others have parts that touch only in a vertex.
 * Each gives a valid body that passes the checks of support/chamfer_run.h, or a refusal that leaves the body as it was.
 *
 * With --part i/n, only every n-th body is used, beginning with number i. The n parts together are the whole test.
 *
 *   test_ops_chamfer_sweep [--long] [--seed n] [--rounds n] [--verbose] [--style name] [--part i/n] */

#include "support/chamfer_run.h"
#include "ubertopo/ops/chamfer/corner_log.h"

#include <cstdlib>
#include <cstring>

using namespace chamfer_test;
using geom::Lattice;
using ops::ChamferCornerStyle;

namespace {

struct Named {
  std::string name;
  Shape shape;
  bool convex = false;
  /* chamfers up to this fit, whichever edges are chosen; 0 if there may be corners that are refused */
  double fits = 0;
  /* Some faces are divided in their plane. All chamfers have the same distances there, because those of two edges in one line
   * could cross otherwise. The edges in the planes aren't chamfered. */
  bool divided = false;
  /* Parts touch only in vertices. One of these is the vertex whose edges are all tried. */
  bool several_fans = false;
};

double between(std::mt19937 &rng, double a, double b)
{
  return a + (b - a) * double(rng()) / 4294967296.0;
}

std::vector<Named> usual_bodies()
{
  std::vector<Named> out;
  out.push_back({"box", box(4, 5, 6), true});
  out.push_back({"prism of three sides", prism({{0, 0}, {6, 0}, {2, 5}}, 5), true});
  out.push_back({"prism of six sides", prism({{4, 0}, {2, 3.5}, {-2, 3.5}, {-4, 0}, {-2, -3.5}, {2, -3.5}}, 5), true});
  out.push_back({"cut pyramid", prism({{4, 4}, {-4, 4}, {-4, -4}, {4, -4}}, 5, 0.5), true});
  out.push_back({"house", house(), true});
  out.push_back({"pyramid of four sides", pyramid(4, 5, 6), true});
  out.push_back({"pyramid of seven sides", pyramid(7, 6, 7), true});
  out.push_back({"L", prism({{0, 0}, {8, 0}, {8, 4}, {4, 4}, {4, 8}, {0, 8}}, 4)});
  out.push_back({"star", prism({{6, 0}, {2, 2}, {0, 6}, {-2, 2}, {-6, 0}, {-2, -2}, {0, -6}, {2, -2}}, 4, 0.7)});
  out.push_back({"box on a slab", cells_of({3, 3, 2}, {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {0, 1, 0}, {1, 1, 0}, {2, 1, 0},
                                                       {0, 2, 0}, {1, 2, 0}, {2, 2, 0}, {1, 1, 1}}, 4)});
  out.push_back({"tower on an L", cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 4)});
  out.push_back({"notch", cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1}}, 4)});
  out.push_back({"frame", *cells({3, 3, 1}, [](int x, int y, int) { return x != 1 || y != 1; }, 4)});
  out.push_back({"room", *cells({3, 3, 3}, [](int x, int y, int z) { return x != 1 || y != 1 || z != 1; }, 4)});
  out.push_back({"steps", *cells({3, 2, 3}, [](int x, int, int z) { return x >= z; }, 3)});
  /* vertices in the middle of straight edges, and edges that divide faces in their plane */
  Shape slab = box(8, 6, 5);
  cut(slab, {3, 0, 5}, {4.5, 6, 5});
  cut(slab, {3, 0, 5}, {3, 0, 0});
  cut(slab, {5.5, 0, 5}, {8, 0, 2});
  cut(slab, {0, 0, 2}, {0, 6, 3});
  out.push_back({"divided box", slab});
  Shape l = prism({{0, 0}, {8, 0}, {8, 4}, {4, 4}, {4, 8}, {0, 8}}, 5);
  cut(l, {4, 4, 2}, {8, 4, 3});
  cut(l, {4, 4, 3.5}, {4, 8, 3.5});
  cut(l, {4, 4, 5}, {0, 0, 5});
  cut(l, {0, 5, 5}, {4, 6, 5});
  out.push_back({"divided L", l});
  for (size_t i = out.size() - 2; i < out.size(); i++) {
    out[i].divided = true;
  }
  for (Named &n : out) {
    n.fits = 0.5;
  }
  return out;
}

/* One of the usual bodies or a hull, without one to three of its faces. */
Named open_body(std::mt19937 &rng, int i)
{
  const std::vector<Named> usual = usual_bodies();
  Named n = i % 3 ? usual[rng() % usual.size()] : Named{"hull", random_hull(rng, 5 + i % 7)};
  std::vector<uint32_t> missing;
  for (uint32_t left = 1 + rng() % 3; left > 0; left--) {
    missing.push_back(uint32_t(rng() % n.shape.faces.size()));
  }
  n.shape = without(n.shape, missing);
  n.name = "open " + std::to_string(i) + ", from " + n.name;
  n.convex = false;
  n.fits = 0;
  return n;
}

/* Blocks of cubes of which some touch only in a corner, and none only in an edge. */
Named touching_blocks(std::mt19937 &rng, int i)
{
  while (true) {
    std::vector<std::array<int, 3>> order;
    for (int c = 0; c < 27; c++) {
      order.push_back({c % 3, c / 3 % 3, c / 9});
    }
    for (size_t c = order.size(); c > 1; c--) {
      std::swap(order[c - 1], order[rng() % c]);
    }
    order.resize(5 + rng() % 12);
    /* A cube stays out if it has only an edge in common with another one. */
    std::set<std::array<int, 3>> full;
    for (const auto &c : order) {
      const bool edge_only = std::any_of(full.begin(), full.end(), [&](const std::array<int, 3> &o) {
        std::array<int, 3> x = c, y = c;
        int apart = 0;
        for (size_t k = 0; k < 3; k++) {
          if (c[k] != o[k]) {
            (apart++ ? y : x)[k] = o[k];
          }
        }
        return apart == 2 && std::abs(c[0] - o[0]) < 2 && std::abs(c[1] - o[1]) < 2 && std::abs(c[2] - o[2]) < 2 &&
               !full.count(x) && !full.count(y);
      });
      if (!edge_only) {
        full.insert(c);
      }
    }
    const auto shape = cells({3, 3, 3}, [&](int x, int y, int z) { return full.count({x, y, z}) > 0; }, 4);
    if (!shape) {
      continue;
    }
    Body<double> b(*shape);
    const Picture p = picture<double>(b.k);
    const Fans fans(p);
    if (b.built && std::any_of(p.verts.begin(), p.verts.end(), [&](const auto &v) { return fans.at(v.first).size() > 1; })) {
      Named n{"touching blocks " + std::to_string(i), *shape};
      n.several_fans = true;
      return n;
    }
  }
}

struct Counts {
  int done = 0;
  int refused[32] = {};
  /* corners with a patch, those of a patch style without one, and those where the style didn't fit */
  int patches = 0, none = 0, fell_back = 0;

  void add(const Counts &c)
  {
    done += c.done;
    patches += c.patches;
    none += c.none;
    fell_back += c.fell_back;
    for (int i = 0; i < 32; i++) {
      refused[i] += c.refused[i];
    }
  }

  void print(const char *what) const
  {
    printf("  %-28s %6d chamfered", what, done);
    if (patches || none || fell_back) {
      printf(", corners: %d patches, %d without, %d fell back", patches, none, fell_back);
    }
    for (int i = 0; i < 32; i++) {
      if (refused[i]) {
        printf(", %s %d", ops::chamfer_refusal_name(ChamferRefusal(i)), refused[i]);
      }
    }
    printf("\n");
  }
};

bool g_verbose = false, g_whole = false;
int g_rounded = 0;
int g_part = 1, g_parts = 1, g_body = 0;

/* Whether the next body is in this part. All bodies are made in every part, so that the random numbers stay the same. */
bool mine()
{
  return g_body++ % g_parts == g_part - 1;
}
ChamferCornerStyle g_style = ChamferCornerStyle::Point;

/* Whether the same chamfers work with a lattice 16 times finer. */
bool fits_finer(const Named &n, const BuildHow &how, std::vector<ChamferEdge> edges)
{
  BuildHow finer = how;
  finer.map = [&](const D3 &p) {
    const D3 q = how.map ? how.map(p) : p;
    return D3{16 * q[0], 16 * q[1], 16 * q[2]};
  };
  for (ChamferEdge &e : edges) {
    e.distance[0] *= 16;
    e.distance[1] *= 16;
  }
  Body<Lattice> b(n.shape, finer); /* the edges have the same rows */
  b.style = g_style;
  return b.built && b.run(edges).refusal == ChamferRefusal::None;
}

template <geom::CoordType C>
void one(const Named &n, const BuildHow &how, Body<C> &b, const std::vector<ChamferEdge> &edges, bool small, Counts &counts)
{
  /* What a chamfer cuts off a convex body leaves a convex one, so only the lengths of edges can be in the way. Not so with
   * Square: the patches at both ends of a short edge can cross before that edge has no length left. */
  const bool only_long = n.convex && g_style != ChamferCornerStyle::Square;
  const PersistentId h0 = content_hash(b.k);
  const auto r = checked<C>(b, edges, n.name.c_str());
  counts.done += r.refusal == ChamferRefusal::None;
  for (const auto &c : r.corners) {
    const bool patch = c.style != ChamferCornerStyle::Point;
    counts.patches += patch && c.closing.size() != 0;
    counts.none += patch && c.closing.size() == 0;
    counts.fell_back += c.fell_back;
    UT_CHECK(c.fell_back == (c.why != ops::CornerMisfit::None));
    UT_CHECK(!patch || c.style == g_style || (g_style == ChamferCornerStyle::Automatic && c.style == ChamferCornerStyle::Flat));
  }
  if (r.refusal != ChamferRefusal::None) {
    counts.refused[int(r.refusal)]++;
    if (g_verbose && r.refusal != ChamferRefusal::TooLong) {
      printf("    %s %s: %s\n", n.name.c_str(), ops::chamfer_refusal_name(r.refusal), r.message.c_str());
    }
  }
  if (std::is_same_v<C, Lattice> && r.refusal == ChamferRefusal::Edit && !small && fits_finer(n, how, edges)) {
    /* Where faces are nearly in one plane, a chamfer's points can be only a few steps apart, and rounding makes two faces
     * cross. That is rare, and main() counts it. */
    g_rounded++;
    UT_CHECK(content_hash(b.k) == h0);
    return;
  }
  if (r.refusal != ChamferRefusal::None && (small || (only_long && r.refusal != ChamferRefusal::TooLong))) {
    fprintf(stderr, "  %s, %d edges: %s: %s\n", n.name.c_str(), int(edges.size()), ops::chamfer_refusal_name(r.refusal),
            r.message.c_str());
    UT_CHECK(false);
  }
  if (r.refusal == ChamferRefusal::Edit || r.refusal == ChamferRefusal::BadCorner) {
    /* what has no room has none when it is a little larger */
    for (const double more : {1.01, 1.03}) {
      std::vector<ChamferEdge> larger = edges;
      for (ChamferEdge &e : larger) {
        e.distance[0] *= more;
        e.distance[1] *= more;
      }
      if (checked<C>(b, larger, n.name.c_str()).refusal == ChamferRefusal::None) {
        fprintf(stderr, "  %s, %d edges: %s, but %g times as large it fits\n", n.name.c_str(), int(edges.size()),
                r.message.c_str(), more);
        UT_CHECK(false);
      }
      while (!(content_hash(b.k) == h0) && b.ed->undo() == EditCode::Ok) {
      }
    }
  }
  if (r.refusal == ChamferRefusal::TooLong) {
    UT_CHECK(r.scale > 0 && r.scale < 1);
    for (const double s : {0.998, 1.002}) {
      std::vector<ChamferEdge> scaled = edges;
      for (ChamferEdge &e : scaled) {
        e.distance[0] *= r.scale * s;
        e.distance[1] *= r.scale * s;
      }
      const auto again = checked<C>(b, scaled, n.name.c_str());
      const bool too_long = again.refusal == ChamferRefusal::TooLong;
      if (too_long != (s > 1) || (only_long && s < 1 && again.refusal != ChamferRefusal::None)) {
        fprintf(stderr, "  %s, %d edges: the scale %g times %g gives %s (%s), scale %g\n", n.name.c_str(), int(edges.size()),
                r.scale, s, ops::chamfer_refusal_name(again.refusal), again.message.c_str(), again.scale);
        UT_CHECK(false);
      }
      while (!(content_hash(b.k) == h0) && b.ed->undo() == EditCode::Ok) {
      }
    }
  }
  while (!(content_hash(b.k) == h0) && b.ed->undo() == EditCode::Ok) {
  }
  UT_CHECK(content_hash(b.k) == h0);
}

template <geom::CoordType C> std::vector<ChamferEdge> distances(std::mt19937 &rng, const Body<C> &b,
                                                                const std::vector<EdgeRef> &edges, double most, bool same)
{
  std::vector<ChamferEdge> in = b.input(edges, most);
  const int kind = int(rng() % 3);
  const double u = unit_of<C>();
  for (ChamferEdge &e : in) {
    /* even steps of the lattice, so that small corners don't vanish there */
    const auto d = [&] { return kind == 0 ? most * u : std::round(between(rng, 0.4, 1) * most * 512) / 512 * u; };
    e.distance[0] = d();
    e.distance[1] = kind == 1 ? e.distance[0] : d();
    if (same) {
      std::copy(in[0].distance, in[0].distance + 2, e.distance);
    }
  }
  return in;
}

template <geom::CoordType C> void sweep(const Named &n, const BuildHow &how, uint32_t seed, int rounds, Counts &counts)
{
  std::mt19937 rng(seed);
  Body<C> b(n.shape, how);
  b.style = g_style;
  if (!b.built) {
    fprintf(stderr, "  %s wasn't built\n", n.name.c_str());
    UT_CHECK(false);
    return;
  }
  std::vector<VertRef> verts;
  const Fans fans(picture<C>(b.k));
  b.k.verts.for_each_live([&](uint32_t v) {
    if (!n.several_fans || fans.at(b.k.vert_id(VertRef(v))).size() > 1) {
      verts.push_back(VertRef(v));
    }
  });
  const VertRef v = verts[rng() % verts.size()];
  std::vector<EdgeRef> at = b.edges_at(v);
  const auto in_one_plane = [&](EdgeRef e) {
    std::vector<D3> normals;
    b.k.for_each_radial(e, [&](topo::CoedgeRef c) { normals.push_back(unit(shape_of<C>(b.k, b.k.face_of(c)).normal)); });
    return n.divided && normals.size() == 2 && len(cross(normals[0], normals[1])) < 0.01;
  };
  const auto faces_at = [&](EdgeRef e) {
    int faces = 0;
    b.k.for_each_radial(e, [&](topo::CoedgeRef) { faces++; });
    return faces;
  };
  const auto left_out = [&](EdgeRef e) { return in_one_plane(e) || faces_at(e) == 1; };
  at.erase(std::remove_if(at.begin(), at.end(), left_out), at.end());
  if (at.size() <= 7) {
    /* the short run takes some of the 127 sets of seven edges */
    const uint32_t step = !g_whole && at.size() > 4 ? 11 : 1;
    for (uint32_t set = 1; set < 1u << at.size(); set += step) {
      std::vector<EdgeRef> edges;
      for (size_t i = 0; i < at.size(); i++) {
        if (set >> i & 1) {
          edges.push_back(at[i]);
        }
      }
      one<C>(n, how, b, distances<C>(rng, b, edges, between(rng, 0.2, 1.2), n.divided), false, counts);
    }
  }
  /* An edge with four faces is refused, and so is any other edge that ends there. So is the rim of an open body. Most rounds
   * leave them out. */
  const std::vector<EdgeRef> all = b.all_edges();
  std::set<uint32_t> crowded;
  for (const EdgeRef e : all) {
    if (faces_at(e) > 2) {
      crowded.insert(b.k.edge_verts(e)[0].i);
      crowded.insert(b.k.edge_verts(e)[1].i);
    }
  }
  for (int round = 0; round < rounds; round++) {
    const uint32_t part = 1 + rng() % 4; /* of four */
    std::vector<EdgeRef> edges;
    const bool leave_out = rng() % 8 != 0 || n.divided;
    for (const EdgeRef e : all) {
      const auto vs = b.k.edge_verts(e);
      const bool clear = !left_out(e) && !crowded.count(vs[0].i) && !crowded.count(vs[1].i);
      if (rng() % 4 < part && (clear || !leave_out)) {
        edges.push_back(e);
      }
    }
    if (!edges.empty()) {
      const bool small = n.fits > 0 && round % 2;
      const double most = small ? between(rng, 0.2, 1) * n.fits : between(rng, 0.2, 2);
      one<C>(n, how, b, distances<C>(rng, b, edges, most, n.divided), small, counts);
    }
  }
}

void sweep_all(const Named &n, uint32_t seed, int rounds, Counts *counts)
{
  std::mt19937 rng(seed);
  BuildHow how;
  if (rng() % 3) {
    how.map = turned(between(rng, 0.1, 3));
  }
  sweep<double>(n, how, rng(), rounds, counts[0]);
  how.projectable = true;
  sweep<Lattice>(n, how, rng(), rounds, counts[1]);
  sweep<float>(n, how, rng(), rounds, counts[2]);
}

struct Style {
  const char *name;
  ChamferCornerStyle style;
};

void sweep_style(const Style &style, uint32_t seed, int rounds)
{
  g_style = style.style;
  printf("%s\n", style.name);
  const char *types[3] = {"double", "lattice", "float"};
  Counts all[3];
  g_body = 0;
  for (const Named &n : usual_bodies()) {
    if (!mine()) {
      continue;
    }
    Counts c[3];
    sweep_all(n, seed, rounds, c);
    for (int t = 0; t < 3; t++) {
      if (g_whole || g_verbose) {
        c[t].print((n.name + ", " + types[t]).c_str());
      }
      all[t].add(c[t]);
    }
  }
  for (int t = 0; t < 3; t++) {
    all[t].print(types[t]);
  }
  Counts hulls[3], blocks[3], sheets[3], touching[3];
  std::mt19937 rng(seed + 100);
  for (int i = 0; i < (g_whole ? 100 : 4); i++) {
    const uint32_t s = rng();
    const Shape hull = random_hull(rng, 4 + i % 7);
    if (mine()) {
      sweep_all({"hull " + std::to_string(i), hull, true, 0}, s, 1 + rounds / 10, hulls);
    }
  }
  for (int i = 0; i < (g_whole ? 200 : 4);) {
    const uint32_t s = rng();
    std::set<std::array<int, 3>> full;
    for (int x = 0; x < 3; x++) {
      for (int y = 0; y < 3; y++) {
        for (int z = 0; z < 3; z++) {
          if (rng() % 2) {
            full.insert({x, y, z});
          }
        }
      }
    }
    const auto shape = cells({3, 3, 3}, [&](int x, int y, int z) { return full.count({x, y, z}) > 0; }, 4);
    if (!shape) {
      continue;
    }
    i++;
    if (mine()) {
      sweep_all({"blocks " + std::to_string(i), *shape, false, 0}, s, 1 + rounds / 10, blocks);
    }
  }
  for (int i = 0; i < (g_whole ? 200 : 6); i++) {
    const uint32_t s = rng();
    Named n = open_body(rng, i);
    if (mine()) {
      sweep_all(n, s, 1 + rounds / 10, sheets);
    }
  }
  for (int i = 0; i < (g_whole ? 50 : 3); i++) {
    const uint32_t s = rng();
    const Named n = touching_blocks(rng, i);
    if (mine()) {
      sweep_all(n, s, 1 + rounds / 10, touching);
    }
  }
  for (int t = 0; t < 3; t++) {
    hulls[t].print((std::string("hulls, ") + types[t]).c_str());
    blocks[t].print((std::string("blocks, ") + types[t]).c_str());
    sheets[t].print((std::string("open bodies, ") + types[t]).c_str());
    touching[t].print((std::string("touching blocks, ") + types[t]).c_str());
  }
}

} // namespace

int main(int argc, char **argv)
{
  uint32_t seed = 1;
  int rounds = 2;
  const char *only = nullptr;
  for (int i = 1; i < argc; i++) {
    g_whole = g_whole || !strcmp(argv[i], "--long");
    g_verbose = g_verbose || !strcmp(argv[i], "--verbose");
    if (i + 1 < argc && !strcmp(argv[i], "--seed")) {
      seed = uint32_t(atoi(argv[i + 1]));
    }
    if (i + 1 < argc && !strcmp(argv[i], "--rounds")) {
      rounds = atoi(argv[i + 1]);
    }
    if (i + 1 < argc && !strcmp(argv[i], "--style")) {
      only = argv[i + 1];
    }
    if (i + 1 < argc && !strcmp(argv[i], "--part")) {
      const bool two = sscanf(argv[i + 1], "%d/%d", &g_part, &g_parts) == 2;
      if (!two || g_part < 1 || g_part > g_parts) {
        fprintf(stderr, "--part needs i/n with i from 1 to n\n");
        return 1;
      }
    }
  }
  if (g_whole) {
    rounds = 60;
  }
  ops::set_corner_log([](std::string_view) {}); /* a style that doesn't fit isn't a mistake */
  for (const Style &s : {Style{"point", ChamferCornerStyle::Point}, Style{"automatic", ChamferCornerStyle::Automatic},
                         Style{"flat", ChamferCornerStyle::Flat}, Style{"square", ChamferCornerStyle::Square}})
  {
    /* the short run leaves out Automatic, which uses Point or Flat at each corner */
    if (only ? !strcmp(only, s.name) : g_whole || s.style != ChamferCornerStyle::Automatic) {
      sweep_style(s, seed, rounds);
    }
  }
  printf("  refused only because of the lattice's step: %d\n", g_rounded);
  UT_CHECK(g_rounded <= (g_whole ? 8 : 1));
  return ut_test_end();
}
