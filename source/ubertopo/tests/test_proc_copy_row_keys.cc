/* RunOptions::copy_row_keys on small graphs: the key of the row on which each copied part stands
 * (docs/plans/2026-12-29-clicked-rows.md, section 4). Random graphs are in test_proc_copy_row_keys_random.cc. */

#include "support/proc_copy_row_keys.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* The labels of a graph's definitions are d1, d2 and so on. The root is the last one. */
DefMaker new_def(const char *label = "d1")
{
  return DefMaker(key_table(), label);
}

/* The keys of an output's parts in the order of the rows, such as `m0 m1`, with `-` for a part without one. */
std::string keys_of(const KeyBench &b, int output)
{
  const Datum &v = b.r.outputs[output];
  std::string out;
  const auto add = [&](const Collection &items) {
    for (int i = 0; i < items.size(); i++) {
      const string *key = b.r.copy_row_keys.find((*items.ids())[i]);
      out += (out.empty() ? "" : " ") + std::string(key ? key->c_str() : "-");
    }
  };
  if (v.type() == b.table->find_type(kCollType)) {
    add(b.coll(output));
  }
  else if (!v.is_none()) {
    for (int t = 0; t < b.tables(output).size(); t++) {
      add(b.tables(output).items(t));
    }
  }
  return out;
}

/* Runs twice, the second time with every result from the cache, and each time beside a run without the option. Both
 * runs have to give the keys @p want, a text for each output, and @p parts parts altogether. */
bool gives_keys(KeyBench &b, const std::vector<std::string> &want, int parts, bool ok = true)
{
  KeyBench plain;
  plain.program = b.program;
  plain.layout = b.layout;
  plain.values = b.values;
  plain.options = b.options;
  plain.options.copy_row_keys = false;
  b.cache.clear();
  for (int round = 0; round < 2; round++) {
    std::string why;
    if (b.attempt() != ok || plain.attempt() != ok) {
      why = std::string("another end: ") + b.r.error.describe().c_str();
    }
    why = why.empty() ? run_difference(b, plain) : why;
    if (why.empty() && (plain.r.copy_row_keys.parts.size() > 0 || plain.r.copy_row_keys.texts.size() > 0)) {
      why = "keys without the option";
    }
    if (why.empty() && round == 1 && ok && b.r.stats.op_runs != 0) {
      why = "the second run called an op";
    }
    for (size_t i = 0; i < want.size() && why.empty(); i++) {
      const std::string got = keys_of(b, int(i));
      why = got == want[i] ? "" : "output " + std::to_string(i) + " has the keys " + got + ", wanted " + want[i];
    }
    if (why.empty() && int(b.r.copy_row_keys.parts.size()) != parts) {
      why = std::to_string(b.r.copy_row_keys.parts.size()) + " parts";
    }
    if (!why.empty()) {
      fprintf(stderr, "run %d: %s\n", round, why.c_str());
      return false;
    }
  }
  return true;
}
bool gives_keys(const std::vector<const DefMaker *> &defs, const std::vector<std::string> &want, int parts)
{
  KeyBench b(defs);
  return gives_keys(b, want, parts);
}

/* Two parts in two tables, on three rows. The parts that aren't copied have no key. */
void test_plain()
{
  DefMaker d = new_def();
  const std::string box = add_instances(d, add_origin(d), add_part(d, 1, {}));
  const std::string ball = add_instances(d, add_origin(d), add_part(d, 2, {}));
  const std::string parts = add_tables(d, {{"boxes", box}, {"balls", ball}});
  d.out("assembly", add_copies(d, parts, add_row(d, 3)));
  d.out("assembly", parts);
  KeyBench b({&d});
  UT_CHECK(gives_keys(b, {"m0 m1 m2 m0 m1 m2", "- -"}, 6));
  UT_CHECK(b.r.copy_row_keys.texts.size() == 3);

  /* the copies aren't in an output */
  DefMaker e = new_def();
  const std::string copies = add_copies(e, add_box(e), add_row(e, 3));
  e.out("assembly", add_box(e, 2));
  /* and here they are, without the assembly */
  e.out("coll", e.add("test.table", {{"parts", copies}, {"at", whole(0)}}));
  UT_CHECK(gives_keys({&e}, {"-", "m0 m1 m2"}, 3));
}

