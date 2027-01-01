/* Errors in the fenced site: which of its six blocks stay, and which fail with what error
 * (docs/plans/2026-12-28-failed-outputs.md, section 3).
 *
 *   test_dcc_proc_site_errors --times  measures updates with and without an error */

#include "proc_site_document.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

using Names = std::set<std::string>;
const Names kAll = {"tile", "site", "lamps", "trees", "shrubs", "masts"};

/* An error, and what it does. */
struct Case {
  const char *what;
  std::function<bool(SiteDoc &)> make, repair;
  Names fail;
  /* The place and a part of the error that every block in `fail` has. */
  const char *place, *error;
  /* The blocks that stay and show something else. */
  Names change = {};
};

/* An error in a field of a list of the compound, and the value that it has in the file. */
Case row_case(const char *what, int64_t node, const char *list, int row, const char *field, double wrong, double right,
              Names fail, const char *place, const char *error)
{
  const auto set = [=](double value) { return [=](SiteDoc &w) { return w.set_row(node, list, row, field, value); }; };
  return Case{what, set(wrong), set(right), std::move(fail), place, error};
}
Case text_case(const char *what, const std::string &path, const char *wrong, const char *right, Names fail,
               const char *place, const char *error)
{
  const auto set = [=](const char *value) {
    return [=](SiteDoc &w) { return set_value(w, w.compound, path, cd::PropValue::ofString(value)); };
  };
  return Case{what, set(wrong), set(right), std::move(fail), place, error};
}

/* The table of the plan. */
std::vector<Case> cases()
{
  const auto road = [](double y) {
    return [y](SiteDoc &w) { return set_value(w, w.root, "nodes[#21].params.points[1].y", number(y)); };
  };
  const SitePlan plan;
  const std::string lamp_key = "nodes[#" + std::to_string(kLamps) + "].params.points[1].key";
  return {
      {"the gate is opened by 120 degrees",
       [](SiteDoc &w) { return w.set_gate(120); },
       [=](SiteDoc &w) { return w.set_gate(plan.gate_angle); },
       {"site"},
       "d5/74",
       "its joint \"left\" has the value 120, but -100 to 100 degrees are allowed"},
      row_case("window spacing 0 in one building", kSpacings, "numbers", 1, "number", 0, plan.places[1].spacing,
               {"site"}, "d1/119 (for row 1 (key \"store\"))", "spacing is 0, but has to be above 0"),
      row_case("a camera is turned by 200 degrees", kPan, "numbers", 2, "number", 200, plan.masts[2].pan, {"masts"},
               "d5/149", "in the copy \"north_east\" the joint \"pan\" has the value 200, but -180 to 180 degrees"),
      text_case("a joint's name has a typo", "nodes[#149].params.poses[1].joint", "tild", "tilt", {"masts"}, "d5/149",
                "the assembly has no joint \"tild\"; it has \"pan\", \"tilt\""),
      {"the road digs into the entrance",
       road(-10),
       road(plan.road[1].y),
       {"tile", "trees", "shrubs"},
       "d13/46",
       "the road with its slopes covers a part of the level place \"entrance\"",
       {"site"}}, /* the drive is shorter; the lamps and masts stand on the level ground */
      {"the road leaves no room for the drive",
       road(5),
       road(plan.road[1].y),
       kAll,
       "d5/129",
       "the last straight piece of the drive, from \"gate\" to \"road\", is too short"},
      row_case("a lamp outside of the ground", kLamps, "points", 2, "x", 300, plan.lamps[2].x,
               {"lamps", "trees", "shrubs"}, "d5/112", "the place \"l3\" is at x 300 and y 15 m, outside the samples"),
      row_case("a mast outside of the ground", kMasts, "points", 2, "x", 300, plan.masts[2].x,
               {"masts", "trees", "shrubs"}, "d5/81",
               "the place \"north_east\" is at x 300 and y 36 m, outside the samples"),
      row_case("a building of width 0", kWidths, "numbers", 1, "number", 0, plan.places[1].width, kAll, "d5/23",
               "the place \"store\" has the width 0, but it has to be more than 0"),
      row_case("a building outside of the ground", kPlaces, "points", 1, "x", 300, plan.places[1].x, kAll, "d5/18",
               "the place \"store\" is at x 300 and y 26 m, outside the samples"),
      text_case("two lamps with one key", lamp_key, "l1", "l2", kAll, "d5/111", "entries 0 and 1 have the key \"l1\""),
  };
}

