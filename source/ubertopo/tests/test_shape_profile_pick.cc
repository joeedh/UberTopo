/* shape/: profile.pick, which takes one outline out of a list with the corners of many
 * (docs/plans/2026-12-30-other-outlines.md). test_small_site.cc has it in a table of buildings. */

#include "support/outline_list.h"
#include "support/shape_bench.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Entries = std::vector<OutlineEntry>;

const Entries kOffice = {{"office", "a", 0, 0}, {"office", "b", 16, 0}, {"office", "c", 16, 6},
                         {"office", "d", 6, 6}, {"office", "e", 6, 10}, {"office", "f", 0, 10}};
/* It runs clockwise and has a courtyard. */
const Entries kStore = {{"store", "a", 0, 0}, {"store", "b", 0, 4}, {"store", "c", 9, 4},   {"store", "d", 9, 0},
                        {"store", "p", 2, 1, 3}, {"store", "q", 3, 1, 3}, {"store", "r", 3, 2, 3}};
const char *const kOfficeText = "a 0,0 b 16,0 c 16,6 d 6,6 e 6,10 f 0,10";
const char *const kStoreText = "a 0,0 d 9,0 c 9,4 b 0,4 | p 2,1 r 3,2 q 3,1";

/* An entry of one, then one of the other. */
Entries mixed(const Entries &a, const Entries &b)
{
  Entries out;
  for (size_t i = 0; i < std::max(a.size(), b.size()); i++) {
    if (i < a.size()) {
      out.push_back(a[i]);
    }
    if (i < b.size()) {
      out.push_back(b[i]);
    }
  }
  return out;
}

/* The outputs are the profile, and with `otherwise` also the rectangle that is linked to it. */
struct PickBench : ShapeBench {
  explicit PickBench(bool otherwise = false)
  {
    DefMaker d(*table, "d1");
    std::map<std::string, From> given = {{"name", text_value("office")}};
    std::string rectangle;
    if (otherwise) {
      rectangle = d.add("profile.rect", {{"width", number(3)}, {"depth", number(2)}});
      given.emplace("otherwise", rectangle);
      node_ = 2;
    }
    d.out("profile", d.add("profile.pick", given));
    if (otherwise) {
      d.out("profile", rectangle);
    }
    use_defs(*this, {&d});
  }
  void give(const Entries &entries, const char *name)
  {
    set("d1", node_, outline_entries(entries, *table));
    set("d1", node_, text_value(name), ValueSlot::Kind::Input, 1);
  }
  std::string of(const Entries &entries, const char *name)
  {
    give(entries, name);
    run_ok();
    return corners_text(profile(0));
  }
  bool refuses(const Entries &entries, const char *name, const char *part)
  {
    give(entries, name);
    return fails(ErrorCode::OpFailed, part);
  }

private:
  int64_t node_ = 1;
};

void test_picks()
{
  PickBench b;
  const Entries both = mixed(kOffice, kStore);
  UT_CHECK(is_text(b.of(both, "office"), kOfficeText));
  UT_CHECK(is_text(b.of(both, "store"), kStoreText) && b.profile(0).rings() == 2);
  /* a fault in one outline is no fault of the others */
  Entries broken = both;
  for (OutlineEntry &e : broken) {
    e.ring = e.outline == "store" ? -1 : e.ring;
  }
  UT_CHECK(is_text(b.of(broken, "office"), kOfficeText));
}

void test_otherwise()
{
  PickBench b(true);
  UT_CHECK(is_text(b.of(kOffice, "office"), kOfficeText));
  for (const auto &[entries, name] : {std::pair(kOffice, "store"), std::pair(kOffice, ""), std::pair(Entries(), "office")}) {
    UT_CHECK(is_text(b.of(entries, name), "a 0,0 b 3,0 c 3,2 d 0,2"));
    UT_CHECK(b.r.outputs[0].hash() == b.r.outputs[1].hash());
  }
}

/* The ids and the draw keys follow from the keys of the corners. Where an entry is, what its own key is, and what else is
 * in the list doesn't matter. */
void test_ids()
{
  PickBench b;
  const auto ids = [&](const Entries &entries, const char *name) {
    b.of(entries, name);
    std::map<std::string, std::pair<PersistentId, Hash128>> out;
    for (int i = 0; i < b.profile(0).size(); i++) {
      out[std::string(b.profile(0).key(i))] = {b.profile(0).id(i), b.profile(0).draw_key(i)};
    }
    return out;
  };
  const auto office = ids(kOffice, "office"), store = ids(kStore, "store");
  UT_CHECK(office.size() == 6 && store.size() == 7);
  UT_CHECK(office.at("a") == store.at("a") && office.at("a") != office.at("b"));
  UT_CHECK(office.at("c").second == shape::corner_draw_key("c"));
  Entries other = mixed(kStore, kOffice);
  for (size_t i = 0; i < other.size(); i++) {
    other[i].key = "corner " + std::to_string(i);
  }
  UT_CHECK(ids(other, "office") == office && ids(other, "store") == store);
}

