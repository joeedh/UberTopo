/* The proof graph of plan 4, a line of poles, from the texts in data/proc and without coredcc
 * (docs/plans/2026-12-24-placement-record/proof.md). test_dcc_proc_placement makes the same graph in a document.
 *
 *   test_proc_placement_proof            checks the result, and compares with data/proc/placement.expected.txt
 *   test_proc_placement_proof --print    prints the tables, for people
 *   test_proc_placement_proof --times    measures; nothing is compared with a limit
 *   test_proc_placement_proof --bytes    measures the memory for each instance, which takes two minutes */

#include "support/proc_placement_proof.h"
#include "support/proc_sizes.h"

#include <cstring>

using namespace ubertopo::test;

namespace {

using Kind = ValueSlot::Kind;

/* The definitions of placement.graph.txt. */
constexpr const char *kPole = "d1", *kLine = "d4", *kRoot = "d7";

struct Proof : Bench {
  explicit Proof(const std::string &text = read_file("placement.graph.txt"))
  {
    table = &proof_table();
    options.tier = RunTier::Strict;
    use(text);
  }
  /** The values of the file. */
  void load()
  {
    Error error;
    const std::string text = read_file("placement.values.txt");
    const Hash128 graph = hash_graph_text(read_file("placement.graph.txt"));
    if (!read_values(text, program, *table, layout, graph, Limits(), values, error)) {
      fprintf(stderr, "%s\n", error.describe().c_str());
      UT_CHECK(false);
      exit(1);
    }
  }
  void set_poles(int count)
  {
    set(kLine, kStationsNode, whole(count), Kind::Input, 0);
  }
  void set_timber(double height)
  {
    set(kRoot, kTimberNode, number(height), Kind::Input, 1);
  }
  void set_seat(const char *name)
  {
    set(kPole, kSeatNode, text_value(name), Kind::Input, 1);
  }
};

void test_files()
{
  const std::string graph = read_file("placement.graph.txt"), expected = read_file("placement.expected.txt");
  Proof f;
  f.load();
  UT_CHECK(view(write_graph(f.program, *f.table, f.layout).text) == graph);
  UT_CHECK(view(write_values(f.program, *f.table, f.layout, f.values, hash_graph_text(graph))) ==
           read_file("placement.values.txt"));
  f.run_ok();
  check_proof(f.r);
  check_made_prototypes(f.r);
  UT_CHECK(is_text(placement_hashes(f.r), expected.c_str()));
  /* from the cache */
  f.run_ok();
  UT_CHECK(f.r.stats.op_runs == 0 && placement_hashes(f.r) == expected);
}

void test_edits()
{
  const std::string expected = read_file("placement.expected.txt");
  Proof f;
  f.load();
  f.run_ok();
  const Vector<Datum> first = f.r.outputs;
  f.set_timber(8.5);
  f.run_ok();
  check_proof(f.r, {8.5, 10});
  check_only_timber_changed(first, f.r);
  UT_CHECK(f.runs("proto.make.body") == 1 && f.runs("random.pick") == 0);
  f.set_timber(8);
  f.run_ok();
  UT_CHECK(f.r.stats.op_runs == 0 && placement_hashes(f.r) == expected);

  f.set_seat("saddle");
  UT_CHECK(f.fails(ErrorCode::OpFailed, "place.connectors: row 0 (id "));
  UT_CHECK(f.fails(ErrorCode::OpFailed, "its prototype has no connector \"seat\"; it has \"saddle\""));
  UT_CHECK(f.r.error.node == kSeatsNode);
  f.set_seat("seat");
  f.run_ok();
  UT_CHECK(f.r.stats.op_runs == 0 && placement_hashes(f.r) == expected);
}

/** The plan's numbers don't depend on which poles are picked. */
void test_seeds()
{
  Proof f;
  f.load();
  size_t kinds[3] = {};
  for (int seed = 0; seed < 10; seed++) {
    f.values.inputs[0] = whole(seed);
    f.run_ok();
    check_proof(f.r);
    kinds[pole_kinds(f.r)]++;
  }
  UT_CHECK(kinds[2] > 0);
}

/* ---- The size of the cache ---- */

Size proof_size(int poles)
{
  Proof f;
  f.load();
  f.set_poles(poles);
  f.run_ok();
  return measure(f);
}

void test_size()
{
  for (const int poles : {4, 50}) {
    UT_CHECK(good_size("the cache of the line of poles", proof_size(poles)));
  }
}

/* ---- By hand: the same line in other graphs ---- */

void replace(std::string &text, const std::string &from, const std::string &to)
{
  const size_t at = text.find(from);
  UT_CHECK(at != std::string::npos);
  if (at != std::string::npos) {
    text.replace(at, from.size(), to);
  }
}
/** Takes out the text from the start of @p first to the start of @p last. */
void take_out(std::string &text, const std::string &first, const std::string &last)
{
  const size_t from = text.find(first), to = text.find(last, from);
  UT_CHECK(from != std::string::npos && to != std::string::npos);
  text.erase(from, to - from);
}

/** The proof graph without its body. */
std::string without_body()
{
  std::string text = read_file("placement.graph.txt");
  take_out(text, "op body.merge", "op column.compare");
  take_out(text, "  out 10 body", "  node 101 group d1");
  take_out(text, "  node 108 body.realize", "  result 2 = 105 3");
  take_out(text, "  result 10 =", "end\n");
  return text;
}

/** The nodes that make the list of the two poles, with these ids. */
std::string pole_types(int first)
{
  const auto id = [&](int i) { return std::to_string(first + i); };
  return "  node " + id(0) + " group d1\n    1 = value\n  node " + id(1) + " group d1\n    1 = value\n  node " + id(2) +
         " proto.entry\n    before = none\n    name = value\n    prototype = " + id(0) + " 2\n  node " + id(3) +
         " proto.entry\n    before = " + id(2) + " items\n    name = value\n    prototype = " + id(1) + " 2\n";
}
void set_pole_types(Bench &b, const char *def, int first)
{
  b.set(def, first, number(8), Kind::Input, 1);
  b.set(def, first + 1, number(10), Kind::Input, 1);
  b.set(def, first + 2, text_value("timber"), Kind::Input, 1);
  b.set(def, first + 3, text_value("steel"), Kind::Input, 1);
}

/** The definitions of the prototypes and of the line. */
std::string line_defs()
{
  std::string text = read_file("placement.graph.txt");
  text.erase(0, text.find("def d1 group"));
  text.erase(text.find("def d5 group"));
  return text;
}

/** Gives the definitions of line_defs() the values of the file. The others have to get theirs in another way, as their
 * labels stand for something else there. Nodes that were added to a definition come before those of the file. */
void copy_line_values(Bench &b)
{
  Proof file;
  file.load();
  for (size_t d = 0; d < file.program.defs.size(); d++) {
    for (size_t e = 0; e < b.program.defs.size(); e++) {
      const std::string_view label = view(file.program.defs[d].label);
      if (view(b.program.defs[e].label) == label && label <= kLine) {
        const size_t count = file.values.defs[d].size(), first = b.values.defs[e].size() - count;
        for (size_t i = 0; i < count; i++) {
          b.values.defs[e][first + i] = file.values.defs[d][i];
        }
      }
    }
  }
  b.values.inputs[0] = whole(1);
}

/** The line's own nodes in the root, or the line @p groups groups deep. The outputs are its three tables. */
void use_one_line(Proof &b, int groups)
{
  std::string defs = line_defs();
  const std::string root = "d" + std::to_string(4 + groups);
  if (groups == 0) {
    replace(defs, "def d4 group\n  in 1 coll \"types\"\n", "def d4 root\n");
    replace(defs, "from = in 1\n", "from = 54 items\n");
    replace(defs, "  node 101 test.stations", pole_types(51) + "  node 101 test.stations");
  }
  std::string inner = kLine;
  for (int i = 1; i <= groups; i++) {
    const bool last = i == groups;
    const std::string label = "d" + std::to_string(4 + i);
    defs += "def " + label + (last ? " root\n" : " group\n  in 1 coll \"types\"\n") +
            "  in 2 int \"seed\"\n  out 3 coll \"poles\"\n  out 4 coll \"arms\"\n  out 5 coll \"insulators\"\n" +
            (last ? pole_types(51) : "") + "  node 101 group " + inner + "\n    1 = " + (last ? "54 items" : "in 1") +
            "\n    2 = in 2\n  result 3 = 101 3\n  result 4 = 101 4\n  result 5 = 101 5\n";
    inner = label;
  }
  b.use(graph_text(defs));
  copy_line_values(b);
  set_pole_types(b, root.c_str(), 51);
}

/** Lines at the depths 1 to @p depths. The arm and the insulator are made in each line, or once in the root. */
void use_lines(Proof &b, int depths, bool passed_in)
{
  std::string defs = line_defs();
  const std::string more_in = passed_in ? "  in 8 proto \"arm\"\n  in 9 proto \"insulator\"\n" : "";
  if (passed_in) {
    replace(defs, "  in 2 int \"seed\"\n", "  in 2 int \"seed\"\n" + more_in);
    replace(defs, "  node 110 group d2\n", "");
    replace(defs, "  node 117 group d3\n", "");
    replace(defs, "prototype = 110 1", "prototype = in 8");
    replace(defs, "prototype = 117 1", "prototype = in 9");
  }
  const std::string root_label = "d" + std::to_string(4 + depths);
  std::string root = "def " + root_label + " root\n  in 1 int \"seed\"\n", nodes = pole_types(51), results;
  if (passed_in) {
    nodes += "  node 55 group d2\n  node 56 group d3\n";
  }
  std::string inner = kLine;
  for (int i = 1; i <= depths; i++) {
    const std::string node = std::to_string(300 + i);
    nodes += "  node " + node + " group " + inner + "\n    1 = 54 items\n    2 = in 1\n" +
             (passed_in ? "    8 = 55 1\n    9 = 56 1\n" : "");
    for (int t = 3; t <= 5; t++) {
      const std::string out = std::to_string(10 * i + t);
      root += "  out " + out + " coll \"" + out + "\"\n";
      results += "  result " + out + " = " + node + " " + std::to_string(t) + "\n";
    }
    const std::string label = "d" + std::to_string(4 + i);
    if (i < depths) {
      defs += "def " + label + " group\n  in 1 coll \"types\"\n  in 2 int \"seed\"\n" + more_in +
              "  out 3 coll \"poles\"\n  out 4 coll \"arms\"\n  out 5 coll \"insulators\"\n  node 101 group " + inner +
              "\n    1 = in 1\n    2 = in 2\n" + (passed_in ? "    8 = in 8\n    9 = in 9\n" : "") +
              "  result 3 = 101 3\n  result 4 = 101 4\n  result 5 = 101 5\n";
    }
    inner = label;
  }
  b.use(graph_text(defs + root + nodes + results));
  copy_line_values(b);
  set_pole_types(b, root_label.c_str(), 51);
}

/* ---- By hand: the measurements ---- */

void line(const char *what, double ms, const Bench &b)
{
  printf("  %-44s %10.4f ms, %4d ops run, %4d found\n", what, ms, int(b.r.stats.op_runs), int(b.r.stats.cache_hits));
}

void print_ops(const Bench &b)
{
  printf("    ops run:");
  for (int op = 0; op < int(b.r.stats.runs_of.size()); op++) {
    if (b.r.stats.runs_of[op] > 0) {
      printf(" %s %d", b.table->op(op)->name.c_str(), int(b.r.stats.runs_of[op]));
    }
  }
  printf("\n");
}

void times(const char *what, const std::string &text, int poles, int rounds)
{
  Proof file, f(text);
  file.load();
  copy_values(file, f);
  f.options.tier = RunTier::Fast;
  f.set_poles(poles);
  printf("%d poles in each of 2 lines, %s\n", poles, what);
  line("the first run", median_ms(rounds, [&] {
         f.cache.clear();
         f.run_ok();
       }), f);
  line("nothing changed", median_ms(501, [&] { f.run_ok(); }), f);
  int round = 0;
  const auto taller = [&] {
    f.set_timber(8 + ++round * 0.015625);
    f.run_ok();
  };
  line("the timber poles taller", median_ms(rounds, taller), f);
  print_ops(f);
  f.cache.clear();
  f.run_ok();
  const RunStats &s = f.r.stats;
  printf("  max_bytes counts %.4f MB: given %.4f, results %.4f, renamed %.4f\n",
         double(s.given_bytes + s.result_bytes + s.renamed_bytes) * 1e-6, double(s.given_bytes) * 1e-6,
         double(s.result_bytes) * 1e-6, double(s.renamed_bytes) * 1e-6);
  print("the cache", measure(f));
}

/** What each table of a line takes alone, for each of its rows. */
void instance_bytes(int rows)
{
  constexpr const char *kNames[] = {"poles", "arms", "insulators"};
  for (int table = 0; table < 3; table++) {
    printf("  %7d %-11s", rows, kNames[table]);
    for (int groups = 0; groups <= 3; groups++) {
      Proof b;
      use_one_line(b, groups);
      b.set_poles(table == kInsulators ? rows / 2 : rows);
      b.run_ok();
      Datum kept = b.r.outputs[table];
      const Collection &items = static_cast<const Collection &>(*kept.object());
      UT_CHECK(items.size() == rows);
      b.r = RunResult();
      b.state = State();
      b.cache.clear();
      const int64_t counted = estimate_with_parts(b.table->type(kept.type())->fns, items), before = allocated_bytes();
      kept = Datum();
      printf("  %6.1f (%6.1f)", double(before - allocated_bytes()) / rows, double(counted) / rows);
    }
    printf("\n");
  }
}

void depths(int poles, int rounds)
{
  printf("lines of %d poles at the depths 1 to n\n", poles);
  for (const int n : {1, 3}) {
    for (const bool passed_in : {false, true}) {
      Proof b;
      use_lines(b, n, passed_in);
      b.options.tier = RunTier::Fast;
      b.set_poles(poles);
      const double ms = median_ms(rounds, [&] {
        b.cache.clear();
        b.run_ok();
      });
      std::set<const Object *> made;
      for (const Datum &d : b.r.outputs) {
        for (const ObjectPtr &p : static_cast<const Collection &>(*d.object()).find(kPrototypeColumn)->prototypes()) {
          made.insert(p.get());
        }
      }
      const std::string what = "n = " + std::to_string(n) + (passed_in ? ", passed in" : ", made inside");
      line(what.c_str(), ms, b);
      printf("    %d boxes and %d prototypes made, %d in the tables\n", int(b.runs("body.box")),
             int(b.runs("proto.make.body")), int(made.size()));
      print("the cache", measure(b));
    }
  }
}

void print_tables()
{
  Proof f;
  f.load();
  f.run_ok();
  for (int i = 0; i < kProofBody; i++) {
    const Collection &c = proof_items(f.r, i / kProofTables, i % kProofTables);
    printf("%s: %d rows\n", kProofNames[i], c.size());
    for (const Collection::Column &column : c.columns()) {
      printf("  %-20s %s\n", column.name.c_str(), cells_text(*column.cells).c_str());
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--print")) {
    print_tables();
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    const std::string whole_graph = read_file("placement.graph.txt");
    times("with the body", whole_graph, 4, 101);
    times("without the body", without_body(), 4, 101);
    times("with the body", whole_graph, 1000, 5);
    times("without the body", without_body(), 1000, 11);
    depths(4, 101);
    depths(1000, 7);
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--bytes")) {
    printf("bytes for each row of a table alone, after leaving 0, 1, 2 and 3 groups: real (estimate)\n");
    for (const int rows : {1000, 10000, 100000}) {
      instance_bytes(rows);
    }
    return ut_test_end();
  }
  test_files();
  test_edits();
  test_seeds();
  test_size();
  return ut_test_end();
}
