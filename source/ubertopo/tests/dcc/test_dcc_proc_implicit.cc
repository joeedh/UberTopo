/* Implicit models in a document: the commands ubertopo.implicit.new and .set, the report in the block's member
 * `texts`, and that a model with an error isn't built again without a reason (docs/plans/2026-12-31-implicit-report.md, step 2). */

#include "proc_generated_rig.h"

#include "ubertopo/dcc/proc/implicit_commands.h"

namespace {

const std::string kBall = "def sdf(p):\n    return part(sphere(p, 40), 'ball', 'steel')\n";
const std::string kBox = "def sdf(p):\n    return part(box(p, 60, 60, 60), 'box', 'oak')\n";
/* It can be read, but the mesher finds no surface. */
const std::string kNothing = "def sdf(p):\n    return sphere(p, 40) + 500\n";

using Args = std::initializer_list<Doc::Arg>;

cd::PropValue str_value(const std::string &s)
{
  return cd::PropValue::ofString(s);
}

struct Models : World {
  Shown ball()
  {
    return outputs(run(dcc::kNewImplicitCommand, {{"name", str_value("ball")},
                                                  {"text", str_value(kBall)},
                                                  {"unit", cd::PropValue::ofEnum(1)},
                                                  {"low", cd::PropValue::ofVec3(-50, -50, -50)},
                                                  {"high", cd::PropValue::ofVec3(50, 50, 50)},
                                                  {"detail", number(15)},
                                                  {"location", cd::PropValue::ofVec3(1, 2, 3)}}));
  }
  /* What a command that may be refused answers. */
  cd::Status tries(const char *command, Args args)
  {
    const cd::CommandDef *def = rt.ext<cd::CommandRegistry>().find(command);
    UT_CHECK(def != nullptr);
    cd::PropertyBag in = def->newInputs();
    for (const Arg &a : args) {
      UT_CHECK(ok(in.set(a.name, a.value)));
    }
    return executor.run(ctx, *def, std::move(in)).status();
  }
  bool refuses(const char *command, Args args, const std::string &part)
  {
    const uint64_t serial = history.state().serial;
    const cd::Status s = tries(command, args);
    const bool good = !s.ok() && str(s.message()).find(part) != std::string::npos && history.state().serial == serial;
    if (!good) {
      fprintf(stderr, "it says: %s\n  wanted: %s\n", s.ok() ? "ok" : s.message(), part.c_str());
    }
    return good;
  }
  bool change(const Shown &s, const char *name, const cd::PropValue &v)
  {
    return ok(tries(dcc::kSetImplicitCommand, {{"object", any(s.object)}, {name, v}}));
  }
  /* The member `texts`, a line `name: text` for each. */
  std::string texts(const Shown &s)
  {
    std::string out;
    const cd::PropValue list = member(s, "texts");
    for (size_t i = 0; i < list.listSize(); i++) {
      const cd::PropValue one = list.listItem(i);
      out += str(one.field("name")->asString()) + ": " + str(one.field("text")->asString()) + "\n";
    }
    return out;
  }
  bool reports(const Shown &s, const std::string &part)
  {
    const std::string all = texts(s);
    const bool found = all.find(part) != std::string::npos;
    if (!found) {
      fprintf(stderr, "the texts are:\n%s", all.c_str());
    }
    return found;
  }
};

/* How often an update runs a graph. */
int64_t runs_of(World &w, dcc::Generators &gens)
{
  const int64_t before = gens.counts().runs;
  update(w, gens);
  return gens.counts().runs - before;
}

void test_new()
{
  Models w;
  const int blocks = w.count(dcc::kGeneratedType), graphs = w.count(cd::kGraphDefType);
  const World::Shown s = w.ball();
  UT_CHECK(w.objects() == 1 && w.state(s.block) == State::NotRun && w.texts(s) == "");
  const cd::Result<cd::ObjectRead> object = cd::readObject(w.lib, s.object);
  UT_CHECK(object.ok() && str(w.lib.get(s.object)->name()) == "ball");

  dcc::Generators gens(w.lib);
  const dcc::GeneratedRun run = one_run(w, gens);
  UT_CHECK(run.state == State::Ready && run.op_runs == 1 && w.text(s, "error") == "");
  UT_CHECK(w.triangles(s.block) > 200 && same(w.list(s, "materials"), "steel") && same(w.list(s, "outputs"), "body"));
  const cd::Box3d box = w.data(s.block).localBounds();
  UT_CHECK(std::fabs(box.max[0] - 0.4) < 0.002 && std::fabs(box.min[2] + 0.4) < 0.002);
  UT_CHECK(w.reports(s, "report: Built with cells of 5 cm for a detail of 15 cm.") && w.reports(s, "- ball (steel): "));
  UT_CHECK(w.list(s, "warnings") == "");

  /* one undo step */
  UT_CHECK(w.undo() && w.objects() == 0 && w.count(dcc::kGeneratedType) == blocks &&
           w.count(cd::kGraphDefType) == graphs);
  UT_CHECK(w.redo() && w.objects() == 1 && w.count(cd::kGraphDefType) == graphs + 1);
  update(w, gens);
  UT_CHECK(w.state(s.block) == State::Ready && w.reports(s, "- ball (steel): "));
}

void test_set()
{
  Models w;
  const World::Shown s = w.ball();
  dcc::Generators gens(w.lib);
  update(w, gens);
  const MeshPtr ball = w.mesh(s.block);
  const std::string report = w.texts(s);

  UT_CHECK(w.change(s, "text", str_value(kBox)) && w.state(s.block) == State::Stale);
  UT_CHECK(one_run(w, gens).op_runs == 1 && w.reports(s, "- box (oak): ") && same(w.list(s, "materials"), "oak"));
  const MeshPtr cube = w.mesh(s.block);
  /* undo and redo find the results */
  UT_CHECK(w.undo() && one_run(w, gens).op_runs == 0 && same_mesh(*w.mesh(s.block), *ball) && same(w.texts(s), report));
  UT_CHECK(w.redo() && one_run(w, gens).op_runs == 0 && same_mesh(*w.mesh(s.block), *cube));

  /* the other settings */
  UT_CHECK(w.change(s, "unit", cd::PropValue::ofEnum(0)));
  UT_CHECK(w.change(s, "unit", cd::PropValue::ofEnum(1)) && w.change(s, "detail", number(9)));
  update(w, gens);
  UT_CHECK(w.reports(s, "cells of 3 cm for a detail of 9 cm") && w.triangles(s.block) > int(cube->indices.size() / 3));
  UT_CHECK(w.change(s, "high", cd::PropValue::ofVec3(50, 50, 10)));
  update(w, gens);
  UT_CHECK(w.reports(s, "WARNING: the shape reaches the border of its space") &&
           std::fabs(w.data(s.block).localBounds().max[2] - 0.1) < 0.002);

  /* what stays the same is no step */
  const uint64_t serial = w.history.state().serial;
  UT_CHECK(w.change(s, "text", str_value(kBox)) && w.change(s, "detail", number(9)) &&
           ok(w.tries(dcc::kSetImplicitCommand, {{"object", w.any(s.object)}})));
  UT_CHECK(w.history.state().serial == serial);

  /* several at once are one step */
  UT_CHECK(ok(w.tries(dcc::kSetImplicitCommand, {{"object", w.any(s.object)},
                                                 {"text", str_value(kBall)},
                                                 {"high", cd::PropValue::ofVec3(50, 50, 50)},
                                                 {"detail", number(15)}})));
  update(w, gens);
  UT_CHECK(same_mesh(*w.mesh(s.block), *ball) && w.undo());
  update(w, gens);
  UT_CHECK(w.reports(s, "- box (oak): ") && w.reports(s, "cells of 3 cm"));
}

void test_refused()
{
  Models w;
  const World::Shown s = w.ball();
  dcc::Generators gens(w.lib);
  update(w, gens);
  const double version = w.version(s.block);
  const cd::PropValue wrong = str_value("def sdf(p):\n    return spere(p, 1)\n");
  const cd::PropValue object = w.any(s.object);
  UT_CHECK(w.refuses(dcc::kNewImplicitCommand, {{"text", wrong}}, "line 2, column 12: "));
  UT_CHECK(
      w.refuses(dcc::kNewImplicitCommand, {{"text", str_value(kBall)}, {"detail", number(-1)}}, "detail has to be"));
  UT_CHECK(w.refuses(dcc::kSetImplicitCommand, {{"object", object}, {"text", wrong}}, "line 2, column 12: "));
  UT_CHECK(w.refuses(dcc::kSetImplicitCommand, {{"object", object}, {"low", cd::PropValue::ofVec3(0, 0, 60)}},
                     "low has to be below high"));
  UT_CHECK(w.objects() == 1 && w.state(s.block) == State::Ready && w.version(s.block) == version);

  /* other objects */
  const World::Shown building = w.show("building", w.root), empty = w.add("empty");
  const char *const no_node = "no node body.implicit";
  UT_CHECK(w.refuses(dcc::kSetImplicitCommand, {{"object", w.any(building.object)}, {"detail", number(1)}}, no_node));
  UT_CHECK(w.refuses(dcc::kSetImplicitCommand, {{"object", w.any(empty.object)}, {"detail", number(1)}}, no_node));

  /* A graph with more in it. The member `texts` has its number too. */
  const Graph g = w.graph(s.graph);
  UT_CHECK(w.edit(g, "Add a number", [](cd::GraphEdit &e) -> cd::Status {
    cd::Result<cd::NodeId> sum = e.addNode("proc.math.add");
    CDCC_TRY(sum.status());
    CDCC_TRY(e.setLiteral(*sum, "a", number(1.5)));
    CDCC_TRY(e.setLiteral(*sum, "b", number(0.25)));
    cd::NodeId out;
    e.def().forEachNode([&](const cd::GraphNode &n) {
      out = str(n.typeName()) == cd::kGraphOutputType ? n.id() : out;
    });
    cd::Result<int64_t> socket = e.addInterface(cd::SocketSide::Output, "sum", "float");
    CDCC_TRY(socket.status());
    return e.link({*sum, "value"}, {out, key(*socket)}).status();
  }));
  update(w, gens);
  UT_CHECK(w.state(s.block) == State::Ready && w.reports(s, "sum: 1.75\n"));
  UT_CHECK(w.refuses(dcc::kSetImplicitCommand, {{"object", object}, {"detail", number(1)}}, "other nodes besides one"));
  UT_CHECK(w.undo() && w.change(s, "detail", number(14)));
}

/* A model with an error is built once, whatever happens to the rest of the document. */
void test_error_is_kept()
{
  Models w;
  const World::Shown s = w.ball();
  dcc::Generators gens(w.lib);
  update(w, gens);
  const MeshPtr ball = w.mesh(s.block);
  UT_CHECK(w.change(s, "text", str_value(kNothing)) && runs_of(w, gens) == 1);
  const std::string error = w.error(s.block);
  UT_CHECK(w.state(s.block) == State::Failed && !w.mesh(s.block) && w.texts(s) == "");
  UT_CHECK(error.find("ball/") == 0 && error.find(": there is no surface in the space of the model") != std::string::npos);

  const auto stays = [&] { return runs_of(w, gens) == 0 && w.state(s.block) == State::Failed; };
  const World::Shown other = w.add("other"); /* its empty graph is the one that runs */
  UT_CHECK(runs_of(w, gens) == 1 && w.state(s.block) == State::Failed && stays());
  UT_CHECK(ok(w.lib.rename(other.object, "another")) && stays());
  UT_CHECK(w.remove(other.object, true) && stays());
  UT_CHECK(w.undo() && stays() && same(w.error(s.block), error));

  /* another name of the graph is in the error's text */
  UT_CHECK(ok(w.lib.rename(s.graph, "round")));
  update(w, gens);
  UT_CHECK(same(w.error(s.block), "round" + error.substr(4)) && stays());

  /* an edit of the graph, and back to one that works */
  UT_CHECK(w.change(s, "detail", number(14)) && runs_of(w, gens) == 1 && w.state(s.block) == State::Failed);
  UT_CHECK(w.change(s, "text", str_value(kBall)) && w.change(s, "detail", number(15)));
  UT_CHECK(runs_of(w, gens) == 1 && w.state(s.block) == State::Ready && same_mesh(*w.mesh(s.block), *ball));
}

void test_saved()
{
  Models w;
  const World::Shown s = w.ball();
  dcc::Generators gens(w.lib);
  update(w, gens);
  const proc::Hash128 shown = w.data(s.block).shown->shown;
  const std::string report = w.texts(s);
  const std::vector<uint8_t> file = w.save();
  UT_CHECK(file.size() < 200000); /* the program, and no mesh */

  World again(false);
  UT_CHECK(again.load(file));
  dcc::Generators more(again.lib);
  const cd::BlockHandle h = again.lib.find(s.id);
  UT_CHECK(h && one_run(again, more).state == State::Ready && again.data(h).shown->shown == shown);
  const auto &texts = again.data(h).shown->texts;
  UT_CHECK(texts.size() == 1 && "report: " + str(texts[0].text) + "\n" == report);
}

} // namespace

int main()
{
  test_new();
  test_set();
  test_refused();
  test_error_is_kept();
  test_saved();
  return ut_test_end();
}
