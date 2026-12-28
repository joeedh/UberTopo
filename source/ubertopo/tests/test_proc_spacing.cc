/* proc/nodes/scatter: prune.spacing and the search behind it (docs/plans/2026-12-27-vegetation-stand/ops.md).
 *
 *   test_proc_spacing --hashes   prints the hashes that every compiler has to give, after a change
 *   test_proc_spacing --times    measures the op with 444,000 rows and more, and the search with hostile circles
 *   test_proc_spacing --reach    prints how far from a cut plants change */

#include "support/proc_op_times.h"
#include "support/scatter_bench.h"

#include "ubertopo/proc/nodes/scatter/spacing.h"

#include "litestl/util/rng.h"

#include <cmath>
#include <cstring>
#include <random>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Circles = std::vector<Circle>;
constexpr int64_t kNoLimit = INT64_MAX;

/* The same numbers with every library. */
struct Dice {
  std::mt19937_64 engine;
  explicit Dice(uint64_t seed) : engine(seed) {}
  double from(double low, double high)
  {
    return low + double(engine() >> 11) * 0x1p-53 * (high - low);
  }
  int below(int n)
  {
    return int(engine() % uint64_t(n));
  }
};

/* ---- The search against all pairs ---- */

/* 1 for each that stays. Every circle is compared with all that stay. */
std::vector<uint8_t> plain(const Circles &circles)
{
  std::vector<uint8_t> out;
  Circles kept;
  for (const Circle &c : circles) {
    const bool stays = std::none_of(kept.begin(), kept.end(), [&](const Circle &k) { return too_close(k, c); });
    out.push_back(stays);
    if (stays) {
      kept.push_back(c);
    }
  }
  return out;
}
std::vector<uint8_t> searched(const Circles &circles, int64_t most_steps = kNoLimit)
{
  Vector<uint8_t, 1> stays;
  UT_CHECK(keep_spaced(std::span(circles.data(), circles.size()), most_steps, stays));
  return std::vector<uint8_t>(stays.data(), stays.data() + stays.size());
}

/* Kinds of circles, the strongest first. */
struct Kind {
  const char *name;
  /* Of about 1 unit of length for each circle, so that some stay and some go. */
  std::function<Circle(Dice &, int i, double side)> make;
};
const std::vector<Kind> &kinds()
{
  static const std::vector<Kind> all = {
      {"equal radii", [](Dice &d, int, double side) { return Circle{d.from(0, side), d.from(0, side), 0.6}; }},
      {"mixed radii", [](Dice &d, int, double side) {
         return Circle{d.from(0, side), d.from(0, side), d.from(0.2, 1.2)};
       }},
      {"few large ones among many small ones",
       [](Dice &d, int, double side) {
         return Circle{d.from(0, side), d.from(0, side), d.below(100) ? d.from(0.1, 0.5) : side * d.from(0.02, 0.15)};
       }},
      {"radii from a millionth to a thousand",
       [](Dice &d, int, double side) {
         return Circle{d.from(0, side), d.from(0, side), std::pow(10, d.from(-6, 3))};
       }},
      {"large ones first",
       [](Dice &d, int i, double side) {
         return Circle{d.from(0, side), d.from(0, side), 0.1 * side / (i + 1) + 0.01};
       }},
      {"clusters",
       [](Dice &d, int, double side) {
         const int at = d.below(5);
         const double wide = std::pow(10, -at);
         return Circle{at * side + d.from(0, wide), at * at * side + d.from(0, wide), d.from(0, 0.1) * wide};
       }},
      {"on a line", [](Dice &d, int, double side) { return Circle{7, d.from(-side * side, 0), d.from(0.1, 1)}; }},
      {"on a slanted line",
       [](Dice &d, int, double side) {
         const double at = d.from(0, side * side);
         return Circle{at, -3 * at, d.from(0.1, 1)};
       }},
      {"far from the origin",
       [](Dice &d, int, double side) {
         return Circle{6e7 + d.from(0, side), -6e7 + d.from(0, side), d.from(0.2, 1)};
       }},
      {"so far that places are 8 apart",
       [](Dice &d, int, double side) {
         return Circle{0x1p56 + 16.0 * d.below(int(side)), 0x1p56 + 16.0 * d.below(int(side)), d.from(1, 40)};
       }},
      {"on a grid, touching",
       [](Dice &d, int, double side) {
         return Circle{0.3 * d.below(int(side)), 0.3 * d.below(int(side)), 0.15 * (1 + d.below(3))};
       }},
      {"in one place", [](Dice &d, int, double) { return Circle{3, 4, double(d.below(2))}; }},
      {"without radii", [](Dice &d, int, double side) {
         return Circle{double(d.below(int(side))), double(d.below(int(side))), 0};
       }},
      {"some without radii",
       [](Dice &d, int, double side) {
         return Circle{double(d.below(int(side))), double(d.below(int(side))), d.below(3) ? 0 : d.from(0, 2)};
       }},
      {"tiny", [](Dice &d, int, double side) {
         return Circle{1e-200 * d.from(0, side), 1e-200 * d.from(0, side), 1e-200 * d.from(0, 1)};
       }},
      {"huge", [](Dice &d, int, double side) {
         return Circle{1e300 * d.from(0, side), 1e300 * d.from(0, side), 1e300 * d.from(0, 1)};
       }},
  };
  return all;
}
Circles make(const Kind &kind, int count, uint64_t seed)
{
  Dice dice(seed);
  Circles out;
  const double side = std::max(1.0, std::ceil(std::sqrt(double(count))));
  for (int i = 0; i < count; i++) {
    out.push_back(kind.make(dice, i, side));
  }
  return out;
}

