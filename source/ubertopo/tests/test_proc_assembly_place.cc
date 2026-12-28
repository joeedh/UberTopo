/* assembly.place: copies of a finished assembly (docs/plans/2026-12-28-small-site/ops.md, "assembly.place"): rows, ids,
 * refs, copies of copies, limits, loops and the messages. test_proc_poses.cc has the arithmetic of the poses.
 *
 *   test_proc_assembly_place            the tests
 *   test_proc_assembly_place --measure  times with 300 and 10,000 copies */

#include "support/proc_op_times.h"
#include "support/proc_poses.h"

#include "ubertopo/proc/nodes/place/joint.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

DefMaker root_def(const char *label = "d1")
{
  return DefMaker(pose_table(), label);
}
/** What a run of @p d ends with: `ok`, or its error. */
std::string says(const DefMaker &d)
{
  PoseBench b({&d});
  return b.attempt() ? "ok" : b.r.error.describe().c_str();
}
bool has_text(const std::string &text, const std::string &part)
{
  if (text.find(part) == std::string::npos) {
    fprintf(stderr, "  got:    %s\n  wanted: %s\n", text.c_str(), part.c_str());
    return false;
  }
  return true;
}
/** `row 3 (id …)` */
std::string row_text(const Collection &items, int row)
{
  string out;
  append_row(out, *items.ids(), row);
  return out.c_str();
}

/** The names of the columns of @p items with @p more. */
std::string with_names(const Collection &items, const std::vector<const char *> &more)
{
  std::set<std::string> names(more.begin(), more.end());
  for (const Collection::Column &c : items.columns()) {
    names.insert(c.name.c_str());
  }
  std::string out;
  for (const std::string &name : names) {
    out += (out.empty() ? "" : " ") + name;
  }
  return out;
}

/* ---- The rows ---- */

/** Three frames, of which the second is mirrored and stands askew. */
const std::vector<Station> kFrames = {
    {1, {10, 0, 0}}, {2, {3, -40, 2}, {1, 2, 0.5}, {0.1, 0.3, 1}, true}, {3, {0, 7, 0}, {0, 1, 0}}};

void test_rows()
{
  DefMaker d = root_def();
  const Masts m = add_masts(d, d.add("place.points", {{"points", place_list({{"a"}, {"b", 2, 1, 30}})}}), 25, 10);
  const std::string parts = add_mast_tables(d, m), frames = add_stations(d, kFrames);
  d.out("assembly", parts);
  d.out("assembly", add_copies(d, parts, frames));
  d.out("coll", frames);
  /* frames without flags */
  d.out("assembly", add_copies(d, parts, add_row(d, 2)));
  PoseBench b({&d});
  b.run_ok();
  const AssemblyTables &one = b.tables(0), &all = b.tables(1);
  const Placements at = b.placements(2);
  UT_CHECK(all.size() == 4 && all.row_count() == 24 && reports_text(all) == "" && reports_text(b.tables(3)) == "");
  std::set<PersistentId> ids;
  for (int t = 0; t < all.size(); t++) {
    const Collection &old = one.items(t), &made = all.items(t);
    const Placements was = placements_of(old, PlacementRows::Instances), now = placements_of(made);
    UT_CHECK(view(all.name(t)) == view(one.name(t)) && made.size() == 6);
    UT_CHECK(is_text(names_text(made), with_names(old, {"copy_of", "mirrored"}).c_str()));
    UT_CHECK(is_text(names_text(b.tables(3).items(t)), with_names(old, {"copy_of"}).c_str()));
    UT_CHECK(is_text(refs_text(made, "copy_of", *at.items), "ref 0 0 1 1 2 2"));
    for (int row = 0; row < 6; row++) {
      const int copy = row / 2, from = row % 2;
      ids.insert(now.id(row));
      UT_CHECK(now.is_mirrored(row) == (copy == 1));
      UT_CHECK(&now.prototype(row) == &was.prototype(from));
      UT_CHECK((*made.draw_keys())[row] ==
               ident::derive(ident::tag::ProcDraw, "copy", (*at.items->draw_keys())[copy], (*old.draw_keys())[from]));
      /* where matrices put the points of the part */
      for (int i = 0; i < kPoints; i++) {
        double p[3], got[3], want[3];
        point_of(was, from, i, p);
        p[1] = copy == 1 ? -p[1] : p[1];
        matrix_of(at.frame(copy)).point(p, want);
        point_of(now, row, i, got);
        UT_CHECK(is_near(got, want, 1e-12));
      }
    }
    for (int copy = 0; copy < 3; copy++) {
      UT_CHECK(compare_rows(made, 2 * copy, old).columns);
      UT_CHECK(same_refs(all, copy, one));
    }
  }
  UT_CHECK(ids.size() == 24);
  for (int t = 0; t < 4; t++) {
    for (const PersistentId &id : one.items(t).ids()->all()) {
      UT_CHECK(!ids.count(id));
    }
  }
}