/* "" if there is none. */
std::string error_of(const SiteDoc &w, cd::BlockHandle h)
{
  const dcc::ProcError e = dcc::generated_error(w.lib, w.data(h));
  return e.code == dcc::ProcError::Code::None ? "" : str(e.describe());
}

/* What a block shows. */
struct Shows {
  double version = 0, copies_version = 0;
  proc::Hash128 content;
  int triangles = 0;

  bool operator==(const Shows &) const = default;
};
std::map<std::string, Shows> shows_of(const SiteDoc &w)
{
  std::map<std::string, Shows> out;
  for (size_t i = 0; i < w.shown.size(); i++) {
    const cd::BlockHandle h = w.shown[i].block;
    const dcc::Generated &g = w.data(h);
    out[kOutputs[i]] = Shows{g.version(), g.instancesVersion(), g.shown->shown, w.triangles(h)};
  }
  return out;
}

/* An update that runs the graph once for all six blocks. Or not at all, if the check before a run refuses it or if it
 * failed before and nothing in it has changed. */
Runs update_once(SiteDoc &w, dcc::Generators &gens, bool runs = true)
{
  const int64_t before = gens.counts().runs;
  Runs out = update(w, gens);
  UT_CHECK(gens.counts().runs - before == (runs ? 1 : 0));
  return out;
}

/* The blocks that show something else. */
Names changed_in(const Runs &runs)
{
  Names out;
  for (const dcc::GeneratedRun &r : runs) {
    if (r.changed) {
      out.insert(str(r.name));
    }
  }
  return out;
}

/* The six blocks are as they were in @p good. Those in @p changed have new versions. */
void check_good(const SiteDoc &w, const std::map<std::string, Shows> &good, const Names &changed)
{
  const std::map<std::string, Shows> now = shows_of(w);
  for (size_t i = 0; i < w.shown.size(); i++) {
    const Shows &a = good.at(kOutputs[i]), &b = now.at(kOutputs[i]);
    UT_CHECK(w.state(w.shown[i].block) == State::Ready && error_of(w, w.shown[i].block) == "");
    UT_CHECK(a.content == b.content && a.triangles == b.triangles && b.triangles + b.copies_version > 0);
    UT_CHECK((a.version == b.version) == (changed.count(kOutputs[i]) == 0));
  }
}

/* @p fail are Failed with the error, and the others are Ready. */
void check_case(SiteDoc &w, const Case &c, const std::map<std::string, Shows> &good, const Runs &runs)
{
  const std::map<std::string, Shows> now = shows_of(w);
  for (size_t i = 0; i < w.shown.size(); i++) {
    const std::string name = kOutputs[i];
    const cd::BlockHandle h = w.shown[i].block;
    if (c.fail.count(name)) {
      UT_CHECK(w.state(h) == State::Failed && !w.mesh(h) && now.at(name).triangles == 0);
      const std::string error = error_of(w, h);
      const bool right = error.rfind(std::string(c.place) + ": ", 0) == 0 && error.find(c.error) != std::string::npos;
      if (!right) {
        fprintf(stderr, "%s: %s says %s\n", c.what, name.c_str(), error.c_str());
      }
      UT_CHECK(right);
    }
    else {
      UT_CHECK(w.state(h) == State::Ready && error_of(w, h) == "");
      UT_CHECK((now.at(name) == good.at(name)) == (c.change.count(name) == 0));
    }
  }
  Names changed = c.fail;
  changed.insert(c.change.begin(), c.change.end());
  UT_CHECK(changed_in(runs) == changed);
  for (const dcc::GeneratedRun &r : runs) {
    UT_CHECK(r.state == (c.fail.count(str(r.name)) ? State::Failed : State::Ready));
  }
  UT_CHECK(dcc::generated_unshown_errors(w.lib).size() == 0); /* a block shows each output */
}

