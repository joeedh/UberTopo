/* `merge` (docs/plans/2026-12-29-merge-tables.md): the rows, their ids and values, a table that was split and put
 * together again, the columns that are filled in and the ops that take the result, every error, and the limits.
 *
 *   test_proc_merge          the tests
 *   test_proc_merge --times  times with 1,000 and 100,000 rows in each table */

#include "support/proc_merge.h"
#include "support/proc_op_times.h"

#include <cstring>
#include <functional>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

const OpTable &ops()
{
  return merge_table();
}
struct MergeBench : PoseBench {
  explicit MergeBench(const std::vector<const DefMaker *> &defs)
  {
    table = &ops();
    options.copy_row_keys = true;
    use_defs(*this, defs);
  }
};
std::string add_cells(DefMaker &d, const std::vector<Cell> &cells)
{
  return d.add("cell.rows", {{"items", cell_list(cells)}});
}
std::string add_series(DefMaker &d, int first, int count)
{
  return d.add("series", {{"first", whole(first)}, {"count", whole(count)}});
}
void put_out(DefMaker &d, const std::vector<std::string> &tables)
{
  for (const std::string &table : tables) {
    d.out("coll", table);
  }
}
/** A column of @p items as text. Refs are the places of rows of @p rows. */
std::string column_of(const Collection &items, const char *name, const Collection *rows = nullptr)
{
  const Cells *cells = items.find(name);
  return cells ? cells_text(*cells, rows ? rows->ids().get() : nullptr) : "none";
}

const std::vector<Cell> kFirst = {{1, 5, 1, 0.5, 0, "a", true},
                                  {2, 6, 1, 1.5, 0, "", false},
                                  {3, 7, 2, 2.5, 0, "c", true}};
const std::vector<Cell> kSecond = {{4, 8, 2, 3.5, 1, "d", false}, {5, 9, 3, 4.5, 2, "a", true}};

/* ---- Rows ---- */

/* All types of cells but frames and prototypes, which test_filled_columns() has. */
void test_rows()
{
  DefMaker d(ops(), "d1");
  const std::string a = d.add("x.next", {{"items", add_cells(d, kFirst)}});
  const std::string b = d.add("x.next", {{"items", add_cells(d, kSecond)}});
  put_out(d, {a, b, add_merged(d, a, b), add_merged(d, b, a), add_merged(d, a, b, true)});
  MergeBench run({&d});
  run.run_ok();
  const Collection &both = run.coll(2);
  UT_CHECK(is_text(merge_difference(both, run.coll(0), run.coll(1)), ""));
  UT_CHECK(is_text(merge_difference(run.coll(3), run.coll(1), run.coll(0)), ""));
  UT_CHECK(is_text(names_text(both), "b color f g i j key next s v2 v3 v4"));
  UT_CHECK(is_text(column_of(both, "b"), "bool true false true false true"));
  UT_CHECK(is_text(column_of(both, "f"), "float 0.5 1.5 2.5 3.5 4.5"));
  UT_CHECK(is_text(column_of(both, "key"), "int 1 2 3 4 5"));
  UT_CHECK(is_text(column_of(both, "s"), "string a  c d a"));
  UT_CHECK(is_text(column_of(both, "v2"), "vec2 0.5,1.5 1.5,2.5 2.5,3.5 3.5,4.5 4.5,5.5"));
  UT_CHECK(is_text(column_of(both, "next", &both), "ref 1 2 - 4 -"));
  /* the switch changes nothing if both have the same columns */
  UT_CHECK(run.r.outputs[4].content_hash() == run.r.outputs[2].content_hash());
  run.run_ok();
  UT_CHECK(run.r.stats.op_runs == 0);
}