/* A column of refs can name parts of any table, rows outside, and nothing. The frames are the rows of the masts
 * themselves, so each has the id of a part. */
void test_refs()
{
  DefMaker d = root_def();
  Masts m = add_masts(d, add_row(d, 2));
  const std::string outside = add_row(d, 3);
  /* rows of @p items by their places in the other table, -1 for null */
  const auto with_refs = [&](const std::string &items, const char *name, const std::string &other,
                             const std::vector<int> &rows) {
    return add_change(
        d, items,
        [=](Collection &x, const Collection *from) {
          CellsBuilder refs(CellType::Ref, x.size());
          for (const int row : rows) {
            refs.add_ref(row < 0 ? ident::kNoId : (*from->ids())[row]);
          }
          string why;
          x.set(name, refs.finish(why));
        },
        other);
  };
  const std::string frames = m.masts;
  m.lamps = with_refs(m.lamps, "to_mast", m.masts, {1, 0});
  m.lamps = with_refs(m.lamps, "to_arm", m.arms, {0, 0});
  m.masts = with_refs(m.masts, "to_lamp", m.lamps, {1, -1});
  m.masts = with_refs(m.masts, "out", outside, {2, 0});
  m.arms = with_refs(m.arms, "self", m.arms, {0, 1});
  /* what an earlier copying left: a frame that isn't a part */
  m.arms = with_refs(m.arms, "copy_of", outside, {1, 1});
  const std::string parts = add_mast_tables(d, m);
  d.out("assembly", parts);
  d.out("assembly", add_copies(d, parts, frames));
  d.out("coll", frames);
  d.out("coll", outside);
  PoseBench b({&d});
  b.run_ok();
  const AssemblyTables &all = b.tables(1);
  UT_CHECK(reports_text(all) == "");
  const Collection &lamps = all.items(0), &arms = all.items(2), &masts = all.items(3);
  UT_CHECK(is_text(refs_text(lamps, "to_mast", masts), "ref 1 0 3 2"));
  UT_CHECK(is_text(refs_text(lamps, "to_arm", arms), "ref 0 0 2 2"));
  UT_CHECK(is_text(refs_text(masts, "to_lamp", lamps), "ref 1 - 3 -"));
  UT_CHECK(is_text(refs_text(masts, "out", b.coll(3)), "ref 2 0 2 0"));
  UT_CHECK(is_text(refs_text(arms, "self", arms), "ref 0 1 2 3"));
  /* a frame's id names a part of the original too, and still `copy_of` leads to the frame */
  for (int t = 0; t < 4; t++) {
    UT_CHECK(is_text(refs_text(all.items(t), "copy_of", b.coll(2)), "ref 0 0 1 1"));
  }
}

/* ---- Ids ---- */

