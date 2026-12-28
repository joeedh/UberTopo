/* shape/: body.realize with random placements (test_shape_realize.cc has the tests by hand).
 *
 *   test_shape_realize_random           80 scenes of parts of all kinds, and 80 of boxes
 *   test_shape_realize_random 20000     that many of each
 *   test_shape_realize_random 1 77      one of each, with the seed 77
 *
 * Every body has to pass the full check. The groups are compared with a search through all pairs of faces, which finds
 * out whether a point is inside with solid angles. Boxes that are only turned by quarters are compared with cells
 * between their sides, and parts that don't touch with their own volumes. Refusals are counted. */

#include "support/shape_joins.h"
#include "support/shape_random.h"

#include "ubertopo/shape/join/placed_part.h"

#include <cstdlib>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Point3 = std::array<double, 3>;
constexpr double kPi = 3.14159265358979323846;

/* ---- Parts ---- */

/** A part, and its body as body.realize reads it. */
struct Kind {
  std::string name;
  std::function<BodyParts()> make;
  shape::PartFaces faces;
};

/* The body that an op made, with ids that a test may give. */
std::function<BodyParts()> made_by(const std::function<std::string(DefMaker &)> &make, Occupancy inside)
{
  PartBench b(make);
  b.run_ok();
  BodyParts parts;
  UT_CHECK(shape::parts_of(b.body(1), parts));
  return [parts, inside] {
    BodyParts out = parts;
    std::map<PersistentId, int> number;
    const auto rename = [&](PersistentId &id) {
      if (!(id == PersistentId())) {
        id = test_id("made", number.emplace(id, int(number.size())).first->second);
      }
    };
    for (BodyParts::Vertex &v : out.vertices) {
      rename(v.id);
    }
    for (BodyParts::Face &face : out.faces) {
      rename(face.id);
      rename(face.side[0]);
      rename(face.side[1]);
    }
    for (auto &stated : out.inside) {
      rename(stated.first);
      stated.second = inside;
    }
    return out;
  };
}

/* Outside a graph, test_id() has no op to ask. */
BodyParts without_graph(const std::function<BodyParts()> &make);

const std::vector<Kind> &kinds()
{
  static const std::vector<Kind> list = [] {
    std::vector<Kind> out;
    const auto add = [&](const char *name, std::function<BodyParts()> make) {
      shape::PartFaces faces(without_graph(make));
      out.push_back({name, std::move(make), std::move(faces)});
    };
    const auto mesh = [&](const char *name, const Mesh &m) { add(name, [m] { return parts_from(m); }); };
    mesh("cube", box({0, 0, 0}, {1, 1, 1}));
    mesh("post", box({-0.05, -0.05, 0}, {0.05, 0.05, 2.2}));
    mesh("board", box({0, 0, 0}, {2, 0.15, 0.025}));
    mesh("angle", prism({{0, 0}, {2, 0}, {2, 1}, {1, 1}, {1, 3}, {0, 3}}, 0, 0.5));
    mesh("arm", cross_arm());
    mesh("pole", turned({{0.15, 0}, {0.09, 3}}, 12));
    mesh("insulator", turned(kInsulatorProfile, 16));
    mesh("disc", turned({{0.4, 0}, {0.4, 0.05}}, 8));
    mesh("room", hollow_box({0, 0, 0}, {1.5, 2, 1}, 0.2));
    mesh("sheet", standing_sheet({{0, 0}, {3, 0}}, 0, 2));
    mesh("bent sheet", standing_sheet({{0, 0}, {1, 0}, {1.5, 1}, {3, 1}}, 0, 1));
    const auto rail = [](DefMaker &d) {
      return add_sweep(d, {block(0.1, 0.3), {{"p", 0, 0, 0}, {"q", 2, 0, 0.5}, {"r", 3, 1.5, 0.5}}});
    };
    const auto ring = [](DefMaker &d) {
      return add_sweep(d, {block(0.2, 0.2), {{"a", 0, 0}, {"b", 2, 0}, {"c", 2, 2}, {"d", 0, 1}}, true, true});
    };
    const auto cone = [](DefMaker &d) { return add_revolve(d, {{"a", 0, 0}, {"b", 0.5, 0}, {"c", 0, 1}}, 7); };
    add("rail", made_by(rail, Occupancy::Solid));
    add("ring", made_by(ring, Occupancy::Empty));
    add("cone", made_by(cone, Occupancy::Solid));
    return out;
  }();
  return list;
}