void test_splitting()
{
  DefMaker d(ops(), "d1");
  const auto split = [&](const std::string &items, double least) {
    return d.add("filter", {{"items", items},
                            {"flags", d.add("column.compare", {{"a", get_column(d, items, "i")},
                                                               {"op", "greater"},
                                                               {"number", number(least)}})}});
  };
  const auto add_random = [&](const std::string &items) {
    return set_column(d, items, "r", d.add("random.value", {{"items", items}, {"seed", whole(3)}, {"name", "x"}}));
  };
  const std::string all = add_cells(d, {{1, 9}, {2, 1}, {3, 8}, {4, 2}, {5, 7}});
  const std::string high = split(all, 5), again = add_merged(d, high, rest_of(high));
  /* the first rows match, so the order stays */
  const std::string sorted = add_cells(d, {{1, 9}, {2, 8}, {3, 1}}), start = split(sorted, 5);
  put_out(d, {add_random(all), add_random(again), sorted, add_merged(d, start, rest_of(start))});
  MergeBench run({&d});
  run.run_ok();
  const Collection &before = run.coll(0), &after = run.coll(1);
  UT_CHECK(is_text(column_of(after, "key"), "int 1 3 5 2 4"));
  std::set<double> different;
  for (int row = 0; row < after.size(); row++) {
    const int was = before.ids()->all().index_of((*after.ids())[row]);
    UT_CHECK(was >= 0 && after.find("r")->number(row) == before.find("r")->number(was));
    different.insert(after.find("r")->number(row));
  }
  UT_CHECK(different.size() == 5);
  UT_CHECK(run.r.outputs[3].content_hash() == run.r.outputs[2].content_hash());
}

void test_empty_tables()
{
  DefMaker d(ops(), "d1");
  const std::string rows = add_cells(d, kFirst), none = add_cells(d, {});
  put_out(d, {rows, add_merged(d, rows, none), add_merged(d, none, rows), add_merged(d, none, none),
              add_merged(d, none, add_cells(d, {}))});
  MergeBench run({&d});
  run.run_ok();
  UT_CHECK(run.r.outputs[1].content_hash() == run.r.outputs[0].content_hash());
  UT_CHECK(run.r.outputs[2].content_hash() == run.r.outputs[0].content_hash());
  UT_CHECK(run.coll(3).size() == 0 && run.coll(4).size() == 0);
  UT_CHECK(names_text(run.coll(3)) == names_text(run.coll(0)));
}

/* Tables made in the root, in a group and in a group inside another one. */
void test_groups()
{
  DefMaker inner(ops(), "d1"), outer(ops(), "d2"), d(ops(), "d3");
  inner.out("coll", inner.add("x.next", {{"items", add_cells(inner, kFirst)}}));
  outer.out("coll", outer.group("d1", 1)[0]);
  const std::string here = d.add("x.next", {{"items", add_cells(d, kFirst)}}), one = d.group("d1", 1)[0];
  const std::string two = d.group("d1", 1)[0], deep = d.group("d2", 1)[0];
  const std::string start = add_merged(d, here, one), end = add_merged(d, deep, two);
  put_out(d, {here, one, two, deep, start, end, add_merged(d, start, end)});
  MergeBench run({&inner, &outer, &d});
  run.run_ok();
  UT_CHECK(is_text(merge_difference(run.coll(4), run.coll(0), run.coll(1)), ""));
  UT_CHECK(is_text(merge_difference(run.coll(5), run.coll(3), run.coll(2)), ""));
  UT_CHECK(is_text(merge_difference(run.coll(6), run.coll(4), run.coll(5)), ""));
  UT_CHECK(is_text(column_of(run.coll(6), "next", &run.coll(6)), "ref 1 2 - 4 5 - 7 8 - 10 11 -"));
}

/* ---- Columns of placements ---- */