void test_ids()
{
  DefMaker g = root_def("d1"), d = root_def("d2");
  g.out("assembly", add_copies(g, add_mast_tables(g, add_masts(g, add_origin(g))), add_row(g, 2)));
  const std::string parts = add_mast_tables(d, add_masts(d, add_origin(d))), row = add_row(d, 3);
  d.out("assembly", add_copies(d, parts, row)); /* 0 and 1: two assemblies on the same frames */
  d.out("assembly", add_copies(d, parts, row));
  d.out("assembly", add_copies(d, parts, add_filter(d, row, "key", "m2"))); /* 2: a node of its own, so other ids */
  d.out("assembly", d.group("d1", 1)[0]);                                   /* 3 and 4: the same group twice */
  d.out("assembly", d.group("d1", 1)[0]);
  PoseBench b({&g, &d});
  b.run_ok();
  std::set<PersistentId> ids;
  size_t count = 0;
  for (int i = 0; i < 5; i++) {
    for (int t = 0; t < 4; t++) {
      const IdArray &rows = *b.tables(i).items(t).ids();
      count += size_t(rows.size());
      ids.insert(rows.all().begin(), rows.all().end());
    }
  }
  UT_CHECK(ids.size() == count);
  for (int t = 0; t < 4; t++) {
    const auto keys = [&](int i) -> const IdArray & { return *b.tables(i).items(t).draw_keys(); };
    UT_CHECK(keys(0).hash() == keys(1).hash() && keys(3).hash() == keys(4).hash());
    UT_CHECK(keys(0)[2] == keys(2)[0] && !(keys(0)[0] == keys(0)[1]) && keys(3)[0] == keys(0)[0]);
  }

  /* another frame comes: the copies that were there keep their ids and draw keys */
  PoseBench few, many;
  const auto use = [&](PoseBench &x, const std::vector<Place> &places) {
    DefMaker e = root_def();
    e.out("assembly", add_copies(e, add_mast_tables(e, add_masts(e, add_origin(e))),
                                 e.add("place.points", {{"points", place_list(places)}})));
    use_defs(x, {&e});
    x.run_ok();
  };
  use(few, {{"a"}, {"b", 1}});
  use(many, {{"new", 5}, {"a"}, {"b", 1}});
  for (int t = 0; t < 4; t++) {
    const Collection &x = few.tables(0).items(t), &y = many.tables(0).items(t);
    for (int row = 0; row < 2; row++) {
      UT_CHECK((*x.ids())[row] == (*y.ids())[row + 1] && (*x.draw_keys())[row] == (*y.draw_keys())[row + 1]);
    }
  }
}

/* Three masts with their own tilt on each of two platforms with their own pan. */
void test_copies_of_copies()
{
  const auto make = [](DefMaker &d, double pan, const std::vector<PoseEntry> &outer, const std::string &at) {
    std::string inner = add_row(d, 3);
    inner = set_column(d, inner, "tilt", add_numbers(d, inner, {{"m0", 3}, {"m1", 4}, {"m2", 5}}));
    return add_copies(
        d, add_copies(d, add_mast_tables(d, add_masts(d, add_stations(d, kSkew), pan, 5)), inner, {{"tilt"}}), at,
        outer);
  };
  DefMaker d = root_def();
  std::string at = add_stations(
      d, {{1, {100, 3, 2}, {1, 2, 0}, {0, 0, 1}, true, "a"}, {2, {7, 7, 7}, {1, 0, 0}, {0, 0, 1}, false, "b"}});
  at = set_column(d, at, "pan", add_numbers(d, at, {{"a", 33}, {"b", -71}}, "part"));
  d.out("assembly", make(d, 10, {{"pan"}}, at));
  d.out("assembly", make(d, 33, {}, add_filter(d, at, "part", "a")));
  d.out("assembly", make(d, -71, {}, add_filter(d, at, "part", "b")));
  d.out("coll", at);
  PoseBench b({&d});
  b.run_ok();
  UT_CHECK(reports_text(b.tables(0)) == "");
  for (int copy = 0; copy < 2; copy++) {
    UT_CHECK(same_refs(b.tables(0), copy, b.tables(1 + copy)));
    for (int t = 0; t < 4; t++) {
      const Collection &got = b.tables(0).items(t), &want = b.tables(1 + copy).items(t);
      const TableDifference x = compare_rows(got, copy * want.size(), want);
      UT_CHECK(x.keys && x.columns && x.mirrored && x.at < 1e-10 && x.turn < 1e-13);
      /* to the frame of the last copying */
      UT_CHECK(is_text(refs_text(got, "copy_of", b.coll(3)), "ref 0 0 0 0 0 0 1 1 1 1 1 1"));
    }
  }
}