BodyParts without_graph(const std::function<BodyParts()> &make)
{
  /* a graph of one op, whose body has all the parts */
  static JoinBench b;
  b.start();
  body_makers().push_back(make);
  DefMaker d(*b.table, "d1");
  d.out("body", d.add("test.body", {{"body", whole(0)}}));
  use_defs(b, {&d});
  b.run_ok();
  BodyParts out;
  UT_CHECK(shape::parts_of(b.body(0), out));
  return out;
}

Frame random_frame(ShapeRandom &r, const Point3 &at, bool quarters)
{
  Frame f;
  if (quarters) {
    for (int i = r.below(8); i > 0; i--) {
      const int axis = r.below(3);
      f = compose(f, turned_by(Frame(), {1, axis == 0 ? 1.0 : 0, axis == 1 ? 1.0 : 0, axis == 2 ? 1.0 : 0}));
    }
  }
  else if (r.chance(0.5)) { /* about z only, as most things stand */
    f = turned_by(f, {r.in(-1, 1), 0, 0, r.in(-1, 1)});
  }
  else {
    f = turned_by(f, {r.in(-1, 1), r.in(-1, 1), r.in(-1, 1), r.in(-1, 1)});
  }
  return compose(frame_at(at[0], at[1], at[2]), f); /* in the one form that a frame has */
}

struct Scene {
  std::vector<PartRows> tables;
  std::vector<const Kind *> kinds; /**< By table. */
};
Scene random_scene(ShapeRandom &r)
{
  Scene out;
  const double size = r.chance(0.2) ? r.in(0.05, 0.5) : r.in(0.5, 12);
  const bool on_grid = r.chance(0.5), quarters = r.chance(0.4);
  const Point3 middle = r.chance(0.9) ? Point3{0, 0, 0} : Point3{r.in(-8000, 8000), r.in(-8000, 8000), r.in(-90, 90)};
  for (int table = 1 + r.below(3); table > 0; table--) {
    const Kind &kind = kinds()[size_t(r.below(int(kinds().size())))];
    PartRows rows("t" + std::to_string(table), Mesh(), {}, "m" + std::to_string(table));
    rows.body = kind.make;
    for (int i = 1 + r.below(4); i > 0; i--) {
      Point3 at;
      for (int c = 0; c < 3; c++) {
        const double x = r.in(-size, size) / (c == 2 ? 3 : 1);
        at[c] = middle[c] + (on_grid ? std::floor(x * 4) / 4 : x);
      }
      rows.rows.push_back({i, random_frame(r, at, quarters || r.chance(0.3)), r.chance(0.3)});
    }
    out.tables.push_back(rows);
    out.kinds.push_back(&kind);
  }
  return out;
}

/* ---- The groups, by comparing everything with everything ---- */