void test_filled_columns()
{
  DefMaker d(ops(), "d1");
  const PartTables p = add_part_tables(d);
  put_out(d, {p.poles, p.arms, p.jointed, p.copies, add_merged(d, p.poles, p.arms), add_merged(d, p.jointed, p.poles),
              add_merged(d, p.poles, p.copies), add_merged(d, p.copies, p.jointed), p.targets});
  MergeBench run({&d});
  run.run_ok();
  const Collection &poles = run.coll(0), &arms = run.coll(1), &jointed = run.coll(2), &copies = run.coll(3);
  const auto has = [](const Collection &items, const Collection &rows,
                      const std::vector<std::pair<const char *, const char *>> &columns) {
    bool good = items.columns().size() == columns.size() + 3; /* and frame, key and prototype */
    for (const auto &[name, want] : columns) {
      good &= is_text(column_of(items, name, &rows), want);
    }
    return good;
  };
  UT_CHECK(is_text(merge_difference(run.coll(4), poles, arms), ""));
  UT_CHECK(has(run.coll(4), poles,
               {{"connector", "string   seat seat"},
                {"connector_kind", "string   arm arm"},
                {"connector_of", "ref - - 0 1"},
                {"mirrored", "bool false false true false"},
                {"scale", "float 1 1 2 0.5"}}));
  UT_CHECK(is_text(merge_difference(run.coll(5), jointed, poles), ""));
  UT_CHECK(has(run.coll(5), poles,
               {{"attached_connector", "string seat seat  "},
                {"attached_to", "ref 0 1 - -"},
                {"connector_kind", "string arm arm  "},
                {"mate", "string revolute revolute fastened fastened"},
                {"mate_connector", "string base base  "},
                {"mate_max", "float 70 70 0 0"},
                {"mate_min", "float -20 -20 0 0"},
                {"mate_name", "string pan pan  "},
                {"mate_offset", "float 0 0 0 0"},
                {"mate_value", "float 15 15 0 0"},
                {"mirrored", "bool false false false false"}}));
  UT_CHECK(is_text(merge_difference(run.coll(6), poles, copies), ""));
  UT_CHECK(has(run.coll(6), run.coll(8), {{"copy_of", "ref - - 0 0 1 1"}}));
  UT_CHECK(is_text(merge_difference(run.coll(7), copies, jointed), ""));
  UT_CHECK(is_text(column_of(run.coll(7), "copy_of", &run.coll(8)), "ref 0 0 1 1 - -"));
  UT_CHECK(is_text(column_of(run.coll(7), "mate"), "string fastened fastened fastened fastened revolute revolute"));
}

/* The ops on assemblies and connectors take a table with filled columns. */
void test_accepted()
{
  for (int kind = 0; kind < 3; kind++) {
    DefMaker d(ops(), "d1");
    const PartTables p = add_part_tables(d);
    const std::string merged = kind == 0 ? add_merged(d, p.arms, p.poles) :
                               kind == 1 ? add_merged(d, p.jointed, p.poles) :
                                           add_merged(d, p.copies, p.poles);
    std::string places = add_places(d, {{"x", 100}, {"y", 200}});
    places = set_column(d, places, "pan", add_numbers(d, places, {{"x", 30}, {"y", 40}}, "key", ops()));
    const std::vector<PoseEntry> poses = kind == 1 ? std::vector<PoseEntry>{{"pan"}} : std::vector<PoseEntry>{};
    const std::string assembly = add_tables(d, {{"parts", merged}});
    const std::string copied = add_copies(d, assembly, places, poses, ops());
    const std::string ends = add_connectors(d, merged);
    const std::string lamp = add_part(d, 5, {{"base", "", {0, 0, 0}, {1, 0, 0}, {0, 0, -1}}});
    d.out("assembly", assembly);
    d.out("assembly", copied);
    const std::string lamps_on = add_mate(d, add_instances(d, ends, lamp), merged, "base");
    put_out(d, {merged, ends, lamps_on, add_table_of(d, copied, "parts"), places, p.copies, p.targets});
    MergeBench run({&d});
    run.run_ok();
    UT_CHECK(is_text(reports_text(run.tables(0)), "") && is_text(reports_text(run.tables(1)), ""));
    const Collection &rows = run.coll(2), &lamps = run.coll(4), &copies = run.coll(5);
    /* arms and poles have two connectors each */
    for (const Collection *table : {&run.coll(3), &lamps, &copies}) {
      UT_CHECK(table->size() == 2 * rows.size());
    }
    for (int row = 0; row < lamps.size(); row++) {
      UT_CHECK(rows.ids()->all().index_of((*lamps.find("attached_to")->refs())[row]) == row / 2);
    }
    if (kind == 1) {
      UT_CHECK(is_text(column_of(copies, "mate_value"), "float 30 30 0 0 40 40 0 0"));
    }
    /* which row a copied part stands on, also for parts that are in the merged table */
    PartKeys want;
    UT_CHECK(add_part_keys(copies, run.coll(6), want) && add_part_keys(run.coll(7), run.coll(8), want));
    UT_CHECK(is_text(wrong_keys(run.r.copy_row_keys, want), ""));
  }
}

