/* shape/: the op wire.span, and wires in a body (docs/plans/2026-12-24-barriers-and-power-lines/ops.md).
 *
 *   test_shape_wire              all tests
 *   test_shape_wire --hashes     prints the hashes that every compiler has to give, after a change
 *   test_shape_wire --times      measures; nothing is compared with a limit
 *   test_shape_wire --line FILE  writes a line of six poles as JSON, to be drawn */

#include "support/proc_op_times.h"
#include "support/proc_sizes.h"
#include "support/shape_wires.h"

#include "ubertopo/proc/text/text.h"
#include "ubertopo/topo/regions.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::BodyParts;

namespace {

constexpr double kStep = shape::kStep;

bool near(double a, double b, double most = 1e-9)
{
  if (!(std::fabs(a - b) <= most)) {
    fprintf(stderr, "%.17g isn't near %.17g\n", a, b);
    return false;
  }
  return true;
}
double sag_of(const WireShape &w)
{
  double middle[3];
  w.at(0.5, middle);
  return (w.ends[0][2] + w.ends[1][2]) / 2 - middle[2];
}
double height_at(const WireShape &w, double part)
{
  double p[3];
  w.at(part, p);
  return p[2];
}

/* ---- One wire ---- */

void test_flat()
{
  WireBench b;
  const Collection &wires = b.of({{pair_at({5, 6, 7}, {45, 6, 7})}}, {0.9, 0.02, 0, "copper"});
  UT_CHECK(wires.size() == 1 && wires.columns().size() == 2);
  const Placements items = placements_of(wires, PlacementRows::Instances);
  UT_CHECK(is_text(frames_text(items), "5,6,7 x 1,0,0 z 0,0,1"));
  const Body &body = body_of(wires, 0);
  UT_CHECK(passes_full_check(body));
  UT_CHECK(body.classes.size() == 0 && body.materials.size() == 1 && body.k.regions.live_count() == 1);
  const WireShape w(body);
  const bool forward = w.range[0] < w.range[1];
  const double *start = w.ends[forward ? 0 : 1], *end = w.ends[forward ? 1 : 0];
  UT_CHECK(start[0] == 0 && start[1] == 0 && start[2] == 0 && end[0] == 40 && end[1] == 0 && end[2] == 0);
  /* 0.9 m are 7372.8 steps */
  UT_CHECK(near(sag_of(w), 7373 * kStep) && w.radius == 0.02 && w.material == "copper");
  /* a cosh(20 / a) = a + sag, which gives a = 200 / sag + sag / 6 but for terms below 1 mm */
  UT_CHECK(near(w.curve->a * kStep, 200 / (7373 * kStep) + 7373 * kStep / 6, 1e-3));
  UT_CHECK(near(height_at(w, 0.25), height_at(w, 0.75)));
  double middle[3];
  w.at(0.5, middle);
  UT_CHECK(near(middle[0], 20) && near(middle[1], 0));

  /* the ids are the op's, and the draw key comes from that of the pair */
  const Collection &pairs = b.coll(0);
  UT_CHECK(!((*wires.ids())[0] == (*pairs.ids())[0]));
  UT_CHECK((*wires.draw_keys())[0] == ident::derive(ident::tag::ProcDraw, "wire", (*pairs.draw_keys())[0]));
  UT_CHECK((*topo::attr::find<shape::WireDrawKey>(body.k.edges.group()))[0] ==
           ident::derive(ident::tag::ProcDraw, "wire"));
}

/* The curve against the equations of a catenary, and that it isn't a parabola. */
void test_curves()
{
  WireBench b;
  const struct {
    double along, up, sag;
    bool lowest_inside;
  } cases[] = {
      {40, 0, 0.9, true},    {40, 10, 0.5, false},   {40, -10, 0.5, false}, {40, 10, 6, true},
      {30, 40, 50, true},    {8000, 0, 0.001, true}, {8000, 0, 8000, true}, {0.01, 0, 0.001, true},
      {0.01, 0, 0.01, true}, {1, 7999, 5, false},    {1, 100, 100, true},   {100, 0, 100, true},
  };
  for (const auto &c : cases) {
    const Collection &wires = b.of({{pair_at({0, 0, 0}, {c.along, 0, c.up})}}, {c.sag});
    const Body &body = body_of(wires, 0);
    if (!passes_full_check(body)) {
      fprintf(stderr, "%g m along, %g m up, sag %g m\n", c.along, c.up, c.sag);
      UT_CHECK(false);
    }
    const WireShape w(body);
    const double along = std::round(c.along / kStep), up = std::round(c.up / kStep), sag = std::round(c.sag / kStep);
    const ReferenceWire r(along, up, sag);
    double worst = 0;
    for (int i = 0; i <= 64; i++) {
      double p[3];
      w.at(i / 64.0, p);
      worst = std::max(worst, std::fabs(p[2] / kStep - r.height(along * i / 64)));
      worst = std::max(worst, std::fabs(p[0] / kStep - along * i / 64));
    }
    if (!(worst < 0.01)) {
      fprintf(stderr, "%g m along, %g m up, sag %g m: %g steps beside the reference\n", c.along, c.up, c.sag, worst);
      UT_CHECK(false);
    }
    UT_CHECK(near(sag_of(w), sag * kStep, 1e-6));
    UT_CHECK((r.lowest() > 0 && r.lowest() < along) == c.lowest_inside);
  }
  /* a parabola with the same sag would be at -75 here */
  const WireShape slack(body_of(b.of({{pair_at({0, 0, 0}, {100, 0, 0})}}, {100}), 0));
  UT_CHECK(near(height_at(slack, 0.25), -82.5288, 1e-4));
}

/* ---- Sharing ---- */

void test_shared()
{
  WireBench b;
  /* 40 m in several directions, two of them the same wire from its two ends */
  const std::vector<FramePair> flat = {pair_at({0, 0, 0}, {40, 0, 0}), pair_at({0, 0, 0}, {24, 32, 0}),
                                       pair_at({24, 32, 0}, {0, 0, 0}), pair_at({1, 2, 3}, {1, -38, 3})};
  const Collection &wires = b.of({flat}, {0.9});
  UT_CHECK(prototypes_of(wires) == 1 && b.runs("wire.span") == 1);
  const Placements items = placements_of(wires, PlacementRows::Instances);
  for (int row = 0; row < 4; row++) {
    UT_CHECK(miss_of(items, row, flat[size_t(row)].to.at) < 1e-12);
  }
  /* another height, or another length by more than half a step, is another wire */
  const std::vector<FramePair> other = {pair_at({0, 0, 0}, {40, 0, 0}), pair_at({0, 0, 0}, {40 + 0.4 * kStep, 0, 0}),
                                        pair_at({0, 0, 0}, {40 + 0.6 * kStep, 0, 0}), pair_at({0, 0, 0}, {40, 0, 1}),
                                        pair_at({0, 0, 1}, {40, 0, 0})};
  UT_CHECK(prototypes_of(b.of({other}, {0.9})) == 4);

  /* only the origins of the frames count */
  FramePair turned = pair_at({0, 0, 0}, {40, 0, 0});
  turned.from.turn[1] = 3;
  turned.to.turn[2] = -0.5;
  const Hash128 plain = prototype_in(*b.of({{flat[0]}}, {0.9}).find(kPrototypeColumn), 0).hash();
  const Collection &again = b.of({{turned}}, {0.9});
  UT_CHECK(prototype_in(*again.find(kPrototypeColumn), 0).hash() == plain);
  UT_CHECK(is_text(frames_text(placements_of(again)), "0,0,0 x 1,0,0 z 0,0,1"));
}

/* Poles that are 40 m apart, each next one in another direction, on flat ground. */
void test_many_directions()
{
  constexpr int kPoles = 1000;
  Random rng(7);
  std::vector<std::array<double, 3>> middle = {{0, 0, 9}};
  for (int i = 1; i < kPoles; i++) {
    const double turn = (rng.below(1 << 20)) * 6.283185307179586 / (1 << 20);
    const auto &from = middle.back();
    middle.push_back({from[0] + 40 * std::cos(turn), from[1] + 40 * std::sin(turn), 9});
  }
  PairTable pairs;
  for (int i = 0; i + 1 < kPoles; i++) {
    pairs.rows.push_back(pair_at(middle[i], middle[i + 1]));
  }
  WireBench b;
  const Collection &wires = b.of(pairs, {0.9});
  UT_CHECK(wires.size() == kPoles - 1 && prototypes_of(wires) == 1);
  const Placements items = placements_of(wires, PlacementRows::Instances);
  double worst = 0;
  for (int i = 0; i < wires.size(); i++) {
    worst = std::max(worst, miss_of(items, i, pairs.rows[size_t(i)].to.at));
  }
  UT_CHECK(worst < 1e-6); /* the span is a whole number of steps */
}

/* Moving one pole changes the wires at that pole and no others. */
void test_moved()
{
  PairTable pairs;
  const auto pole = [](int i) { return std::array<double, 3>{40.0 * i, 3.0 * (i % 3), 9 + 0.5 * i}; };
  for (int i = 0; i < 9; i++) {
    pairs.rows.push_back(pair_at(pole(i), pole(i + 1)));
  }
  WireBench b;
  const Collection before = b.of(pairs, {0.9});
  std::array<double, 3> moved = pole(4);
  moved[1] += 2;
  pairs.rows[3] = pair_at(pole(3), moved);
  pairs.rows[4] = pair_at(moved, pole(5));
  const Collection &after = b.of(pairs, {0.9});
  UT_CHECK(before.ids()->hash() == after.ids()->hash() && before.draw_keys()->hash() == after.draw_keys()->hash());
  for (int i = 0; i < 9; i++) {
    const bool same =
        prototype_in(*before.find(kPrototypeColumn), i).hash() ==
            prototype_in(*after.find(kPrototypeColumn), i).hash() &&
        frame_text(frame_in(*before.find(kFrameColumn), i)) == frame_text(frame_in(*after.find(kFrameColumn), i));
    UT_CHECK(same == (i != 3 && i != 4));
  }
}

/* ---- The sag ---- */

void test_of_span()
{
  WireBench b;
  PairTable pairs;
  for (const double span : {40.0, 80.0, 20.0, 1.0, 0.01, 8000.0}) {
    pairs.rows.push_back(pair_at({0, 0, 0}, {span, 0, 0}));
  }
  const Collection &wires = b.of(pairs, {0.5, 0.01, 40});
  const double wanted[] = {0.5, 2, 0.125, 0.001, 0.001, 8000};
  for (int i = 0; i < 6; i++) {
    UT_CHECK(near(sag_of(WireShape(body_of(wires, i))), std::round(wanted[i] / kStep) * kStep, 1e-6));
  }
  /* a sloping span counts with its whole length, 50 m */
  const Collection &slope = b.of({{pair_at({0, 0, 0}, {30, 0, 40})}}, {0.5, 0.01, 50});
  UT_CHECK(near(sag_of(WireShape(body_of(slope, 0))), 0.5, 1e-6));
}

void test_refusals()
{
  WireBench b;
  const PairTable one = {{pair_at({0, 0, 0}, {40, 0, 0})}};
  const auto refuses = [&](std::array<double, 3> from, std::array<double, 3> to, const Hung &w, const char *part) {
    return b.refuses({{pair_at({0, 0, 0}, {40, 0, 0}), pair_at(from, to)}}, w, part);
  };
  UT_CHECK(b.refuses(one, {1, 0}, "wire.span: radius is 0, but has to be above 0"));
  UT_CHECK(b.refuses(one, {1, -0.01}, "wire.span: radius is -0.01, but has to be above 0"));
  UT_CHECK(b.refuses(one, {0.0009}, "wire.span: sag is 9e-04, but has to be at least 0.001 m"));
  UT_CHECK(b.refuses(one, {1, 0.01, 0.005}, "wire.span: of_span is 0.005, but has to be 0 or from 0.01 to 8000 m"));
  UT_CHECK(b.refuses(one, {1, 0.01, -40}, "wire.span: of_span is -40, but has to be 0 or from 0.01 to 8000 m"));
  UT_CHECK(b.refuses(one, {41, 0.01, 40}, "wire.span: sag is 41 m, which is more than of_span, 40 m"));
  /* the message names the row */
  UT_CHECK(refuses({0, 0, 0}, {40, 0, 0}, {40.1}, "wire.span: row 0 (id "));
  UT_CHECK(refuses({0, 0, 0}, {30, 0, 0}, {30.5}, "): its span is 30 m, which is less than the sag, 30.5 m"));
  UT_CHECK(refuses({0, 0, 0}, {30, 0, 0}, {30.5}, "wire.span: row 1 (id "));
  UT_CHECK(
      refuses({0, 0, 0}, {0, 0.0078125, 5}, {1}, "): its ends are 0.0078125 m apart in plan, which is less than 1 cm"));
  UT_CHECK(refuses({1, 1, 1}, {1, 1, 1}, {1}, "): its ends are 0 m apart in plan, which is less than 1 cm"));
  for (const double far : {8000.5, 1e9, 1e300}) {
    UT_CHECK(refuses({0, 0, 0}, {far, 0, 0}, {1}, "): its ends are more than 8000 m apart"));
    UT_CHECK(refuses({0, 0, 0}, {1, 0, far}, {1}, "): its ends are more than 8000 m apart"));
  }
  UT_CHECK(refuses({0, 0, 0}, {6000, 0, 6000}, {1}, "): its ends are more than 8000 m apart"));
  UT_CHECK(b.refuses({{pair_at({0, 0, 0}, {10, 0, -6000})}}, {6000}, "): it would hang down to 9"));
  UT_CHECK(b.refuses({{pair_at({0, 0, 0}, {10, 0, -6000})}}, {6000},
                     " m below its first end, but a body only has room for 8192 m"));
  UT_CHECK(b.refuses(
      {{pair_at({0, 0, 0}, {0.01, 0, 7999})}}, {7999},
      "): a wire can't hang there: it is so steep, with so much sag, that its points can't be calculated to 1 mm"));

  /* the limits themselves are allowed */
  b.of({{pair_at({0, 0, 0}, {40, 0, 0}), pair_at({0, 0, 0}, {0, -40, 0})}}, {40});
  b.of({{pair_at({0, 0, 0}, {0.01, 0, 0}), pair_at({0, 0, 0}, {8000, 0, 0})}}, {0.001});
  /* rounded to steps, the sag is longer here than the line between the rounded ends */
  b.of({{pair_at({0, 0, 0}, {800.49 * kStep, 0, 600.49 * kStep})}}, {1000.68 * kStep});
  /* no pairs, no wires */
  UT_CHECK(b.of({}, {1}).size() == 0);

  const auto without = [](Collection &rows) { rows.remove("to_frame"); };
  UT_CHECK(b.refuses({one.rows, without}, {1}, "wire.span: pairs has no column \"to_frame\""));
  const auto wrong = [](Collection &rows) {
    CellsBuilder names(CellType::String, rows.size());
    names.add_text("x");
    string why;
    rows.set("to_frame", names.finish(why));
  };
  UT_CHECK(b.refuses({one.rows, wrong}, {1}, "to_frame"));
  const auto no_frame = [](Collection &rows) { rows.remove("frame"); };
  UT_CHECK(b.refuses({one.rows, no_frame}, {1}, "frame"));

  OpTable empty;
  string why;
  UT_CHECK(!shape::add_wire_ops(empty, why));
  UT_CHECK(is_text(why.c_str(), "wires need the types coll, frame, proto and body in the table first"));
}

/* ---- Lines of poles ---- */

const std::vector<ConnectorEntry> kWireConnectors = {{"left", "wire", {0, 1.2, 9}},
                                                     {"top", "wire", {0, 0, 9}, {0, 1, 0}, {1, 0, 0}},
                                                     {"right", "wire", {0, -1.2, 9}},
                                                     {"base", "base", {0, 0, 0}}};
struct Line {
  std::string poles, pairs;
};
/* Poles on the stations of a path, and a row for each pair of connectors, as a power line has them. */
Line add_line(DefMaker &d, const Asked &a)
{
  const std::string stations = add_path_stations(d, add_path(d, a.points, a.closed), a);
  const std::string post =
      add_finish(d, add_revolve(d, {{"foot", 0, 0}, {"low", 0.15, 0}, {"high", 0.1, 9}, {"tip", 0, 9}}, 6));
  const std::string part =
      d.add("proto.make.body", {{"content", post}, {"connectors", connector_list(kWireConnectors, wire_table())}});
  Line line;
  line.poles = add_instances(d, stations, part);
  const std::string all = add_filter(d, add_connectors(d, line.poles), kConnectorKindColumn, "wire");
  line.pairs = d.add("attr.join", {{"items", add_linked(d, all)}, {"from", all}, {"by", "next"}, {"prefix", "to_"}});
  return line;
}
const PathPoints kCorner = {{"a", 0, 0, 0}, {"b", 80, 0, 2}, {"c", 160, 60, 6}};

std::string columns_of(const Collection &items)
{
  std::string out;
  for (const Collection::Column &c : items.columns()) {
    out += (out.empty() ? "" : " ") + std::string(c.name.c_str());
  }
  return out;
}

/* What stays of the columns, and where `next` goes. */
void test_line()
{
  for (const bool closed : {false, true}) {
    DefMaker d(wire_table(), "d1");
    const Line line = add_line(d, {kCorner, 40, true, closed});
    const std::string wires = add_span(d, line.pairs, {0.9});
    const std::string left = add_span(d, add_filter(d, line.pairs, kConnectorColumn, "left"), {0.9});
    const std::string flags =
        d.add("column.compare", {{"a", get_column(d, line.pairs, "number")}, {"op", "equal"}, {"number", number(1)}});
    const std::string one = d.add("filter", {{"items", line.pairs}, {"flags", flags}});
    const std::string some = add_span(d, other_output(one, "rest"), {0.9});
    for (const std::string &made : {line.poles, line.pairs, wires, left, some}) {
      d.out("coll", made);
    }
    WireBench b({&d});
    b.run_ok();
    const int poles = b.coll(0).size(), spans = closed ? poles : poles - 1;
    const Collection &pairs = b.coll(1), &made = b.coll(2);
    UT_CHECK(pairs.size() == 3 * spans && made.size() == 3 * spans && b.coll(3).size() == spans);
    UT_CHECK(is_text(columns_of(made), "corner distance frame is_last next number prototype"));
    for (const char *gone : {"mirrored", "connector", "connector_of", "connector_kind", "to_frame", "to_next"}) {
      UT_CHECK(!made.find(gone) && (pairs.find(gone) || !strcmp(gone, "mirrored")));
    }
    const Placements items = placements_of(made, PlacementRows::Instances), ends = placements_of(pairs);
    double worst = 0;
    for (int i = 0; i < made.size(); i++) {
      worst = std::max(worst, miss_of(items, i, frame_in(*pairs.find("to_frame"), i).at));
      const Frame at = items.frame(i), wanted = ends.frame(i);
      UT_CHECK(at.at[0] == wanted.at[0] && at.at[1] == wanted.at[1] && at.at[2] == wanted.at[2]);
      UT_CHECK(made.find("number")->whole(i) == pairs.find("number")->whole(i));
    }
    UT_CHECK(worst < 1e-4);

    /* the wire after each one hangs from the same connector */
    const auto next_of = [](const Collection &c, int row) {
      const PersistentId id = (*c.find("next")->refs())[row];
      return id == PersistentId() ? -1 : c.ids()->all().index_of(id);
    };
    for (int i = 0; i < made.size(); i++) {
      const int next = next_of(made, i);
      const bool last = !closed && made.find("number")->whole(i) == poles - 2;
      UT_CHECK((next < 0) == last);
      if (next >= 0) {
        UT_CHECK(pairs.find(kConnectorColumn)->text(next) == pairs.find(kConnectorColumn)->text(i));
        UT_CHECK(made.find("number")->whole(next) == (made.find("number")->whole(i) + 1) % poles);
      }
    }
    /* without the wires from pole 1, those from pole 0 have no next one */
    const Collection &rest = b.coll(4);
    UT_CHECK(rest.size() == made.size() - 3);
    for (int i = 0; i < rest.size(); i++) {
      const int64_t at = rest.find("number")->whole(i);
      UT_CHECK(((*rest.find("next")->refs())[i] == PersistentId()) == (at == 0 || (!closed && at == poles - 2)));
    }
  }
}

/* Wires from the origin of each arm to that of the next. The arms are on joints, so the pairs have the nine columns of
 * an attachment, and a wire has none of them. */
void test_jointed_parts()
{
  DefMaker d(wire_table(), "d1");
  const std::string poles = add_line(d, {kCorner, 40, true}).poles;
  const std::string bar = add_finish(d, add_revolve(d, {{"foot", 0, 0}, {"low", 0.05, 0}, {"end", 0, 1}}, 6));
  const std::string arm =
      d.add("proto.make.body",
            {{"content", bar}, {"connectors", connector_list({{"base", "base", {0, 0, 0}}}, wire_table())}});
  const std::string arms = add_joint(d, add_instances(d, add_connectors(d, poles, "top"), arm), poles, "base", 30,
                                     {{"name", text_value("left")}});
  const std::string pairs =
      d.add("attr.join", {{"items", add_linked(d, arms)}, {"from", arms}, {"by", "next"}, {"prefix", "to_"}});
  const std::string wires = add_span(d, pairs, {0.5});
  d.out("coll", pairs);
  d.out("coll", wires);
  /* reading them as placements finds no joint without its attachment */
  d.out("coll", add_move(d, wires, d.add("frame.make", {{"at", vector_value(1, 0, 0)}})));
  WireBench b({&d});
  b.run_ok();
  for (const char *name : {"attached_to", "attached_connector", "mate_connector", "mate_offset", "mate", "mate_value",
                           "mate_min", "mate_max", "mate_name"})
  {
    UT_CHECK(b.coll(0).find(name) && !b.coll(1).find(name));
  }
  UT_CHECK(is_text(columns_of(b.coll(1)), "corner distance frame is_last next number prototype"));
}

/* Refs to other tables stay, also in a user's column, and refs to pairs become the wires. */
void test_refs()
{
  WireBench b;
  PairTable pairs = {
      {pair_at({0, 0, 0}, {40, 0, 0}), pair_at({40, 0, 0}, {80, 0, 0}), pair_at({80, 0, 0}, {99, 0, 0})}};
  PersistentId other;
  pairs.change = [&other](Collection &rows) {
    other = test_id("another table");
    CellsBuilder on(CellType::Ref, 3), next(CellType::Ref, 3);
    for (const PersistentId &id : {(*rows.ids())[2], other, PersistentId()}) {
      on.add_ref(id);
      next.add_ref(id);
    }
    string why;
    rows.set("road", on.finish(why));
    rows.set("next", next.finish(why));
  };
  const Collection &wires = b.of(pairs, {1});
  UT_CHECK(is_text(refs_text(wires, "road", wires), "ref 2 ? -") &&
           is_text(refs_text(wires, "next", wires), "ref 2 - -"));
  UT_CHECK((*wires.find("road")->refs())[1] == other);
}

/* The size of a pole isn't that of its wires. */
void test_sizes()
{
  WireBench b;
  PairTable pairs = {{pair_at({0, 0, 0}, {40, 0, 0}), pair_at({40, 0, 0}, {80, 0, 0})}};
  const Hash128 plain = b.of(pairs, {1}).find(kFrameColumn)->hash();
  pairs.change = [](Collection &rows) {
    string why;
    for (const char *name : {"scale", "to_scale", "tension"}) {
      CellsBuilder sizes(CellType::Float, 2);
      sizes.add_float(2);
      sizes.add_float(0.5);
      rows.set(name, sizes.finish(why));
    }
  };
  const Collection &wires = b.of(pairs, {1});
  UT_CHECK(is_text(columns_of(wires), "frame prototype tension") && wires.find(kFrameColumn)->hash() == plain);
}

/* ---- In a body ---- */

/* The body of a fan of wires with and without a shape's faces, at two depths of groups. */
struct Fan : WireBench {
  explicit Fan(int count) : WireBench(std::vector<const DefMaker *>())
  {
    body_makers() = {[count] { return fan_of_wires(count); }};
    DefMaker d(*table, "d1");
    d.out("body", d.add("test.body", {}));
    use_two_depths(*this, d, {"body"});
    run_ok();
  }
};

std::string wires_text(const Body &body)
{
  BodyParts parts;
  UT_CHECK(shape::parts_of(body, parts));
  std::map<std::string, std::string> lines; /* the rows of a complex are in the order of ids */
  for (const BodyParts::Wire &w : parts.wires) {
    string key, line;
    append_hash(key, w.draw_key);
    append_float(line, w.catenary);
    append(line, " ");
    append_float(line, w.radius);
    append(line, " ");
    append(line, parts.materials[w.material]);
    for (const uint32_t end : {w.from, w.to}) {
      append(line, " ");
      append_float(line, geom::to_double3<geom::Lattice>(parts.vertices[end].at)[0] * kStep);
    }
    lines[key.c_str()] = line.c_str();
  }
  std::string out;
  for (const auto &[key, line] : lines) {
    out += line + "\n";
  }
  return out;
}

void test_saved()
{
  const SavedForm form(shape::kBodyType, wire_table());
  for (const int count : {1, 5}) {
    const Fan b(count);
    const Body &body = b.body(0);
    UT_CHECK(passes_full_check(body) && passes_full_check(b.body(1)));
    UT_CHECK(int(body.k.edges.live_count()) == count && !(b.r.outputs[0].hash() == b.r.outputs[1].hash()));
    UT_CHECK(is_text(wires_text(body), wires_text(b.body(1)).c_str()));
    const int changed = form.check(body, 1);
    UT_CHECK(changed > 0);
    form.check_rename(body);
    string why;
    const ObjectPtr read = form.read(form.bytes(body), why);
    UT_CHECK(read && is_text(wires_text(static_cast<const Body &>(*read)), wires_text(body).c_str()));
    IdList ids;
    form.fns.ids(body, ids);
    UT_CHECK(int(ids.elements.size()) == 2 * count + 1 && ids.mentions.size() == 0);
  }
}

/* Complexes with a correct hash that no op writes. */
void test_damaged()
{
  const SavedForm form(shape::kBodyType, wire_table());
  const Fan b(2);
  const auto changed = [&](const std::function<void(topo::Complex<geom::Lattice> &)> &change, const char *part) {
    Body other = b.body(0);
    change(other.k);
    return form.refuses(other, part);
  };
  constexpr const char *kNoWire = "or with an edge without faces that isn't a wire";
  constexpr const char *kOther = "a complex that body.finish doesn't make";
  constexpr const char *kValue = "a wire of a body has a wrong id, radius or name";
  UT_CHECK(changed([](auto &k) { k.edges.template get<".e.curve">().set(0, {}); }, kNoWire));
  for (const double radius : {0.0, -1.0, double(NAN), double(INFINITY)}) {
    UT_CHECK(changed([&](auto &k) { topo::attr::ensure<shape::WireRadius>(k.edges.group())->set(0, radius); }, kValue));
  }
  UT_CHECK(changed([](auto &k) { topo::attr::ensure<shape::WireMaterialName>(k.edges.group())->set(0, 9); }, kValue));
  UT_CHECK(changed([](auto &k) { topo::attr::ensure<shape::WireMaterialName>(k.edges.group())->set(0, 1); },
                   "nothing has one of them") ||
           changed([](auto &k) { topo::attr::ensure<shape::WireMaterialName>(k.edges.group())->set(1, 1); },
                   "nothing has one of them"));
  /* a range that isn't the whole curve, and a curve with other ends */
  UT_CHECK(changed([](auto &k) { k.edges.template get<".e.range">().set(0, litestl::math::double2(1, 5)); }, kOther));
  const auto moved = [](auto &k) {
    const auto *curve = k.geom.template try_get<curves::Catenary3Pool>(k.edges.template get<".e.curve">()[0]);
    curves::Catenary3 other;
    const double from[3] = {curve->A[0] + 1, curve->A[1], curve->A[2]};
    UT_CHECK(!curves::Catenary3::make(from, curve->B, curve->a, other));
    k.edges.template get<".e.curve">().set(
        0, k.geom.template intern<curves::Catenary3Pool>(curves::pool_id(curves::catenary3_kind()), other));
  };
  UT_CHECK(changed(moved, kOther));
}

/* What build_body() says about wires that can't be. */
void test_unbuildable()
{
  const auto refuses = [](const std::function<void(BodyParts &)> &change, const char *part) {
    BodyParts parts = fan_of_wires(2);
    change(parts);
    std::string why;
    const bool good = !built_body(std::move(parts), why) && why.find(part) != std::string::npos;
    if (!good) {
      fprintf(stderr, "  got: %s\n  wanted: %s\n", why.c_str(), part);
    }
    return good;
  };
  constexpr const char *kCurve = "a wire can't hang there: ";
  UT_CHECK(refuses([](BodyParts &p) { p.wires[1].catenary = 0; }, kCurve));
  UT_CHECK(refuses([](BodyParts &p) { p.wires[1].catenary = NAN; }, kCurve));
  UT_CHECK(refuses([](BodyParts &p) { p.wires[1].catenary = 1; }, kCurve));
  const auto steep = [](BodyParts &p) {
    p.vertices[1].at[2] = geom::Lattice(1 << 25);
    p.wires[0].catenary = 1e20;
  };
  UT_CHECK(refuses(steep, "it is so steep, with so much sag, that its points can't be calculated to 1 mm"));
  UT_CHECK(refuses([](BodyParts &p) { p.vertices[1].at = p.vertices[0].at; },
                   "a wire can't hang there: catenary3: anchors on one vertical line"));
  UT_CHECK(refuses([](BodyParts &p) { p.wires[1].to = p.wires[1].from; }, "the builder refuses it: DegenerateWire"));
  UT_CHECK(refuses([](BodyParts &p) { p.wires[1].id = p.wires[0].id; }, "the builder refuses it: DuplicateWireId"));
}

/* A wire beside a building, in one body. */
void test_with_faces()
{
  DefMaker d(wire_table(), "d1");
  const std::string shape = add_building(d, {kRectangle, equal_storeys(1, 3)});
  const std::string body = add_finish(d, shape);
  body_makers() = {[] { return BodyParts(); }};
  d.out("body", body);
  WireBench plain({&d});
  plain.run_ok();
  static ObjectPtr house;
  house = plain.r.outputs[0].shared_object();
  UT_CHECK(!topo::attr::find<shape::WireRadius>(plain.body(0).k.edges.group()));
  UT_CHECK(!topo::attr::find<shape::WireDrawKey>(plain.body(0).k.edges.group()));
  body_makers() = {[] {
    /* the op may only give ids that it made */
    const TypeFns &fns = SavedForm(shape::kBodyType, wire_table()).fns;
    IdList ids;
    fns.ids(*house, ids);
    IdMap made;
    for (const Vector<PersistentId> *some : {&ids.elements, &ids.mentions}) {
      for (const PersistentId &id : *some) {
        made.set(id, test_id("house", id));
      }
    }
    string why;
    const ObjectPtr mine = fns.rename(*house, made, why);
    BodyParts parts;
    UT_CHECK(shape::parts_of(static_cast<const Body &>(*mine), parts) && parts.wires.size() == 0);
    const BodyParts fan = fan_of_wires(2);
    const uint32_t first = uint32_t(parts.vertices.size()), names = uint32_t(parts.materials.size());
    for (const BodyParts::Vertex &v : fan.vertices) {
      parts.vertices.append(v);
    }
    for (BodyParts::Wire w : fan.wires) {
      w.from += first;
      w.to += first;
      w.material += names;
      parts.wires.append(w);
    }
    parts.materials.append(fan.materials[0]);
    parts.materials.append(fan.materials[1]);
    return parts;
  }};
  /* body.set_columns keeps the wires, and proto.make.body takes such a body */
  DefMaker e(wire_table(), "d1");
  const std::string made = e.add("test.body", {}), again = add_building(e, {kRectangle, equal_storeys(1, 3)});
  const std::string rows = e.add("shape.faces", {{"shape", again}});
  const TypeId names = wire_table().find_type(kColumnNameType);
  ListBuilder none(wire_table().type(names)->list);
  const Value nothing = list_value(names, none.finish());
  e.out("body", made);
  e.out("body", e.add("body.set_columns",
                      {{"body", made},
                       {"faces", e.add("filter", {{"items", rows},
                                                  {"flags", e.add("column.is", {{"a", get_column(e, rows, "class")},
                                                                                {"text", text_value("nothing")}})}})},
                       {"columns", nothing}}));
  const std::string part = e.add("proto.make.body", {{"content", made}});
  e.out("coll", e.add("place.set", {{"prototype", part}, {"frame", e.add("frame.make", {})}}));
  WireBench b({&e});
  b.run_ok();
  UT_CHECK(passes_full_check(b.body(0)) && b.body(0).k.faces.live_count() == 6);
  UT_CHECK(is_text(wires_text(b.body(0)), wires_text(body_of(b.coll(2), 0)).c_str()));
  UT_CHECK(b.r.outputs[0].hash() == b.r.outputs[1].hash());
  const SavedForm form(shape::kBodyType, wire_table());
  form.check(b.body(0), 41);
  form.check_rename(b.body(0));
}

/* Wires in a saved state, and in groups. */
void test_kept()
{
  DefMaker d(wire_table(), "d1");
  const std::string wires = add_span(d, add_line(d, {kCorner, 40, true}).pairs, {0.9});
  const std::string read = d.add("feedback.read.coll", {{"initial", wires}});
  d.add("feedback.write.coll", {{"pair", other_output(read, "pair")}, {"value", wires}});
  d.out("coll", wires);
  d.out("coll", read);
  WireBench b({&d});
  b.run_ok();
  const string saved = write_state(*b.table, b.state);
  State state;
  Error error;
  UT_CHECK(read_state(view(saved), *b.table, b.limits, state, error) && hash_state(state) == hash_state(b.state));
  UT_CHECK(good_size("a line with wires", measure(b)));

  DefMaker e(wire_table(), "d1");
  e.out("coll", add_span(e, add_line(e, {kCorner, 40, true}).pairs, {0.9}));
  WireBench deep(std::vector<const DefMaker *>{});
  use_two_depths(deep, e, {"coll"});
  deep.run_ok();
  const Collection &once = deep.coll(0), &twice = deep.coll(1);
  UT_CHECK(once.draw_keys()->hash() == twice.draw_keys()->hash() && !(once.ids()->hash() == twice.ids()->hash()));
  /* the ids inside are others, but not what hangs there */
  for (int i = 0; i < once.size(); i++) {
    UT_CHECK(is_text(wires_text(body_of(once, i)), wires_text(body_of(twice, i)).c_str()));
  }

  /* a table of many different wires */
  PairTable pairs;
  for (int i = 0; i < 200; i++) {
    pairs.rows.push_back(pair_at({0, 0, 0}, {30 + 0.1 * i, 0, 0}));
  }
  WireBench many;
  many.of(pairs, {0.9});
  UT_CHECK(good_size("different wires", measure(many)));
}

/* ---- Times, hashes, and a line to be drawn ---- */

void print_times()
{
  /* 3 alike is a line of three wires on uneven ground */
  for (const int alike : {3000, 3, 1}) {
    for (const int count : {100, 3000}) {
      PairTable pairs;
      for (int i = 0; i < count; i++) {
        pairs.rows.push_back(pair_at({40.0 * i, 0, 9}, {40.0 * i + 30 + 0.005 * (i / alike), 0, 9}));
      }
      pair_tables() = {pairs};
      OpTimer span("wire.span", wire_table());
      DefMaker d(span.table(), "d1");
      const std::string made = d.add("timed", {{"pairs", d.add("test.pairs", {})},
                                               {"sag", number(0.9)},
                                               {"radius", number(0.01)},
                                               {"of_span", number(0)},
                                               {"material", text_value("copper")}});
      d.out("coll", made);
      span.print(d, made,
                 (std::to_string(count) + ", " + std::to_string((count + alike - 1) / alike) + " kinds").c_str());
    }
  }
  const Fan b(1);
  topo::Complex<geom::Lattice> k = b.body(0).k;
  for (const bool all : {true, false}) {
    std::vector<double> times;
    for (int i = 0; i < 301; i++) {
      topo::RegionReport report;
      const auto start = OpTimer::Clock::now();
      UT_CHECK(all ? topo::build_regions_all_stages(k, report) : topo::build_regions(k, report));
      times.push_back(OpTimer::ms_since(start));
    }
    printf("  build_regions on one wire, %-18s %8.4f ms\n", all ? "all stages" : "with the shortcut",
           OpTimer::median(times));
  }
}

bool write_line(const char *path)
{
  DefMaker d(wire_table(), "d1");
  const Line line = add_line(d, {{{"a", 0, 0, 0}, {"b", 120, 0, 3.6}, {"c", 176.568542, 56.568542, 6}}, 40, true});
  d.out("coll", line.poles);
  d.out("coll", add_span(d, line.pairs, {0.9, 0.01, 0, "copper"}));
  WireBench b({&d});
  b.run_ok();
  FILE *out = fopen(path, "w");
  if (!out) {
    return false;
  }
  const auto point = [&](const double p[3]) { fprintf(out, "[%.9g, %.9g, %.9g]", p[0], p[1], p[2]); };
  const Placements wires = placements_of(b.coll(1), PlacementRows::Instances), poles = placements_of(b.coll(0));
  fprintf(out, "{\n\"wires\": [\n");
  for (int row = 0; row < wires.size(); row++) {
    const WireShape w(body_of(b.coll(1), row));
    fprintf(out, "%s{\"radius\": %.9g, \"points\": [", row > 0 ? ",\n" : "", w.radius);
    for (int i = 0; i <= 32; i++) {
      double own[3], p[3];
      w.at(i / 32.0, own);
      wires.matrix(row).point(own, p);
      fprintf(out, i > 0 ? ", " : "");
      point(p);
    }
    fprintf(out, "]}");
  }
  fprintf(out, "\n],\n\"poles\": [\n");
  for (int row = 0; row < poles.size(); row++) {
    const FrameMatrix m = poles.matrix(row);
    fprintf(out, "%s{", row > 0 ? ",\n" : "");
    const char *const names[] = {"at", "x", "y", "z"};
    for (int i = 0; i < 4; i++) {
      const int column = (i + 3) % 4;
      const double p[3] = {m.m[0][column], m.m[1][column], m.m[2][column]};
      fprintf(out, "%s\"%s\": ", i > 0 ? ", " : "", names[i]);
      point(p);
    }
    fprintf(out, "}");
  }
  fprintf(out, "\n]\n}\n");
  fclose(out);
  printf("%d poles, %d wires\n", poles.size(), wires.size());
  return true;
}

/* In the order of all_hashes(): a body with five wires, four tables of wires, a line of poles. */
const char *const kHashes[] = {
    "1567b731dce3d1fb7b8634b227643c92", "f77cdb881537f28e160327569a50889f", "6e47b92790079901b812c1497487bb11",
    "b081ad89ddbd564ecdac293cdda2be3d", "a08b0caeef550450eeaed8eb0b81da90", "bd0552f8e5256f523038faa8f6eb492f",
};
std::vector<std::string> all_hashes()
{
  std::vector<std::string> out;
  const auto add = [&](const Hash128 &h) {
    string text;
    append_hash(text, h);
    out.push_back(text.c_str());
  };
  add(Fan(5).r.outputs[0].hash());
  WireBench b;
  const PairTable pairs = {{pair_at({1, 2, 3}, {40, 7, 9}), pair_at({0, 0, 0}, {0.01, 0, 0}),
                            pair_at({0, 0, 0}, {-4000, 3000, 2000}), pair_at({0, 0, 0}, {1, 0, 7000}),
                            pair_at({0, 0, 0}, {40, 0, 0})}};
  for (const Hung &w : {Hung{0.001}, Hung{0.01}, Hung{0.5, 0.02, 40, "copper"}, Hung{40, 0.02, 40}}) {
    b.of(pairs, w);
    add(b.r.outputs[1].hash());
  }
  DefMaker d(wire_table(), "d1");
  d.out("coll", add_span(d, add_line(d, {kCorner, 40, true}).pairs, {0.9}));
  WireBench line({&d});
  line.run_ok();
  add(line.r.outputs[0].hash());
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

} // namespace

int main(int argc, char **argv)
{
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
  if (argc == 3 && !strcmp(argv[1], "--line")) {
    UT_CHECK(write_line(argv[2]));
    return ut_test_end();
  }
  test_flat();
  test_curves();
  test_shared();
  test_many_directions();
  test_moved();
  test_of_span();
  test_refusals();
  test_line();
  test_jointed_parts();
  test_refs();
  test_sizes();
  test_saved();
  test_damaged();
  test_unbuildable();
  test_with_faces();
  test_kept();
  test_hashes();
  return ut_test_end();
}