/* ---- Runs ---- */

/* One angle of 12 changes: nothing is put together again, and only the parts above that joint move. */
void test_another_angle()
{
  TextNumbers pan, tilt;
  for (int i = 0; i < 12; i++) {
    pan.push_back({"m" + std::to_string(i), 30.0 * i - 170});
    tilt.push_back({"m" + std::to_string(i), 2.0 * i - 12});
  }
  PoseBench b;
  const auto use = [&] {
    DefMaker d = root_def();
    std::string frames = add_row(d, 12);
    frames =
        set_column(d, set_column(d, frames, "pan", add_numbers(d, frames, pan)), "tilt", add_numbers(d, frames, tilt));
    d.out("assembly",
          add_copies(d, add_mast_tables(d, add_masts(d, add_origin(d), 10, 5)), frames, {{"pan"}, {"tilt"}}));
    use_defs(b, {&d});
  };
  use();
  b.run_ok();
  UT_CHECK(b.runs("t.box") == 4 && b.runs("assembly.place") == 1);
  const AssemblyTables before = b.tables(0);
  pan[4].second = 77;
  use();
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 4); /* column.by_text, attr.set twice and assembly.place */
  UT_CHECK(b.runs("assembly.place") == 1 && b.runs("t.box") == 0 && b.runs("proto.make.body") == 0 &&
           b.runs("place.joint") == 0);
  const AssemblyTables &after = b.tables(0);
  int moved = 0;
  for (int t = 0; t < 4; t++) {
    const Collection &x = before.items(t), &y = after.items(t);
    UT_CHECK(x.ids()->hash() == y.ids()->hash() && x.draw_keys()->hash() == y.draw_keys()->hash());
    const Placements p = placements_of(x), q = placements_of(y);
    for (int row = 0; row < 12; row++) {
      const bool same = same_frame(p.frame(row), q.frame(row));
      moved += !same;
      UT_CHECK(same || row == 4);
    }
  }
  UT_CHECK(moved == 3); /* the arm, the camera and the lamp */
  pan[4].second = 181;
  use();
  UT_CHECK(!b.attempt());
  UT_CHECK(has_text(b.r.error.describe().c_str(),
                    "in the copy \"m4\" the joint \"pan\" has the value 181, but -180 to 180 degrees are allowed; the "
                    "joint is that of " +
                        row_text(before.items(2), 0).substr(0, 5)));
}