/* Joining by copy_of needs a filter first, because the parts that aren't copies have no ref. */
void test_joining_by_copy()
{
  for (const bool filtered : {false, true}) {
    DefMaker d(ops(), "d1");
    const PartTables p = add_part_tables(d);
    std::string parts = add_merged(d, p.poles, p.copies);
    if (filtered) {
      const std::string flags = d.add("column.has_ref", {{"a", get_column(d, parts, "copy_of")}});
      parts = d.add("filter", {{"items", parts}, {"flags", flags}});
    }
    d.out("coll", d.add("attr.join", {{"items", parts},
                                      {"from", remove_column(d, p.targets, "frame")},
                                      {"by", "copy_of"},
                                      {"prefix", "at_"}}));
    MergeBench run({&d});
    if (filtered) {
      run.run_ok();
      UT_CHECK(is_text(column_of(run.coll(0), "at_key"), "string n n s s"));
    }
    else {
      UT_CHECK(run.fails(ErrorCode::OpFailed, "has no ref in \"copy_of\""));
    }
  }
}

/* ---- Errors ---- */

/** Changes the two tables before they are put together. */
using Change = std::function<void(DefMaker &, std::string &first, std::string &second)>;

/** Runs `merge` on kFirst and kSecond, or on poles and jointed arms, after @p change. Without @p message it has to work
 * and give the columns @p names, and otherwise it has to fail with this message. */
bool gives(bool parts, bool common_only, const Change &change, const char *message, const char *names = "")
{
  DefMaker d(ops(), "d1");
  std::string first, second;
  if (parts) {
    const PartTables p = add_part_tables(d);
    first = p.poles;
    second = p.jointed;
  }
  else {
    first = add_cells(d, kFirst);
    second = add_cells(d, kSecond);
  }
  change(d, first, second);
  d.out("coll", add_merged(d, first, second, common_only));
  MergeBench run({&d});
  if (message) {
    return run.fails(ErrorCode::OpFailed, message);
  }
  run.run_ok();
  return is_text(names_text(run.coll(0)), names);
}
/** The same message with and without common_only. */
bool always_fails(bool parts, const std::string &message, const Change &change)
{
  return gives(parts, false, change, message.c_str()) && gives(parts, true, change, message.c_str());
}
void set_whole_numbers(DefMaker &d, std::string &items, const char *name)
{
  items = add_change(d, items, [name](Collection &out, const Collection *) {
    CellsBuilder cells(CellType::Int, out.size());
    for (int row = 0; row < out.size(); row++) {
      cells.add_int(row + 2);
    }
    string why;
    out = with_column(out, name, cells.finish(why));
  });
}

void test_errors_of_rows()
{
  UT_CHECK(always_fails(false, ") of first is also row 0 of second; a table can't have a row twice",
                        [](DefMaker &, std::string &first, std::string &second) { second = first; }));
  /* the last row of first, after the two rows of second */
  UT_CHECK(always_fails(false, ") of first is also row 2 of second; a table can't have a row twice",
                        [](DefMaker &d, std::string &first, std::string &second) {
                          const std::string flags = d.add("column.compare", {{"a", get_column(d, first, "i")},
                                                                             {"op", "greater"},
                                                                             {"number", number(6.5)}});
                          second = add_merged(d, second, d.add("filter", {{"items", first}, {"flags", flags}}));
                        }));
}