/* S6 of proof.md, with a formula of its own: no two that stay are too close, and each that went has a stronger one that
 * stays and is too close. */
bool is_right(const Circles &circles, const std::vector<uint8_t> &stays)
{
  const auto gap = [](const Circle &a, const Circle &b) {
    const double sum = a.radius + b.radius;
    return std::hypot(a.x - b.x, a.y - b.y) / sum;
  };
  for (size_t i = 0; i < circles.size(); i++) {
    bool blocked = false;
    for (size_t k = 0; k < i; k++) {
      if (stays[k]) {
        const double part = gap(circles[i], circles[k]); /* NaN for two in one place without a radius */
        if (stays[i] && part < 1 - 1.001e-6) {
          return false;
        }
        blocked = blocked || part < 1 - 0.999e-6;
      }
    }
    if (!stays[i] && !blocked) {
      return false;
    }
  }
  return true;
}

void test_against_all_pairs()
{
  for (const Kind &kind : kinds()) {
    int stay = 0, all = 0;
    for (uint64_t seed = 0; seed < 40; seed++) {
      const Circles circles = make(kind, seed < 20 ? int(seed) : 60 * int(seed) - 1100, seed);
      const std::vector<uint8_t> got = searched(circles);
      const bool same = got == plain(circles), right = is_right(circles, got);
      if (!same || !right) {
        fprintf(stderr, "%s, seed %d: %s\n", kind.name, int(seed), same ? "a rule is broken" : "differs from all pairs");
        UT_CHECK(false);
        break;
      }
      stay += int(std::count(got.begin(), got.end(), 1));
      all += int(got.size());
    }
    /* so that both answers are tested */
    UT_CHECK(stay > 0 && (stay < all || !strcmp(kind.name, "without radii")));
  }
}

/* Few steps for each circle, whatever they look like. This counts and needs no clock. */
void test_steps()
{
  std::vector<Kind> all = kinds();
  all.push_back({"without radii, in one place", [](Dice &, int, double) { return Circle{5, 5, 0}; }});
  for (const Kind &kind : all) {
    const Circles circles = make(kind, 40000, 7);
    Vector<uint8_t, 1> stays;
    if (!keep_spaced(std::span(circles.data(), circles.size()), 30 * 40000, stays)) {
      fprintf(stderr, "%s: too many steps\n", kind.name);
      UT_CHECK(false);
    }
  }
}

/* Small circles on a ring, and then large ones round its middle, which only the last of the small ones is close to. */
Circles ring(int count)
{
  Circles out;
  const double radius = count;
  for (int i = 0; i < count; i++) {
    const double angle = 6.283185307179586 * i / count;
    out.push_back({(radius + 1.5) * std::cos(angle), (radius + 1.5) * std::sin(angle), 1});
  }
  out.push_back({-radius + 3, 0, 1});
  for (int i = 0; i < count; i++) {
    out.push_back({0.1 * i / count, 0, radius});
  }
  return out;
}