Point3 minus(const Point3 &a, const Point3 &b)
{
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
double dot(const Point3 &a, const Point3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
Point3 cross(const Point3 &a, const Point3 &b)
{
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

/** The space of the part in which the point is: seen from there, the faces of the space fill all directions. */
PersistentId space_around(const shape::PlacedPart &part, const shape::GridPoint &p)
{
  const shape::PartFaces &own = *part.own;
  std::map<PersistentId, double> angle;
  for (size_t f = 0; f < own.parts.faces.size(); f++) {
    double sum = 0;
    size_t corner = own.first_corner[f];
    for (size_t loop = own.first_loop[f]; loop < own.first_loop[f + 1]; loop++) {
      std::vector<Point3> at;
      for (const size_t end = corner + own.parts.loop_sizes[loop]; corner < end; corner++) {
        const int64_t *x = part.at[own.parts.corners[corner]].x;
        at.push_back({double(x[0] - p.x[0]), double(x[1] - p.x[1]), double(x[2] - p.x[2])});
      }
      for (size_t i = 1; i + 1 < at.size(); i++) {
        const Point3 &a = at[0], &b = at[i], &c = at[i + 1];
        const double la = std::sqrt(dot(a, a)), lb = std::sqrt(dot(b, b)), lc = std::sqrt(dot(c, c));
        sum += 2 * std::atan2(dot(a, cross(b, c)), la * lb * lc + dot(a, b) * lc + dot(b, c) * la + dot(c, a) * lb);
      }
    }
    angle[own.parts.faces[f].side[0]] += sum;
    angle[own.parts.faces[f].side[1]] -= sum;
  }
  for (const auto &[space, sum] : angle) {
    if (!(space == PersistentId()) && std::fabs(sum) > 2 * kPi) {
      return space;
    }
  }
  return PersistentId();
}

bool meet(const shape::PlacedPart &a, const shape::PlacedPart &b)
{
  for (const shape::GridBox &x : a.boxes) {
    for (const shape::GridBox &y : b.boxes) {
      bool touch = true;
      for (int c = 0; c < 3; c++) {
        touch = touch && x.lo[c] <= y.hi[c] && y.lo[c] <= x.hi[c];
      }
      if (touch) {
        return true;
      }
    }
  }
  const auto inside = [](const shape::PlacedPart &x, const shape::PlacedPart &y) {
    return std::any_of(x.own->point_of.begin(), x.own->point_of.end(),
                       [&](uint32_t point) { return !(space_around(y, x.at[point]) == PersistentId()); });
  };
  return inside(a, b) || inside(b, a);
}

struct Groups {
  std::vector<shape::PlacedPart> parts;
  std::vector<int> first; /**< By part: the first one of its group. */
  int count = 0;
};
/** Checks find_groups() too. */
Groups groups_of(const Scene &scene)
{
  Groups out;
  for (size_t t = 0; t < scene.tables.size(); t++) {
    for (const Placed &p : scene.tables[t].rows) {
      out.parts.emplace_back();
      UT_CHECK(shape::place_part(scene.kinds[t]->faces, placement_matrix(p.frame, p.mirrored, 1), p.mirrored,
                                 out.parts.back()));
      out.first.push_back(int(out.first.size()));
    }
  }
  const int count = int(out.parts.size());
  for (int i = 0; i < count; i++) {
    for (int j = 0; j < i; j++) {
      if (meet(out.parts[i], out.parts[j])) {
        const int a = std::min(out.first[i], out.first[j]), b = std::max(out.first[i], out.first[j]);
        std::replace(out.first.begin(), out.first.end(), b, a);
      }
    }
  }
  const auto found = shape::find_groups(std::span<const shape::PlacedPart>(out.parts));
  for (int i = 0; i < count; i++) {
    UT_CHECK(found[i] == out.first[i]);
    out.count += out.first[i] == i ? 1 : 0;
  }
  return out;
}

/* ---- What came out ---- */

struct Tally {
  int made = 0, parts = 0, groups = 0, joined = 0, gaps = 0, saved = 0;
  std::map<std::string, int> refused;
};

/** An error without its ids and names: `row N of T: TEXT`. */
std::string reason_of(const std::string &error)
{
  const size_t blamed = error.find("row ");
  const size_t start = error.find(": ", blamed), end = error.find("; input parts");
  if (blamed == std::string::npos || start == std::string::npos) {
    return error;
  }
  return error.substr(start + 2, end - start - 2);
}

/** The volumes of the spaces, in cubic millimetres, from the largest to the smallest. */
std::vector<int64_t> volumes_of(const BodyFacts &facts, Occupancy inside)
{
  std::vector<int64_t> out;
  for (const auto &[id, space] : facts.spaces) {
    if (space.inside == inside) {
      out.push_back(std::llround(space.volume * 1e9));
    }
  }
  std::sort(out.rbegin(), out.rend());
  return out;
}
bool alike(const std::vector<int64_t> &a, const std::vector<int64_t> &b, int64_t most)
{
  bool same = a.size() == b.size();
  for (size_t i = 0; same && i < a.size(); i++) {
    same = std::llabs(a[i] - b[i]) <= most;
  }
  if (!same) {
    for (const std::vector<int64_t> *list : {&a, &b}) {
      for (const int64_t v : *list) {
        fprintf(stderr, " %lld", (long long)v);
      }
      fprintf(stderr, "\n");
    }
  }
  return same;
}

/* Runs a scene. Returns whether it has a body. */
bool run_scene(JoinBench &b, const Scene &scene, Tally &tally)
{
  b.give(scene.tables);
  if (!b.attempt()) {
    const std::string error = b.r.error.describe().c_str();
    tally.refused[reason_of(error)]++;
    /* a part that is no valid body is the scene's fault, and a union that fails is the op's */
    const bool parts_fault = error.find("it isn't a valid body where it stands") != std::string::npos;
    if (!parts_fault) {
      fprintf(stderr, "refused: %s\n", error.c_str());
      for (size_t t = 0; t < scene.kinds.size(); t++) {
        fprintf(stderr, "  %s: %s\n", scene.tables[t].name.c_str(), scene.kinds[t]->name.c_str());
      }
      UT_CHECK(false);
    }
    return false;
  }
  tally.made++;
  return true;
}

/** Whether a solid space is at the point. */
bool is_solid(const shape::PlacedPart &part, const shape::GridPoint &p)
{
  const PersistentId space = space_around(part, p);
  for (const auto &[id, inside] : part.own->parts.inside) {
    if (id == space) {
      return inside == Occupancy::Solid;
    }
  }
  return false;
}

/** Compares what is at random points with what the parts have there. */
void check_points(ShapeRandom &r, const Groups &groups, const BodyFacts &facts)
{
  const shape::PartFaces own(facts.parts);
  shape::PlacedPart all;
  shape::keep_part(own, all);
  for (int i = 0; i < 8; i++) {
    /* in the box of one of the parts, and not near the faces that aren't flat */
    const shape::GridBox &box = groups.parts[size_t(r.below(int(groups.parts.size())))].box;
    shape::GridPoint p;
    for (int c = 0; c < 3; c++) {
      p.x[c] = int64_t(std::floor(r.in(double(box.lo[c]), double(box.hi[c]))));
    }
    const auto near_faces = [&](const shape::PlacedPart &part) {
      for (const shape::GridBox &b : part.boxes) {
        bool near = true;
        for (int c = 0; c < 3; c++) {
          near = near && p.x[c] >= b.lo[c] - 3 && p.x[c] <= b.hi[c] + 3;
        }
        if (near) {
          return true;
        }
      }
      return false;
    };
    if (near_faces(all) || std::any_of(groups.parts.begin(), groups.parts.end(), near_faces)) {
      continue;
    }
    const bool wanted = std::any_of(groups.parts.begin(), groups.parts.end(),
                                    [&](const shape::PlacedPart &part) { return is_solid(part, p); });
    UT_CHECK(is_solid(all, p) == wanted);
  }
}

template <class Test> void with_seed(uint64_t seed, const char *what, const Test &test)
{
  const int failed = failures();
  test(seed);
  if (failures() != failed) {
    fprintf(stderr, "in the scene of %s with the seed %llu\n", what, (unsigned long long)seed);
  }
}

void print(const char *what, const Tally &t)
{
  printf("%s: %d bodies of %d parts in %d groups; %d with joined parts, %d with empty spaces, %d saved\n", what, t.made,
         t.parts, t.groups, t.joined, t.gaps, t.saved);
  for (const auto &[text, count] : t.refused) {
    printf("  %d refused: %s\n", count, text.c_str());
  }
}

void count_parts(const Groups &groups, const BodyFacts &facts, Tally &tally)
{
  tally.parts += int(groups.parts.size());
  tally.groups += groups.count;
  tally.joined += groups.count < int(groups.parts.size()) ? 1 : 0;
  tally.gaps += volumes_of(facts, Occupancy::Empty).empty() ? 0 : 1;
}

void test_all_kinds(uint64_t first, int count)
{
  JoinBench b;
  Tally tally;
  const SavedForm form(shape::kBodyType, join_table());
  const auto test = [&](uint64_t seed) {
    ShapeRandom r(seed);
    const Scene scene = random_scene(r);
    const Groups groups = groups_of(scene);
    if (!run_scene(b, scene, tally)) {
      return;
    }
    UT_CHECK(passes_full_check(b.body(0)));
    const BodyFacts facts(b.body(0)); /* no id is there twice */
    UT_CHECK(facts.equal_draw_keys() == 0);
    count_parts(groups, facts, tally);
    check_points(r, groups, facts);
    if (groups.count == int(groups.parts.size())) {
      std::vector<int64_t> wanted[2];
      for (const shape::PlacedPart &part : groups.parts) {
        const BodyFacts alone(shape::placed_parts(part));
        for (int i = 0; i < 2; i++) {
          const std::vector<int64_t> own = volumes_of(alone, i == 0 ? Occupancy::Solid : Occupancy::Empty);
          wanted[i].insert(wanted[i].end(), own.begin(), own.end());
        }
      }
      for (int i = 0; i < 2; i++) {
        std::sort(wanted[i].rbegin(), wanted[i].rend());
        UT_CHECK(alike(volumes_of(facts, i == 0 ? Occupancy::Solid : Occupancy::Empty), wanted[i], 2));
      }
    }
    if (seed % 16 == 0) {
      form.check_rename(b.body(0));
      form.check(b.body(0), form.bytes(b.body(0)).size() / 5);
      tally.saved++;
    }
  };
  for (int i = 0; i < count; i++) {
    with_seed(first + uint64_t(i), "all kinds", test);
  }
  print("all kinds", tally);
}

/* ---- Boxes, with cells ---- */

/** The volumes of the pieces and of the gaps that boxes make, if of two that overlap the first one is whole. The
 * planes of all sides cut the space into cells. */
struct Cells3 {
  std::vector<int64_t> solid, gaps;

  explicit Cells3(const std::vector<shape::PlacedPart> &parts)
  {
    std::array<std::vector<int64_t>, 3> at;
    for (int c = 0; c < 3; c++) {
      for (const shape::PlacedPart &part : parts) {
        at[c].insert(at[c].end(), {part.box.lo[c], part.box.hi[c]});
      }
      std::sort(at[c].begin(), at[c].end());
      at[c].erase(std::unique(at[c].begin(), at[c].end()), at[c].end());
      at[c].insert(at[c].begin(), at[c].front() - 1); /* one more cell on each side, for the outside */
      at[c].push_back(at[c].back() + 1);
    }
    const std::array<int, 3> size = {int(at[0].size()) - 1, int(at[1].size()) - 1, int(at[2].size()) - 1};
    const auto place = [&](const std::array<int, 3> &i) { return size_t((i[0] * size[1] + i[1]) * size[2] + i[2]); };
    std::vector<int> owner(size_t(size[0]) * size_t(size[1]) * size_t(size[2]), -1);
    std::array<int, 3> i;
    const auto for_all = [&](const auto &fn) {
      for (i[0] = 0; i[0] < size[0]; i[0]++) {
        for (i[1] = 0; i[1] < size[1]; i[1]++) {
          for (i[2] = 0; i[2] < size[2]; i[2]++) {
            fn();
          }
        }
      }
    };
    for_all([&] {
      for (int p = 0; p < int(parts.size()) && owner[place(i)] < 0; p++) {
        bool in = true;
        for (int c = 0; c < 3; c++) {
          in = in && parts[p].box.lo[c] <= at[c][i[c]] && at[c][i[c] + 1] <= parts[p].box.hi[c];
        }
        owner[place(i)] = in ? p : -1;
      }
    });
    std::vector<uint8_t> seen(owner.size(), 0);
    for_all([&] {
      if (seen[place(i)]) {
        return;
      }
      const int own = owner[place(i)];
      double volume = 0;
      bool outside = false;
      std::vector<std::array<int, 3>> open = {i};
      seen[place(i)] = 1;
      while (!open.empty()) {
        const std::array<int, 3> cell = open.back();
        open.pop_back();
        double v = 1e9;
        for (int c = 0; c < 3; c++) {
          v *= double(at[c][cell[c] + 1] - at[c][cell[c]]) * shape::kStep;
          for (const int step : {-1, 1}) {
            std::array<int, 3> next = cell;
            next[c] += step;
            if (next[c] < 0 || next[c] >= size[c]) {
              outside = true;
            }
            else if (!seen[place(next)] && owner[place(next)] == own) {
              seen[place(next)] = 1;
              open.push_back(next);
            }
          }
        }
        volume += v;
      }
      if (own >= 0 || !outside) {
        (own >= 0 ? solid : gaps).push_back(std::llround(volume));
      }
    });
    std::sort(solid.rbegin(), solid.rend());
    std::sort(gaps.rbegin(), gaps.rend());
  }
};

/** Six boards around a cube of @p size, which other boxes can stand in or go through. */
void add_boards(ShapeRandom &r, double size, Scene &scene, std::vector<Kind> &kinds)
{
  const Mesh m = box({0, 0, 0}, {size, size, 0.125});
  const auto make = [m] { return parts_from(m); };
  kinds.push_back({"", make, shape::PartFaces(without_graph(make))});
  PartRows boards("boards", m, {}, "m");
  const double far = size, near = -0.125;
  boards.rows = {{0, frame_at(0, 0, near)},
                 {1, frame_at(0, 0, far)},
                 {2, turned_by(frame_at(near, 0, 0), {1, 1, 1, 1})},
                 {3, turned_by(frame_at(far, 0, 0), {1, 1, 1, 1})},
                 {4, turned_by(frame_at(0, far + 0.125, 0), {1, 1, 0, 0})},
                 {5, turned_by(frame_at(0, 0, 0), {1, 1, 0, 0})}};
  std::rotate(boards.rows.begin(), boards.rows.begin() + r.below(6), boards.rows.end());
  scene.tables.insert(scene.tables.begin() + r.below(int(scene.tables.size()) + 1), boards);
  scene.kinds.clear();
  for (const PartRows &table : scene.tables) {
    scene.kinds.push_back(table.name == "boards" ? &kinds.back() : &kinds[size_t(std::stoi(table.name.substr(1)))]);
  }
}

void test_boxes(uint64_t first, int count)
{
  JoinBench b;
  Tally tally;
  const auto test = [&](uint64_t seed) {
    ShapeRandom r(seed);
    Scene scene;
    std::vector<Kind> kinds;
    const double step = r.chance(0.6) ? 0.5 : 0.001; /* sides often lie in one plane */
    const auto length = [&](double low, double high) { return std::floor(r.in(low, high) / step) * step; };
    const int tables = 1 + r.below(4);
    kinds.reserve(size_t(tables) + 1);
    for (int t = 0; t < tables; t++) {
      const Mesh m = box({0, 0, 0}, {length(0.5, 4), length(0.5, 4), r.chance(0.5) ? 0.5 : length(0.5, 4)});
      const auto make = [m] { return parts_from(m); };
      kinds.push_back({"", make, shape::PartFaces(without_graph(make))});
      PartRows rows("t" + std::to_string(t), m, {}, "m");
      for (int i = 1 + r.below(5); i > 0; i--) {
        const Frame f = random_frame(r, {length(-3, 3), length(-3, 3), length(-3, 3)}, true);
        rows.rows.push_back({i, f, r.chance(0.3)});
      }
      scene.tables.push_back(rows);
      scene.kinds.push_back(&kinds.back());
    }
    if (r.chance(0.2)) {
      add_boards(r, length(1, 5), scene, kinds);
    }
    const Groups groups = groups_of(scene);
    if (!run_scene(b, scene, tally)) {
      return;
    }
    UT_CHECK(passes_full_check(b.body(0)));
    const BodyFacts facts(b.body(0));
    UT_CHECK(facts.equal_draw_keys() == 0);
    count_parts(groups, facts, tally);
    const Cells3 cells(groups.parts);
    UT_CHECK(alike(volumes_of(facts, Occupancy::Solid), cells.solid, 2));
    UT_CHECK(alike(volumes_of(facts, Occupancy::Empty), cells.gaps, 2));
  };
  for (int i = 0; i < count; i++) {
    with_seed(first + uint64_t(i), "boxes", test);
  }
  print("boxes", tally);
}

} // namespace

int main(int argc, char **argv)
{
  const int count = argc > 1 ? atoi(argv[1]) : 80;
  const uint64_t seed = argc > 2 ? strtoull(argv[2], nullptr, 10) : 1;
  test_all_kinds(seed, count);
  test_boxes(seed, count);
  return ut_test_end();
}