void test_refusals()
{
  PickBench b;
  const Entries both = mixed(kOffice, kStore);
  UT_CHECK(b.refuses({}, "office", "profile.pick: there is no outline \"office\"; the list has no corners"));
  UT_CHECK(b.refuses(both, "Office", "profile.pick: there is no outline \"Office\"; the list has \"office\", \"store\""));
  UT_CHECK(b.refuses(both, "", "profile.pick: the name of the outline is empty; the list has \"office\", \"store\""));
  Entries many;
  for (int i = 0; i < 23; i++) {
    many.push_back({"house " + std::to_string(i), "a"});
  }
  UT_CHECK(b.refuses(many, "office", "\"house 18\", \"house 19\" and 3 more"));

  const auto with = [&](size_t entry, const auto &change) {
    Entries out = both;
    change(out[entry]);
    return out;
  };
  const char *const kSays = "profile.pick: the outline \"office\": ";
  const auto says = [&](const char *what) { return std::string(kSays) + what; };
  UT_CHECK(b.refuses(with(1, [](OutlineEntry &e) { e.outline = ""; }), "office",
                     "profile.pick: entry 1, the corner \"a\", names no outline"));
  UT_CHECK(b.refuses(with(2, [](OutlineEntry &e) { e.corner = "a"; }), "office",
                     says("two corners have the key \"a\"").c_str()));
  UT_CHECK(b.refuses(with(2, [](OutlineEntry &e) { e.corner = ""; }), "office", says("a corner has an empty key").c_str()));
  UT_CHECK(b.refuses(with(2, [](OutlineEntry &e) { e.ring = -2; }), "office",
                     says("the corner \"b\" has the ring -2").c_str()));
  UT_CHECK(b.refuses({{"office", "a", 0, 0}, {"office", "b", 4, 3}, {"office", "c", 4, 0}, {"office", "d", 0, 3}}, "office",
                     says("the side from \"a\" to \"b\" and the side from \"c\" to \"d\" cross or touch").c_str()));
  UT_CHECK(b.refuses({{"office", "a", 0, 0, 1}, {"office", "b", 1, 0, 1}, {"office", "c", 1, 1, 1}}, "office",
                     says("no corner has the ring 0").c_str()));
  UT_CHECK(b.refuses({{"office", "a"}, {"office", "b", 1, 0}}, "office",
                     says("the outer ring has fewer than three corners").c_str()));
  Entries round;
  for (int i = 0; i <= shape::kMaxCorners; i++) {
    round.push_back({"office", std::to_string(i), double(i), i % 2 * 1.0});
  }
  UT_CHECK(b.refuses(round, "office", says("there are more than 4096 corners").c_str()));
}

/* Corners from nodes come first, and the values are saved with the graph and loaded again. */
void test_nodes_and_values()
{
  DefMaker d(shape_table(), "d1");
  const std::string first = d.add("outline_corner.add", {{"key", text_value("o a")}, {"outline", text_value("office")},
                                                         {"corner", text_value("a")}, {"x", number(0)}, {"y", number(0)},
                                                         {"ring", whole(0)}});
  const Entries rest(kOffice.begin() + 1, kOffice.end());
  d.out("profile", d.add("profile.pick", {{"before", first}, {"name", text_value("office")},
                                          {"corners", outline_entries(rest, shape_table())}}));
  ShapeBench b(d);
  b.run_ok();
  UT_CHECK(is_text(corners_text(b.profile(0)), kOfficeText));
  const Hash128 hash = b.r.outputs[0].hash(), graph = write_graph(b.program, *b.table, b.layout).hash;
  const string saved = write_values(b.program, *b.table, b.layout, b.values, graph);
  Error error;
  b.values = RunValues();
  UT_CHECK(read_values(view(saved), b.program, *b.table, b.layout, graph, Limits(), b.values, error));
  b.cache.clear();
  b.run_ok();
  UT_CHECK(b.r.outputs[0].hash() == hash);
}

} // namespace

int main()
{
  test_picks();
  test_otherwise();
  test_ids();
  test_refusals();
  test_nodes_and_values();
  return ut_test_end();
}