void test_limit()
{
  const Circles circles = ring(1000);
  Vector<uint8_t, 1> stays;
  UT_CHECK(!keep_spaced(std::span(circles.data(), circles.size()), 100000, stays));
  UT_CHECK(searched(circles) == plain(circles));
  UT_CHECK(!keep_spaced(std::span(circles.data(), 1), 0, stays));
  UT_CHECK(keep_spaced(std::span<const Circle>(), 0, stays) && stays.size() == 0);
}

void test_too_close()
{
  /* the same in both directions, and for circles that only touch: 3, 4 and 5 are exact, the others are rounded */
  UT_CHECK(!too_close({0, 0, 2}, {3, 4, 3}) && !too_close({3, 4, 3}, {0, 0, 2}));
  UT_CHECK(too_close({0, 0, 2.0001}, {3, 4, 3}) && !too_close({0, 0, 1.9999}, {3, 4, 3}));
  int rounded_down = 0;
  for (int i = 1; i < 2000; i++) {
    const Circle a{0.3 * i, 1e6, 0.15}, b{0.3 * (i + 1), 1e6, 0.15};
    rounded_down += b.x - a.x < 0.15 + 0.15;
    UT_CHECK(!too_close(a, b) && !too_close(b, a));
  }
  UT_CHECK(rounded_down > 100);
  UT_CHECK(!too_close({1, 1, 0}, {1, 1, 0}) && too_close({1, 1, 0}, {1, 1, 1e-300}) && too_close({1, 1, 1}, {1, 1, 0}));
  UT_CHECK(!too_close({0, 0, 1}, {1, 0, 0}) && too_close({0, 0, 1}, {0.999, 0, 0}));
  Dice d(3);
  for (int i = 0; i < 100000; i++) {
    /* near the limit, in all directions */
    const double angle = d.from(0, 7), r = d.from(0, 3), s = d.from(0, 3), away = (r + s) * (1 + d.from(-2e-6, 0));
    const Circle a{d.from(-1000, 1000), d.from(-1000, 1000), r};
    const Circle b{a.x + away * std::cos(angle), a.y + away * std::sin(angle), s};
    UT_CHECK(too_close(a, b) == too_close(b, a));
  }
}

/* ---- The op ---- */

struct Plant {
  int64_t key;
  double x, y, radius, priority;
};
using Plants = std::vector<Plant>;

/* More rows than a list may have. The priority goes down from row to row. */
Circles given_circles;
/* Each two rows have one draw key, and the rows are given from the last to the first if the input isn't 0. */
bool given_twins = false;
void give_circles(OpCall &call)
{
  const int count = int(given_circles.size());
  const bool turned = call.input(0).value().i != 0;
  Rows rows(count);
  CellsBuilder frames(CellType::Frame, count), radii(CellType::Float, count), priority(CellType::Float, count);
  for (int row = 0; row < count; row++) {
    const int i = turned ? count - 1 - row : row;
    rows.add(call.make_id(i), ident::derive(ident::tag::TestOnly, given_twins ? i / 2 : i));
    Frame f;
    f.at[0] = given_circles[size_t(i)].x;
    f.at[1] = given_circles[size_t(i)].y;
    add_frame(frames, f);
    radii.add_float(given_circles[size_t(i)].radius);
    priority.add_float(-i);
  }
  string why;
  Collection out(std::move(rows));
  out.set("frame", frames.finish(why));
  out.set("radius", radii.finish(why));
  out.set("priority", priority.finish(why));
  call.give(0, make_object(std::move(out)));
}

const OpTable &spacing_table()
{
  static const OpTable table = [] {
    OpTable t = scatter_table();
    ListDef plant;
    plant.name = "plant";
    plant.key = "key";
    plant.fields.append(FieldDef{"key", kInt, Value()});
    plant.fields.append(FieldDef{"at", kVec3, Value()});
    plant.fields.append(FieldDef{"radius", kFloat, Value()});
    plant.fields.append(FieldDef{"priority", kFloat, Value()});
    string why;
    const TypeId plants = t.add_list(plant, why);
    UT_CHECK(plants >= 0 && add_list_rows(t, plants, why) >= 0);
    OpDef many;
    many.name = "x.circles";
    many.inputs.append(InputDef{"turned", kInt, false, Value()});
    many.outputs.append(OutputDef{"items", t.find_type(kCollType)});
    many.fn = give_circles;
    many.tier = OpTier::Exact;
    UT_CHECK(t.add_op(std::move(many), why) >= 0);
    return t;
  }();
  return table;
}