/* The assembly of one run is copied in the next. */
void test_feedback()
{
  DefMaker d = root_def();
  const std::string read =
      d.add("feedback.read.assembly", {{"initial", add_mast_tables(d, add_masts(d, add_origin(d)))}});
  std::string frame = d.add("place.points", {{"points", place_list({{"s", 2, 0, 90}})}});
  frame = set_column(d, frame, "pan", add_numbers(d, frame, {{"s", 40}}));
  const std::string next = add_copies(d, read, frame, {{"pan"}});
  d.add("feedback.write.assembly", {{"pair", other_output(read, "pair")}, {"value", next}});
  d.out("assembly", next);
  d.out("coll", frame);
  PoseBench b({&d});
  std::set<PersistentId> ids;
  const double want[4][2] = {{2, 0}, {2, 2}, {0, 2}, {0, 0}}; /* 2 m forward and a quarter turn each time */
  for (int run = 0; run < 4; run++) {
    b.run_ok();
    const Placements masts = placements_of(b.tables(0).items(3));
    ids.insert(masts.id(0));
    UT_CHECK(masts.size() == 1 && masts.frame(0).at[0] == want[run][0] && masts.frame(0).at[1] == want[run][1]);
    UT_CHECK(reports_text(b.tables(0)) == "");
    UT_CHECK(is_text(refs_text(b.tables(0).items(1), "copy_of", b.coll(1)), "ref 0"));
    UT_CHECK(is_text(cells_text(*b.tables(0).items(2).find("mate_value")), "float 40"));
  }
  UT_CHECK(ids.size() == 4);
}

/* A pose from the row of a table, in a group that runs for each row. */
void test_each_row()
{
  DefMaker g = root_def("d1"), d = root_def("d2");
  const std::string angle = g.add("row.number", {{"row", g.in("row")}, {"name", "f"}});
  const std::string entry =
      g.add("pose.add", {{"joint", text_value("pan")}, {"column", text_value("one")}, {"times", angle}});
  const std::string frame =
      add_change(g, add_origin(g), [](Collection &x, const Collection *) { x = with_numbers(x, "one", {1}); });
  const std::string made = g.add("assembly.place", {{"parts", add_mast_tables(g, add_masts(g, add_origin(g)))},
                                                    {"frames", frame},
                                                    {"before", entry},
                                                    {"poses", pose_list({})}});
  g.out("float",
        g.add("x.sum",
              {{"values", get_column(g, g.add("test.table", {{"parts", made}, {"at", whole(2)}}), "mate_value")}}));
  d.out("column", d.group("d1", 1, {add_rows(d, {{1, 10}, {2, -20.5}, {3, 100}})})[0]);
  PoseBench b({&g, &d});
  b.run_ok();
  UT_CHECK(is_text(b.cells(0), "float 10 -20.5 100"));
}

/* ---- What is refused ---- */

/** Makes an assembly.place of masts, whose frames have the columns `key`, `pan` and `name`. */
using Maker = std::function<std::string(DefMaker &, const Masts &, const std::string &frames)>;
std::string refused(const Maker &make, bool no_frames)
{
  DefMaker d = root_def();
  std::string frames = add_row(d, 3);
  frames = set_column(d, frames, "pan", add_numbers(d, frames, {{"m0", 1}, {"m1", 2}, {"m2", 3}}));
  frames = no_frames ? add_filter(d, frames, "key", "none") : frames;
  d.out("assembly", make(d, add_masts(d, add_origin(d), 10, 5), frames));
  return says(d);
}

