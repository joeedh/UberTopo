/* Errors in some outputs of a graph (docs/plans/2026-12-28-failed-outputs.md): which blocks fail and with what, which
 * runs blocks share, and the errors that no block shows (generated_unshown_errors()). test_dcc_proc_site_errors.cc has
 * a whole site. */

#include "proc_generated_rig.h"

#include "ubertopo/shape/draw/placed_mesh.h"

#include "coredcc/api/change_bus.h"

#include <string>
#include <vector>

namespace {

/* ---- The document ---- */

/* The nodes with a width, and the one with a size. */
constexpr int64_t kA = 10, kB = 11, kC = 12, kSide = 22, kScale = 34;

/* Five outputs. A box fails if its width is negative, and the message has the number.
 *
 *   a       a box
 *   c       a table with a box. It can't be drawn if the size in it is 0
 *   b       a box
 *   b_bent  a number of the same box
 *   area    of a rectangle, which is made in the root itself */
Recipe parts_recipe()
{
  Recipe r("parts");
  RecipeDef &box = r.def("box");
  box.in(1, "width", "float");
  {
    Steps s{box};
    const Arg outline = s.add("profile.rect", "profile", {{"width", from_in(1)}, {"depth", lit(2.0)}});
    const Arg storeys = add_storeys(s, lit(1), lit(3.0), lit(3.0));
    const Arg shape = s.add("extrude", "shape", {{"profile", outline}, {"storeys", storeys}});
    const Arg body = s.add("body.finish", "body", {{"shape", shape}});
    box.out(2, "body", "body");
    box.out(3, "bent", "int");
    box.result(2, body);
    box.result(3, at(body.node, "bent"));
  }
  RecipeDef &root = r.def("parts");
  for (const int64_t node : {kA, kB, kC}) {
    root.group(node, "box", {{key(1), lit(double(node))}});
  }
  root.node(kSide, "math.mul", {{"a", lit(5.0)}, {"b", lit(1.0)}});
  root.node(20, "profile.rect", {{"width", at(kSide, "value")}, {"depth", lit(5.0)}});
  root.node(21, "profile.area", {{"profile", at(20, "profile")}});
  root.node(31, "proto.make.body", {{"content", at(kC, int64_t(2))}});
  root.node(30, "frame.make", {{"at", lit(0.0, 9.0, 0.0)}});
  root.node(32, "place.set", {{"prototype", at(31, "prototype")}, {"frame", at(30, "frame")}, {"key", lit(1)}});
  root.node(33, "attr.get", {{"items", at(32, "items")}}, {Steps::text("name", "mirrored")});
  root.node(kScale, "select", {{"choice", at(33, "values")}, {"no_number", lit(1.0)}, {"yes_number", lit(1.0)}});
  root.node(35, "attr.set", {{"items", at(32, "items")}, {"values", at(kScale, "values")}},
            {Steps::text("name", "scale")});
  root.out(1, "a", "body");
  root.out(2, "c", "coll");
  root.out(3, "b", "body");
  root.out(4, "b_bent", "int");
  root.out(5, "area", "float");
  root.result(1, at(kA, int64_t(2)));
  root.result(2, at(35, "items"));
  root.result(3, at(kB, int64_t(2)));
  root.result(4, at(kB, int64_t(3)));
  root.result(5, at(21, "area"));
  return r;
}

struct Parts : World {
  Parts() : World(parts_recipe()) {}