void test_errors_of_types()
{
  /* the column @p to of second has the values of its column @p from */
  const auto fails = [](const char *from, const char *to, const char *first, const char *second, const char *hint) {
    const std::string message = std::string("merge: the column \"") + to + "\" has values of the type " + first +
                                " in first, but of the type " + second + " in second" + hint + "; input second";
    return always_fails(false, message, [=](DefMaker &d, std::string &, std::string &items) {
      items = copy_column(d, items, from, to);
    });
  };
  const std::string hint = "; column.math with a number as the second operand makes floats";
  UT_CHECK(fails("f", "i", "int", "float", hint.c_str()));
  UT_CHECK(fails("i", "f", "float", "int", hint.c_str()));
  UT_CHECK(fails("b", "s", "string", "bool", ""));
  /* agreed names, in tables with frames */
  const auto agreed = [](const char *name, const std::string &input, const char *type, const std::string &wanted) {
    return std::string("merge: the column \"") + name + "\" of " + input + " has values of the type " + type +
           ", but in a table with frames it has to have the type " + wanted + "; input " + input;
  };
  UT_CHECK(always_fails(true, agreed("scale", "first", "int", "float" + hint),
                        [](DefMaker &d, std::string &first, std::string &) { set_whole_numbers(d, first, "scale"); }));
  UT_CHECK(always_fails(true, agreed("scale", "second", "int", "float" + hint),
                        [](DefMaker &d, std::string &, std::string &second) { set_whole_numbers(d, second, "scale"); }));
  /* also if both have the same wrong type */
  UT_CHECK(always_fails(true, agreed("scale", "first", "int", "float" + hint),
                        [](DefMaker &d, std::string &first, std::string &second) {
                          set_whole_numbers(d, first, "scale");
                          set_whole_numbers(d, second, "scale");
                        }));
  const auto text_as = [](const char *name) {
    return [name](DefMaker &d, std::string &first, std::string &) { first = copy_column(d, first, "key", name); };
  };
  UT_CHECK(always_fails(true, agreed("copy_of", "first", "string", "ref"), text_as("copy_of")));
  UT_CHECK(always_fails(true, agreed("prototype", "first", "string", "prototype"), text_as("prototype")));
  /* without frames these are ordinary names */
  UT_CHECK(gives(false, false, [](DefMaker &d, std::string &first, std::string &second) {
    first = copy_column(d, first, "i", "copy_of");
    second = copy_column(d, second, "i", "copy_of");
  }, nullptr, "b color copy_of f g i j key s v2 v3 v4"));
}

void test_errors_of_columns()
{
  const std::string hint = "; take such columns out with attr.remove, or set common_only, which leaves out every column "
                           "that one of the tables lacks";
  const auto check = [&](bool parts, const std::string &message, const char *common, const Change &change) {
    const std::string all = "merge: " + message + hint;
    return gives(parts, false, change, all.c_str()) && gives(parts, true, change, nullptr, common);
  };
  UT_CHECK(check(false, "only first has \"s\"", "b color f g i j key v2 v3 v4",
                 [](DefMaker &d, std::string &, std::string &second) { second = remove_column(d, second, "s"); }));
  UT_CHECK(check(false, "only second has \"f\", \"j\"", "b color g i key s v2 v3 v4",
                 [](DefMaker &d, std::string &first, std::string &) {
                   first = remove_column(d, remove_column(d, first, "f"), "j");
                 }));
  UT_CHECK(check(false,
                 R"(only first has "q1", "q2", "q3", "q4", "q5", "q6", "q7", "q8" and 2 more, )"
                 R"(and only second has "p1", "p2", "p3", "p4", "p5", "p6", "p7", "p8")",
                 "b color f g i j key s v2 v3 v4", [](DefMaker &d, std::string &first, std::string &second) {
                   for (const char *name : {"q1", "q2", "q3", "q4", "q5", "q6", "q7", "q8", "q9", "r1"}) {
                     first = copy_column(d, first, "i", name);
                   }
                   for (const char *name : {"p1", "p2", "p3", "p4", "p5", "p6", "p7", "p8"}) {
                     second = copy_column(d, second, "i", name);
                   }
                 }));
  /* the columns of an empty table count */
  UT_CHECK(check(false, "only first has \"own\"", "b color f g i j key s v2 v3 v4",
                 [](DefMaker &d, std::string &first, std::string &) {
                   first = copy_column(d, add_cells(d, {}), "i", "own");
                 }));
  /* nothing is filled in without frames, and a prototype never is */
  UT_CHECK(check(false, "only first has \"scale\"", "b color f g i j key s v2 v3 v4",
                 [](DefMaker &d, std::string &first, std::string &) { first = copy_column(d, first, "f", "scale"); }));
  UT_CHECK(check(true, "only second has \"prototype\"",
                 "attached_connector attached_to connector_kind frame key mate mate_connector mate_max mate_min "
                 "mate_name mate_offset mate_value mirrored",
                 [](DefMaker &d, std::string &first, std::string &) { first = remove_column(d, first, "prototype"); }));
}