void test_messages()
{
  const auto all = [](DefMaker &d, const Masts &m) { return add_mast_tables(d, m); };
  const struct {
    const char *text;
    Maker make;
  } cases[] = {
      {"assembly.place: the assembly has no joint \"pam\"; it has \"tilt\", \"pan\"",
       [&](DefMaker &d, const Masts &m, const std::string &f) {
         return add_copies(d, all(d, m), f, {{"pam", "pan"}});
       }},
      {"the assembly has no joint \"pan\"; it has \"tilt\"; joints without a name: 1 (the input name of place.joint "
       "gives one)",
       [&](DefMaker &d, const Masts &, const std::string &f) {
         return add_copies(d, all(d, add_masts(d, add_origin(d), 0, 0, "")), f, {{"pan"}});
       }},
      {"the assembly has no joint \"pan\"; none of its joints has a name",
       [&](DefMaker &d, const Masts &m, const std::string &f) {
         return add_copies(d, add_tables(d, {{"masts", m.masts}}), f, {{"pan"}});
       }},
      {"assembly.place: frames has no column \"tilt\"; it has",
       [&](DefMaker &d, const Masts &m, const std::string &f) { return add_copies(d, all(d, m), f, {{"tilt"}}); }},
      {"the column \"key\" has values of the type string, not int or float",
       [&](DefMaker &d, const Masts &m, const std::string &f) {
         return add_copies(d, all(d, m), f, {{"tilt", "key"}});
       }},
      {" of \"arms\" has the joint \"pan\", but the part it is attached to isn't in the assembly; add that table with "
       "assembly.add",
       [&](DefMaker &d, const Masts &m, const std::string &f) {
         return add_copies(d, add_tables(d, {{"arms", m.arms}}), f, {{"pan"}});
       }},
      {"assembly.place: entry 1 of the poses has no name of a joint",
       [&](DefMaker &d, const Masts &m, const std::string &f) {
         return add_copies(d, all(d, m), f, {{"pan"}, {"", "pan"}});
       }},
      {"the table \"poles\" has a second column of frames, \"to_frame\", which would stay where it is; take it out "
       "with "
       "attr.remove",
       [&](DefMaker &d, const Masts &m, const std::string &f) {
         return add_copies(d, add_tables(d, {{"poles", copy_column(d, m.masts, "frame", "to_frame")}}), f);
       }},
      {"frames has the column \"scale\", but an assembly can't change its size",
       [&](DefMaker &d, const Masts &m, const std::string &f) {
         return add_copies(d, all(d, m), copy_column(d, f, "pan", "scale"));
       }},
      {"frames has no column \"frame\"",
       [&](DefMaker &d, const Masts &m, const std::string &f) {
         return add_copies(d, all(d, m), remove_column(d, f, "frame"));
       }},
      {"entries 0 and 1 have the key \"pan\"",
       [&](DefMaker &d, const Masts &m, const std::string &f) {
         const std::string before = d.add("pose.add", {{"joint", text_value("pan")}});
         return d.add("assembly.place",
                      {{"parts", all(d, m)}, {"frames", f}, {"before", before}, {"poses", pose_list({{"pan"}})}});
       }},
      {"of \"cameras\" has to move with a joint, but the prototype of the part it stands on has no connector \"nose\"",
       [&](DefMaker &d, const Masts &m, const std::string &f) {
         Masts x = m;
         x.cameras = add_change(
             d, m.cameras, [](Collection &c, const Collection *) { c = with_text(c, "attached_connector", {"nose"}); });
         return add_copies(d, all(d, x), f, {{"pan"}});
       }},
      {"of \"cameras\" has to move with a joint, but its prototype has no connector \"foot\"",
       [&](DefMaker &d, const Masts &m, const std::string &f) {
         Masts x = m;
         x.cameras = add_change(
             d, m.cameras, [](Collection &c, const Collection *) { c = with_text(c, "mate_connector", {"foot"}); });
         return add_copies(d, all(d, x), f, {{"pan"}});
       }},
      {"of \"lamps\" has to move with a joint, but the prototype of the part it stands on has no connector \"glass\"",
       [&](DefMaker &d, const Masts &m, const std::string &f) {
         Masts x = m;
         x.lamps = add_change(d, m.lamps,
                              [](Collection &c, const Collection *) { c = with_text(c, "connector", {"glass"}); });
         return add_copies(d, all(d, x), f, {{"pan"}});
       }},
      {"ok", [&](DefMaker &d, const Masts &m, const std::string &f) { return add_copies(d, all(d, m), f, {{"pan"}}); }},
      /* the arm's mast isn't there, and nobody turns the arm */
      {"ok",
       [&](DefMaker &d, const Masts &m, const std::string &f) {
         return add_copies(d, add_tables(d, {{"arms", m.arms}, {"cameras", m.cameras}}), f, {{"tilt", "pan"}});
       }},
      /* a table with joints but without rows: nobody knows its names */
      {"ok",
       [&](DefMaker &d, const Masts &m, const std::string &f) {
         return add_copies(d, add_tables(d, {{"masts", m.masts}, {"arms", add_filter(d, m.arms, "key", "none")}}), f,
                           {{"pan"}});
       }},
      {"frames has no column \"tilt\"",
       [&](DefMaker &d, const Masts &m, const std::string &f) {
         return add_copies(d, add_tables(d, {{"arms", add_filter(d, m.arms, "key", "none")}}), f, {{"tilt"}});
       }},
  };
  /* all of these are found without a frame too */
  for (const bool no_frames : {false, true}) {
    for (const auto &c : cases) {
      UT_CHECK(has_text(refused(c.make, no_frames), c.text));
    }
  }
  UT_CHECK(has_text(refused(
                        [&](DefMaker &d, const Masts &m, const std::string &f) {
                          const std::string at = add_change(d, f, [](Collection &c, const Collection *) {
                            const Frame far{{1e308, 0, 0}};
                            c = with_frames(c, 1, [&](const Frame &) { return far; });
                          });
                          Masts x = m;
                          x.masts = add_change(d, m.masts, [](Collection &c, const Collection *) {
                            c = with_frames(c, 0, [&](const Frame &) { return Frame{{1e308, 0, 0}}; });
                          });
                          return add_copies(d, all(d, x), at);
                        },
                        false),
                    "): the new position of row 0"));
}

