/* The proof graphs of docs/plans/2026-12-24-barriers-and-power-lines/proof.md in documents: a power line, a fence with
 * a noise wall, and a line of joined poles. test_proc_barriers_proof runs the same graphs from tests/data/proc, without
 * coredcc.
 *
 *   test_dcc_proc_barriers              all tests
 *   test_dcc_proc_barriers --write DIR  writes the graphs' texts, their values and their expected hashes */

#include "proc_barriers_proof.h"
#include "proc_proof_doc.h"

#include <cstring>

namespace {

struct Proof {
  const char *name;
  Recipe (*recipe)();
};
constexpr Proof kProofs[] = {
    {"power_line", power_line_recipe}, {"barriers", barriers_recipe}, {"joined_pole", joined_pole_recipe}};

struct BarrierDoc : ProofDoc {
  explicit BarrierDoc(Recipe (*recipe)(), uint64_t seed = 0, bool undoable = false)
      : ProofDoc(recipe(), test::output_hashes, seed, undoable)
  {
  }
};

/* P1 of all three graphs: the document gives the texts and the hashes of the files. The texts are read and written
 * once more, and the graph is changed as someone uses it. */
void test_p1()
{
  const struct {
    int64_t input;
    cd::PropValue value;
  } changes[3][3] = {
      {{test::kPoleHeight, number(11)},
       {test::kSag, number(2)},
       {test::kOtherMaterial, cd::PropValue::ofString("steel \"new\"")}},
      {{test::kPorosity, number(0.3)}, {test::kPostSpacing, number(2)}, {test::kFenceHeight, number(1.8)}},
      {{test::kJoinedArmWidth, number(3)},
       {test::kJoinedCap, cd::PropValue::ofBool(false)},
       {test::kJoinedSag, number(2)}}};
  for (int i = 0; i < 3; i++) {
    BarrierDoc d(kProofs[i].recipe);
    check_p1(d, kProofs[i].name);
    const std::string first = d.hashes(d.r);
    std::set<std::string> seen = {first};
    for (const auto &c : changes[i]) {
      UT_CHECK(d.set(c.input, c.value) && d.run() && seen.insert(d.hashes(d.r)).second);
    }
    UT_CHECK(d.undo() && d.undo() && d.undo() && d.run() && d.r.stats.op_runs == 0 && d.hashes(d.r) == first);

    proc::Program program;
    proc::Layout layout;
    proc::RunValues values;
    proc::Error error;
    UT_CHECK(d.set(changes[i][2].input, changes[i][2].value) && d.run());
    UT_CHECK(proc::read_graph(d.graph_text(), d.table, proc::Limits(), program, layout, error));
    const proc::GraphText again = proc::write_graph(program, d.table, layout);
    UT_CHECK(same(str(again.text), d.graph_text()));
    UT_CHECK(proc::read_values(d.values_text(), program, d.table, layout, again.hash, proc::Limits(), values, error));
    UT_CHECK(same(str(proc::write_values(program, d.table, layout, values, again.hash)), d.values_text()));
  }
}

/* In whichever order an author makes the nodes and links, the texts are the same. */
void test_orders()
{
  for (const Proof &p : kProofs) {
    for (uint64_t seed = 1; seed <= 12; seed++) {
      BarrierDoc d(p.recipe, seed);
      const Text t = d.good(d.root.h);
      UT_CHECK(t.warnings.empty());
      UT_CHECK(same_as_file(t.graph, std::string(p.name) + ".graph.txt") &&
               same_as_file(t.run, std::string(p.name) + ".values.txt"));
    }
  }
}

/* Every edit is a command. All of them are undone and done again, and the document is saved and loaded. */
void test_undo_and_files()
{
  for (const Proof &p : kProofs) {
    BarrierDoc d(p.recipe, 77, true);
    for (int i = 0; i < d.author.commands; i++) {
      UT_CHECK(d.undo());
    }
    UT_CHECK(d.author.commands > 100 && d.root.def->node(cd::NodeId{test::kGroupNode}) == nullptr);
    for (int i = 0; i < d.author.commands; i++) {
      UT_CHECK(d.redo());
    }
    check_p1(d, p.name);

    cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(d.lib);
    UT_CHECK(ok(file.status()));
    Doc e(test::make_product_table());
    UT_CHECK(ok(cd::loadLibrary(e.ctx, std::span<const uint8_t>(file->data(), file->size())).status()));
    const Text t = e.good(e.named(d.recipe.root.c_str()).h);
    UT_CHECK(same(t.graph, d.graph_text()) && same(t.run, d.values_text()));
  }
}

/* A line without heights for the ground is another graph. Its poles stand at the height of the path. */
void test_without_ground()
{
  BarrierDoc d(power_line_recipe);
  UT_CHECK(d.set(test::kRiseInput, number(0), test::kHillsNode) && d.run());
  const std::string flat = d.hashes(d.r), with = d.graph_text();
  const cd::LinkId link = link_into(d.root, test::kGroupNode, key(test::kLineGround));
  UT_CHECK(d.edit(d.root, "Unlink", [=](cd::GraphEdit &g) { return g.unlink(link); }) && d.run());
  UT_CHECK(d.graph_text() != with && d.hashes(d.r) == flat);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--write")) {
    for (const Proof &p : kProofs) {
      BarrierDoc d(p.recipe);
      write_proof(argv[2], p.name, d);
    }
    return ut_test_end();
  }
  test_p1();
  test_orders();
  test_undo_and_files();
  test_without_ground();
  return ut_test_end();
}