void test_groups()
{
  /* two levels of groups */
  DefMaker inner = new_def(), middle = new_def("d2"), outer = new_def("d3");
  inner.out("assembly", add_copies(inner, add_box(inner), add_row(inner, 2)));
  middle.out("assembly", middle.group("d1", 1)[0]);
  outer.out("assembly", outer.group("d2", 1)[0]);
  UT_CHECK(gives_keys({&inner, &middle, &outer}, {"m0 m1"}, 2));

  /* the same group twice, with other keys: the ids inside are the same */
  DefMaker named = new_def(), twice = new_def("d2");
  const std::string text = named.in("string");
  named.out("assembly", add_copies(named, add_box(named), add_key_text(named, add_row(named, 2), text)));
  twice.out("assembly", twice.group("d1", 1, {text_value("p")})[0]);
  twice.out("assembly", twice.group("d1", 1, {text_value("q")})[0]);
  UT_CHECK(gives_keys({&named, &twice}, {"p/m0 p/m1", "q/m0 q/m1"}, 4));

  /* two such groups in a group that is there twice too */
  DefMaker both = new_def("d2"), four = new_def("d3");
  const std::string given = both.in("string");
  both.out("assembly", both.group("d1", 1, {given})[0]);
  both.out("assembly", both.group("d1", 1, {text_value("b")})[0]);
  for (const char *name : {"x", "y"}) {
    for (const std::string &out : four.group("d2", 2, {text_value(name)})) {
      four.out("assembly", out);
    }
  }
  UT_CHECK(gives_keys({&named, &both, &four}, {"x/m0 x/m1", "b/m0 b/m1", "y/m0 y/m1", "b/m0 b/m1"}, 8));

  /* places from one group in another, which changes their keys */
  DefMaker places = new_def(), copies = new_def("d2"), last = new_def("d3");
  places.out("coll", add_row(places, 2));
  const std::string at = copies.in("coll");
  copies.out("assembly", add_copies(copies, add_box(copies), add_key_text(copies, at, text_value("in"))));
  last.out("assembly", last.group("d2", 1, {last.group("d1", 1)[0]})[0]);
  UT_CHECK(gives_keys({&places, &copies, &last}, {"in/m0 in/m1"}, 2));
}

/* Two ops get the same rows with different keys. The column `copy_of` is the same in both. */
void test_one_table_two_keys()
{
  DefMaker d = new_def();
  const std::string at = add_row(d, 2), parts = add_box(d);
  d.out("assembly", add_copies(d, parts, at));
  d.out("assembly", add_copies(d, parts, add_key_text(d, at, text_value("x"))));
  KeyBench b({&d});
  UT_CHECK(gives_keys(b, {"m0 m1", "x/m0 x/m1"}, 4));
  UT_CHECK(b.tables(0).items(0).find(kCopyOfColumn)->hash() == b.tables(1).items(0).find(kCopyOfColumn)->hash());

  /* the key is changed only after the copies were made */
  DefMaker e = new_def();
  const std::string before = add_row(e, 2);
  e.out("assembly", add_copies(e, add_box(e), before));
  e.out("coll", add_key_text(e, before, text_value("late")));
  UT_CHECK(gives_keys({&e}, {"m0 m1", "- -"}, 2));

  /* only the side of a switch that was chosen */
  for (const bool yes : {false, true}) {
    DefMaker s = new_def();
    const std::string rows = add_row(s, 2), box = add_box(s);
    s.out("assembly", s.add("switch.assembly", {{"choice", flag_value(yes)},
                                                {"no", add_copies(s, box, rows)},
                                                {"yes", add_copies(s, box, add_key_text(s, rows, text_value("x")))}}));
    UT_CHECK(gives_keys({&s}, {yes ? "x/m0 x/m1" : "m0 m1"}, 2));
  }
}