  /* An object that shows this output of @p g. */
  Shown part(const char *output, const Graph &g)
  {
    const Shown s = show(*output ? output : "all", g);
    UT_CHECK(set_output(s, output));
    return s;
  }
  Shown part(const char *output)
  {
    return part(output, root);
  }
  /* Another width for a box or for the area. One undo step. */
  bool wide(const Graph &g, int64_t node, double width)
  {
    return edit(g, "Width", [=](cd::GraphEdit &e) {
      return e.setLiteral(cd::NodeId{node}, node == kSide ? std::string("a") : key(1), number(width));
    });
  }
  bool wide(int64_t node, double width)
  {
    return wide(root, node, width);
  }
  bool scale(double size)
  {
    return edit(root, "Scale",
                [=](cd::GraphEdit &e) { return e.setLiteral(cd::NodeId{kScale}, "no_number", number(size)); });
  }
  /* A copy of the object with a graph of its own. The boxes' group is the same one. */
  Shown copy(const Shown &s)
  {
    return outputs(run(dcc::kCopyGeneratedCommand, {{"object", any(s.object)}}));
  }
  bool ready(const Shown &s)
  {
    UT_CHECK((text(s, "error") == "") == (state(s.block) == State::Ready));
    return state(s.block) == State::Ready && mesh(s.block);
  }
  /* Failed with this error. */
  bool fails(const Shown &s, const std::string &want) const
  {
    return state(s.block) == State::Failed && !mesh(s.block) && same(error(s.block), want);
  }
  /* The errors that no block shows, a line for each. */
  std::string unshown() const
  {
    std::string out;
    for (const dcc::UnshownError &e : dcc::generated_unshown_errors(lib)) {
      out += str(lib.get(lib.find(e.graph))->name());
      for (size_t i = 0; i < e.outputs.size(); i++) {
        out += (i ? "," : " ") + str(e.outputs[i]);
      }
      out += " | " + str(e.error.describe()) + "\n";
    }
    return out;
  }
};

/* What a rectangle that is too small says. Its node is the first one of the boxes' group. */
std::string too_small(double width, const char *where = "box/101")
{
  return std::string(where) + ": profile.rect: width is " + std::to_string(int(width)) +
         ", but has to be at least 0.01 m; input width isn't linked to a node";
}

/* What the rectangle of "area" says. The message itself has the name of the graph too. */
std::string bad_side(double width, const std::string &graph)
{
  return graph + "/20: profile.rect: width is " + std::to_string(int(width)) +
         ", but has to be at least 0.01 m; input width is from " + graph + "/22 (instance 22)";
}

/* How often an update ran a graph. */
int64_t runs_of(World &w, dcc::Generators &gens)
{
  const int64_t before = gens.counts().runs;
  update(w, gens);
  return gens.counts().runs - before;
}

/* The blocks that show something else after an update, as "a,b". A block is listed too if it was run and stays as it
 * is. */
std::string changed_in(const Runs &runs)
{
  std::string out;
  for (const dcc::GeneratedRun &r : runs) {
    out += r.changed ? (out.empty() ? "" : ",") + str(r.name) : "";
  }
  return out;
}
std::string changes(World &w, dcc::Generators &gens)
{
  return changed_in(update(w, gens));
}

const char *const kDrawable = "a,c,b";
const std::string kThese = "these can be drawn: a, c, b";
const std::string kNoSuch = "parts: there is no output \"nope\"; " + kThese;

/* ---- Which blocks fail ---- */

void test_blocks()
{
  Parts w;
  const World::Shown a = w.part("a"), b = w.part("b"), c = w.part("c"), area = w.part("area"), all = w.part(""),
                     nope = w.part("nope");
  dcc::Generators gens(w.lib);
  const std::string undrawable = "parts: the output \"area\" can't be drawn; " + kThese;
  const auto others = [&] {
    for (const World::Shown &s : {a, b, c, area, all, nope}) {
      UT_CHECK(same(w.list(s, "outputs"), kDrawable));
    }
    UT_CHECK(w.fails(nope, kNoSuch) && same(w.unshown(), ""));
  };
  UT_CHECK(runs_of(w, gens) == 1);
  others();
  UT_CHECK(w.ready(a) && w.ready(b) && w.ready(c) && w.ready(all) && w.fails(area, undrawable));
  const double version = w.version(a.block);

  /* an output with a name */
  UT_CHECK(w.wide(kB, -1) && runs_of(w, gens) == 1);
  others();
  UT_CHECK(w.ready(a) && w.ready(c) && w.fails(b, too_small(-1)) && w.fails(all, too_small(-1)) &&
           w.fails(area, undrawable));

  /* and one before it: each block has its own error, and the one without a name the first */
  UT_CHECK(w.wide(kA, -2) && runs_of(w, gens) == 1);
  others();
  UT_CHECK(w.fails(a, too_small(-2)) && w.ready(c) && w.fails(b, too_small(-1)) && w.fails(all, too_small(-2)));
  UT_CHECK(w.undo() && w.undo() && runs_of(w, gens) == 1);
  others();
  UT_CHECK(w.ready(a) && w.ready(b) && w.ready(c) && w.ready(all) && w.version(a.block) > version);

  /* one that can't be drawn. The block without a name doesn't show it */
  UT_CHECK(w.wide(kSide, -3) && runs_of(w, gens) == 1);
  others();
  UT_CHECK(w.ready(a) && w.ready(b) && w.ready(c) && w.ready(all) && w.fails(area, bad_side(-3, "parts")));
  UT_CHECK(w.undo());

  /* a table that can't be drawn, alone and before an error of the run */
  UT_CHECK(w.scale(0) && runs_of(w, gens) == 1);
  others();
  const std::string wrong = w.error(c.block);
  printf("a wrong table: %s\n", wrong.c_str());
  UT_CHECK(wrong.find("has to be from 0.01 to 100") != std::string::npos && w.state(c.block) == State::Failed);
  UT_CHECK(w.ready(a) && w.ready(b) && w.fails(all, wrong) && w.fails(area, undrawable));
  UT_CHECK(w.wide(kB, -1) && runs_of(w, gens) == 1);
  others();
  UT_CHECK(w.ready(a) && w.fails(b, too_small(-1)) && w.fails(c, wrong) && w.fails(all, too_small(-1)));
  UT_CHECK(w.undo() && w.wide(kSide, -3) && runs_of(w, gens) == 1);
  others();
  UT_CHECK(w.ready(a) && w.ready(b) && w.fails(c, wrong) && w.fails(all, wrong) &&
           w.fails(area, bad_side(-3, "parts")));
}

/* Blocks that stay aren't listed, don't change, and aren't told about the errors of others. */
void test_quiet()
{
  Parts w;
  const World::Shown a = w.part("a"), b = w.part("b");
  dcc::Generators gens(w.lib);
  update(w, gens);
  const double version = w.version(a.block);
  const MeshPtr mesh = w.mesh(a.block);
  UT_CHECK(w.wide(kB, -1));
  const Runs runs = update(w, gens);
  UT_CHECK(changed_in(runs) == "b" && runs.size() == 2 && runs[0].state != runs[1].state);
  for (int i = 0; i < 3; i++) {
    UT_CHECK(ok(w.lib.rename(a.object, ("a" + std::to_string(i)).c_str())) && update(w, gens).size() == 0);
  }
  UT_CHECK(w.version(a.block) == version && w.mesh(a.block) == mesh && w.ready(a));
  /* nothing has changed since: no run at all */
  UT_CHECK(runs_of(w, gens) == 0 && w.fails(b, too_small(-1)));
}

/* ---- Which blocks share a run ---- */

void test_sharing()
{
  Parts w;
  const World::Shown a = w.part("a"), b = w.part("b");
  dcc::Generators gens(w.lib);
  UT_CHECK(runs_of(w, gens) == 1);

  /* the same texts, in another graph */
  const World::Shown other = w.copy(a);
  const Graph copy = w.graph(other.graph);
  UT_CHECK(copy.id != w.root.id && w.wide(kB, 7) && w.wide(copy, kB, 7) && runs_of(w, gens) == 1);
  UT_CHECK(w.ready(other) && w.mesh(other.block) == w.mesh(a.block) && gens.bridges() == 2);

  /* the same graph text with other values */
  UT_CHECK(w.wide(copy, kA, 5) && runs_of(w, gens) == 1);
  UT_CHECK(w.wide(copy, kA, 6) && w.wide(kB, 8) && runs_of(w, gens) == 2);
  UT_CHECK(w.data(other.block).shown->graph_text == w.data(a.block).shown->graph_text);
  UT_CHECK(w.data(other.block).shown->values_text != w.data(a.block).shown->values_text);
  UT_CHECK(w.data(a.block).localBounds().max[0] == 10 && w.data(other.block).localBounds().max[0] == 6);

  /* another graph text */
  const cd::BlockId box = w.named("box").id;
  UT_CHECK(ok(copy.def->insertNode(node_state(99, "proc.profile.rect"))) && w.wide(copy, kA, 10) &&
           w.wide(copy, kB, 9) && w.wide(kB, 9) && runs_of(w, gens) == 2);
  UT_CHECK(w.data(other.block).shown->graph_text != w.data(a.block).shown->graph_text);
  UT_CHECK(w.mesh(other.block) == w.mesh(a.block) && box != w.root.id);

  /* the results of an update aren't kept for the next one: without the cache every op runs again */
  gens.cache().clear();
  UT_CHECK(w.wide(kB, 8) && runs_of(w, gens) == 1 && w.undo());
  gens.cache().clear();
  int64_t op_runs = 0;
  const Runs runs = update(w, gens);
  for (const dcc::GeneratedRun &run : runs) {
    op_runs += run.op_runs;
  }
  UT_CHECK(changed_in(runs) == "b" && op_runs > 0);
}

/* Two graphs with the same texts have errors in different places. */
void test_sharing_errors()
{
  Parts w;
  const World::Shown a = w.part("area"), b = w.part("area");
  dcc::Generators gens(w.lib);
  update(w, gens);
  const World::Shown c = w.copy(a);
  const Graph copy = w.graph(c.graph);
  UT_CHECK(ok(w.lib.rename(copy.h, "others")) && w.wide(kSide, -1) && w.wide(copy, kSide, -1));
  UT_CHECK(runs_of(w, gens) == 2);
  UT_CHECK(w.data(c.block).shown->graph_text == w.data(a.block).shown->graph_text);
  UT_CHECK(w.data(c.block).shown->values_text == w.data(a.block).shown->values_text);
  UT_CHECK(w.fails(a, bad_side(-1, "parts")) && w.fails(b, bad_side(-1, "parts")));
  UT_CHECK(w.fails(c, bad_side(-1, "others")) && w.data(c.block).shown->error.block == copy.id);
}

/* Who hears of a block's new version may change the document while the other blocks still wait for their update. Here
 * the graph gets another name. Its texts stay the same, but the message has the name. */
void test_change_in_update()
{
  Parts w;
  const World::Shown box = w.part("b");
  /* the document has an order of its own, so there are more blocks until one comes after the box */
  std::vector<World::Shown> areas;
  const auto last = [&] {
    cd::BlockHandle h;
    w.lib.forEachOfType(cd::TypeId::of(dcc::kGeneratedType), [&](cd::BlockHandle one) { h = one; });
    return h;
  };
  while (last() == box.block && areas.size() < 100) {
    areas.push_back(w.part("area"));
  }
  UT_CHECK(areas.size() > 0 && last() == areas.back().block);
  dcc::Generators gens(w.lib);
  const cd::OwnerKey changed = cd::OwnerKey::ofBlock(w.lib.get(box.block)->id());
  update(w, gens);
  UT_CHECK(w.wide(kSide, -1) && w.wide(kB, 9));
  int renames = 0;
  cd::ScopedConnection c = w.rt.ext<cd::ChangeBus>().addListener([&](const cd::OwnerKey *o) {
    if (o && *o == changed && renames == 0) {
      renames++;
      UT_CHECK(ok(w.lib.rename(w.root.h, "plot")));
    }
  });
  UT_CHECK(runs_of(w, gens) == 2 && renames == 1 && w.fails(areas.back(), bad_side(-1, "plot")));
  /* the next update brings the others after it, from the run with the new name */
  UT_CHECK(runs_of(w, gens) == 0);
  for (const World::Shown &area : areas) {
    UT_CHECK(w.fails(area, bad_side(-1, "plot")));
  }
}

/* ---- The errors that no block shows ---- */

const std::string kUnshownB = "parts b,b_bent | " + too_small(-1) + "\n";

void test_unshown()
{
  Parts w;
  const World::Shown a = w.part("a"), c = w.part("c");
  UT_CHECK(same(w.unshown(), "")); /* before the first update */
  auto gens = std::make_unique<dcc::Generators>(w.lib);
  update(w, *gens);
  UT_CHECK(same(w.unshown(), ""));

  UT_CHECK(w.wide(kB, -1) && changes(w, *gens) == "");
  UT_CHECK(same(w.unshown(), kUnshownB) && w.ready(a) && w.ready(c));
  const proc::Vector<dcc::UnshownError> found = dcc::generated_unshown_errors(w.lib);
  UT_CHECK(found.size() == 1 && found[0].graph == w.root.id && found[0].error.block == w.named("box").id &&
           found[0].error.code == dcc::ProcError::Code::Run);

  /* updates in which no text changes */
  UT_CHECK(update(w, *gens).size() == 0 && same(w.unshown(), kUnshownB));
  UT_CHECK(ok(w.lib.rename(a.object, "first")) && update(w, *gens).size() == 0 && same(w.unshown(), kUnshownB));
  const Graph box = w.named("box");
  UT_CHECK(ok(w.lib.rename(box.h, "crate")));
  const std::string renamed = "parts b,b_bent | " + too_small(-1, "crate/101") + "\n";
  UT_CHECK(same(w.unshown(), renamed) && update(w, *gens).size() == 0 && same(w.unshown(), renamed));
  UT_CHECK(ok(w.lib.rename(box.h, "box")));

  /* the boxes come from another group with the same text, so the error has another place */
  const cd::BlockHandle twin = w.handle(w.run(cd::kDuplicateBlockCommand, {{"block", w.any(box.h)}})->get("block"));
  const proc::Hash128 texts = w.data(a.block).shown->graph_text;
  const auto error_in = [&](cd::BlockId group) {
    UT_CHECK(update(w, *gens).size() == 0 && w.data(a.block).shown->graph_text == texts);
    const proc::Vector<dcc::UnshownError> now = dcc::generated_unshown_errors(w.lib);
    return now.size() == 1 && now[0].error.block == group;
  };
  const cd::BlockId twin_id = w.lib.get(twin)->id();
  UT_CHECK(w.edit(w.root, "Twin", [&](cd::GraphEdit &g) {
    CDCC_TRY(g.setGroup(cd::NodeId{kA}, twin_id));
    CDCC_TRY(g.setGroup(cd::NodeId{kB}, twin_id));
    return g.setGroup(cd::NodeId{kC}, twin_id);
  }));
  UT_CHECK(error_in(twin_id) && w.undo() && error_in(box.id) && same(w.unshown(), kUnshownB));

  /* another text, but the same error */
  UT_CHECK(w.wide(kA, 4) && changes(w, *gens) == "a" && same(w.unshown(), kUnshownB));

  /* undo and redo. The second step made the other group */
  UT_CHECK(w.undo() && w.undo() && w.undo() && changes(w, *gens) == "a" && same(w.unshown(), ""));
  UT_CHECK(w.redo() && changes(w, *gens) == "" && same(w.unshown(), kUnshownB));

  /* a block starts to show the output */
  UT_CHECK(w.set_output(c, "b") && update(w, *gens).size() == 1);
  UT_CHECK(w.fails(c, too_small(-1)) && same(w.unshown(), "")); /* that of b_bent is reported too */
  UT_CHECK(w.undo() && update(w, *gens).size() == 1 && same(w.unshown(), kUnshownB));
  UT_CHECK(w.set_output(c, "") && update(w, *gens).size() == 1);
  UT_CHECK(w.fails(c, too_small(-1)) && same(w.unshown(), ""));
  UT_CHECK(w.undo() && update(w, *gens).size() == 1 && same(w.unshown(), kUnshownB));

  /* a block that shows it is deleted, and comes back */
  const World::Shown b = w.part("b");
  UT_CHECK(update(w, *gens).size() == 1 && w.fails(b, too_small(-1)) && same(w.unshown(), ""));
  UT_CHECK(w.remove(b.object, false) && w.remove(b.block, false) && same(w.unshown(), kUnshownB));
  UT_CHECK(update(w, *gens).size() == 0 && same(w.unshown(), kUnshownB));
  UT_CHECK(w.undo());
  update(w, *gens);
  UT_CHECK(w.fails(b, too_small(-1)) && same(w.unshown(), ""));
  UT_CHECK(w.redo() && same(w.unshown(), kUnshownB));

  /* another Generators for the same document */
  gens = std::make_unique<dcc::Generators>(w.lib);
  UT_CHECK(update(w, *gens).size() == 0 && same(w.unshown(), kUnshownB));
  UT_CHECK(ok(w.lib.rename(a.object, "again")) && update(w, *gens).size() == 0 && same(w.unshown(), kUnshownB));

  /* a file */
  {
    World loaded(false);
    UT_CHECK(loaded.load(w.save()));
    UT_CHECK(dcc::generated_unshown_errors(loaded.lib).size() == 0);
    dcc::Generators others(loaded.lib);
    UT_CHECK(update(loaded, others).size() == 2);
    const proc::Vector<dcc::UnshownError> errors = dcc::generated_unshown_errors(loaded.lib);
    UT_CHECK(errors.size() == 1 && errors[0].graph == w.root.id && errors[0].outputs.size() == 2 &&
             same(str(errors[0].error.describe()), too_small(-1)));
  }

  /* repaired by an edit */
  UT_CHECK(w.wide(kB, 3) && changes(w, *gens) == "" && same(w.unshown(), ""));
  UT_CHECK(w.undo() && changes(w, *gens) == "" && same(w.unshown(), kUnshownB));

  /* no block names the graph any more */
  UT_CHECK(w.remove(a.object, false) && w.remove(a.block, false) && same(w.unshown(), kUnshownB));
  UT_CHECK(w.remove(c.object, false) && w.remove(c.block, false) && same(w.unshown(), ""));
  UT_CHECK(update(w, *gens).size() == 0 && same(w.unshown(), ""));
}

/* Several errors, and several graphs with one. */
void test_unshown_several()
{
  Parts w;
  const World::Shown c = w.part("c");
  dcc::Generators gens(w.lib);
  UT_CHECK(w.wide(kA, -2) && w.wide(kB, -1) && w.wide(kSide, -3));
  update(w, gens);
  const std::string a = "parts a | " + too_small(-2) + "\n", area = "parts area | " + bad_side(-3, "parts") + "\n";
  UT_CHECK(w.ready(c) && same(w.unshown(), a + kUnshownB + area));
  /* the block's own error is another one */
  UT_CHECK(w.scale(0));
  update(w, gens);
  UT_CHECK(w.state(c.block) == State::Failed && same(w.unshown(), a + kUnshownB + area));
  UT_CHECK(w.wide(kC, -4));
  update(w, gens);
  UT_CHECK(w.fails(c, too_small(-4)) && same(w.unshown(), a + kUnshownB + area));
  /* a block without an output name shows a, c and b, and reports the first */
  const World::Shown all = w.part("");
  update(w, gens);
  const std::string rest = "parts b_bent | " + too_small(-1) + "\n" + area;
  UT_CHECK(w.fails(all, too_small(-2)) && same(w.unshown(), rest));
  /* in whatever order the blocks come */
  UT_CHECK(w.set_output(all, "c") && w.set_output(c, ""));
  update(w, gens);
  UT_CHECK(w.fails(all, too_small(-4)) && w.fails(c, too_small(-2)) && same(w.unshown(), rest));
  UT_CHECK(w.set_output(c, "c"));
  UT_CHECK(w.set_output(all, "nope"));
  update(w, gens);
  UT_CHECK(w.fails(all, kNoSuch) && same(w.unshown(), a + kUnshownB + area));
  UT_CHECK(w.wide(kA, 1) && w.wide(kB, -3) && w.wide(kC, 1) && w.scale(1) && w.wide(kSide, 1));
  update(w, gens);

  /* the error is in a group that two graphs have: it is there once, and not at all if a block of either reports it */
  const std::string shared = "parts b,b_bent | " + too_small(-3) + "\n";
  UT_CHECK(w.ready(c) && same(w.unshown(), shared));
  const World::Shown copy = w.copy(c);
  update(w, gens);
  UT_CHECK(w.ready(copy) && same(w.unshown(), shared));
  UT_CHECK(w.set_output(copy, "b"));
  update(w, gens);
  UT_CHECK(w.fails(copy, too_small(-3)) && same(w.unshown(), ""));
  /* another error there is another entry */
  UT_CHECK(w.wide(w.graph(copy.graph), kB, -5));
  update(w, gens);
  UT_CHECK(w.fails(copy, too_small(-5)) && same(w.unshown(), shared));

  /* an error of the translation has no outputs */
  UT_CHECK(w.set_output(copy, "c") && ok(w.root.def->insertNode(node_state(98, "proc.profile.make"))));
  UT_CHECK(ok(w.root.def->insertNode(node_state(97, "proc.body.finish"))));
  update(w, gens);
  printf("a graph that can't be run: %s\n", w.error(c.block).c_str());
  UT_CHECK(w.state(c.block) == State::Failed && w.ready(copy) && w.list(c, "outputs") == "");
}

/* ---- Feedback ---- */

/* The product has no feedback nodes, so this adds some to its table. */
const dcc::ProcOps &load_with_feedback(cd::Runtime &rt)
{
  UT_CHECK(ok(rt.kits().add(dcc::ubertopo_kit()).status()) &&
           ok(rt.kits().add(dcc::ubertopo_procedural_kit()).status()));
  const dcc::ProcOps &ops = *dcc::kit_ops(rt);
  proc::string why;
  UT_CHECK(const_cast<proc::OpTable &>(ops.table).add_feedback(proc::kFloat, why) >= 0);
  UT_CHECK(ok(dcc::register_proc_graphs(rt, ops.table, ops.snapshots)));
  return ops;
}

/* What a graph hands to its next run is made by a node that fails. Blocks never have a next run. */
void test_feedback()
{
  Recipe r = parts_recipe();
  RecipeDef &root = r.def("parts");
  root.node(41, "feedback.read.float", {{"initial", lit(2.0)}});
  root.node(42, "math.sub", {{"a", at(41, "value")}, {"b", lit(5.0)}});
  root.node(43, "profile.rect", {{"width", at(42, "value")}, {"depth", lit(1.0)}});
  root.node(44, "profile.area", {{"profile", at(43, "profile")}});
  root.node(45, "feedback.write.float", {{"pair", at(41, "pair")}, {"value", at(44, "area")}});
  root.out(6, "last", "float"); /* a write is only looked at if something needs its read */
  root.result(6, at(41, "value"));
  World w(r, load_with_feedback);
  const Text t = w.good(w.root.h);
  proc::Cache cache;
  proc::RunResult result;
  UT_CHECK(!proc::run(t.all.program, w.table, t.all.layout, t.all.values, proc::State(), cache, proc::RunOptions(),
                      result) &&
           result.error.node == 43);
  const World::Shown s = w.show("all", w.root);
  dcc::Generators gens(w.lib);
  const dcc::GeneratedRun run = one_run(w, gens);
  UT_CHECK(run.state == State::Ready && w.mesh(s.block) && w.text(s, "error") == "");
  UT_CHECK(dcc::generated_unshown_errors(w.lib).size() == 0);
}

} // namespace

int main()
{
  test_blocks();
  test_quiet();
  test_sharing();
  test_sharing_errors();
  test_change_in_update();
  test_unshown();
  test_unshown_several();
  test_feedback();
  return ut_test_end();
}
