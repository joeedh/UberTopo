/* shape/deform/: a shape is cut into bands and moved by a formula, here a twist or a bend
 * (docs/plans/2026-12-29-graph-bending/ops.md).
 *
 *   test_shape_move_bands                  all tests, with 150 random shapes
 *   test_shape_move_bands --cases N [SEED] N random shapes from another start
 *   test_shape_move_bands --hashes         prints the hashes that every compiler has to give, after a change
 *   test_shape_move_bands --times          how long a tower takes */

#include "support/shape_bands.h"

#include "ubertopo/proc/text/text.h"

#include <chrono>
#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::Bands;
using shape::kStep;
using shape::StepPoint;

namespace {

Make building(const Outline &outline, const Storeys &storeys)
{
  return [=](DefMaker &d) { return add_building(d, {outline, storeys}); };
}
Make facade(const Outline &outline, const Storeys &storeys, Ground ground = Ground::Windows)
{
  return [=](DefMaker &d) { return add_facade(d, {outline, storeys}, ground); };
}
/* A box with its middle at x = @p off and y = 0. */
Outline box(double width, double depth, double off = 0)
{
  return {{"a", off - width / 2, -depth / 2},
          {"b", off + width / 2, -depth / 2},
          {"c", off + width / 2, depth / 2},
          {"d", off - width / 2, depth / 2}};
}
const Outline kTower = box(20, 16);
const std::array<double, 3> kSlanted = {1, 2, 3};
/* The most that a face with more than three corners may be bent by, in steps: 2 from the rule for whole pieces, and the
 * rounding of its corners, which matters more for small ones. */
constexpr double kMostBent = 6;

/* The sum of the areas of all faces, each as a vector. */
double total_area(const Shape &s)
{
  double out = 0;
  for (int face = 0; face < s.faces().size(); face++) {
    const std::array<double, 3> n = face_area(s, face);
    out += std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  }
  return out;
}
/* The number of a face's band in the text `-1 0 0 1`, in order. */
std::string bands_text(const Shape &s)
{
  std::vector<int64_t> all;
  for (int face = 0; face < s.faces().size(); face++) {
    all.push_back(band_of(s, face));
  }
  std::sort(all.begin(), all.end());
  std::string out;
  for (const int64_t band : all) {
    out += (out.empty() ? "" : " ") + std::to_string(band);
  }
  return out;
}

/* Whether every face lies in the band that its column names, before a move. A corner may be 9 steps beyond: 8 on a cut,
 * and one for rounding. */
bool in_their_bands(const Shape &s, const Bands &bands)
{
  const FrameMatrix m = matrix_of(bands.axis);
  const double width = bands.length / bands.count, near = 9 * kStep;
  for (int face = 0; face < s.faces().size(); face++) {
    const int64_t band = band_of(s, face);
    const double low = band < 0 ? -1e9 : band * width, high = band == bands.count ? 1e9 : (band + 1) * width;
    for (int loop = s.loops()->first_loop(face); loop < s.loops()->first_loop(face + 1); loop++) {
      for (int i = 0; i < s.loops()->size(loop); i++) {
        const StepPoint &p = (*s.places())[s.loops()->points(loop)[i]];
        const double z = (p.x * kStep - m.m[0][3]) * m.m[0][2] + (p.y * kStep - m.m[1][3]) * m.m[1][2] +
                         (p.z * kStep - m.m[2][3]) * m.m[2][2];
        if (band < -1 || band > bands.count || z < low - near || z > high + near) {
          fprintf(stderr, "  a corner of row %d in band %d is at %g\n", face, int(band), z);
          return false;
        }
      }
    }
  }
  return true;
}

/* ---- What always holds ---- */

/* A building with windows and a door, all ways round. */
void test_neighbours()
{
  const Make house = facade(kEll, equal_storeys(3, 3.2), Ground::Door);
  struct Case {
    Bands bands;
    shape::BandFormula formula;
  };
  const std::vector<Case> cases = {
      {upwards(9.6, 4, 30), twist},
      {upwards(9.6, 7, -65), twist},
      {upwards(5, 4, 40), twist},
      {along({1, 2, 0.5}, kSlanted, {1, 0, 0}, 6, 5, 40), twist},
      {along({-3, 2, 1}, {1, 0, 0}, {0, 0, 1}, 20, 5, 35), bend},
      {along({0, 0, 1.7}, {0, 0, 1}, {0, 1, 0}, 6, 3, 15), bend},
      {along({1, 2, 0.5}, kSlanted, {1, 0, 0}, 6, 5, 11), bend},
  };
  for (const Case &c : cases) {
    Bands flat = c.bands;
    flat.degrees = 0;
    BandBench b(house, {{flat, c.formula}});
    b.run_ok();
    const Shape &before = b.shape(0);
    const double volume = volume_of(before), area = total_area(before);
    UT_CHECK(is_closed(before) && is_closed(b.made()) && in_their_bands(b.made(), flat));
    UT_CHECK(near(volume_of(b.made()), volume, 1e-3) && near(total_area(b.made()), area, 0.02));
    /* no point moves at an angle of 0 */
    const std::map<PersistentId, StepPoint> old = places_by_id(before), same = places_by_id(b.made());
    for (const auto &[id, place] : old) {
      UT_CHECK(same.count(id) && same.at(id) == place);
    }
    UT_CHECK(same.size() > old.size());
    const std::set<PersistentId> ids = face_ids(b.made());
    const std::string bands = bands_text(b.made());

    b.change(c.bands);
    b.run_ok();
    const Shape &made = b.made();
    UT_CHECK(is_closed(made) && face_ids(made) == ids && bands_text(made) == bands && bent_by(made) < kMostBent);
    UT_CHECK(c.formula == bend || near(volume_of(made), volume, 0.02 * volume));
    UT_CHECK(places_by_id(made).size() == same.size());
    UT_CHECK(b.body(2).k.regions.live_count() == size_t(1 + before.spaces().size()));
  }
}

/* The places of single points, by hand. */
void test_places()
{
  /* corners before the beginning, on it, between two cuts, on the end and beyond it */
  const Make sheet = by_hand([](shape::ShapeMaker &m, const Shape &) {
    add_sheet(m, "sheet",
              {at(1, 0, -1), at(3, 0, -1), at(3, 0, 5), at(1, 0, 5), at(1, 0, 4), at(1, 0, 1), at(1, 0, 0)});
  });
  BandBench b(sheet, {{upwards(4, 2, 90), twist}}, false);
  b.run_ok();
  const auto place_of = [&](StepPoint before) {
    const std::map<PersistentId, StepPoint> old = places_by_id(b.shape(0)), now = places_by_id(b.made());
    for (const auto &[id, place] : old) {
      if (place == before) {
        return now.at(id);
      }
    }
    UT_CHECK(false);
    return StepPoint();
  };
  const double half = std::sqrt(0.5);
  UT_CHECK(place_of(at(3, 0, -1)) == at(3, 0, -1) && place_of(at(1, 0, 0)) == at(1, 0, 0));
  UT_CHECK(place_of(at(1, 0, 4)) == at(0, 1, 4) && place_of(at(3, 0, 5)) == at(0, 3, 5));
  /* half way between (1, 0) and 45 degrees further */
  UT_CHECK(place_of(at(1, 0, 1)) == at((1 + half) / 2, half / 2, 1));

  /* a bend to the left: the point beyond the end moves along the turned direction */
  b.change(upwards(4, 2, 90), bend);
  b.run_ok();
  const double r = 4 / 1.5707963267948966;
  UT_CHECK(place_of(at(3, 0, -1)) == at(3, 0, -1) && place_of(at(1, 0, 4)) == at(r, 0, r - 1));
  UT_CHECK(place_of(at(1, 0, 5)) == at(r + 1, 0, r - 1));
  UT_CHECK(place_of(at(1, 0, 1)) == at((1 + r - (r - 1) * half) / 2, 0, (r - 1) * half / 2));
}

/* The rows of a tower: cuts on its floors make no new points in the walls, and the floors stay level. */
void test_tower()
{
  BandBench b(facade(kTower, equal_storeys(6, 3)), {{upwards(18, 6, 60), twist}});
  b.run_ok();
  const Shape &before = b.shape(0), &made = b.made();
  UT_CHECK(made.places()->size() == before.places()->size());
  UT_CHECK(near(volume_of(made), volume_of(before), 0.01 * volume_of(before)));
  int level = 0;
  for (int face = 0; face < made.faces().size(); face++) {
    if (made.face_class(face) != "floor" && made.face_class(face) != "roof") {
      continue;
    }
    level++;
    const int loop = made.loops()->first_loop(face);
    for (int i = 0; i < made.loops()->size(loop); i++) {
      const int32_t z = (*made.places())[made.loops()->points(loop)[i]].z;
      UT_CHECK(z == (*made.places())[made.loops()->points(loop)[0]].z);
    }
    UT_CHECK(band_of(made, face) == (made.face_class(face) == "roof" ? 5 : made.number(face)));
    UT_CHECK((*before.faces().ids())[find_face(before, face_name(made, face).c_str())] == (*made.faces().ids())[face]);
  }
  UT_CHECK(level == 7);
}

/* In a bend, walls that are upright or square to the arc stay whole. */
void test_terrace()
{
  const Make terrace = facade(box(80, 12, 40), equal_storeys(3, 3.2), Ground::Door);
  const Bands bands = along({0, 0, 0}, {1, 0, 0}, {0, 1, 0}, 80, 9, 90);
  BandBench b(terrace, {{bands, bend}});
  b.run_ok();
  UT_CHECK(count_triangles(b.made()) == 0 && is_closed(b.made()) && bent_by(b.made()) < kMostBent);
  UT_CHECK(near(volume_of(b.made()), volume_of(b.shape(0)), 0.01 * volume_of(b.shape(0))));
  /* the same twisted: every wall becomes triangles */
  b.change(bands, twist);
  b.run_ok();
  UT_CHECK(count_triangles(b.made()) > 1000);
}

/* ---- Columns, ids and draw keys ---- */

void test_columns()
{
  const Make noted = [](DefMaker &d) {
    const std::string shape = add_facade(d, {kEll, equal_storeys(2, 3)}, Ground::Windows);
    std::string rows = d.add("shape.faces", {{"shape", shape}});
    rows = set_column(d, rows, "note", get_column(d, rows, "height"));
    rows = set_column(d, rows, "band", get_column(d, rows, "class"));
    return d.add("shape.set_faces", {{"shape", shape}, {"faces", rows}});
  };
  /* a column of the spaces that a graph has added */
  const auto prepare = [](const Shape &s) {
    CellsBuilder cells(CellType::Int, s.spaces().size());
    for (int i = 0; i < s.spaces().size(); i++) {
      cells.add_int(100 + i);
    }
    string why;
    Collection spaces = s.spaces();
    spaces.set("people", cells.finish(why));
    return Shape(s.point_ids(), s.places(), s.loops(), s.faces(), std::move(spaces));
  };
  /* two in a row: the second one writes the column `band` again */
  BandBench b(noted, {{upwards(6, 4, 30), twist, prepare}, {upwards(6, 1, 20), twist}});
  b.run_ok();
  const Shape &before = b.shape(0), &made = b.made();
  UT_CHECK(before.faces().find("band")->type() == CellType::String);
  UT_CHECK(made.faces().find("band")->type() == CellType::Int);
  UT_CHECK(made.faces().columns().size() == before.faces().columns().size());
  std::map<std::string, int> old;
  std::map<Hash128, int> old_keys;
  for (int face = 0; face < before.faces().size(); face++) {
    old_keys.emplace((*before.faces().draw_keys())[face], face);
  }
  UT_CHECK(int(old_keys.size()) == before.faces().size());
  std::set<int> used;
  for (int face = 0; face < made.faces().size(); face++) {
    const auto found = old_keys.find((*made.faces().draw_keys())[face]);
    UT_CHECK(found != old_keys.end());
    if (found == old_keys.end()) {
      return;
    }
    const int from = found->second;
    used.insert(from);
    for (const Collection::Column &column : before.faces().columns()) {
      if (view(column.name) == "band") {
        continue;
      }
      const Cells &a = *column.cells, &c = *made.faces().find(view(column.name));
      UT_CHECK(a.type() == c.type());
      switch (a.type()) {
      case CellType::Bool:
        UT_CHECK(a.boolean(from) == c.boolean(face));
        break;
      case CellType::Int:
        UT_CHECK(a.whole(from) == c.whole(face));
        break;
      case CellType::Float:
        UT_CHECK(a.number(from) == c.number(face));
        break;
      case CellType::String:
        UT_CHECK(a.text(from) == c.text(face));
        break;
      default:
        UT_CHECK(a.type() == CellType::Ref && (*a.refs())[from] == (*c.refs())[face]);
      }
    }
  }
  UT_CHECK(int(used.size()) == before.faces().size());
  UT_CHECK(made.spaces().ids()->hash() == before.spaces().ids()->hash());
  UT_CHECK(made.spaces().find("people") && made.spaces().find("people")->whole(1) == 101);
}

/* What a cut leaves alone keeps its id, and what it changes has the same ones at every angle. */
void test_ids()
{
  const double height = 1.2;
  struct Case {
    Make make;
    double height;
    int bands;
  };
  const std::vector<Case> cases = {{building(box(0.012, 0.012), {{0, height}}), height, 8},
                                   {building(box(0.3, 0.02), {{0, height}}), height, 8},
                                   {facade(kEll, equal_storeys(3, 3)), 9, 8}};
  for (const Case &c : cases) {
    for (const shape::BandFormula formula : {twist, bend}) {
      BandBench b(c.make, {{upwards(c.height, c.bands, 0), formula}}, false);
      b.run_ok();
      const std::set<PersistentId> ids = face_ids(b.made());
      const std::map<PersistentId, StepPoint> points = places_by_id(b.made());
      for (int i = 1; i <= 40; i++) {
        /* small ones, large ones and both ways; a bend may not reach the centre */
        const double most = formula == bend && c.height > 2 ? 40 : 350;
        const double degrees = (i % 2 ? 1 : -1) * (i <= 10 ? std::pow(10, -i) : most * i / 40);
        b.change(upwards(c.height, c.bands, degrees));
        b.run_ok();
        const std::map<PersistentId, StepPoint> now = places_by_id(b.made());
        UT_CHECK(face_ids(b.made()) == ids && now.size() == points.size());
        UT_CHECK(std::all_of(now.begin(), now.end(), [&](const auto &p) { return points.count(p.first) == 1; }));
      }
    }
  }
  /* a cut through the upper storey only: the lower one keeps its walls, unless they no longer are flat */
  BandBench b(building(kRectangle, equal_storeys(2, 3)), {{along({0, 0, 4}, {0, 0, 1}, {1, 0, 0}, 1, 1, 20), twist}});
  b.run_ok();
  UT_CHECK(is_text(kept_text(b.shape(0), b.made()), "7 faces, 12 points"));
  UT_CHECK(is_text(bands_text(b.made()), "-1 -1 -1 -1 -1 -1 -1 -1 -1 -1 0 0 0 0 0 0 0 0 1 1 1 1 1"));
  /* the same shape at another depth of groups has other ids and the same draw keys */
  DefMaker d(bands_table(), "d1");
  const std::string from = add_building(d, {kRectangle, {{0, 3}}});
  d.out("shape", d.add("test.bands", {{"shape", from}, {"round", whole(0)}, {"move", whole(0)}}));
  BuildingBench depths;
  depths.table = &bands_table();
  use_two_depths(depths, d, {"shape"});
  depths.run_ok();
  UT_CHECK(is_text(kept_text(depths.shape(0), depths.shape(1)), "0 faces, 0 points"));
  UT_CHECK(depths.shape(0).faces().draw_keys()->hash() == depths.shape(1).faces().draw_keys()->hash());
}

/* ---- Cuts ---- */

/* A corner counts as being on a cut up to 8 steps from it on both sides, and keeps its place. */
void test_near_cuts()
{
  const auto sheet = [](int steps) {
    return by_hand([=](shape::ShapeMaker &m, const Shape &) {
      StepPoint c = at(2, 0, 1), d = at(1, 0, 1);
      c.z += steps;
      d.z += steps;
      add_sheet(m, "sheet", {at(1, 0, 0), at(2, 0, 0), c, at(3, 0, 2), at(0, 0, 2), d});
    });
  };
  for (const int steps : {-9, -8, 0, 8, 9}) {
    BandBench b(sheet(steps), {{upwards(2, 2, 0), twist}}, false);
    b.run_ok();
    UT_CHECK(b.made().places()->size() == (std::abs(steps) == 9 ? 8 : 6));
    const std::map<PersistentId, StepPoint> now = places_by_id(b.made());
    for (const auto &[id, place] : places_by_id(b.shape(0))) {
      UT_CHECK(now.count(id) && now.at(id) == place);
    }
  }
  /* the corner moves by its own height: between the cuts it would lie on the straight line */
  BandBench b(sheet(8), {{upwards(2, 2, 80), twist}}, false);
  b.run_ok();
  const double3 want = twist(double3(2, 0, 1 + 8 * kStep), 2, 80 * 3.14159265358979323846 / 180);
  const std::map<PersistentId, StepPoint> places = places_by_id(b.made());
  UT_CHECK(std::any_of(places.begin(), places.end(),
                       [&](const auto &p) { return p.second == at(want[0], want[1], want[2]); }));

  /* cuts are only where they are needed: none at the ends of the shape */
  BandBench ends(building(kRectangle, {{0, 3}}), {{upwards(3, 1, 0), twist}});
  ends.run_ok();
  UT_CHECK(is_text(kept_text(ends.shape(0), ends.made()), "2 faces, 8 points") && ends.made().places()->size() == 8);
}

/* A plate with holes whose corners lie on cuts, near them and between them. */
void test_holes()
{
  const auto plate = [](shape::ShapeMaker &m, const Shape &) {
    const PersistentId space = test_id("space");
    m.add_space(space, {}, {});
    struct Hole {
      double x, z, r;
    };
    const std::vector<Hole> holes = {{1, 1, 0.5}, {2.5, 1.5, 0.5}, {4, 2, 0.5},   {1, 3, 0.7},
                                     {3, 3.5, 0.5}, {5, 3, 0.75},    {5, 1, 0.0625}, {4.5, 5, 0.25}};
    shape::FaceLoops front = one_loop(m, {at(0, 0, 0), at(6, 0, 0), at(6, 0, 6), at(0, 0, 6)});
    shape::FaceLoops back = one_loop(m, {at(0, 1, 0), at(0, 1, 6), at(6, 1, 6), at(6, 1, 0)});
    shape::FaceValues v;
    v.side[1] = space;
    const auto add = [&](const std::string &name, shape::FaceLoops loops) {
      v.name = name.c_str();
      m.add_face(test_id(std::string_view(name)), ident::derive(ident::tag::TestOnly, std::string_view(name)), v,
                 std::move(loops));
    };
    int number = 0;
    for (const Hole &h : holes) {
      const double c[4][2] = {{h.x, h.z - h.r}, {h.x - h.r, h.z}, {h.x, h.z + h.r}, {h.x + h.r, h.z}};
      front.append(loop_of(m, {at(c[0][0], 0, c[0][1]), at(c[1][0], 0, c[1][1]), at(c[2][0], 0, c[2][1]),
                               at(c[3][0], 0, c[3][1])}));
      back.append(loop_of(m, {at(c[0][0], 1, c[0][1]), at(c[3][0], 1, c[3][1]), at(c[2][0], 1, c[2][1]),
                              at(c[1][0], 1, c[1][1])}));
      for (int i = 0; i < 4; i++) {
        const double *p = c[i], *q = c[(i + 1) % 4];
        add("hole " + std::to_string(number++),
            one_loop(m, {at(q[0], 0, q[1]), at(p[0], 0, p[1]), at(p[0], 1, p[1]), at(q[0], 1, q[1])}));
      }
    }
    add("front", std::move(front));
    add("back", std::move(back));
    add("low", one_loop(m, {at(0, 0, 0), at(0, 1, 0), at(6, 1, 0), at(6, 0, 0)}));
    add("high", one_loop(m, {at(0, 0, 6), at(6, 0, 6), at(6, 1, 6), at(0, 1, 6)}));
    add("left", one_loop(m, {at(0, 0, 0), at(0, 0, 6), at(0, 1, 6), at(0, 1, 0)}));
    add("right", one_loop(m, {at(6, 0, 0), at(6, 1, 0), at(6, 1, 6), at(6, 0, 6)}));
  };
  for (const int count : {1, 6, 12, 13, 24}) {
    for (const shape::BandFormula formula : {twist, bend}) {
      BandBench b(by_hand(plate), {{along({0, 0, 0}, {0, 0, 1}, {0, 1, 0}, 6, count, 0), formula}});
      b.run_ok();
      const double volume = volume_of(b.shape(0)), area = total_area(b.shape(0));
      UT_CHECK(is_closed(b.shape(0)) && is_closed(b.made()) && in_their_bands(b.made(), band_moves()[0].bands));
      UT_CHECK(near(volume_of(b.made()), volume, 1e-3) && near(total_area(b.made()), area, 0.01));
      b.change(along({0, 0, 0}, {0, 0, 1}, {0, 1, 0}, 6, count, 40));
      b.run_ok();
      UT_CHECK(is_closed(b.made()));
      /* the middle of the plate is 0.5 m towards the centre of the bend */
      const double want = formula == twist ? volume : volume * (1 - 0.5 * 0.6981317 / 6);
      UT_CHECK(near(volume_of(b.made()), want, (count == 1 ? 0.12 : 0.02) * volume));
    }
  }
}

/* ---- Two shapes with one wall ---- */

/* The same edge cut from its other end can give another place, one step away. Such edges are looked for here: the cut
 * at 1 m hits them where a coordinate is half way between two steps. */
void test_direction_of_edges()
{
  const auto cut_x = [](StepPoint a, StepPoint b) {
    const double part = (1 - a.z * kStep) / (b.z * kStep - a.z * kStep);
    return shape::to_steps(a.x * kStep + part * (b.x * kStep - a.x * kStep));
  };
  std::vector<std::pair<StepPoint, StepPoint>> edges;
  ShapeRandom r(7);
  for (int i = 0; i < 200000 && edges.size() < 40; i++) {
    const int half = 1 + r.below(4000), below = 1 + 2 * r.below(half);
    StepPoint a{r.below(100000), int32_t(edges.size()) * 1000, 8192 - below}, b = a;
    b.z += 2 * half;
    b.x += half * (2 * r.below(20) + 1) * (r.chance(0.5) ? 1 : -1);
    if (below > 8 && 2 * half - below > 8 && cut_x(a, b) != cut_x(b, a)) {
      edges.emplace_back(a, b);
    }
  }
  UT_CHECK(edges.size() == 40);
  /* the same sheets with their points in both orders */
  std::vector<std::set<std::array<int32_t, 3>>> found;
  for (const bool turned : {false, true}) {
    BandBench b(by_hand([&](shape::ShapeMaker &m, const Shape &) {
                  for (size_t i = 0; i < edges.size(); i++) {
                    const auto &[a, c] = edges[i];
                    /* the third corner beside the upper end, so its cut points don't matter */
                    StepPoint d = c;
                    d.y += 500;
                    loop_of(m, {turned ? c : a, turned ? a : c});
                    const std::string name = "sheet " + std::to_string(i);
                    turned ? add_sheet(m, name.c_str(), {c, a, d}) : add_sheet(m, name.c_str(), {a, c, d});
                  }
                }),
                {{upwards(2, 2, 0), twist}}, false);
    b.run_ok();
    std::set<std::array<int32_t, 3>> places;
    for (const auto &[id, p] : places_by_id(b.made())) {
      places.insert({p.x, p.y, p.z});
    }
    UT_CHECK(places.size() == 5 * edges.size());
    found.push_back(std::move(places));
  }
  UT_CHECK(found[0] == found[1]);
}

/* Two buildings side by side with windows in other places, turned about a slanted axis. */
void test_shared_wall()
{
  const Bands bands = along({4, 1, -1}, kSlanted, {1, 0, 0}, 8, 7, 55);
  Outline right = turned(box(9, 6, 9.5), 0.3), left = turned(box(10, 6), 0.3);
  std::rotate(right.begin(), right.begin() + 2, right.end());
  std::vector<std::map<std::array<int32_t, 3>, StepPoint>> moved;
  for (const Outline &outline : {left, right}) {
    Bands flat = bands;
    flat.degrees = 0;
    BandBench b(building(outline, equal_storeys(2, 3)), {{flat, twist}});
    b.run_ok();
    const std::map<PersistentId, StepPoint> before = places_by_id(b.made());
    b.change(bands);
    b.run_ok();
    std::map<std::array<int32_t, 3>, StepPoint> &out = moved.emplace_back();
    for (const auto &[id, p] : places_by_id(b.made())) {
      const StepPoint &from = before.at(id);
      out.emplace(std::array<int32_t, 3>{from.x, from.y, from.z}, p);
    }
  }
  int shared = 0, on_wall = 0;
  for (const auto &[from, to] : moved[0]) {
    /* x = 5 before the outline was turned */
    on_wall += std::fabs(from[0] * std::cos(0.3) + from[1] * std::sin(0.3) - 5 / kStep) < 2;
    const auto other = moved[1].find(from);
    shared += other != moved[1].end();
    UT_CHECK(other == moved[1].end() || other->second == to);
  }
  UT_CHECK(shared == on_wall && shared > 12);
}

/* ---- Thin plates ---- */

/* A plate with small bumps between the cuts, on one side only. Corners that followed the true arc would come out of
 * the other side: the volume was then wrong by up to 8.5 times (pressure-test.md, finding 1). */
void test_bumpy_plate()
{
  for (const double thick : {0.01, 0.03, 0.1}) {
    for (const double radius : {2.0, 10.0, 40.0}) {
      const double length = radius * 1.0471975511965976;
      Outline outline = {{"a", 0, 0}, {"b", length, 0}, {"c", length, thick}};
      for (int i = 5; i >= 0; i--) {
        const double low = length * (i + 0.4) / 6, high = length * (i + 0.6) / 6;
        const std::string n = std::to_string(i);
        outline.push_back({"p" + n, high, thick});
        outline.push_back({"q" + n, high, 1.5 * thick + 0.005});
        outline.push_back({"r" + n, low, 1.5 * thick + 0.005});
        outline.push_back({"s" + n, low, thick});
      }
      outline.push_back({"d", 0, thick});
      for (const double side : {1.0, -1.0}) {
        BandBench b(building(outline, {{0, 1}}),
                    {{along({0, 0, 0}, {1, 0, 0}, {0, side, 0}, length, 6, 60), bend}});
        b.run_ok();
        UT_CHECK(near(volume_of(b.made()) / volume_of(b.shape(0)), 1, 0.04));
      }
    }
  }
}

/* A wide plate with bumps on one side, twisted with as many bands as the plan's rule asks for: the middle of a diagonal
 * is off by at most 0.15 of the thickness. Only one side has the corners of the bumps, so it gets other diagonals and
 * the plate another thickness. Twice the bands halve that. */
void test_wide_plate()
{
  const double thick = 0.05, wide = 1, length = 2;
  Outline outline = {{"a", 0, 0}, {"b", wide, 0}, {"c", wide, thick}};
  for (int i = 2; i >= 0; i--) {
    const std::string n = std::to_string(i);
    outline.push_back({"p" + n, 0.25 * i + 0.3, thick});
    outline.push_back({"q" + n, 0.25 * i + 0.3, thick + 0.02});
    outline.push_back({"r" + n, 0.25 * i + 0.2, thick + 0.02});
    outline.push_back({"s" + n, 0.25 * i + 0.2, thick});
  }
  outline.push_back({"d", 0, thick});
  /* without bumps both sides get the same diagonals, even with few bands */
  BandBench plain(building({{"a", 0, 0}, {"b", wide, 0}, {"c", wide, thick}, {"d", 0, thick}}, {{0, length}}),
                  {{upwards(length, 4, 60), twist}});
  plain.run_ok();
  UT_CHECK(near(volume_of(plain.made()) / volume_of(plain.shape(0)), 1, 0.02));

  /* 1 m times 60 degrees in 35 bands, by 4: 0.0075 m */
  double errors[2][2];
  for (const int twice : {0, 1}) {
    for (const int back : {0, 1}) {
      BandBench b(building(outline, {{0, length}}), {{upwards(length, 35 << twice, back ? -60 : 60), twist}});
      b.run_ok();
      errors[twice][back] = volume_of(b.made()) / volume_of(b.shape(0)) - 1;
    }
  }
  UT_CHECK(near(errors[0][0], 0, 0.05) && near(errors[0][1], -errors[0][0], 0.005));
  UT_CHECK(near(errors[1][0], errors[0][0] / 2, 0.005) && near(errors[1][1], errors[0][1] / 2, 0.005));
}

/* ---- Refusals ---- */

void test_refusals()
{
  const Make tower = building(kRectangle, {{0, 3}});
  const auto refuses = [](const Make &make, const Bands &bands, const char *part, shape::BandFormula formula = twist) {
    return BandBench(make, {{bands, formula}}, false).fails(ErrorCode::OpFailed, part);
  };
  const double infinite = std::numeric_limits<double>::infinity();
  UT_CHECK(refuses(tower, upwards(3, 1, 90),
                   "test.bands: 1 band for 90 degrees is too few: 45 degrees in a band is the most, so use at least 2"));
  UT_CHECK(refuses(tower, upwards(3, 5, -226), "5 bands for -226 degrees are too few: 45 degrees in a band is the "
                                               "most, so use at least 6"));
  UT_CHECK(refuses(tower, upwards(3, 5, 1e9), "are too few: 45 degrees in a band is the most"));
  UT_CHECK(refuses(tower, upwards(3, 0, 0), "test.bands: 0 bands, but there can be 1 to 1000"));
  UT_CHECK(refuses(tower, upwards(3, 1001, 0), "test.bands: 1001 bands, but there can be 1 to 1000"));
  UT_CHECK(refuses(tower, upwards(0, 1, 0), "test.bands: the length is 0 m, but it must be above 0"));
  UT_CHECK(refuses(tower, upwards(-2, 1, 0), "test.bands: the length is -2 m, but it must be above 0"));
  UT_CHECK(refuses(tower, upwards(0.5, 500, 0), "test.bands: the bands would be 0.001 m wide, which is too narrow"));
  for (const Bands &bands : {upwards(infinite, 1, 0), upwards(3, 1, infinite), upwards(3, 1, NAN)}) {
    UT_CHECK(refuses(tower, bands, "test.bands: the axis, the length and the angle must be finite numbers"));
  }
  /* exactly 45 degrees are allowed, also after a calculation */
  for (const int count : {1, 3, 7, 11}) {
    BandBench b(tower, {{upwards(3, count, 0.1 * count * 450), twist}}, false);
    b.run_ok();
  }

  /* a long arm behind the bend swings beyond the grid */
  BandBench arm(building(box(1, 1), {{0, 8000}}), {{upwards(4, 2, 90), bend}});
  arm.run_ok();
  const Make far_arm = [](DefMaker &d) {
    return add_building(d, {box(1, 1, 4000), {{0, 8000}}});
  };
  UT_CHECK(refuses(far_arm, along({4000, 0, 0}, {0, 0, 1}, {1, 0, 0}, 4, 2, 90),
                   "test.bands: a corner of the face \"wall\" at the corner \"a\" of storey 0 (row 1) would be more than "
                   "8192 m from the origin",
                   bend));

  /* a wedge whose tip ends just beyond a cut */
  const Make wedge = by_hand([](shape::ShapeMaker &m, const Shape &) {
    StepPoint tip = at(0, 0, 1);
    tip.z += 9;
    add_sheet(m, "blade", {at(-0.01, 0, 0), at(0.01, 0, 0), tip});
  });
  UT_CHECK(refuses(wedge, upwards(2, 2, 10),
                   "test.bands: two corners fell together: the face \"blade\" (row 0); the part is too thin there"));
  /* three points on one line */
  const Make line = by_hand([](shape::ShapeMaker &m, const Shape &) {
    add_sheet(m, "line", {at(0, 0, 0), at(0, 0, 1), at(0, 0, 2)});
  });
  UT_CHECK(refuses(line, upwards(4, 1, 10), "test.bands: a part of the face \"line\" (row 0) has no area left"));

  /* an empty shape stays empty, and has the column */
  BandBench empty([](DefMaker &d) { return d.add("shape.empty", {}); }, {{upwards(3, 2, 40), twist}});
  empty.run_ok();
  UT_CHECK(empty.made().faces().size() == 0 && empty.made().faces().find("band"));
}

/* ---- Random shapes ---- */

/* @p most is how far off the volume of a twisted shape may be. Thin plates beside the axis are the worst. */
void test_random(int count, uint64_t from, double most_error)
{
  int made = 0, not_made = 0, refused = 0, wrong = 0;
  double worst = 0;
  for (int i = 0; i < count; i++) {
    ShapeRandom r(from + uint64_t(i));
    Make make;
    Bands bands;
    const bool bends = r.chance(0.5);
    std::string kind;
    double reach = 0;
    if (r.chance(0.4)) {
      kind = "facade";
      const int storeys = 1 + r.below(4);
      const double height = r.in(2.6, 4) * storeys;
      /* one after the other: compilers evaluate the arguments of a call in different orders */
      const Ground ground = r.chance(0.5) ? Ground::Door : Ground::Windows;
      const double heading = r.in(0, 6);
      make = facade(turned(r.chance(0.5) ? kEll : box(12, 9), heading), equal_storeys(storeys, height / storeys), ground);
      const double x = r.in(0, 6);
      const double extent = r.in(0.4, 1) * height;
      const std::array<double, 3> z = {r.in(-0.4, 0.4), r.in(-0.4, 0.4), 1};
      const std::array<double, 3> begin = {r.in(-2, 2), r.in(-2, 2), r.in(-1, height / 2)};
      bands = along(begin, z, {std::cos(x), std::sin(x), 0}, extent, 1, 0);
      reach = 16;
    }
    else {
      Swept s;
      while (kind.empty() || !s.closed) {
        s.section = random_section(r, s.closed, kind);
      }
      const double length = r.in(1, 8), heading = r.in(0, 6), c = std::cos(heading), n = std::sin(heading);
      s.path = {{"p", 0, 0, 0}, {"q", length * c, length * n, 0}};
      make = [=](DefMaker &d) { return add_sweep(d, s); };
      const double begin = r.in(-0.2, 0.5) * length;
      const double extent = r.in(0.3, 1) * length;
      const std::array<double, 3> x = {n * r.in(-1, 1), -c * r.in(-1, 1), r.in(0.1, 1)};
      bands = along({begin * c, begin * n, 0}, {c, n, 0}, x, extent, 1, 0);
      reach = 5;
    }
    const double turn = r.in(1, 180);
    bands.degrees = r.chance(0.5) ? turn : -turn;
    if (bends) {
      const double most = 0.7 * bands.length / reach * 57.3;
      bands.degrees = std::clamp(bands.degrees, -most, most);
    }
    bands.count = std::max(1, int(std::ceil(std::fabs(bands.degrees) / 10)));
    Bands flat = bands;
    flat.degrees = 0;
    BandBench b(make, {{flat, bends ? bend : twist}});
    if (!b.attempt()) {
      not_made++;
      continue;
    }
    const std::set<PersistentId> ids = face_ids(b.made());
    const double volume = volume_of(b.shape(0));
    bool good = is_closed(b.made()) && in_their_bands(b.made(), flat) &&
                near(volume_of(b.made()), volume, 2e-3 * (1 + volume));
    b.change(bands);
    if (b.attempt()) {
      made++;
      const double error = std::fabs(volume_of(b.made()) / volume - 1);
      worst = bends ? worst : std::max(worst, error);
      good = good && is_closed(b.made()) && face_ids(b.made()) == ids && bent_by(b.made()) < std::max(kMostBent, 2 + bent_by(b.shape(0))) &&
             (bends || error < most_error);
    }
    else {
      /* only the full check may refuse one: thin parts can cross */
      const std::string message = b.r.error.describe().c_str();
      refused++;
      good = good && message.find("body.finish") != std::string::npos;
    }
    if (!good) {
      fprintf(stderr, "  case %llu, %s %s by %g in %d bands: %s\n", (unsigned long long)(from + uint64_t(i)), kind.c_str(),
              bends ? "bent" : "twisted", bands.degrees, bands.count, b.r.error.describe().c_str());
      wrong++;
    }
  }
  printf("  %d shapes: %d changed, %d refused, %d not made at all, %d wrong; worst volume of a twist %.1f %%\n", count, made,
         refused, not_made, wrong, 100 * worst);
  UT_CHECK(wrong == 0 && refused <= count / 25 && made > count * 3 / 4);
}

/* ---- Hashes and times ---- */

const char *const kHashes[] = {
    "edb6c7c625d4de25611a542a4ed94fd1", "80c78d5b84876e697df59c55c773623f", "1b5d8374ae5b2424b470da032fe40652",
    "754ba4dfe9fc9f9bdf72b275376e3705", "3777f4a903dbe2925be5c90990c28395", "9114ad7976586beebd0111c70fce17eb",
    "49b72901018db24c03faad40a0b557c1", "49ae810748376ff2f8322a1aee62e4b4",
};

/* Of the shapes and the bodies. */
std::vector<std::string> all_hashes()
{
  std::vector<std::string> out;
  const Make house = facade(turned(kEll, 0.2), equal_storeys(3, 3.1), Ground::Door);
  const Bands slanted = along({1, 2, 0.5}, kSlanted, {1, 0, 0}, 6, 5, 40);
  Bands less = slanted;
  less.degrees = 12;
  for (const BandMove &move : {BandMove{upwards(9.3, 7, -65), twist, {}}, BandMove{slanted, twist, {}},
                               BandMove{along({-3, 2, 1}, {1, 0.1, 0}, {0, 0, 1}, 20, 5, 35), bend, {}},
                               BandMove{less, bend, {}}})
  {
    BandBench b(house, {move});
    b.run_ok();
    for (const int output : {1, 2}) {
      string text;
      append_hash(text, b.r.outputs[output].hash());
      out.push_back(text.c_str());
    }
  }
  return out;
}
void test_hashes()
{
  const std::vector<std::string> got = all_hashes();
  UT_CHECK(got.size() == std::size(kHashes));
  for (size_t i = 0; i < got.size() && i < std::size(kHashes); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
}

void print_times()
{
  const auto time = [](const char *what, const Make &make, const Bands &bands, shape::BandFormula formula) {
    BandBench b(make, {{bands, formula}}, false);
    b.run_ok();
    double best = 1e9;
    for (int i = 0; i < 5; i++) {
      b.change(bands);
      const auto start = std::chrono::steady_clock::now();
      b.run_ok();
      best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
    printf("  %s: %d faces to %d, %.1f ms\n", what, b.shape(0).faces().size(), b.made().faces().size(), best);
  };
  const Make tower = facade(kTower, equal_storeys(40, 3.2));
  time("tower of 40 storeys, 40 bands", tower, upwards(128, 40, 90), twist);
  time("the same, 1000 bands", tower, upwards(128, 1000, 90), twist);
  time("terrace of 80 m, 9 bands", facade(box(80, 12, 40), equal_storeys(5, 3.2), Ground::Door),
       along({0, 0, 0}, {1, 0, 0}, {0, 1, 0}, 80, 9, 90), bend);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc >= 3 && !strcmp(argv[1], "--cases")) {
    test_random(atoi(argv[2]), argc > 3 ? strtoull(argv[3], nullptr, 10) : 1, 0.3);
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &h : all_hashes()) {
      printf("    \"%s\",\n", h.c_str());
    }
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  test_neighbours();
  test_places();
  test_tower();
  test_terrace();
  test_columns();
  test_ids();
  test_near_cuts();
  test_holes();
  test_direction_of_edges();
  test_shared_wall();
  test_bumpy_plate();
  test_wide_plate();
  test_refusals();
  test_random(150, 1, 0.05);
  test_hashes();
  return ut_test_end();
}