/* The outer row counts. The parts of the first copying have other ids, and are there only if they are shown too. */
void test_copy_of_a_copy()
{
  DefMaker d = new_def();
  const std::string lamps = add_copies(d, add_box(d), add_row(d, 2));
  const std::string yards = add_copies(d, lamps, add_places(d, {{"yard"}, {"lot", 50}}));
  d.out("assembly", yards);
  UT_CHECK(gives_keys({&d}, {"yard yard lot lot"}, 4));
  d.out("assembly", lamps);
  UT_CHECK(gives_keys({&d}, {"yard yard lot lot", "m0 m1"}, 6));

  /* copied inside a group and again outside, on rows without a key: nothing, and not the inner key */
  DefMaker in = new_def(), out = new_def("d2");
  in.out("assembly", add_copies(in, add_box(in), add_row(in, 2)));
  const std::string inner = out.group("d1", 1)[0];
  out.out("assembly", add_copies(out, inner, add_places(out, {{"north"}, {"south", 50}})));
  out.out("assembly", add_copies(out, inner, remove_column(out, add_row(out, 2), "key")));
  UT_CHECK(gives_keys({&in, &out}, {"north north south south", "- - - -"}, 4));

  /* the copies themselves are the places */
  DefMaker e = new_def();
  const std::string posts = add_copies(e, add_box(e), add_row(e, 2));
  const std::string at = e.add("test.table", {{"parts", posts}, {"at", whole(0)}});
  e.out("assembly", add_copies(e, add_box(e, 2), at));
  UT_CHECK(gives_keys({&e}, {"o o"}, 2)); /* the key of the box, which its copies have too */
}

void test_places()
{
  /* connectors of posts, some of which were filtered out: a connector's row has the post's key */
  DefMaker d = new_def();
  const std::string some = add_filter(d, add_row(d, 3), "key", "m1");
  const std::string posts = add_instances(d, some, add_part(d, 2, {{"top", "", {0, 0, 3}}, {"side", "", {1, 0, 0}}}));
  d.out("assembly", add_copies(d, add_box(d), add_connectors(d, posts)));
  UT_CHECK(gives_keys({&d}, {"m1 m1"}, 2));

  /* no column `key`, one of numbers, an empty key, and no rows at all */
  DefMaker e = new_def();
  const std::string parts = add_box(e), row = add_row(e, 2);
  e.out("assembly", add_copies(e, parts, remove_column(e, row, "key")));
  e.out("assembly", add_copies(e, parts, add_stations(e, {{1, {1, 0, 0}}, {2, {2, 0, 0}}})));
  const std::string no_text = e.add("column.text", {{"rows", row}, {"text", text_value("")}});
  e.out("assembly", add_copies(e, parts, set_column(e, row, "key", no_text)));
  e.out("assembly", add_copies(e, parts, add_places(e, {{""}, {"b", 5}})));
  e.out("assembly", add_copies(e, parts, add_filter(e, row, "key", "nothing")));
  UT_CHECK(gives_keys({&e}, {"- -", "- -", "- -", "- b", ""}, 1));

  /* one key for all: its text is there once, also from two tables */
  DefMaker f = new_def();
  for (int i = 0; i < 2; i++) {
    const std::string at = add_row(f, 5);
    const std::string same = f.add("column.text", {{"rows", at}, {"text", text_value("same")}});
    f.out("assembly", add_copies(f, add_box(f), set_column(f, at, "key", same)));
  }
  KeyBench b({&f});
  UT_CHECK(gives_keys(b, {"same same same same same", "same same same same same"}, 10));
  UT_CHECK(b.r.copy_row_keys.texts.size() == 1);

  /* `copy_of` that no copying made */
  DefMaker g = new_def();
  const std::string made = add_instances(g, add_row(g, 2), add_part(g, 2, {{"top", "", {0, 0, 3}}}));
  const std::string tops = add_instances(g, add_connectors(g, made), add_part(g, 3, {}));
  g.out("coll", set_column(g, tops, kCopyOfColumn, get_column(g, tops, kConnectorOfColumn)));
  UT_CHECK(gives_keys({&g}, {"- -"}, 0));
}