/* A node for the rows and one for the op, whose numbers stay, so that ids can be compared. */
struct Spacing : ScatterBench {
  enum Given { kNone = 0, kGiveRadii = 1, kGivePriority = 2, kTurned = 4, kKeyAsPriority = 8 };
  Spacing(const Plants &plants, int given, double radius = 1, int64_t seed = 1) : ScatterBench(spacing_table())
  {
    DefMaker d(*table, "d1");
    const TypeId type = table->find_type("plant");
    ListBuilder b(table->type(type)->list);
    for (const Plant &p : plants) {
      /* heights that differ, as distances are level */
      const Value v[4] = {whole(p.key), vector_value(p.x, p.y, double(p.key % 7) * 100), number(p.radius),
                          number(p.priority)};
      b.append(v);
    }
    const std::string rows = d.add("plant.rows", {{"items", list_value(type, b.finish())}});
    const std::string items = set_column(d, rows, "frame", d.add("column.frame", {{"at", get_column(d, rows, "at")}}));
    const auto column = [&](const char *name) {
      const std::string values = get_column(d, items, name);
      return given & kTurned ? d.add("x.turn", {{"items", values}}) : values;
    };
    std::map<std::string, From> inputs = {{"items", items}, {"radius", number(radius)}, {"seed", whole(seed)}};
    if (given & kGiveRadii) {
      inputs.insert({"radii", column("radius")});
    }
    if (given & (kGivePriority | kKeyAsPriority)) {
      inputs.insert({"priority", column(given & kKeyAsPriority ? "key" : "priority")});
    }
    const std::string match = d.add("prune.spacing", inputs);
    d.out("coll", match);
    d.out("coll", other_output(match, "rest"));
    d.out("coll", items);
    use_defs(*this, {&d});
  }
  /* The keys of the rows of an output. */
  std::vector<int64_t> keys(int output) const
  {
    const Cells &cells = *coll(output).find("key");
    std::vector<int64_t> out;
    for (int row = 0; row < cells.size(); row++) {
      out.push_back(cells.whole(row));
    }
    return out;
  }
};

/* What the op has to give, from its input and without its code. */
struct Wanted {
  Vector<int, 1> sides[2];
};
Wanted wanted(const Collection &items, const std::vector<double> &radii, const std::vector<double> &priority)
{
  std::vector<int> order;
  for (int row = 0; row < items.size(); row++) {
    order.push_back(row);
  }
  std::sort(order.begin(), order.end(), [&](int a, int b) {
    return std::make_tuple(-priority[a], (*items.draw_keys())[a], (*items.ids())[a]) <
           std::make_tuple(-priority[b], (*items.draw_keys())[b], (*items.ids())[b]);
  });
  Circles circles;
  for (const int row : order) {
    circles.push_back({items.find("frame")->number(row, 0), items.find("frame")->number(row, 1), radii[row]});
  }
  const std::vector<uint8_t> stays = plain(circles);
  std::vector<int> side(order.size());
  for (size_t i = 0; i < order.size(); i++) {
    side[order[i]] = stays[i] ? 0 : 1;
  }
  Wanted out;
  for (int row = 0; row < items.size(); row++) {
    out.sides[side[row]].append(row);
  }
  return out;
}
/* The rows with their ids, draw keys and columns, in the order of the items. */
bool gives(const Spacing &b, const Wanted &w)
{
  bool same = true;
  for (int side = 0; side < 2; side++) {
    const Collection want = b.coll(2).some_rows(w.sides[side]);
    const Collection &got = b.coll(side);
    same = same && got.ids()->hash() == want.ids()->hash() && got.draw_keys()->hash() == want.draw_keys()->hash() &&
           got.columns().size() == want.columns().size();
    for (int i = 0; same && i < int(want.columns().size()); i++) {
      same = got.columns()[i].name == want.columns()[i].name &&
             got.columns()[i].cells->hash() == want.columns()[i].cells->hash();
    }
  }
  return same;
}