void test_two_kinds_of_parents()
{
  const auto message = [](const std::string &placed, const std::string &attached) {
    return "merge: " + placed + " has the column \"connector_of\", and " + attached +
           " has \"attached_to\", which would both name a parent; attach the parts of " + placed +
           " with place.mate too, or, if they need not follow a joint, take out \"connector_of\" and \"connector\" with "
           "attr.remove; input " + placed;
  };
  UT_CHECK(always_fails(true, message("first", "second"),
                        [](DefMaker &d, std::string &first, std::string &) { first = add_part_tables(d).arms; }));
  UT_CHECK(always_fails(true, message("second", "first"),
                        [](DefMaker &d, std::string &first, std::string &second) {
                          first = second;
                          second = add_part_tables(d).arms;
                        }));
  /* both ways out of it */
  const char *const names = "attached_connector attached_to connector_kind frame key mate mate_connector mate_max "
                            "mate_min mate_name mate_offset mate_value mirrored prototype scale";
  UT_CHECK(gives(true, false, [](DefMaker &d, std::string &first, std::string &) {
    const PartTables p = add_part_tables(d);
    first = add_mate(d, p.arms, p.poles, "base");
  }, nullptr, names));
  UT_CHECK(gives(true, false, [](DefMaker &d, std::string &first, std::string &) {
    first = remove_column(d, remove_column(d, add_part_tables(d).arms, "connector_of"), "connector");
  }, nullptr, names));
}

/* ---- Limits ---- */

void test_limits()
{
  for (const int most : {5, 4}) {
    DefMaker d(ops(), "d1");
    d.out("coll", add_merged(d, add_series(d, 0, 3), add_series(d, 10, 2)));
    MergeBench run({&d});
    run.options.limits.max_ids = most;
    UT_CHECK(most == 5 ? run.attempt() : run.fails(ErrorCode::OpFailed, "merge: more than 4 rows"));
  }
  /* two columns of 129 MiB. The two tables share one, which saves half the time and memory */
  DefMaker d(ops(), "d1");
  const auto shared = std::make_shared<CellsPtr>();
  const auto add_texts = [&] {
    return add_change(d, add_series(d, 0, 129), [shared](Collection &out, const Collection *) {
      if (!*shared) {
        const std::string text(size_t(1) << 20, 'x');
        CellsBuilder cells(CellType::String, out.size());
        for (int row = 0; row < out.size(); row++) {
          cells.add_text(text);
        }
        string why;
        *shared = cells.finish(why);
      }
      out = with_column(out, "text", *shared);
    });
  };
  const std::string first = add_texts(), second = add_texts();
  d.out("coll", add_merged(d, first, second));
  MergeBench run({&d});
  UT_CHECK(run.fails(ErrorCode::OpFailed,
                     "merge: the strings of a column can't have more than 268435456 bytes together"));
}

void test_table_of_ops()
{
  OpTable bare;
  string why;
  UT_CHECK(!add_merge(bare, why) && is_text(why.c_str(), "merge needs the type coll in the table first"));
  OpTable twice = ops();
  UT_CHECK(!add_merge(twice, why));
}

/* ---- Times ---- */

void print_times()
{
  for (const int rows : {1000, 100000}) {
    for (const int more : {0, 16}) {
      OpTimer timer("merge", ops());
      DefMaker d(timer.table(), "d1");
      const auto add_table = [&] {
        std::string items = add_series(d, 0, rows);
        for (int i = 0; i < more; i++) {
          items = copy_column(d, items, "number", ("c" + std::to_string(i)).c_str());
        }
        return items;
      };
      const std::string first = add_table(), second = add_table();
      const std::string made = d.add("timed", {{"first", first}, {"second", second}});
      d.out("coll", made);
      timer.print(d, made, (std::to_string(rows) + " rows, " + std::to_string(more + 1) + " col.").c_str());
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  test_rows();
  test_splitting();
  test_empty_tables();
  test_groups();
  test_filled_columns();
  test_accepted();
  test_joining_by_copy();
  test_errors_of_rows();
  test_errors_of_types();
  test_errors_of_columns();
  test_two_kinds_of_parents();
  test_limits();
  test_table_of_ops();
  return ut_test_end();
}