/* An op that isn't assembly.place and keeps the ids of its items. In a group those are from outside, so leaving the
 * group doesn't change them. */
void test_kept_ids()
{
  OpTable table = key_table();
  const TypeId coll = table.find_type(kCollType);
  OpDef mark = make_op("x.mark", 1, {input("items", coll), input("rows", coll)}, {{"items", coll}});
  mark.fn = [](OpCall &call) {
    Collection out = call.object<Collection>(0);
    string why;
    CellsBuilder refs(CellType::Ref, out.size());
    for (int i = 0; i < out.size(); i++) {
      refs.add_ref((*call.object<Collection>(1).ids())[i]);
    }
    out.set(kCopyOfColumn, refs.finish(why));
    call.give(0, make_object(std::move(out)));
  };
  mark.copy_rows_input = 1;
  string why;
  UT_CHECK(table.add_op(std::move(mark), why) >= 0);
  DefMaker in(table, "d1"), out(table, "d2");
  const std::string items = in.in("coll"), rows = in.in("coll");
  in.out("coll", in.add("x.mark", {{"items", items}, {"rows", rows}}));
  out.out("coll", out.group("d1", 1, {add_row(out, 2), add_places(out, {{"yard"}, {"lot", 50}})})[0]);
  KeyBench b;
  b.table = &table;
  use_defs(b, {&in, &out});
  UT_CHECK(b.attempt() && keys_of(b, 0) == "yard lot" && b.r.copy_row_keys.parts.size() == 2);
}

/* Copies from an earlier run have a key only if this run makes them too. */
void test_feedback()
{
  DefMaker d = new_def();
  const std::string box = add_box(d);
  const std::string read = d.add("feedback.read.assembly", {{"initial", add_copies(d, box, add_row(d, 2))}});
  const std::string next = add_copies(d, box, add_places(d, {{"yard"}, {"lot", 50}}));
  d.add("feedback.write.assembly", {{"pair", other_output(read, "pair")}, {"value", next}});
  d.out("assembly", read);
  KeyBench b({&d});
  b.run_ok();
  UT_CHECK(keys_of(b, 0) == "m0 m1" && b.r.copy_row_keys.parts.size() == 2);
  b.run_ok();
  UT_CHECK(keys_of(b, 0) == "yard lot" && b.r.copy_row_keys.parts.size() == 2);
  b.options.each_output = true; /* the writes aren't worked out */
  UT_CHECK(b.attempt() && keys_of(b, 0) == "- -" && b.r.copy_row_keys.parts.size() == 0);
}