Plants random_plants(int count, uint64_t seed, double side)
{
  Dice d(seed);
  Plants out;
  for (int i = 0; i < count; i++) {
    /* from 1, as a row with the key 0 gets its draw key from its place in the list */
    out.push_back({i + 1, d.from(0, side), d.from(-side, 0), d.from(0.7, 5), double(d.below(4))});
  }
  return out;
}

void test_op()
{
  const Plants plants = random_plants(1200, 5, 120);
  for (const int given : {0, 1, 2, 3, 7, 9, 13}) {
    Spacing b(plants, given, 2.5, 4);
    b.run_ok();
    std::vector<double> radii, priority;
    for (int row = 0; row < b.coll(2).size(); row++) {
      radii.push_back(given & Spacing::kGiveRadii ? plants[row].radius : 2.5);
      if (given & Spacing::kKeyAsPriority) {
        priority.push_back(double(plants[row].key));
      }
      else if (given & Spacing::kGivePriority) {
        priority.push_back(plants[row].priority);
      }
      else {
        const litestl::rng::Stream stream(ident::derive(ident::tag::ProcDraw, "spacing", int64_t(4)));
        priority.push_back(stream.uniform(litestl::rng::Stream::element_of((*b.coll(2).draw_keys())[row])));
      }
    }
    UT_CHECK(gives(b, wanted(b.coll(2), radii, priority)));
    UT_CHECK(b.coll(0).size() > 50 && b.coll(1).size() > 200);

    /* the rows in other orders: the same ones stay */
    std::vector<int64_t> stay = b.keys(0);
    std::sort(stay.begin(), stay.end());
    Dice d(given);
    for (int round = 0; round < 3; round++) {
      Plants mixed(plants.rbegin(), plants.rend());
      if (round > 0) {
        std::shuffle(mixed.begin(), mixed.end(), d.engine);
      }
      Spacing other(mixed, given, 2.5, 4);
      other.run_ok();
      std::vector<int64_t> keys = other.keys(0);
      /* in the order of the rows */
      size_t at = 0;
      for (const Plant &p : mixed) {
        at += at < keys.size() && keys[at] == p.key;
      }
      UT_CHECK(at == keys.size());
      std::sort(keys.begin(), keys.end());
      UT_CHECK(keys == stay);
    }
  }
}

/* Rows with equal draw keys go by their ids. No op of the product gives such rows today. */
void test_twins()
{
  given_circles = make(kinds()[1], 2000, 3);
  for (size_t i = 0; i + 1 < given_circles.size(); i += 2) {
    given_circles[i + 1] = given_circles[i]; /* so that only one of the two can stay */
    given_circles[i + 1].x += 0.01;
  }
  given_twins = true;
  std::vector<PersistentId> stay[2];
  for (const int turned : {0, 1}) {
    DefMaker d(spacing_table(), "d1");
    const std::string items = d.add("x.circles", {{"turned", whole(0)}});
    d.out("coll", d.add("prune.spacing", {{"items", items}}));
    ScatterBench b(d, spacing_table());
    b.set("d1", std::stoi(items), whole(turned), ValueSlot::Kind::Input, 0); /* the same node, so the same ids */
    b.run_ok();
    for (const PersistentId &id : b.coll(0).ids()->all()) {
      stay[turned].push_back(id);
    }
    std::sort(stay[turned].begin(), stay[turned].end());
  }
  given_twins = false;
  UT_CHECK(stay[0].size() > 100 && stay[0] == stay[1]);
}

void test_seed()
{
  const Plants plants = random_plants(1000, 9, 100);
  const auto stay = [&](int given, int64_t seed) {
    Spacing b(plants, given, 3, seed);
    b.run_ok();
    return b.keys(0);
  };
  /* another seed changes the choice, but not if each row has a priority of its own */
  UT_CHECK(stay(0, 1) != stay(0, 2) && stay(1, 1) != stay(1, 2));
  UT_CHECK(stay(8, 1) == stay(8, 2));
  /* without a priority it doesn't go with the first draw of random.value, whose seed and stream are others */
  Plants same = plants;
  for (Plant &p : same) {
    p.priority = 3;
  }
  Spacing equal(same, 2, 3, 1);
  equal.run_ok();
  UT_CHECK(gives(equal, wanted(equal.coll(2), std::vector<double>(1000, 3.0), std::vector<double>(1000, 3.0))));
}

