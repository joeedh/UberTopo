/* implicit/mesh and shape/implicit: from a model to a finished body, with every fault that can be reached, small things
 * that vanish between the grid points, and ids that stay (plan 2026-12-30-implicit-mesher, steps 7 and 9). */

#include <cmath>
#include <cstring>

#include "litestl/tests/test_harness.h"
#include "support/implicit_body.h"
#include "support/implicit_random.h"
#include "ubertopo/implicit/mesh/small_places.h"

using namespace implicit_test;
using litestl::test::FailureLog;
using namespace ubertopo;
using namespace ubertopo::implicit;
using Kind = MeshFault::Kind;

test_init;

namespace {

constexpr double kPi = 3.14159265358979323846, kSteps3 = 8192. * 8192 * 8192;

bool near(double a, double b, double part)
{
  return std::fabs(a - b) <= part * std::fabs(b);
}
bool is(const litestl::util::string &a, const char *b)
{
  return !strcmp(a.c_str(), b);
}
double ball_volume(double r)
{
  return 4 * kPi / 3 * r * r * r;
}

/* ---- Spaces ---- */

void test_shapes()
{
  {
    Formula f;
    box(f, 1, 0.75, 0.5);
    MadeBody made;
    make_body(f, options_for(0.8, 0.05), made);
    test_assert(made.ok && !made.report.cut_off_at_box && made.report.small_places.count == 0);
    const Contents c(made.body);
    test_assert(c.spaces.size() == 1 && c.spaces[0].solid && c.bad_sides == 0);
    test_assert(c.spaces[0].volume == 0.375 * kSteps3);
    test_assert(c.open_faces == int(c.parts.faces.size()));
    test_assert(made.body.classes.size() == 1 && is(made.body.classes[0], "model"));
    test_assert(made.body.materials.size() == 1 && is(made.body.materials[0], "stone"));
  }
  {
    Formula f;
    ball(f, 0, 0, 0, 0.6);
    MadeBody made;
    make_body(f, options_for(0.8, 0.05), made);
    test_assert(made.ok);
    const Contents c(made.body);
    test_assert(c.spaces.size() == 1 && c.spaces[0].solid && c.bad_sides == 0);
    test_assert(near(c.spaces[0].volume, ball_volume(0.6) * kSteps3, 0.01));
  }
  {
    Formula f;
    cut(f, ball(f, 0, 0, 0, 0.6), ball(f, 0, 0, 0, 0.35));
    MadeBody made;
    make_body(f, options_for(0.8, 0.05), made);
    test_assert(made.ok);
    const Contents c(made.body);
    test_assert(c.spaces.size() == 2 && c.bad_sides == 0);
    test_assert(c.spaces[0].solid && near(c.spaces[0].volume, (ball_volume(0.6) - ball_volume(0.35)) * kSteps3, 0.01));
    test_assert(!c.spaces[1].solid && near(c.spaces[1].volume, ball_volume(0.35) * kSteps3, 0.02));
    test_assert(c.open_faces + c.spaces[1].faces == int(c.parts.faces.size()));
  }
  {
    Formula f;
    const int32_t shell = cut(f, ball(f, 0, 0, 0, 0.6), ball(f, 0, 0, 0, 0.45));
    f.add(Op::min, shell, ball(f, 0.1, 0, 0, 0.2));
    MadeBody made;
    make_body(f, options_for(0.8, 0.05), made);
    test_assert(made.ok);
    const Contents c(made.body);
    test_assert(c.spaces.size() == 3 && c.bad_sides == 0);
    test_assert(c.spaces[0].solid && near(c.spaces[0].volume, (ball_volume(0.6) - ball_volume(0.45)) * kSteps3, 0.02));
    test_assert(!c.spaces[1].solid && near(c.spaces[1].volume, (ball_volume(0.45) - ball_volume(0.2)) * kSteps3, 0.02));
    test_assert(c.spaces[2].solid && near(c.spaces[2].volume, ball_volume(0.2) * kSteps3, 0.03));
    /* the faces of the hollow are the shell's inner ones and those of the ball in it */
    test_assert(c.spaces[1].faces > c.spaces[2].faces);
  }
}

/** A box that reaches out of its space on every side is that space. */
void test_cut_off()
{
  Formula f;
  box(f, 3, 3, 3);
  MadeBody made;
  make_body(f, {{-0.5, -0.25, 0}, {0.5, 0.25, 1}, 0.0625}, made);
  test_assert(made.ok && made.report.cut_off_at_box);
  const Contents c(made.body);
  test_assert(c.spaces.size() == 1 && c.spaces[0].volume == 0.5 * kSteps3);
}

/** A model in other units gives the same body. */
void test_units()
{
  Formula f, g;
  ball(f, 0, 0, 0, 0.5);
  ball(g, 0, 0, 0, 500);
  MadeBody a, b;
  make_body(f, options_for(0.75, 0.125), a);
  MeshOptions options = options_for(750, 125);
  options.meters_per_unit = 0.001;
  make_body(g, options, b);
  test_assert(a.ok && b.ok);
  const Contents c(a.body), d(b.body);
  test_assert(c.parts.faces.size() == d.parts.faces.size() && near(c.spaces[0].volume, d.spaces[0].volume, 1e-3));
}

/** Three coordinates in a turned system. */
void turned(Formula &f, int32_t (&along)[3])
{
  const double turn[3][3] = {{0.6, 0.64, 0.48}, {-0.8, 0.48, 0.36}, {0, -0.6, 0.8}};
  for (int i = 0; i < 3; i++) {
    const int32_t x = f.add(Op::mul, f.add(Op::x), f.constant(turn[i][0])),
                  y = f.add(Op::mul, f.add(Op::y), f.constant(turn[i][1])),
                  z = f.add(Op::mul, f.add(Op::z), f.constant(turn[i][2]));
    along[i] = f.add(Op::add, f.add(Op::add, x, y), z);
  }
}

/* ---- Faults ---- */

bool fails(const Formula &f, const MeshOptions &options, Kind kind)
{
  MadeBody made;
  make_body(f, options, made);
  if (made.ok || made.fault.mesh.kind != kind || !strlen(made.fault.mesh.message()) || made.fault.text.size()) {
    fprintf(stderr, "fault %d, \"%s\"\n", int(made.fault.mesh.kind), made.message().c_str());
    return false;
  }
  return true;
}

void test_faults()
{
  Formula f;
  ball(f, 0, 0, 0, 0.5);
  MeshOptions options = options_for(1, 0.1);
  test_assert(fails(f, {{0, 0, 0}, {1, 0, 1}, 0.1}, Kind::empty_space));
  test_assert(fails(f, options_for(1, 5 * 0x1p-13), Kind::cell_too_small));
  test_assert(fails(f, options_for(100, 9), Kind::cell_too_large));
  test_assert(fails(f, {{8200, 0, 0}, {8201, 1, 1}, 0.1}, Kind::too_far));
  test_assert(fails(f, options_for(8000, 0.001), Kind::grid_too_large));
  options.most_triangles = 100;
  {
    MadeBody made;
    make_body(f, options, made);
    test_assert(made.fault.mesh.kind == Kind::too_many_triangles && made.fault.mesh.cell > 0.1);
    options.cell = made.fault.mesh.cell;
    make_body(f, options, made);
    test_assert(made.ok);
  }
  {
    MadeBody made;
    make_body(f, {{0.7, 0.7, 0.7}, {1, 1, 1}, 0.1}, made);
    test_assert(!made.ok && made.fault.mesh.kind == Kind::nothing_there && made.fault.mesh.count == 0);
  }
  {
    /* the root of a negative number, for x above 0.3 */
    Formula g;
    const int32_t root = g.add(Op::sqrt, g.add(Op::sub, g.constant(0.3), g.add(Op::x)));
    g.add(Op::sub, root, g.constant(0.4));
    MadeBody made;
    make_body(g, options_for(1, 0.1), made);
    test_assert(!made.ok && made.fault.mesh.kind == Kind::not_a_number && made.fault.mesh.at[0] > 0.3);
  }
  {
    /* A ball of a fifth of a step around a point of the grid: all of its vertices become one. */
    const double cell = 0x1p-10;
    const MeshOptions small = options_for(0x1p-6, cell);
    const double at = grid_origin(small.lo[0], cell) + 16 * cell;
    Formula g;
    ball(g, at, at, at, 0.2 * 0x1p-13);
    MadeBody made;
    make_body(g, small, made);
    test_assert(!made.ok && made.fault.mesh.kind == Kind::nothing_left);
    for (const double a : made.fault.mesh.at) {
      test_assert(std::fabs(a - at) <= 0x1p-13);
    }
  }
  {
    /* Waves that are shorter than two cells, so that the surface crosses itself everywhere. The model is in
     * millimeters, away from the origin. */
    const double cell = 5;
    Formula g;
    int32_t along[3], waves = -1;
    turned(g, along);
    for (const int32_t a : along) {
      const int32_t wave = g.add(Op::sin, g.add(Op::mul, a, g.constant(2.9 / cell)));
      waves = waves < 0 ? wave : g.add(Op::add, waves, wave);
    }
    MeshOptions far = {{1000, 1000, 1000}, {1025, 1025, 1025}, cell};
    far.meters_per_unit = 0.001;
    MadeBody made;
    make_body(g, far, made);
    test_assert(!made.ok && made.fault.mesh.kind == Kind::cant_be_repaired && made.fault.mesh.count > 0);
    for (const double a : made.fault.mesh.at) {
      test_assert(a >= 1000 && a <= 1025);
    }
  }
  test_assert(strcmp(MeshFault{Kind::nothing_there}.message(), MeshFault{Kind::nothing_there, {}, 3}.message()));
  /* Each kind has a message of its own. */
  std::vector<std::string> messages;
  for (int kind = 1; kind <= int(Kind::nothing_left); kind++) {
    messages.push_back(MeshFault{Kind(kind)}.message());
    test_assert(messages.back().size() > 10);
  }
  std::sort(messages.begin(), messages.end());
  test_assert(std::adjacent_find(messages.begin(), messages.end()) == messages.end());
}

/** The second half of the way to a body, with meshes that make_mesh() would never return. */
void test_mesh_faults()
{
  Formula f;
  ball(f, 0, 0, 0, 0.5);
  Model model;
  test_assert(!model.build(f));
  TriangleMesh mesh;
  Pieces pieces;
  MeshReport report;
  MeshFault fault;
  test_assert(make_mesh(model, options_for(1, 0.1), mesh, pieces, report, fault));
  test_assert(pieces.list.size() == 1 && pieces.of_triangle.size() == mesh.triangle_count());

  const shape::PartNames parts[2] = {{"door", "wood"}, {"window", "stone"}};
  shape::ImplicitBodyNames names{{1, 2}, {"house", "stone"}, parts};
  shape::ImplicitBodyFault refused;
  {
    /* Parts of the mesh have owners: names, and materials that two of them share. */
    TriangleMesh owned = mesh;
    for (int t = 0; t < 30; t++) {
      owned.owner[t] = t < 10 ? 0 : 1;
    }
    Body body;
    test_assert(body_of_mesh(owned, pieces, names, true, 1, body, refused) && !refused);
    test_assert(body.classes.size() == 3 && is(body.classes[0], "door") && is(body.classes[1], "house") &&
                is(body.classes[2], "window"));
    test_assert(body.materials.size() == 2 && is(body.materials[0], "stone") && is(body.materials[1], "wood"));
    const Contents c(body);
    int count[3] = {}, wood = 0;
    for (const BodyParts::Face &face : c.parts.faces) {
      count[face.name]++;
      wood += face.material == 1;
      test_assert((face.name == 0) == (face.material == 1));
    }
    test_assert(count[0] == 10 && count[2] == 20 && wood == 10);
  }
  {
    TriangleMesh owned = mesh;
    owned.owner[40] = 2;
    Body body;
    test_assert(!body_of_mesh(owned, pieces, names, true, 1, body, refused) && refused.text.size() > 0);
    const GridPoint &p = mesh.vertices[int(mesh.corners[3 * 40])];
    test_assert(refused.at[0] == double(p[0].raw) / 8192 && refused.at[2] == double(p[2].raw) / 8192);
  }
  {
    /* One vertex on the far side of the ball: triangles cross there. */
    TriangleMesh crossed = mesh;
    const int moved = int(mesh.corners[0]);
    for (int a = 0; a < 3; a++) {
      crossed.vertices[moved][a] = geom::Lattice(-mesh.vertices[moved][a].raw * 3 / 2);
    }
    Body body;
    test_assert(!body_of_mesh(crossed, pieces, names, true, 1, body, refused) && refused.text.size() > 0);
  }
}

/* ---- Names of parts ---- */

/** Checks each face by its middle. expected(x, y, z), in cells from the middle of the model, gives the number of a name
 * in Body::classes, or -1 near a border between two parts. Returns how many faces each name has. */
template <typename Expected> std::vector<int> check_names(const MadeBody &made, double cell, Expected expected)
{
  std::vector<int> count(made.body.classes.size());
  int wrong = 0;
  const Contents c(made.body);
  for (int f = 0; f < int(c.parts.faces.size()); f++) {
    double middle[3] = {};
    for (int i = 0; i < 3; i++) {
      for (int a = 0; a < 3; a++) {
        middle[a] += double(c.parts.vertices[int(c.parts.corners[3 * f + i])].at[a].raw) / 8192 / 3 / cell;
      }
    }
    const int name = expected(middle[0], middle[1], middle[2]);
    wrong += name >= 0 && name != int(c.parts.faces[f].name);
    count[c.parts.faces[f].name]++;
  }
  test_assert(wrong == 0);
  return count;
}

/** A wall with a post on it, a bore with a name through the wall and a slot without one. The wall reaches out of its
 * space, and the bore lies at the border of the space. */
void test_part_names()
{
  constexpr double kCell = 0.05;
  Formula f;
  const auto moved_box = [&](double x, double y, double z, double sx, double sy, double sz) {
    const double sizes[5] = {sx, sy, sz, 0, 0};
    return f.add(Op::box, f.add(Op::sub, f.add(Op::x), f.constant(x)), f.add(Op::sub, f.add(Op::y), f.constant(y)),
                 f.add(Op::sub, f.add(Op::z), f.constant(z)), sizes);
  };
  const int32_t wall = f.mark(moved_box(0, 0, -0.5, 4, 4, 0.6), 0);   /* up to z = -0.2 */
  const int32_t post = f.mark(ball(f, 0.4, 0.4, 0.1, 0.35), 1);        /* sinks into the wall */
  const int32_t bore = f.mark(moved_box(-0.9, 0, 0, 0.5, 0.5, 4), 2);  /* x from -1.15 to -0.65, over the border at -1 */
  const int32_t slot = moved_box(0, -0.6, -0.2, 0.3, 0.3, 0.3);        /* down to z = -0.35 */
  cut(f, cut(f, f.add(Op::min, wall, post), bore), slot);
  const shape::PartNames parts[3] = {{"wall", "brick"}, {"post", "wood"}, {"thread", "steel"}};
  shape::ImplicitBodyNames names{{7, 11}, {"model", "stone"}, parts};
  Model model;
  test_assert(!model.build(f));
  PersistentId hash[2];
  for (const int threads : {1, 4}) {
    MadeBody made;
    MeshOptions options = options_for(1, kCell);
    options.threads = threads;
    made.ok = make_implicit_body(model, options, names, true, made.body, made.report, made.fault);
    test_assert(made.ok && made.report.cut_off_at_box && !made.report.unclear_owner);
    /* In the order of the letters; nothing is without an owner. */
    const auto &classes = made.body.classes;
    test_assert(classes.size() == 3 && is(classes[0], "post") && is(classes[1], "thread") && is(classes[2], "wall"));
    const std::vector<int> count = check_names(made, kCell, [](double x, double y, double z) {
      const double px = x - 8, py = y - 8;
      if (z > -4 + 1.5) {
        return 0;
      }
      if (px * px + py * py < 8 * 8) {
        return z > -4 - 1.5 ? -1 : 2;
      }
      /* The bore: its walls at x = -13 and y = -5 and 5 */
      const bool deep = z < -4 - 1.5 && z > -16 + 1.5;
      if (deep && x > -20 + 1.5 && x < -13 + 0.5 && std::fabs(y) < 5 + 0.5) {
        return 1;
      }
      return x < -13 + 1.5 && std::fabs(y) < 5 + 1.5 ? -1 : 2;
    });
    test_assert(count[0] > 200 && count[1] > 200 && count[2] > 5000);
    hash[threads == 4] = content_hash(made.body);
    if (threads == 1) {
      printf("names: %d post, %d thread, %d wall\n", count[0], count[1], count[2]);
    }
  }
  test_assert(hash[0] == hash[1]);
}

/** Two parts in a calculation that is no union: the report says where. */
void test_unclear_names()
{
  Formula f;
  const int32_t a = f.mark(ball(f, 0, 0, 0, 0.5), 0), b = f.mark(ball(f, 0.2, 0, 0, 0.5), 1);
  f.add(Op::mul, f.add(Op::add, a, b), f.constant(0.5));
  const shape::PartNames parts[2] = {{"left", "stone"}, {"right", "stone"}};
  Model model;
  test_assert(!model.build(f));
  MadeBody made;
  made.ok = make_implicit_body(model, options_for(1, 0.1), {{7, 11}, {"model", "stone"}, parts}, true, made.body,
                               made.report, made.fault);
  test_assert(made.ok && made.report.unclear_owner && made.body.classes.size() == 1 && is(made.body.classes[0], "left"));
  double value;
  Evaluator(model).values(model.graph(), made.report.unclear_at, made.report.unclear_at + 1, made.report.unclear_at + 2, 1,
                          &value);
  test_assert(std::fabs(value) < 1e-6);
}

/* ---- Small things ---- */

/** Whether a listed place holds the ball, and isn't much larger. */
bool holds(const SmallPlaces::Place &p, double x, double y, double z, double r, double cell)
{
  const double at[3] = {x, y, z};
  for (int a = 0; a < 3; a++) {
    if (p.lo[a] > at[a] - r + cell / 4 || p.hi[a] < at[a] + r - cell / 4 || p.hi[a] - p.lo[a] > 2 * r + 2 * cell) {
      return false;
    }
  }
  return true;
}

void test_small_things()
{
  const double cell = 0.05;
  const MeshOptions options = options_for(2.1, cell);
  const auto between = [&](int i) { return grid_origin(options.lo[0], cell) + (i + 0.5) * cell; };
  /* Balls between the grid points, beside a large one. Cell 32 is the first of the second cube. */
  Formula f;
  int32_t root = ball(f, 1, 1, 1, 0.6);
  const double r = 0.4 * cell;
  const int at[4][3] = {{10, 10, 10}, {32, 20, 7}, {31, 32, 64}, {70, 5, 5}};
  for (const auto &p : at) {
    root = f.add(Op::min, root, ball(f, between(p[0]), between(p[1]), between(p[2]), r));
  }
  /* A wire along x, through three cubes, and a bubble in the large ball */
  const double wire[2] = {0.3 * cell, 100 * cell};
  const int32_t x = f.add(Op::sub, f.add(Op::x), f.constant(between(45))),
                y = f.add(Op::sub, f.add(Op::y), f.constant(between(10))),
                z = f.add(Op::sub, f.add(Op::z), f.constant(between(30)));
  const double ends[8] = {-30 * cell, 0, 0, wire[0], 30 * cell, 0, 0, wire[0]};
  root = f.add(Op::min, root, f.add(Op::sweep, x, y, z, ends));
  cut(f, root, ball(f, between(62), between(62), between(62), r));

  MadeBody made;
  make_body(f, options, made);
  const SmallPlaces &found = made.report.small_places;
  test_assert(made.ok && found.searched_all && found.count == 6 && found.largest.size() == 6);
  test_assert(Contents(made.body).spaces.size() == 1);
  if (found.largest.size() == 6) {
    /* the largest place is the wire, all of it */
    const SmallPlaces::Place &w = found.largest[0];
    test_assert(w.lo[0] <= between(15) && w.hi[0] >= between(75) && w.hi[0] - w.lo[0] < 63 * cell);
    test_assert(w.lo[1] <= between(10) && w.hi[1] >= between(10) && w.hi[1] - w.lo[1] < 3.01 * cell);
    int balls = 0;
    for (int i = 1; i < 6; i++) {
      for (const auto &p : at) {
        balls += holds(found.largest[i], between(p[0]), between(p[1]), between(p[2]), r, cell);
      }
      balls += holds(found.largest[i], between(62), between(62), between(62), r, cell);
    }
    test_assert(balls == 5);
  }

  /* The option, and the number of threads */
  Model model;
  test_assert(!model.build(f));
  TriangleMesh mesh;
  Pieces pieces;
  MeshFault fault;
  for (const int threads : {2, 4, 7}) {
    MeshOptions many = options;
    many.threads = threads;
    MeshReport report;
    test_assert(make_mesh(model, many, mesh, pieces, report, fault) && report.small_places.count == 6);
    test_assert(report.small_places.largest.size() == 6 &&
                !memcmp(report.small_places.largest.data(), found.largest.data(), 6 * sizeof(SmallPlaces::Place)));
  }
  MeshOptions without = options;
  without.find_small = false;
  MeshReport report;
  test_assert(make_mesh(model, without, mesh, pieces, report, fault) && report.small_places.count == 0);
}

/** The edges and corners of a turned box reach a little into cells whose corners are all outside. These lie beside the
 * surface, so nothing is missing there. */
void test_nothing_small()
{
  for (const double size : {0.31, 0.5, 0.77, 1.0}) {
    Formula f;
    int32_t p[3];
    turned(f, p);
    const double sizes[5] = {size, size, size, 0, 0};
    f.add(Op::box, p[0], p[1], p[2], sizes);
    MadeBody made;
    make_body(f, options_for(1, 0.05), made);
    test_assert(made.ok && made.report.small_places.searched_all && made.report.small_places.count == 0);
  }
}

/** Nothing but small things: the error says where the largest is. */
void test_only_small_things()
{
  const double cell = 0.05;
  const MeshOptions options = options_for(1.6, cell);
  const auto between = [&](int i) { return grid_origin(options.lo[0], cell) + (i + 0.5) * cell; };
  Formula f;
  int32_t root = -1;
  for (int i = 0; i < 27; i++) {
    /* 27 balls. The 14th is on the wall between two cells, so its place has twice as many. */
    const double x = between(5 + 20 * (i / 9)) + (i == 13 ? cell / 2 : 0);
    const int32_t b = ball(f, x, between(5 + 20 * (i / 3 % 3)), between(5 + 20 * (i % 3)), 0.4 * cell);
    root = i ? f.add(Op::min, root, b) : b;
  }
  MadeBody made;
  make_body(f, options, made);
  const SmallPlaces &found = made.report.small_places;
  test_assert(!made.ok && made.fault.mesh.kind == Kind::nothing_there);
  test_assert(made.fault.mesh.count == 27 && found.count == 27 && found.largest.size() == SmallPlaces::kMostListed);
  const double want[3] = {between(25) + cell / 2, between(25), between(25)};
  for (int a = 0; a < 3; a++) {
    test_assert(std::fabs(made.fault.mesh.at[a] - want[a]) < 1e-9);
  }
}

/** A formula whose bounds say nothing: the search ends after a number of cells, and any number of threads finds the
 * same until there. */
void test_search_ends()
{
  /* x - x is 0, but not for the bounds. So every cell of the space is sampled. */
  Formula f;
  const int32_t x = f.add(Op::x), y = f.add(Op::y);
  const int32_t nothing = f.add(Op::mul, f.add(Op::sub, f.add(Op::add, x, y), f.add(Op::add, y, x)), f.constant(1e6));
  const double cell = 0.05;
  const MeshOptions options = options_for(1.6, cell);
  const auto between = [&](int i) { return grid_origin(options.lo[0], cell) + (i + 0.5) * cell; };
  int32_t root = ball(f, 0, 0, 0, 0.1);
  for (int i = 0; i < 8; i++) {
    const double at[3] = {between(i & 4 ? 50 : 10), between(i & 2 ? 50 : 10), between(i & 1 ? 50 : 10)};
    root = f.add(Op::min, root, ball(f, at[0], at[1], at[2], 0.4 * cell));
  }
  f.add(Op::add, root, nothing);
  Model model;
  test_assert(!model.build(f));
  MeshInput input{model};
  input.threads = 1;
  std::copy_n(options.lo, 3, input.space.lo);
  std::copy_n(options.hi, 3, input.space.hi);
  test_assert(make_grid(options.lo, options.hi, cell, input.grid));
  MeshFault fault;
  Crossings crossings;
  test_assert(find_crossings(input, 1'000'000, crossings, fault));
  int64_t last = 0;
  for (const int64_t most : {int64_t(0), int64_t(40'000), int64_t(100'000), int64_t(1'000'000)}) {
    SmallPlaces one;
    input.threads = 1;
    find_small_places(input, crossings, most, one);
    test_assert(one.searched_all == (most == 1'000'000) && one.count >= last);
    last = one.count;
    for (const int threads : {2, 5}) {
      SmallPlaces many;
      input.threads = threads;
      find_small_places(input, crossings, most, many);
      test_assert(many.count == one.count && many.searched_all == one.searched_all);
      test_assert(many.largest.size() == one.largest.size() &&
                  !memcmp(many.largest.data(), one.largest.data(), one.largest.size() * sizeof(SmallPlaces::Place)));
    }
  }
  test_assert(last == 8);
}

/* ---- Ids ---- */

/** Everything with an id, and what is said about it. */
struct Known {
  double at[3] = {}; /* a place of it, in metres */
  uint64_t rest = 0;
};
std::map<std::pair<uint64_t, uint64_t>, Known> known_ids(const Contents &c, bool vertices)
{
  std::map<std::pair<uint64_t, uint64_t>, Known> out;
  const auto place = [&](int v, Known &k) {
    for (int a = 0; a < 3; a++) {
      k.at[a] = double(c.parts.vertices[v].at[a].raw) / 8192;
    }
  };
  if (vertices) {
    for (int v = 0; v < int(c.parts.vertices.size()); v++) {
      const PersistentId id = c.parts.vertices[v].id;
      place(v, out[{id.lo, id.hi}]);
    }
    return out;
  }
  for (int f = 0; f < int(c.parts.faces.size()); f++) {
    const BodyParts::Face &face = c.parts.faces[f];
    Known &k = out[{face.id.lo, face.id.hi}];
    place(int(c.parts.corners[3 * f]), k);
    k.rest = face.side[1].lo ^ face.draw_key.hi;
  }
  return out;
}

/** A ball beside a box. */
Formula ball_and_box(double at, double radius, bool hole)
{
  Formula f;
  const int32_t b = ball(f, at, at + 0.02, at + 0.01, radius);
  f.add(Op::min, box(f, 1, 0.75, 0.5), hole ? cut(f, b, ball(f, at, at, at, 0.2)) : b);
  return f;
}

/** The ball changes, and the box keeps everything. */
void test_ids_stay()
{
  const MeshOptions options = options_for(1.6, 0.05);
  /* On one side of the box, the ball's cells come before those of the box, so all numbers change. */
  for (const double at : {-1.0, 1.0}) {
    MadeBody a, b, c;
    make_body(ball_and_box(at, 0.5, false), options, a);
    make_body(ball_and_box(at, 0.4, true), options, b);
    make_body(ball_and_box(at, 0.5, false), options, c);
    test_assert(a.ok && b.ok && c.ok && content_hash(a.body) == content_hash(c.body));
    test_assert(!(content_hash(a.body) == content_hash(b.body)));
    const Contents first(a.body), second(b.body);
    test_assert(first.spaces.size() == 2 && second.spaces.size() == 3);
    int kept[2] = {};
    for (const bool vertices : {true, false}) {
      const auto before = known_ids(first, vertices), after = known_ids(second, vertices);
      test_assert(before.size() == (vertices ? first.parts.vertices.size() : first.parts.faces.size())); /* all differ */
      for (const auto &[id, k] : before) {
        if ((k.at[0] + k.at[1] + k.at[2]) * at > 1.2) {
          continue; /* of the ball */
        }
        const auto it = after.find(id);
        test_assert(it != after.end() && !memcmp(&it->second, &k, sizeof(k)));
        kept[vertices]++;
      }
    }
    test_assert(kept[0] > 1000 && kept[1] > 500);
  }
}

void test_other_id()
{
  const MeshOptions options = options_for(1.6, 0.05);
  const Formula f = ball_and_box(1, 0.5, false);
  MadeBody one;
  make_body(f, options, one);
  const Contents first(one.body);
  /* Another id of the whole gives other ids everywhere, but the same keys for drawing. */
  Model m;
  test_assert(!m.build(f));
  shape::ImplicitBodyNames names{{7, 12}, {"model", "stone"}, {}};
  MadeBody other;
  test_assert(make_implicit_body(m, options, names, false, other.body, other.report, other.fault));
  const Contents third(other.body);
  const auto before = known_ids(first, false), after = known_ids(third, false);
  std::vector<uint64_t> draws[2];
  for (const Contents *all : {&first, &third}) {
    for (const BodyParts::Face &face : all->parts.faces) {
      draws[all == &third].push_back(face.draw_key.lo);
    }
    std::sort(draws[all == &third].begin(), draws[all == &third].end());
  }
  for (const auto &[id, k] : before) {
    test_assert(!after.contains(id));
  }
  test_assert(draws[0] == draws[1]);
}

/** A plate that is thinner than a step of the grid is lost, but the report says where it was. */
void test_lost_plate()
{
  const double steps = 6;
  MeshOptions options = options_for(50, 1);
  options.meters_per_unit = steps / 8192;
  const double z = grid_origin(options.lo[2], 1) + 30; /* a grid point */
  Formula f;
  const double sizes[5] = {10, 10, 0.6 / steps, 0, 0};
  const int32_t plate = f.add(Op::box, f.add(Op::sub, f.add(Op::x), f.constant(-20)), f.add(Op::y),
                              f.add(Op::sub, f.add(Op::z), f.constant(z)), sizes);
  f.add(Op::min, plate, ball(f, 30, 0, 0, 10));
  MadeBody made;
  make_body(f, options, made);
  test_assert(made.ok && Contents(made.body).spaces.size() == 1 && made.report.dropped_pieces == 1);
  const double lo[3] = {-25, -5, z}, hi[3] = {-15, 5, z};
  for (int a = 0; a < 3; a++) {
    test_assert(std::fabs(made.report.widest_dropped.lo[a] - lo[a]) <= 0.5);
    test_assert(std::fabs(made.report.widest_dropped.hi[a] - hi[a]) <= 0.5);
  }
}

/** Solids, hollows and repairs, with 1 and 4 threads. */
void test_threads()
{
  Formula f;
  int32_t root = -1;
  Random r(11);
  for (int i = 0; i < 40; i++) {
    const double x = r.between(-1, 1), y = r.between(-1, 1), z = r.between(-1, 1), radius = r.between(0.02, 0.4);
    const int32_t b = ball(f, x, y, z, radius);
    root = !i ? b : i % 3 ? f.add(Op::min, root, b) : cut(f, root, b);
  }
  MadeBody one, four;
  MeshOptions options = options_for(1.2, 0.04);
  make_body(f, options, one);
  options.threads = 4;
  make_body(f, options, four);
  test_assert(one.ok && four.ok && one.report.repairs == four.report.repairs);
  const PersistentId hash = content_hash(one.body);
  test_assert(hash == content_hash(four.body));
  /* Every compiler has to give these bytes. A change to how bodies are stored may change the number. */
  if (!(hash == PersistentId{0xd80fe49c11f1683bu, 0x8cecfc534e7a3cb7u})) {
    printf("hash 0x%llxu, 0x%llxu\n", (unsigned long long)hash.lo, (unsigned long long)hash.hi);
    test_assert(false);
  }
  printf("threads: %u repairs, %u dropped, %zu spaces\n", one.report.repairs, one.report.dropped_pieces,
         Contents(one.body).spaces.size());
}

} // namespace

int main()
{
  const size_t baseline = litestl::alloc::getMemorySize();
  test_shapes();
  test_cut_off();
  test_units();
  test_faults();
  test_mesh_faults();
  test_part_names();
  test_unclear_names();
  test_small_things();
  test_nothing_small();
  test_only_small_things();
  test_search_ends();
  test_ids_stay();
  test_other_id();
  test_lost_plate();
  test_threads();
  test_assert(litestl::alloc::getMemorySize() == baseline);
  return test_end();
}