void test_errors()
{
  /* a joint that isn't there */
  DefMaker d = new_def();
  const std::string parts = add_box(d), at = add_row(d, 2);
  const std::string good = add_copies(d, parts, at), bad = add_copies(d, parts, at, {{"nothere"}}, key_table());
  d.out("assembly", good);
  d.out("assembly", bad);
  d.out("assembly", add_copies(d, good, add_places(d, {{"yard"}})));
  KeyBench b({&d});
  b.options.each_output = true;
  UT_CHECK(gives_keys(b, {"m0 m1", "", "yard yard"}, 4, false));
  UT_CHECK(b.r.outputs[1].is_none() && b.r.errors[1].code != ErrorCode::None);
  b.options.each_output = false;
  UT_CHECK(gives_keys(b, {}, 0, false));
  UT_CHECK(b.r.copy_row_keys.texts.size() == 0 && b.r.outputs.size() == 0);

  /* a limit ends the run in the middle, and the result of a run before is gone */
  DefMaker e = new_def();
  e.out("assembly", add_copies(e, add_box(e), add_row(e, 2)));
  KeyBench limited({&e});
  UT_CHECK(gives_keys(limited, {"m0 m1"}, 2));
  for (const bool each : {false, true}) {
    limited.options.each_output = each;
    limited.options.limits.max_steps = 3;
    UT_CHECK(gives_keys(limited, {}, 0, false));
  }

  /* a strict run that is refused before anything is evaluated */
  OpTable loose = key_table();
  const TypeId type = loose.find_type(kAssemblyType);
  OpDef op = make_op("x.loose", 1, {input("a", type)}, {{"b", type}});
  op.fn = [](OpCall &call) { call.give(0, make_object(AssemblyTables(call.object<AssemblyTables>(0)))); };
  string why;
  UT_CHECK(loose.add_op(op, why) >= 0);
  DefMaker f(loose, "d1");
  f.out("assembly", f.add("x.loose", {{"a", add_copies(f, add_box(f), add_row(f, 2))}}));
  KeyBench strict;
  strict.table = &loose;
  use_defs(strict, {&f});
  for (const bool each : {false, true}) {
    strict.options.each_output = each;
    strict.options.tier = RunTier::Fast;
    UT_CHECK(strict.attempt() && keys_of(strict, 0) == "m0 m1");
    strict.options.tier = RunTier::Strict;
    UT_CHECK(!strict.attempt() && strict.r.error.code == ErrorCode::NotStrict);
    UT_CHECK(strict.r.copy_row_keys.parts.size() == 0 && strict.r.copy_row_keys.texts.size() == 0);
  }
}

/* The flag is only for this option. */
void test_flag()
{
  const OpDef *place = key_table().op(key_table().find_op("assembly.place"));
  UT_CHECK(place && view(place->inputs[place->copy_rows_input].name) == "frames");
  int flagged = 0;
  for (int i = 0; i < key_table().op_count(); i++) {
    flagged += key_table().op(i)->copy_rows_input >= 0;
  }
  UT_CHECK(flagged == 1);
  OpDef wrong = make_op("x.wrong", 1, {input("a", kInt)}, {{"b", kInt}});
  wrong.fn = [](OpCall &) {};
  wrong.copy_rows_input = 1;
  string why;
  OpTable t = key_table();
  UT_CHECK(t.add_op(wrong, why) < 0 && why.size() > 0);

  /* the same op under another name, with the flag and without: only the keys differ, also with one cache for both */
  OpTable tables[2] = {key_table(), key_table()};
  for (int with = 0; with < 2; with++) {
    OpDef op = *place;
    op.name = "x.place";
    op.copy_rows_input = with ? place->copy_rows_input : -1;
    UT_CHECK(tables[with].add_op(std::move(op), why) >= 0);
  }
  DefMaker d(tables[0], "d1");
  const Value poses = pose_list({}, tables[0]);
  d.out("assembly", d.add("x.place", {{"parts", add_box(d)}, {"frames", add_row(d, 2)}, {"poses", poses}}));
  KeyBench b;
  b.table = &tables[0];
  use_defs(b, {&d});
  UT_CHECK(b.attempt() && b.r.stats.op_runs > 0 && keys_of(b, 0) == "- -");
  const Hash128 before = b.r.outputs[0].hash();
  b.table = &tables[1];
  UT_CHECK(b.attempt() && b.r.stats.op_runs == 0 && b.r.outputs[0].hash() == before && keys_of(b, 0) == "m0 m1");
}

} // namespace

int main()
{
  test_plain();
  test_groups();
  test_one_table_two_keys();
  test_copy_of_a_copy();
  test_places();
  test_kept_ids();
  test_feedback();
  test_errors();
  test_flag();
  return ut_test_end();
}