std::string error_of(const Plants &plants, int given, double radius = 1)
{
  Spacing b(plants, given, radius);
  return b.attempt() ? "" : b.r.error.describe().c_str();
}
bool has(const std::string &text, const char *part)
{
  if (text.find(part) == std::string::npos) {
    fprintf(stderr, "  got:    %s\n  wanted: %s\n", text.c_str(), part);
    return false;
  }
  return true;
}

void test_edges()
{
  const auto sizes = [](const Plants &plants, int given, double radius = 1) {
    Spacing b(plants, given, radius);
    b.run_ok();
    return std::make_pair(b.coll(0).size(), b.coll(1).size());
  };
  using Sizes = std::pair<int, int>;
  UT_CHECK(sizes({}, 3) == Sizes(0, 0) && sizes({}, 0) == Sizes(0, 0));
  UT_CHECK(sizes({{1, 5, 5, 2, 0}}, 3) == Sizes(1, 0));
  Plants heap;
  for (int i = 0; i < 5000; i++) {
    heap.push_back({i + 1, 12.5, -3, i == 77 ? 0.5 : 0.0, 1});
  }
  UT_CHECK(sizes(heap, 0) == Sizes(1, 4999));
  UT_CHECK(sizes(heap, 0, 0) == Sizes(5000, 0));
  /* one circle with a radius among them: it stays alone, or it goes */
  const Sizes one = sizes(heap, 1);
  UT_CHECK(one == Sizes(1, 4999) || one == Sizes(4999, 1));
  heap[77].priority = 2;
  UT_CHECK(sizes(heap, 3) == Sizes(1, 4999));
  heap[77].priority = 0;
  UT_CHECK(sizes(heap, 3) == Sizes(4999, 1));

  UT_CHECK(has(error_of({{1, 0, 0, 1, 0}}, 0, -0.5), "prune.spacing: radius has to be 0 or more"));
  /* radii replace it */
  UT_CHECK(sizes({{1, 0, 0, 1, 0}}, 1, -0.5) == Sizes(1, 0));
  const std::string negative = error_of({{1, 0, 0, 1, 0}, {2, 9, 0, -0.25, 0}}, 1);
  UT_CHECK(has(negative, "prune.spacing: row 1 (id ") && has(negative, ") has the negative radius -0.25"));
  UT_CHECK(!error_of({{1, 0, 0, 1, 0}}, 0, NAN).empty());

  /* no frame, a column of another type, and rows without a value */
  DefMaker bare(spacing_table(), "d1");
  const std::string rows = bare.add("point.rows", {{"items", point_list({{0, 0, ""}})}});
  bare.out("coll", bare.add("prune.spacing", {{"items", rows}}));
  UT_CHECK(ScatterBench(bare, spacing_table()).fails(ErrorCode::OpFailed, "\"frame\""));
  for (const char *input : {"radii", "priority"}) {
    DefMaker d(spacing_table(), "d1");
    const std::string rows = add_points(d, {{0, 0, "a"}, {5, 0, "b"}});
    d.out("coll", d.add("prune.spacing", {{"items", rows}, {input, get_column(d, rows, "text")}}));
    UT_CHECK(ScatterBench(d, spacing_table()).fails(ErrorCode::OpFailed, " is a column of string, not of int or float"));
    DefMaker e(spacing_table(), "d1");
    const std::string other = add_points(e, {{0, 0, "a"}}), more = add_points(e, {{0, 0, "a"}});
    const std::string numbers = e.add("random.value", {{"items", more}, {"name", "a"}});
    e.out("coll", e.add("prune.spacing", {{"items", other}, {input, numbers}}));
    UT_CHECK(ScatterBench(e, spacing_table())
                 .fails(ErrorCode::OpFailed, (std::string("of items has no value in ") + input).c_str()));
  }
}