/* Loops can only be made by hand. Without a pose they are copied, as read_assembly() reports them. */
void test_loops()
{
  const auto attach = [](const char *column, const char *names, const char *name) {
    return [=](Collection &c, const Collection *other) {
      c = with_refs(c, column, ids_of(*other, std::vector<int>(size_t(c.size()), 0)));
      c = with_text(c, names, {name});
    };
  };
  for (const bool posed : {false, true}) {
    const std::vector<PoseEntry> poses = posed ? std::vector<PoseEntry>{{"tilt", "pan"}} : std::vector<PoseEntry>{};
    /* a part on itself */
    const std::string self = refused(
        [&](DefMaker &d, const Masts &m, const std::string &f) {
          Masts x = m;
          x.arms = add_change(d, m.arms, attach("attached_to", "attached_connector", "axle"), m.arms);
          return add_copies(d, add_mast_tables(d, x), f, poses);
        },
        false);
    UT_CHECK(has_text(self, posed ? " of \"arms\" is attached to itself" : "ok"));
    /* the lamp was placed on the camera, the camera is on the arm, the arm on the mast, and the mast on the lamp */
    const std::string round = refused(
        [&](DefMaker &d, const Masts &m, const std::string &f) {
          Masts x = m;
          x.masts = add_change(d, m.masts, attach("connector_of", "connector", "top"), m.lamps);
          return add_copies(d, add_mast_tables(d, x), f, poses);
        },
        false);
    UT_CHECK(has_text(round, posed ? " stands on itself, by way of the parts that it stands on" : "ok"));
  }
}

void test_limits()
{
  /* 1,048,576 copies of 80 parts would take more than 10 GB */
  DefMaker d = root_def();
  const std::string rows = d.add("series", {{"count", whole(1 << 20)}});
  const std::string frames =
      set_column(d, rows, "frame",
                 d.add("column.frame", {{"at", d.add("column.vec3", {{"x", get_column(d, rows, "number")},
                                                                     {"y", get_column(d, rows, "number")},
                                                                     {"z", get_column(d, rows, "number")}})}}));
  d.out("assembly", add_copies(d, add_mast_tables(d, add_masts(d, add_row(d, 20))), frames));
  UT_CHECK(has_text(says(d), "assembly.place: more than "));

  DefMaker e = root_def();
  e.out("assembly", add_copies(e, add_mast_tables(e, add_masts(e, add_origin(e))), add_row(e, 30)));
  PoseBench b({&e});
  b.run_ok();
  b.cache.clear();
  b.options.limits.max_ids = 119;
  UT_CHECK(b.fails(ErrorCode::OpFailed, "assembly.place: more than 119 rows"));
}

