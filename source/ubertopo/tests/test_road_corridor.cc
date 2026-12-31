/* gen/road: the type `corridor` and the op corridor.fit (docs/plans/2026-12-25-terrain-and-road/ops.md, "The road"),
 * without coredcc. test_road_random.cc has many more roads.
 *
 *   test_road_corridor           all tests
 *   test_road_corridor --hashes  prints what kHashes has to be */

#include "support/gap_roads.h"

#include "ubertopo/gen/road/cross_section.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using road::kLeft;
using road::kRight;

namespace {

bool is_near(double a, double b, double by = 1e-6)
{
  if (!(std::fabs(a - b) <= by)) {
    fprintf(stderr, "  got: %.9g, wanted: %.9g\n", a, b);
    return false;
  }
  return true;
}
/* What a border has at a distance along the curve, in metres. */
double offset_at(const Corridor &c, int border, double distance)
{
  return c.borders[border].offset.eval(c.begin + distance / kStepSize) * kStepSize;
}
double height_at(const Corridor &c, int border, double distance)
{
  return c.borders[border].height.eval(c.begin + distance / kStepSize) * kStepSize;
}
std::string stations_of(const Corridor &c)
{
  std::string out;
  for (const road::Station &station : c.stations) {
    char at[40];
    snprintf(at, sizeof at, " at %.1f", c.distance(station.at));
    out += (out.empty() ? "" : ", ") + station_name(station) + at;
  }
  return out;
}

/* ---- Values ---- */

void test_level()
{
  /* above the ground, and below it */
  for (const double height : {13.0, 8.0}) {
    CorridorBench b(straight(height));
    b.run_ok();
    const Corridor &c = b.corridor();
    /* from the right to the left */
    UT_CHECK(c.strips() == 6 && c.lanes.size() == 4 && c.middle == 3 && c.foot(kRight) == 0 && c.edge(kLeft) == 5);
    UT_CHECK(view(c.lanes[0].key) == "right edge" && view(c.lanes[1].key) == "right");
    UT_CHECK(view(c.lanes[2].key) == "left" && view(c.lanes[3].key) == "left edge");
    UT_CHECK(view(c.lanes[0].material) == "gravel" && view(c.lanes[0].lane_class) == "shoulder");
    UT_CHECK(view(c.slope_material) == "grass");
    const double edge = height - 3.5 * 0.02 - 2 * 0.04, up = edge - 10;
    const double run = (up > 0 ? 2 : 1.5) * up, width = std::sqrt(1 + run * run);
    for (const double at : {50.0, 131.7, 250.0}) {
      const double offsets[7] = {-5.5 - width, -5.5, -3.5, 0, 3.5, 5.5, 5.5 + width};
      const double heights[7] = {10, edge, height - 0.07, height, height - 0.07, edge, 10};
      for (int i = 0; i < 7; i++) {
        UT_CHECK(is_near(offset_at(c, i, at), offsets[i]) && is_near(height_at(c, i, at), heights[i]));
      }
    }
    for (const road::Border &border : c.borders) {
      UT_CHECK(is_near(c.distance(border.enter), 50) && is_near(c.distance(border.leave), 250));
    }
    UT_CHECK(is_near(c.highest_fill, std::max(up, 0.0)) && is_near(c.deepest_cut, std::max(-up, 0.0)));
    UT_CHECK(b.r.outputs[1].value().f[0] == c.deepest_cut && b.r.outputs[2].value().f[0] == c.highest_fill);
    UT_CHECK(c.terrain == b.r.outputs[3].content_hash());
    UT_CHECK(is_text(stations_of(c), "start 1 at 100.0, start 2 at 150.0, start 3 at 200.0"));
    CorridorFacts facts;
    UT_CHECK(is_text(check_corridor(c, straight(height), 1, facts), ""));
    /* where it enters, x is that of the west edge, and the road goes from the south to the north */
    const Vector<road::CutPoint> &end = c.cuts[1][5].points;
    const road::CutPoint &first = c.cuts[0][0].points[0], &last = end[int(end.size()) - 1];
    UT_CHECK(first.x == -kHalf * 8192 && is_near(first.y * kStepSize, 20 - 5.5 - width, 2e-4) && first.z == 10 * 8192);
    UT_CHECK(last.x == kHalf * 8192 && is_near(last.y * kStepSize, 20 + 5.5 + width, 2e-4));
  }
}

/* Between two widths a lane has a smooth edge that is level at both, and the lanes beside it follow. */
void test_widths()
{
  RoadCase c = straight(10.5);
  c.lanes[0].widths = {{90, 3.5}, {130, 6}, {160, 6}, {170, 4}};
  CorridorBench b(c);
  b.run_ok();
  const Corridor &made = b.corridor();
  const std::pair<double, double> wanted[] = {
      {60, 3.5}, {90, 3.5}, {100, 3.5 + 2.5 * 5 / 32}, {110, 4.75}, {130, 6}, {150, 6}, {165, 5}, {170, 4}, {240, 4}};
  for (const auto &[at, width] : wanted) {
    UT_CHECK(is_near(offset_at(made, 4, at), width) && is_near(offset_at(made, 5, at), width + 2));
    UT_CHECK(is_near(height_at(made, 5, at), 10.5 - 0.02 * width - 0.08) && is_near(offset_at(made, 2, at), -3.5));
  }
  CorridorFacts facts;
  UT_CHECK(is_text(check_corridor(made, c, 0.5, facts), ""));
}

/* The curves that stage 6 gives to a body. */
void test_curves(const Corridor &c)
{
  curves::attr::PoolStore store;
  curves::register_pools(store);
  road::CorridorCurves first, again;
  UT_CHECK(!road::add_curves(c, store, first) && !road::add_curves(c, store, again));
  UT_CHECK(first.borders.size() == c.borders.size() && first.lines.size() == c.borders.size());
  UT_CHECK(first.road == again.road && first.slopes[kLeft] == again.slopes[kLeft] && first.line == again.line);
  for (int i = 0; i < int(c.borders.size()); i++) {
    UT_CHECK(first.borders[i] == again.borders[i] && first.lines[i] == again.lines[i]);
    /* a border in space, and the same place on the surfaces on both sides */
    const auto curve = curves::curve3(store, first.borders[i]);
    const road::Border &border = c.borders[i];
    for (const double part : {0.0, 0.3, 0.77, 1.0}) {
      const double s = border.enter + part * (border.leave - border.enter);
      curves::Vec<3> p;
      curve->eval(s, 0, &p, curves::Side::Above);
      UT_CHECK(is_near(p[2], border.height.eval(s), 1e-3));
      for (const int strip : {i - 1, i}) {
        if (strip < 0 || strip >= c.strips()) {
          continue;
        }
        curves::Vec<3> q;
        const auto surface = curves::surface(store, first.surface(c, strip));
        surface->eval_piece(s, border.offset.eval(s), 0, &q, road::CorridorCurves::piece(c, strip));
        UT_CHECK(is_near(p[0], q[0], 1e-3) && is_near(p[1], q[1], 1e-3) && is_near(p[2], q[2], 1e-3));
      }
    }
  }
}

void test_curved()
{
  const RoadCase road = curved();
  CorridorBench b(road);
  b.run_ok();
  const Corridor &c = b.corridor();
  CorridorFacts facts;
  UT_CHECK(is_text(check_corridor(c, road, 0.4, facts), ""));
  UT_CHECK(facts.off_ground < 0.005 && facts.too_close < 0.03 && facts.corners == 0);
  /* the middle is the curve */
  const shape::HeightLine &heights = b.path(4).heights();
  for (double at = 65; at < 280; at += 7.3) {
    UT_CHECK(offset_at(c, c.middle, at) == 0 && is_near(height_at(c, c.middle, at), heights.at(at), 1e-9));
  }
  UT_CHECK(c.deepest_cut > 0.3 && c.highest_fill > 0.3);
  /* the middles of the two arcs have the number 0 */
  const std::string stations = stations_of(c);
  UT_CHECK(stations.find("start 1 at ") == 0 && stations.find("after b 0 at ") != std::string::npos);
  UT_CHECK(stations.find("after c 0 at ") != std::string::npos && stations.find("after d") == std::string::npos);
  test_curves(c);
}

void test_corner()
{
  const RoadCase road = through_corner();
  CorridorBench b(road);
  b.run_ok();
  CorridorFacts facts;
  UT_CHECK(is_text(check_corridor(b.corridor(), road, 1, facts), ""));
  UT_CHECK(facts.corners > 0);
  /* it is a point of the cut, with its place on the road */
  bool found = false;
  for (const road::Cut &cut : b.corridor().cuts[0]) {
    for (const road::CutPoint &p : cut.points) {
      found |= p.x == -kHalf * 8192 && p.y == -kHalf * 8192;
    }
  }
  UT_CHECK(found);
}

/* ---- Gaps ---- */

std::string gaps_of(const Corridor &c)
{
  std::string out;
  for (const road::Gap &gap : c.gaps()) {
    char text[80];
    snprintf(text, sizeof text, "%s%s from %.1f to %.1f", out.empty() ? "" : ", ", gap.key.c_str(),
             c.distance(gap.from), c.distance(gap.to));
    out += text;
  }
  return out;
}

void test_level_gaps()
{
  CorridorBench b(straight_with_gaps()), whole(straight(13));
  b.run_ok();
  whole.run_ok();
  const Corridor &c = b.corridor(), &w = whole.corridor();
  UT_CHECK(c.has_gaps() && !w.has_gaps() && w.gaps().size() == 0);
  UT_CHECK(is_text(gaps_of(c), "river from 100.0 to 124.0, path from 180.0 to 190.0"));
  /* the station start 1 is where the first gap begins, and has its name */
  UT_CHECK(is_text(stations_of(c), "gap river 0 at 100.0, gap river 1 at 124.0, start 2 at 150.0, gap path 0 at 180.0, "
                                   "gap path 1 at 190.0, start 3 at 200.0"));
  UT_CHECK(view(c.wall_material) == "concrete" && w.wall_material.size() == 0);
  UT_CHECK(c.highest_fill == w.highest_fill && c.deepest_cut == w.deepest_cut);
  for (int piece = 0; piece <= int(c.stations.size()); piece++) {
    UT_CHECK(c.is_open(piece) == (piece == 1 || piece == 4));
  }
  /* the borders go on through the gaps */
  for (double at = 50; at <= 250; at += 3.7) {
    for (int i = 0; i < int(c.borders.size()); i++) {
      UT_CHECK(is_near(offset_at(c, i, at), offset_at(w, i, at)) && is_near(height_at(c, i, at), height_at(w, i, at)));
    }
  }
  /* cut across where the first gap ends: 124 m along a line that begins at x -150 */
  const road::RoadFrame frame(c.line);
  const Vector<road::SectionPoint> section = road::cross_section(c, frame, c.gaps()[0].to);
  const double slope = std::sqrt(1 + 5.7 * 5.7);
  const double offsets[7] = {-5.5 - slope, -5.5, -3.5, 0, 3.5, 5.5, 5.5 + slope};
  const double heights[7] = {10, 12.85, 12.93, 13, 12.93, 12.85, 10};
  UT_CHECK(section.size() == 7);
  for (int i = 0; i < int(section.size()); i++) {
    const road::SectionPoint &p = section[i];
    UT_CHECK(is_near(p.offset * kStepSize, offsets[i]) && is_near(p.x * kStepSize, -26));
    UT_CHECK(is_near(p.y * kStepSize, 20 + offsets[i]) && is_near(p.z * kStepSize, heights[i]));
  }
}

/* The width of a slope at a place along the road, in metres. */
double slope_width(const Corridor &c, int side, double s)
{
  return (c.borders[c.foot(side)].offset.eval(s) - c.borders[c.edge(side)].offset.eval(s)) * road::sign_of(side) *
         kStepSize;
}

void test_gaps_in_bends()
{
  const RoadCase road = over_rivers();
  CorridorBench b(road), whole(over_rivers({}));
  b.run_ok();
  whole.run_ok();
  const Corridor &c = b.corridor(), &w = whole.corridor();
  CorridorFacts facts;
  UT_CHECK(is_text(check_corridor(c, road, 0.4, facts), ""));
  UT_CHECK(facts.off_ground < 0.005 && facts.too_close < 0.03);
  /* the middle of the first bend, after b 0, is in the first gap, and that of the second bend in the second one */
  UT_CHECK(is_text(stations_of(w), "start 1 at 99.1, after b 0 at 138.3, after b 1 at 174.9, after b 2 at 211.6, "
                                   "after c 0 at 248.2"));
  UT_CHECK(is_text(stations_of(c), "start 1 at 99.1, gap river 0 at 118.0, gap river 1 at 150.0, after b 1 at 174.9, "
                                   "after b 2 at 211.6, gap brook 0 at 235.0, gap brook 1 at 262.0"));
  /* In a gap the widths of the slopes go evenly from one end to the other, although the river is 3 m deep there. */
  for (const road::Gap &gap : c.gaps()) {
    for (const int side : {kRight, kLeft}) {
      const double from = slope_width(c, side, gap.from), to = slope_width(c, side, gap.to);
      double before = from;
      for (double s = gap.from; s <= gap.to; s += 0.1 / kStepSize) {
        const double width = slope_width(c, side, s);
        UT_CHECK(width > std::min(from, to) - 0.3 && width < std::max(from, to) + 0.3);
        UT_CHECK(std::fabs(width - before) < 0.03);
        before = width;
      }
    }
  }
  /* The rest of the road doesn't change. A slope is smoothed over a few metres, so it does near a gap. */
  for (int i = 0; i < int(c.borders.size()); i++) {
    const road::Border &border = c.borders[i];
    for (double s = border.enter; s < border.leave; s += 1 / kStepSize) {
      bool near = false;
      for (const road::Gap &gap : c.gaps()) {
        near |= s > gap.from - 20 / kStepSize && s < gap.to + 20 / kStepSize;
      }
      UT_CHECK(near || (is_near(border.offset.eval(s), w.borders[i].offset.eval(s), 0.01) &&
                        is_near(border.height.eval(s), w.borders[i].height.eval(s), 0.01)));
    }
  }
  test_curves(c);
}

/* A table without rows is the same as no table: also the hash of the corridor, and what is saved. */
void test_no_gaps()
{
  RoadCase road = over_rivers({});
  CorridorBench without(road);
  road.fit.gaps = GapsOf();
  road.fit.wall_material = "stone";
  CorridorBench empty(road);
  without.run_ok();
  empty.run_ok();
  const SavedForm form(road::kCorridorType, line_table());
  UT_CHECK(form.bytes(without.corridor()) == form.bytes(empty.corridor()));
  UT_CHECK(without.r.outputs[0].content_hash() == empty.r.outputs[0].content_hash());
}

/* The order of the rows doesn't matter, and rows without a key are called 1, 2 and so on along the road. */
void test_gap_rows()
{
  using Change = std::function<std::string(DefMaker &, const std::string &)>;
  const auto fit = [](const Change &change) {
    auto b = std::make_unique<RoadBench>();
    DefMaker d(*b->table, "d1");
    const RoadCase road = straight(13);
    const RoadNodes nodes = add_road(d, road);
    const std::string rows = change(d, add_gaps(d, {{"path", 180, 190}, {"river", 100, 124}}));
    d.out("corridor", add_fit(d, nodes.terrain, nodes.curve, nodes.lanes, road.fit, rows));
    use_defs(*b, {&d});
    return b;
  };
  const auto made = [&](const Change &change) {
    const auto b = fit(change);
    b->run_ok();
    return gaps_of(static_cast<const Corridor &>(*b->r.outputs[0].object()));
  };
  UT_CHECK(is_text(made([](DefMaker &, const std::string &rows) { return rows; }),
                   "river from 100.0 to 124.0, path from 180.0 to 190.0"));
  UT_CHECK(is_text(made([](DefMaker &d, const std::string &rows) { return remove_column(d, rows, "key"); }),
                   "1 from 100.0 to 124.0, 2 from 180.0 to 190.0"));

  const auto refuses = [&](const char *part, const Change &change) {
    return fit(change)->fails(ErrorCode::OpFailed, part);
  };
  const auto same_text = [](const char *text) {
    return [text](DefMaker &d, const std::string &rows) {
      return set_column(d, rows, "key", d.add("column.text", {{"rows", rows}, {"text", text_value(text)}}));
    };
  };
  UT_CHECK(refuses("corridor.fit: gaps has no column \"from\"",
                   [](DefMaker &d, const std::string &rows) { return remove_column(d, rows, "from"); }));
  UT_CHECK(refuses("corridor.fit: gaps has no column \"to\"",
                   [](DefMaker &d, const std::string &rows) { return remove_column(d, rows, "to"); }));
  UT_CHECK(refuses("the column \"key\" has values of the type float, not string",
                   [](DefMaker &d, const std::string &rows) { return copy_column(d, rows, "from", "key"); }));
  UT_CHECK(refuses("has the `key` \"ford\", which another gap has too", same_text("ford")));
  UT_CHECK(refuses("corridor.fit: row 0 (id ", same_text("")));
  UT_CHECK(refuses("has an empty `key`", same_text("")));
}

void test_refused_gaps()
{
  const auto refuses = [](const GapsOf &gaps, const char *part) {
    return CorridorBench(straight_with_gaps(gaps)).fails(ErrorCode::OpFailed, part);
  };
  const auto makes = [](const GapsOf &gaps) { return CorridorBench(straight_with_gaps(gaps)).attempt(); };
  /* the least lengths */
  UT_CHECK(makes({{"a", 100, 100.5}, {"b", 101.5, 110}}));
  UT_CHECK(refuses({{"a", 100, 100.49}},
                   "corridor.fit: the gap \"a\" goes from 100 m to 100.49 m, but has to be at least 0.5 m long"));
  UT_CHECK(refuses({{"a", 100, 90}}, "corridor.fit: the gap \"a\" goes from 100 m to 90 m, but has to be at least"));
  UT_CHECK(refuses({{"b", 110.9, 120}, {"a", 100, 110}},
                   "corridor.fit: the gap \"a\" ends at the distance 110 m, and the gap \"b\" begins at the distance "
                   "110.9 m. There has to be at least 1 m of road between them"));
  UT_CHECK(refuses({{"a", 100, 110}, {"b", 105, 107}}, "and the gap \"b\" begins at the distance 105 m"));
  /* the edge of the tile, at 50 m and at 250 m */
  UT_CHECK(makes({{"a", 51.01, 60}, {"b", 240, 248.99}}));
  UT_CHECK(refuses({{"a", 50.9, 60}}, "corridor.fit: the gap \"a\" begins at the distance 50.9 m, and the edge of the "
                                      "tile cuts the road up to 50 m on. There has to be at least 1 m of road"));
  UT_CHECK(refuses({{"a", 240, 249.1}}, "corridor.fit: the gap \"a\" ends at the distance 249.1 m, and the edge of the "
                                        "tile cuts the road from 250 m on. There has to be at least 1 m of road"));
  UT_CHECK(refuses({{"a", 10, 20}}, "corridor.fit: the gap \"a\" begins at the distance 10 m, and the edge of the"));
  UT_CHECK(refuses({{"a", 260, 270}}, "corridor.fit: the gap \"a\" ends at the distance 270 m, and the edge of the"));

  /* A wall needs ground that is lower than the road. The right edge is 16 cm lower than the middle, and the left one
   * 15 cm. */
  const auto wall = [](double height, const char *part) {
    RoadCase c = straight(height);
    c.lanes[3].crossfall = -0.045;
    c.fit.gaps = GapsOf{{"dig", 90, 100}};
    CorridorBench b(c);
    return part ? b.fails(ErrorCode::OpFailed, part) : b.attempt();
  };
  UT_CHECK(wall(10.22, nullptr));
  UT_CHECK(wall(10.19,
                "corridor.fit: the gap \"dig\" can't begin at the distance 90 m: the ground there is 0.03 m below the "
                "lane \"right edge\", 5.5 m to the right of the line. A wall has to go down from the road to the "
                "ground there, by at least 5 cm below a lane. So the road has to be higher, or the gap longer"));
  UT_CHECK(wall(9, "the ground there is 1.16 m higher than the lane \"right edge\", 5.5 m to the right of the line"));
  /* the other end of a gap that is too short for its river */
  RoadCase low = over_rivers(GapsOf{{"river", 118, 150}});
  low.heights[1].height = 99;
  UT_CHECK(CorridorBench(low).fails(ErrorCode::OpFailed, "corridor.fit: the gap \"river\" can't "));
}

/* ---- What is refused ---- */

void test_refused()
{
  const auto refuses = [](const RoadCase &c, const char *part) {
    return CorridorBench(c).fails(ErrorCode::OpFailed, part);
  };
  const auto with = [](RoadCase c, const std::function<void(RoadCase &)> &change) {
    change(c);
    return c;
  };
  const RoadCase plain = straight(10);
  const auto line = [&](const Turns &points, double height = 10) {
    return with(plain, [&](RoadCase &c) {
      c.points = points;
      c.heights = {{0, height}, {1000, height}};
      /* the last row can't be behind the end of the curve */
      const SecondLine second(points);
      c.heights[1].distance = second.length;
    });
  };

  /* the numbers */
  const auto number_is = [&](double FitOptions::*which, double v, const char *part) {
    return refuses(with(plain, [&](RoadCase &c) { c.fit.*which = v; }), part);
  };
  UT_CHECK(number_is(&FitOptions::cut, -0.1, "corridor.fit: the slope in a cut is -0.1 m for each metre of height"));
  UT_CHECK(number_is(&FitOptions::fill, 101, "corridor.fit: the slope of a fill is 101 m for each metre of height"));
  UT_CHECK(number_is(&FitOptions::verge, 0.02, "corridor.fit: the verge is 0.02 m, and only 0.1 to 100 m"));
  UT_CHECK(number_is(&FitOptions::limit, 0.9,
                     "corridor.fit: the limit of a slope's width is 0.9 m, and only 1 to 200 m are possible"));
  UT_CHECK(number_is(&FitOptions::limit, 201, "the limit of a slope's width is 201 m"));
  UT_CHECK(number_is(&FitOptions::step, 4, "corridor.fit: the largest length of a piece is 4 m"));

  /* the curve and the tile */
  UT_CHECK(refuses(line({{"a", -90, 20}, {"b", 150, 20}}),
                   "corridor.fit: the curve begins inside the tile, 10 m from its edge"));
  UT_CHECK(refuses(line({{"a", -150, 20}, {"b", 70, 20}}), "corridor.fit: the curve ends inside the tile, 30 m"));
  UT_CHECK(refuses(line({{"a", -150, 120}, {"b", 150, 120}}), "corridor.fit: the curve never enters the tile"));
  UT_CHECK(refuses(line({{"a", 80, 119.5}, {"b", 120.5, 79}}), "corridor.fit: the curve is in the tile for "));
  /* the line is 4.2 m and 6 m from a corner of the tile */
  UT_CHECK(
      refuses(line({{"a", 0, 194}, {"b", 194, 0}}), "the outer edge of the lane \"left edge\" never enters the tile"));
  UT_CHECK(refuses(line({{"a", 0, 191.5}, {"b", 191.5, 0}}), "the foot of the left slope never enters the tile"));
  /* a bend near the edge, whose outer side leaves the tile for a while */
  UT_CHECK(refuses(line({{"a", -150, -60}, {"b", 0, 140, 60, 0}, {"c", 150, -60}}),
                   "the outer edge of the lane \"left\" crosses the edge of the tile more than twice: it leaves the "
                   "tile at the distance "));
  UT_CHECK(refuses(line({{"a", -150, 93}, {"b", 150, 93}}),
                   "the foot of the left slope runs along the edge of the tile at the distance "));

  /* the slopes */
  UT_CHECK(refuses(straight(40),
                   "corridor.fit: the right slope doesn't meet the ground within 40 m at the distance 50.25 m; 9.86 m "
                   "of height are left there"));
  UT_CHECK(refuses(with(straight(12),
                        [](RoadCase &c) {
                          c.ground = Heights(41, 41, [](int, int) { return 10.0; });
                          c.margin = 0;
                          c.points = {{"a", -150, 92}, {"b", 150, 92}};
                        }),
                   "corridor.fit: the foot of the left slope is beyond the samples of the terrain at the distance "));

  /* tight bends */
  const Turns tight = {{"a", -150, 0}, {"b", 0, 0, 10, 0}, {"c", 0, 150}};
  UT_CHECK(refuses(line(tight, 13), "corridor.fit: the left slope folds over itself at the distance "));
  UT_CHECK(refuses(line(tight, 13), ": the bend has a radius of 10 m there, and the foot of the slope is "));
  UT_CHECK(refuses(with(line(tight), [](RoadCase &c) { c.lanes[0].widths = {{0, 9}}; }),
                   "corridor.fit: the road folds over itself at the distance "));

  /* there and back, 20.4 m apart, with slopes that need 19.5 m of that; and a line that crosses itself */
  const Turns back = {{"a", -150, 0}, {"b", 0, 0, 10, 0}, {"c", 0, 20.4, 10, 0}, {"d", -150, 20.4}};
  UT_CHECK(refuses(with(line(back), [](RoadCase &c) { c.lanes[0].widths = c.lanes[2].widths = {{0, 6.7}}; }),
                   "corridor.fit: the road comes back to itself: at the distances "));
  const Turns crossed = {
      {"a", -150, 0}, {"b", 60, 0, 25, 0}, {"c", 60, 60, 25, 0}, {"d", 0, 60, 25, 0}, {"e", 0, -150}};
  UT_CHECK(refuses(line(crossed), "corridor.fit: the road comes back to itself: at the distances "));

  /* a road that is wider than the tile */
  UT_CHECK(refuses(with(plain, [](RoadCase &c) { c.lanes[0].widths = {{0, 78}}; }),
                   "the outer edge of the lane \"left edge\" never enters the tile"));
  /* the left foot is in the tile for 0.4 m */
  UT_CHECK(refuses(line({{"a", 0, 190.525}, {"b", 190.525, 0}}),
                   "the road is in the tile for less than 1 m, as its slopes cut a corner off"));
  /* across the northern edge at one degree, on a tile of 800 m */
  UT_CHECK(refuses(with(line({{"a", -450, 407.85}, {"b", 450, 392.15}}), [](RoadCase &c) { c.spacing = 20; }),
                   "the foot of the right slope crosses the edge of the tile at too flat an angle where the road "
                   "enters"));

  /* Rough ground with a sample every 10 cm, on which 10 rounds aren't enough. */
  RoadCase rough = straight(10);
  litestl::test::SplitMix64 random(3);
  rough.ground = Heights(261, 100, [&](int, int) { return 10 + 3 * random.unit(); });
  rough.spacing = 0.1;
  rough.margin = 30;
  rough.points = {{"a", -4, 0}, {"b", 4, 0}};
  rough.heights = {{0, 10}, {8, 10}};
  UT_CHECK(refuses(rough, "corridor.fit: the right slope can't be fitted to the ground within 16 mm at the distance "));
}

/* ---- Saving, ids, groups ---- */

void test_saved()
{
  const SavedForm form(road::kCorridorType, line_table());
  RoadCase road = curved();
  road.fit.step = 80;
  CorridorBench b(road);
  b.run_ok();
  const Corridor &c = b.corridor();
  UT_CHECK(form.check(c, 397) > 0);
  string why;
  IdList ids;
  form.fns.ids(c, ids);
  const ObjectPtr renamed = form.fns.rename(c, IdMap(), why);
  UT_CHECK(ids.elements.size() == 0 && ids.mentions.size() == 0);
  UT_CHECK(renamed && form.hash(*renamed) == form.hash(c));

  const auto refuses = [&](const std::function<void(Corridor &)> &change, const char *part) {
    Corridor other = c;
    change(other);
    return form.refuses(other, part);
  };
  UT_CHECK(refuses([](Corridor &v) { v.middle = 0; }, "a wrong number of lanes"));
  UT_CHECK(refuses([](Corridor &v) { v.begin = -1; }, "its curve begins nowhere"));
  UT_CHECK(refuses([](Corridor &v) { v.borders[2].leave = v.borders[2].enter; }, "a border doesn't cross the tile"));
  UT_CHECK(refuses([](Corridor &v) { std::swap(v.stations[0].at, v.stations[1].at); }, "stations aren't in their"));
  UT_CHECK(refuses([](Corridor &v) { v.stations[0].kind = road::Station::Kind::Start; }, "a station has a wrong name"));
  UT_CHECK(refuses([](Corridor &v) { v.foot_tolerances[1][0] = 200; }, "a tolerance of a slope"));
  UT_CHECK(refuses([](Corridor &v) { v.cuts[0][1].points[0].z += 1; }, "the cuts at the edge of the tile don't meet"));
  UT_CHECK(refuses([](Corridor &v) { v.cuts[1][0].points[0].x += 0.5; }, "isn't on the grid"));
  UT_CHECK(refuses([](Corridor &v) { v.cuts[1][0].tolerances[0] = -1; }, "a cut at the edge of the tile is wrong"));
  UT_CHECK(refuses([](Corridor &v) { v.deepest_cut = std::nan(""); }, "its largest heights are wrong"));
  /* two borders that cross each other */
  UT_CHECK(refuses([](Corridor &v) { v.borders[2].offset = v.borders[4].offset; }, "a corridor is wrong: "));

  const int64_t before = allocated_bytes();
  const ObjectPtr again = form.read(form.bytes(c), why);
  const Size size = {form.fns.bytes(*again), allocated_bytes() - before};
  UT_CHECK(good_size("a corridor", size));
}

void test_saved_gaps()
{
  const SavedForm form(road::kCorridorType, line_table());
  CorridorBench b(over_rivers());
  b.run_ok();
  const Corridor &c = b.corridor();
  UT_CHECK(form.check(c, 397) > 0);
  string why;
  const ObjectPtr again = form.read(form.bytes(c), why);
  UT_CHECK(again);
  if (again) {
    const Corridor &read = static_cast<const Corridor &>(*again);
    UT_CHECK(is_text(gaps_of(read), gaps_of(c).c_str()) && is_text(stations_of(read), stations_of(c).c_str()));
    UT_CHECK(view(read.wall_material) == "concrete");
  }
  /* The stations 1 and 2 are the gap river, and the last two are the gap brook. */
  using Kind = road::Station::Kind;
  const auto refuses = [&](const std::function<void(Corridor &)> &change, const char *part) {
    Corridor other = c;
    change(other);
    return form.refuses(other, part);
  };
  const auto name_second = [](Corridor &v, const char *key) { v.stations[5].key = v.stations[6].key = key; };
  UT_CHECK(refuses([](Corridor &v) { v.stations[1].number = 1; }, "a gap has only one end"));
  UT_CHECK(refuses([](Corridor &v) { v.stations[2].number = 0; }, "a gap has only one end"));
  UT_CHECK(refuses([](Corridor &v) { v.stations[2].key = "brook"; }, "a gap has only one end"));
  UT_CHECK(refuses([](Corridor &v) { v.stations[2].kind = Kind::Bend; }, "a gap has only one end"));
  UT_CHECK(refuses([](Corridor &v) { v.stations[2].at = v.stations[1].at + 4000; }, "a gap is too short"));
  UT_CHECK(refuses([&](Corridor &v) { name_second(v, "river"); }, "two gaps have the same key, or one has none"));
  UT_CHECK(refuses([&](Corridor &v) { name_second(v, ""); }, "two gaps have the same key, or one has none"));
  UT_CHECK(refuses([](Corridor &v) { std::swap(v.stations[1].at, v.stations[2].at); }, "stations aren't in their"));
  UT_CHECK(refuses([](Corridor &v) { v.stations[0].kind = Kind(3); }, "a corridor is cut off"));
}

/* The same road in a group, in a group of that one, and without one. The points of the curve have ids of their own each
 * time, so it is fitted three times, but the corridor has no ids and is the same. */
void test_groups()
{
  const OpTable &table = line_table();
  RoadCase road = straight(11);
  DefMaker inner(table, "d1"), outer(table, "d2"), root(table, "d3");
  inner.out("corridor", add_road(inner, road).corridor);
  outer.out("corridor", outer.group("d1", 1)[0]);
  root.out("corridor", root.group("d1", 1)[0]);
  root.out("corridor", root.group("d2", 1)[0]);
  root.out("corridor", add_road(root, road).corridor);
  RoadBench b({&inner, &outer, &root});
  b.run_ok();
  UT_CHECK(b.runs("corridor.fit") == 3);
  UT_CHECK(b.r.outputs[0].content_hash() == b.r.outputs[1].content_hash());
  UT_CHECK(b.r.outputs[0].content_hash() == b.r.outputs[2].content_hash());
}

/* ---- Every compiler ---- */

const char *const kHashes[] = {
    "db046fbb0ac72af2455309d550e2cc8f",
    "d6d2c076588e656f5c5eff6489f2b51a",
};
std::vector<std::string> all_hashes()
{
  std::vector<std::string> out;
  RoadCase wide = straight(104, hills());
  wide.lanes[2].widths = {{90, 3.5}, {130, 6}};
  for (const RoadCase &road : {curved(), wide}) {
    CorridorBench b(road);
    b.run_ok();
    Hasher128 h(ident::tag::TestOnly);
    h.str(SavedForm(road::kCorridorType, line_table()).bytes(b.corridor())).h128(b.r.outputs[0].content_hash());
    out.push_back(hash_text(h.finish()));
  }
  return out;
}

} // namespace

int main(int argc, char **argv)
{
  const std::vector<std::string> got = all_hashes();
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &hash : got) {
      printf("    \"%s\",\n", hash.c_str());
    }
    return 0;
  }
  test_level();
  test_widths();
  test_curved();
  test_corner();
  test_level_gaps();
  test_gaps_in_bends();
  test_no_gaps();
  test_gap_rows();
  test_refused_gaps();
  test_refused();
  test_saved();
  test_saved_gaps();
  test_groups();
  for (size_t i = 0; i < got.size(); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
  return ut_test_end();
}