void test_depths_and_table()
{
  DefMaker d(spacing_table(), "d1");
  std::vector<Point> points;
  Dice dice(2);
  for (int i = 0; i < 300; i++) {
    points.push_back({dice.from(0, 30), dice.from(0, 30), ""});
  }
  const std::string match = d.add("prune.spacing", {{"items", add_points(d, points)}, {"radius", number(1)}});
  d.out("coll", match);
  ScatterBench b(spacing_table());
  use_two_depths(b, d, {"coll"});
  b.run_ok();
  UT_CHECK(b.coll(0).size() > 50 && same_but_ids(b.coll(0), b.coll(1)));

  OpTable bare;
  string why;
  UT_CHECK(!add_prune_spacing(bare, why) &&
           is_text(why.c_str(), "prune.spacing needs the types coll and column in the table first"));
  UT_CHECK(spacing_table().op(spacing_table().find_op("prune.spacing"))->tier == OpTier::Exact);
}

/* ---- How far an effect reaches ---- */

/* A stand as in the proof: a point every 3 m, radii of 4, 3 and 1.5 m, sizes from 0.7 to 1.3. */
enum class First { Large, Random, Slope };
Circles stand(int cells, uint64_t seed, First first)
{
  struct Seedling {
    double priority;
    Circle c;
  };
  Dice d(seed);
  std::vector<Seedling> all;
  for (int i = 0; i < cells * cells; i++) {
    const double species = d.from(0, 1), size = d.from(0.7, 1.3);
    const Circle c{(i % cells + d.from(0, 1) - cells / 2) * 3, (i / cells + d.from(0, 1)) * 3,
                   (species < 0.4 ? 4 : species < 0.7 ? 3 : 1.5) * size};
    const double random = d.from(0, 1);
    all.push_back({first == First::Large ? c.radius : first == First::Random ? random : c.x + 0.6 * c.y, c});
  }
  std::sort(all.begin(), all.end(), [](const Seedling &a, const Seedling &b) { return a.priority > b.priority; });
  Circles out;
  for (const Seedling &s : all) {
    out.push_back(s.c);
  }
  return out;
}
/* The half with x < 0 alone, and how far from its edge the farthest plant is that differs. */
struct Reach {
  double farthest = 0;
  int differ = 0;
  double edge = 0;
  /* how many differ more than 10, 20, 30 and 40 m away */
  int beyond[4] = {0, 0, 0, 0};
};
Reach reach_of_a_cut(const Circles &all)
{
  Circles half;
  for (const Circle &c : all) {
    if (c.x < 0) {
      half.push_back(c);
    }
  }
  const std::vector<uint8_t> whole_stays = searched(all), half_stays = searched(half);
  Reach out;
  size_t at = 0;
  for (size_t i = 0; i < all.size(); i++) {
    out.edge = std::max(out.edge, all[i].y);
    if (all[i].x < 0 && whole_stays[i] != half_stays[at++]) {
      out.differ++;
      out.farthest = std::max(out.farthest, -all[i].x);
      for (int k = 0; k < 4; k++) {
        out.beyond[k] += -all[i].x > 10 * (k + 1);
      }
    }
  }
  return out;
}

void test_reach()
{
  for (uint64_t seed = 0; seed < 5; seed++) {
    for (const First first : {First::Large, First::Random}) {
      const Reach r = reach_of_a_cut(stand(120, seed, first));
      UT_CHECK(r.differ > 0 && r.farthest < 40 && r.differ < r.edge / 5);
    }
  }
}

void print_reach()
{
  const char *const names[] = {"large first", "random", "slope"};
  for (const First first : {First::Large, First::Random, First::Slope}) {
    double farthest = 0, differ = 0, edge = 0;
    int beyond[4] = {0, 0, 0, 0};
    for (uint64_t seed = 0; seed < 100; seed++) {
      const Reach r = reach_of_a_cut(stand(400, seed, first));
      farthest = std::max(farthest, r.farthest);
      differ += r.differ;
      edge += r.edge;
      for (int k = 0; k < 4; k++) {
        beyond[k] += r.beyond[k];
      }
    }
    printf("  %-12s farthest %5.1f m, %4.1f rows for each 100 m of the edge. "
           "Beyond 10, 20, 30, 40 m on %.0f km: %d %d %d %d\n",
           names[int(first)], farthest, 100 * differ / edge, edge / 1000, beyond[0], beyond[1], beyond[2], beyond[3]);
  }
}

/* ---- Hashes and times ---- */

const char *const kHashes[] = {
    "3d9e7cee76c51a49fa7240f3c0bcc881",
};