/* A chain of @p count parts in one table, each attached to the row after it. The joint in the middle gets another
 * angle. Nothing may be called once for each part below another. */
void test_chain(int count)
{
  const std::vector<ConnectorEntry> link = {{"in", "", {0, 0, 0}, {1, 0, 0}, {0, 0, -1}}, {"out", "", {0, 0, 1}}};
  DefMaker d = root_def();
  const std::string rows = d.add("series", {{"count", whole(count)}});
  const std::string framed = add_change(d, rows, [=](Collection &c, const Collection *) {
    CellsBuilder frames(CellType::Frame, count);
    for (int row = 0; row < count; row++) {
      add_frame(frames, Frame{{0, 0, double(count - 1 - row)}});
    }
    string why;
    c.set("frame", frames.finish(why));
  });
  const std::string items =
      add_change(d, add_instances(d, framed, add_part(d, 1, link)), [=](Collection &c, const Collection *) {
        std::vector<PersistentId> below;
        std::vector<std::string> names;
        for (int row = 0; row < count; row++) {
          below.push_back(row + 1 < count ? (*c.ids())[row + 1] : ident::kNoId);
          names.push_back(row == count / 2 ? "middle" : "");
        }
        c = with_text(with_text(with_refs(c, "attached_to", below), "attached_connector", {"out"}), "mate_connector",
                      {"in"});
        c = with_text(with_text(with_numbers(c, "mate_offset", {0}), "mate", {"revolute"}), "mate_name", names);
        c = with_numbers(with_numbers(with_numbers(c, "mate_value", {0}), "mate_min", {-180}), "mate_max", {180});
      });
  const std::string frame =
      add_change(d, add_origin(d), [](Collection &c, const Collection *) { c = with_numbers(c, "middle", {90}); });
  d.out("assembly", add_copies(d, add_tables(d, {{"links", items}}), frame, {{"middle"}}));
  PoseBench b({&d});
  b.run_ok();
  const Placements links = placements_of(b.tables(0).items(0));
  bool good = true;
  for (int row = 0; row < count; row++) {
    const FrameMatrix m = matrix_of(links.frame(row));
    const bool turned = row <= count / 2;
    good &= m.m[0][0] == (turned ? 0 : 1) && m.m[1][0] == (turned ? 1 : 0) && m.m[2][3] == count - 1 - row;
  }
  UT_CHECK(good && reports_text(b.tables(0)) == "");
}

void test_table()
{
  /* without the type `assembly` */
  OpTable t = placement_table();
  string why;
  UT_CHECK(!add_assembly_place(t, why) && std::string(why.c_str()).find("assembly") != std::string::npos);
}

/* ---- Times ---- */

void print_times()
{
  for (const int copies : {300, 10000}) {
    for (const bool posed : {false, true}) {
      OpTimer timer("assembly.place", pose_table());
      DefMaker d(timer.table(), "d1");
      const std::string frames = add_many_frames(d, copies);
      const std::string made = d.add(
          "timed",
          {{"parts", add_mast_tables(d, add_masts(d, add_origin(d), 10, 5))},
           {"frames", frames},
           {"poses", pose_list(posed ? std::vector<PoseEntry>{{"pan", "number", 0.017, -5}, {"tilt", "number", 0.005}} :
                                       std::vector<PoseEntry>{})}});
      d.out("assembly", made);
      timer.print(d, made, (std::to_string(copies) + (posed ? " posed" : " plain")).c_str());
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--measure")) {
    print_times();
    return ut_test_end();
  }
  test_rows();
  test_refs();
  test_ids();
  test_copies_of_copies();
  test_another_angle();
  test_feedback();
  test_each_row();
  test_messages();
  test_loops();
  test_limits();
  test_chain(20000);
  test_table();
  return ut_test_end();
}