void test_table()
{
  SiteDoc w;
  w.show_all();
  dcc::Generators gens(w.lib);
  gens.set_list_bodies(true);
  UT_CHECK(update_once(w, gens).size() == 6);
  for (const Case &c : cases()) {
    Names changed = c.fail;
    changed.insert(c.change.begin(), c.change.end());
    const bool runs = c.what != std::string("two lamps with one key");
    /* repaired by an edit, and then by an undo */
    for (const bool undo : {false, true}) {
      const std::map<std::string, Shows> good = shows_of(w);
      UT_CHECK(c.make(w));
      check_case(w, c, good, update_once(w, gens, runs));
      UT_CHECK(ok(w.lib.rename(w.shown[0].object, undo ? "ground" : c.what)));
      UT_CHECK(update_once(w, gens, false).size() == 0); /* known */
      UT_CHECK(undo ? w.undo() : c.repair(w));
      UT_CHECK(changed_in(update_once(w, gens)) == changed);
      check_good(w, good, changed);
    }
  }
}

/* Each block has the error that its own output needs. The one without an output name has the first. */
void test_two_errors()
{
  SiteDoc w;
  w.show_all();
  const World::Shown all = w.show("everything", w.root);
  dcc::Generators gens(w.lib);
  UT_CHECK(update_once(w, gens).size() == 7 && w.state(all.block) == State::Ready);
  UT_CHECK(w.set_gate(120) && w.set_row(kLamps, "points", 2, "x", 300));
  update_once(w, gens);
  const auto error = [&](int i) { return error_of(w, w.shown[size_t(i)].block); };
  UT_CHECK(error(0) == "" && error(5) == "");
  UT_CHECK(error(1).find("its joint \"left\" has the value 120") != std::string::npos);
  UT_CHECK(error(2).find("the place \"l3\" is at x 300") != std::string::npos);
  UT_CHECK(error(3) == error(2) && error(4) == error(2));
  UT_CHECK(error_of(w, all.block) == error(1) && !w.mesh(all.block));
  UT_CHECK(w.list(all, "outputs") == "tile,site,lamps,trees,shrubs,masts");
  UT_CHECK(w.undo());
  update_once(w, gens);
  UT_CHECK(error(2) == "" && error_of(w, all.block) == error(1) && error(1) != "");
}

/* ---- Times ---- */

/* Medians of updates of the six blocks. Each edit has another number, so that the cache doesn't have its results. */
void print_times()
{
  constexpr int kRounds = 15;
  SiteDoc w;
  w.show_all();
  dcc::Generators gens(w.lib);
  gens.set_list_bodies(true);
  const auto timed = [&] {
    const auto start = std::chrono::steady_clock::now();
    update(w, gens);
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  };
  const auto median = [](std::vector<double> ms) {
    std::sort(ms.begin(), ms.end());
    return ms[ms.size() / 2];
  };
  printf("the first update: %.0f ms\n", timed());
  const auto measure = [&](const char *what, const std::function<bool(int)> &change) {
    std::vector<double> ms, others;
    for (int i = 1; i <= kRounds; i++) {
      UT_CHECK(change(i));
      ms.push_back(timed());
      UT_CHECK(ok(w.lib.rename(w.shown[0].object, ("tile " + std::to_string(i)).c_str())));
      others.push_back(timed());
    }
    printf("%-34s %6.1f ms; then a renamed object %6.1f ms\n", what, median(ms), median(others));
    for (int i = 0; i < kRounds; i++) {
      UT_CHECK(w.undo());
    }
    timed();
  };
  measure("the gate opened", [&](int i) { return w.set_gate(60 - i); });
  measure("the gate opened too far", [&](int i) { return w.set_gate(120 + i); });
  measure("a camera turned too far", [&](int i) { return w.set_row(kPan, "numbers", 2, "number", 200 + i); });
  measure("the store wider", [&](int i) { return w.set_row(kWidths, "numbers", 1, "number", 20 + 0.1 * i); });
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  test_table();
  test_two_errors();
  return ut_test_end();
}