std::vector<std::string> all_hashes()
{
  Hasher128 h(ident::tag::TestOnly);
  for (int round = 0; round < 24; round++) {
    /* some on a grid, where many only touch */
    Plants plants = random_plants(700, uint64_t(round), 60.0 + round);
    for (Plant &p : plants) {
      if (round % 3 == 0) {
        p.x = 0.3 * std::floor(p.x);
        p.y = 0.3 * std::floor(p.y);
        p.radius = 0.15 * (1 + p.key % 4);
      }
    }
    Spacing b(plants, round % 4, 1.7, round);
    b.run_ok();
    h.h128(b.r.outputs[0].hash());
    h.h128(b.r.outputs[1].hash());
  }
  string text;
  append_hash(text, h.finish());
  return {text.c_str()};
}

void test_hashes()
{
  const std::vector<std::string> got = all_hashes();
  UT_CHECK(got.size() == std::size(kHashes));
  for (size_t i = 0; i < got.size() && i < std::size(kHashes); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
}

/* @p circles are in a random order, and the largest have the highest priority. */
void print_op_time(Circles circles, const char *what)
{
  given_circles = std::move(circles);
  OpTimer timer("prune.spacing", spacing_table());
  DefMaker d(timer.table(), "d1");
  const std::string items = d.add("x.circles", {{"turned", whole(0)}});
  const std::string made = d.add("timed", {{"items", items},
                                           {"radii", get_column(d, items, "radius")},
                                           {"priority", get_column(d, items, "radius")}});
  d.out("coll", made);
  timer.print(d, made, what);
}

void print_search_time(const Circles &circles, const char *what)
{
  Vector<uint8_t, 1> stays;
  const auto start = OpTimer::Clock::now();
  const bool done = keep_spaced(std::span(circles.data(), circles.size()), 2'000'000'000, stays);
  printf("  %-40s %9d circles %9.1f ms, %d stay%s\n", what, int(circles.size()), OpTimer::ms_since(start),
         int(std::count(stays.data(), stays.data() + stays.size(), 1)), done ? "" : ", REFUSED");
}

void print_times()
{
  print_op_time(stand(667, 1, First::Random), "444,889 rows");
  print_op_time(stand(1000, 1, First::Random), "1,000,000 rows");
  for (const Kind &kind : kinds()) {
    print_search_time(make(kind, 1000000, 1), kind.name);
  }
  Circles inside = make(kinds()[0], 1000000, 1);
  for (Circle &c : inside) {
    c.radius = 2000;
  }
  print_search_time(inside, "all inside one radius");
  for (Circle &c : inside) {
    c.radius = 0.001;
  }
  inside.push_back({500, 500, 400});
  print_search_time(inside, "a large one last");
  std::rotate(inside.begin(), inside.end() - 1, inside.end());
  print_search_time(inside, "a large one first");
  print_search_time(ring(20000), "ring");
  print_search_time(ring(500000), "ring");

  /* the op refuses such a ring */
  given_circles = ring(100000);
  DefMaker d(spacing_table(), "d1");
  const std::string items = d.add("x.circles", {{"turned", whole(0)}});
  d.out("coll", d.add("prune.spacing", {{"items", items},
                                        {"radii", get_column(d, items, "radius")},
                                        {"priority", get_column(d, items, "priority")}}));
  ScatterBench b(d, spacing_table());
  const auto start = OpTimer::Clock::now();
  UT_CHECK(b.fails(ErrorCode::OpFailed, "prune.spacing: these rows would take minutes to compare"));
  printf("  %-40s %9d circles %9.1f ms, REFUSED by the op\n", "ring", int(given_circles.size()),
         OpTimer::ms_since(start));
}

} // namespace

int main(int argc, char **argv)
{
  const auto is = [&](const char *option) { return argc == 2 && !strcmp(argv[1], option); };
  if (is("--hashes")) {
    for (const std::string &h : all_hashes()) {
      printf("    \"%s\",\n", h.c_str());
    }
    return ut_test_end();
  }
  if (is("--times")) {
    print_times();
    return ut_test_end();
  }
  if (is("--reach")) {
    print_reach();
    return ut_test_end();
  }
  test_too_close();
  test_against_all_pairs();
  test_steps();
  test_limit();
  test_op();
  test_twins();
  test_seed();
  test_edges();
  test_depths_and_table();
  test_reach();
  test_hashes();
  return ut_test_end();
}
