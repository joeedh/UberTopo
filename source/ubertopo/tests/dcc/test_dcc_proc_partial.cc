/* The option `partialResults` of generated blocks (PD-059, docs/procedural-decisions/from-pd-050.md): what a block shows
 * of a model that failed, that nothing else changes by it, and how often the graphs run. */

#include "proc_generated_picks.h"
#include "proc_implicit_rig.h"

#include "ubertopo/dcc/proc/generated_commands.h"
#include "ubertopo/dcc/proc/generated_overlaps.h"

namespace {

/* No number below z = -20, which cuts the ball. */
const std::string kHalf = "def sdf(p):\n"
                          "    return part(sphere(p, 40), 'ball', 'steel') + 0.01*np.log(p[:, 2] + 20)\n";
/* Waves that are far too fine for the cells. The mesher gives up on the repairs. */
const std::string kWaves =
    "def sdf(p):\n"
    "    q = p / 0.7337\n"
    "    w = np.sin(2.1*q[:, 0]) * np.sin(2.31*q[:, 1]) * np.sin(2.52*q[:, 2]) + 0.03\n"
    "    return part(w, 'waves', 'steel')\n";

const cd::PropValue kOn = cd::PropValue::ofBool(true), kOff = cd::PropValue::ofBool(false);

struct Partials : Models {
  bool option(const Shown &s)
  {
    return member(s, "partialResults").asBool();
  }
  bool available(const Shown &s)
  {
    return member(s, "partialAvailable").asBool();
  }
  bool switch_to(const Shown &s, bool on)
  {
    return ok(set_member(s, "partialResults", on ? kOn : kOff));
  }
  /* What a failed block has in common with one without the option. */
  bool failed(const Shown &s)
  {
    return state(s.block) == State::Failed && same(text(s, "state"), "Failed") && !error(s.block).empty() &&
           texts(s) == "" && same(list(s, "outputs"), "body");
  }
  bool shows_nothing(const Shown &s)
  {
    return failed(s) && !mesh(s.block) && warning(s) == "";
  }
  bool shows_partial(const Shown &s)
  {
    return failed(s) && mesh(s.block) && mesh(s.block)->partial() && available(s) &&
           warning(s).find("what is shown is only a partial result.") != std::string::npos;
  }
  std::string warning(const Shown &s)
  {
    const auto &shown = data(s.block).shown;
    std::string out;
    for (size_t i = 0; shown && i < size_t(shown->warnings.size()); i++) {
      out += str(shown->warnings[i].message) + "\n";
    }
    return out;
  }
  /* The ball with a program that fails, after an update. */
  Shown half(dcc::Generators &gens)
  {
    const Shown s = ball();
    UT_CHECK(change(s, "text", str_value(kHalf)));
    update(*this, gens);
    return s;
  }
};

void test_switch()
{
  Partials w;
  dcc::Generators gens(w.lib);
  const World::Shown s = w.half(gens);
  /* off by default, and then the block only says that there would be something */
  UT_CHECK(!w.option(s) && w.shows_nothing(s) && w.available(s));
  const std::string error = w.error(s.block);

  UT_CHECK(w.switch_to(s, true) && w.option(s) && w.state(s.block) == State::Stale);
  UT_CHECK(runs_of(w, gens) == 1 && w.shows_partial(s) && same(w.error(s.block), error));
  const MeshPtr shown = w.mesh(s.block);
  UT_CHECK(w.triangles(s.block) > 200 && same(w.list(s, "materials"), "fault,steel"));
  UT_CHECK(w.list(s, "warnings").find("ball/") == 0);
  const cd::Box3d box = w.data(s.block).localBounds();
  /* cells of 5 cm */
  UT_CHECK(std::fabs(box.max[2] - 0.4) < 0.02 && std::fabs(box.min[2] + 0.2) < 0.02);

  /* One undo step. What was made once isn't made again. */
  UT_CHECK(w.undo() && !w.option(s) && runs_of(w, gens) == 0 && w.shows_nothing(s) && same(w.error(s.block), error));
  UT_CHECK(w.redo() && w.option(s) && runs_of(w, gens) == 0 && w.shows_partial(s) &&
           same_mesh(*w.mesh(s.block), *shown));
  UT_CHECK(w.switch_to(s, false) && runs_of(w, gens) == 0 && w.shows_nothing(s));
  UT_CHECK(w.switch_to(s, true) && runs_of(w, gens) == 0 && w.shows_partial(s));

  /* A program without an error is shown as ever, and the option changes nothing then. */
  UT_CHECK(w.change(s, "text", str_value(kBall)));
  update(w, gens);
  UT_CHECK(w.state(s.block) == State::Ready && !w.mesh(s.block)->partial() && !w.available(s) && w.warning(s) == "");
  const proc::Hash128 ball = w.data(s.block).shown->shown;
  const double version = w.version(s.block);
  UT_CHECK(w.switch_to(s, false) && runs_of(w, gens) == 0 && w.state(s.block) == State::Ready);
  UT_CHECK(w.data(s.block).shown->shown == ball && w.version(s.block) == version);

  /* An error that leaves nothing to show */
  UT_CHECK(w.switch_to(s, true) && w.change(s, "text", str_value(kNothing)));
  update(w, gens);
  UT_CHECK(w.shows_nothing(s) && !w.available(s));
}

void test_commands()
{
  Partials w;
  dcc::Generators gens(w.lib);
  const auto make = [&](const cd::PropValue &partial) {
    return w.outputs(w.run(dcc::kNewImplicitCommand, {{"name", str_value("waves")},
                                                      {"text", str_value(kWaves)},
                                                      {"unit", cd::PropValue::ofEnum(2)},
                                                      {"low", cd::PropValue::ofVec3(-1.5, -1.5, -1.5)},
                                                      {"high", cd::PropValue::ofVec3(1.5, 1.5, 1.5)},
                                                      {"detail", number(2.2011)},
                                                      {"partialResults", partial}}));
  };
  const World::Shown s = make(kOn);
  update(w, gens);
  UT_CHECK(w.option(s) && w.shows_partial(s) && same(w.list(s, "materials"), "fault,steel"));
  UT_CHECK(w.warning(s).find("Triangles that cross each other") != std::string::npos);
  UT_CHECK(w.undo() && w.objects() == 0 && w.redo() && w.option(s));
  update(w, gens);

  /* The command changes the option alone, in one undo step, or together with the program. */
  uint64_t serial = w.history.state().serial;
  UT_CHECK(w.change(s, "partialResults", kOn) && w.history.state().serial == serial);
  UT_CHECK(w.change(s, "partialResults", kOff) && w.history.state().serial != serial && !w.option(s));
  UT_CHECK(w.undo() && w.option(s) && w.redo() && !w.option(s));
  const cd::PropValue object = w.any(s.object);
  UT_CHECK(ok(w.tries(dcc::kSetImplicitCommand, {{"object", object},
                                                 {"partialResults", kOn},
                                                 {"text", str_value(kBox)},
                                                 {"unit", cd::PropValue::ofEnum(1)}})));
  UT_CHECK(w.option(s) && w.undo() && !w.option(s));
  update(w, gens);
  UT_CHECK(w.shows_nothing(s) && w.redo() && w.option(s));

  /* Refused: nothing changes. */
  UT_CHECK(w.refuses(dcc::kSetImplicitCommand, {{"object", object}, {"partialResults", kOff}, {"detail", number(-1)}},
                     "detail has to be"));
  UT_CHECK(w.option(s));
}

/* No edit elsewhere runs a graph with an error again, and blocks with different settings don't take turns. */
void test_runs()
{
  Partials w;
  dcc::Generators gens(w.lib);
  const World::Shown s = w.half(gens);
  const cd::BlockHandle twin =
      w.handle(w.run(cd::kDuplicateBlockCommand, {{"block", w.any(s.block)}})->get("block"));
  World::Shown other = s;
  other.block = twin;
  other.id = w.lib.get(twin)->id();
  update(w, gens);
  UT_CHECK(w.switch_to(s, true) && runs_of(w, gens) == 1);
  const auto stays = [&] { return runs_of(w, gens) == 0 && w.shows_partial(s) && w.shows_nothing(other); };
  UT_CHECK(stays() && stays());

  const World::Shown more = w.add("more"); /* its empty graph is the one that runs */
  UT_CHECK(runs_of(w, gens) == 1 && stays());
  UT_CHECK(ok(w.lib.rename(more.object, "another")) && stays());
  UT_CHECK(w.remove(more.object, true) && stays() && w.undo() && stays());

  /* Both show the same mesh, which is made once. */
  const int64_t meshes = gens.counts().meshes;
  UT_CHECK(w.switch_to(other, true) && runs_of(w, gens) == 0 && w.shows_partial(other));
  UT_CHECK(w.mesh(s.block) == w.mesh(twin) && gens.counts().meshes == meshes);

  /* A change of the program */
  UT_CHECK(w.change(s, "detail", number(12)) && runs_of(w, gens) == 1 && w.shows_partial(s) && w.shows_partial(other));
}

void test_saved()
{
  Partials w;
  dcc::Generators gens(w.lib);
  const World::Shown s = w.half(gens);
  const std::vector<uint8_t> without = w.save();
  UT_CHECK(w.switch_to(s, true));
  update(w, gens);
  const proc::Hash128 shown = w.data(s.block).shown->shown;
  const std::vector<uint8_t> with = w.save();
  UT_CHECK(with.size() < 200000 && with != without); /* no mesh */
  /* A file says nothing about the option while it is off. */
  const auto names_it = [](const std::vector<uint8_t> &file) {
    const std::string name = "partialResults";
    return std::search(file.begin(), file.end(), name.begin(), name.end()) != file.end();
  };
  UT_CHECK(!names_it(without));

  for (const bool on : {false, true}) {
    World again(false);
    UT_CHECK(again.load(on ? with : without));
    dcc::Generators more(again.lib);
    const cd::BlockHandle h = again.lib.find(s.id);
    UT_CHECK(h && again.data(h).partial_results == on && one_run(again, more).state == State::Failed);
    UT_CHECK(bool(again.mesh(h)) == on && again.data(h).shown->partial_available);
    UT_CHECK(!on || again.data(h).shown->shown == shown);
  }

  /* A copy of the object keeps the option. */
  World::Shown copy = w.outputs(w.run(dcc::kCopyGeneratedCommand, {{"object", w.any(s.object)}}));
  update(w, gens);
  UT_CHECK(w.option(copy) && w.shows_partial(copy));
}

/* The object can be picked, but not a face of it. */
void test_picking()
{
  Partials w;
  dcc::Generators gens(w.lib);
  const World::Shown s = w.half(gens);
  const cd::ViewMath view = view_from(double3(1, -1, 3.1), double3(1, 2, 3.1));
  const auto middle = [&] { return pick(w, view, 400, 300); };
  const cd::ViewRegion inside = view.regionFromRect(395, 295, 405, 305), corner = view.regionFromRect(0, 0, 20, 20);
  UT_CHECK(middle().size() == 0 && !object_in(w, inside));

  UT_CHECK(w.switch_to(s, true));
  update(w, gens);
  const Hits hits = middle();
  UT_CHECK(hits.size() == 1);
  if (hits.size() == 1) {
    UT_CHECK(hits[0].object == s.object && hits[0].element == -1);
    UT_CHECK(dcc::generated_hit_face(w.data(s.block), hits[0]) == PlacedMesh::kNoFace);
    UT_CHECK(std::fabs(hits[0].point[1] - (2 - std::sqrt(0.4 * 0.4 - 0.1 * 0.1))) < 0.03);
  }
  /* Just beside the ball, but inside its bounds */
  UT_CHECK(pick(w, view, 400 - 75, 300 - 65).size() == 0);
  UT_CHECK(object_in(w, inside) && !object_in(w, corner));
  UT_CHECK(w.member(s, "faces.length").asInt() == 0);
}

/* The command that measures leaves the object out, as it does without the option. */
void test_overlaps()
{
  Partials w;
  dcc::Generators gens(w.lib);
  const World::Shown s = w.half(gens);
  w.ball();
  update(w, gens);
  const auto answer = [&] {
    const cd::CommandDef *def = w.rt.ext<cd::CommandRegistry>().find(dcc::kGeneratedOverlapsCommand);
    const cd::Result<cd::PropertyBag> bag = w.executor.run(w.ctx, *def, def->newInputs());
    UT_CHECK(ok(bag.status()));
    return !bag.ok() ? std::string() :
                       std::to_string(bag->get("notCompared")->listSize()) + " not compared, " +
                           std::to_string(bag->get("groups")->listSize()) + " groups";
  };
  const std::string without = answer();
  UT_CHECK(same(without, "1 not compared, 0 groups"));
  UT_CHECK(w.switch_to(s, true));
  update(w, gens);
  UT_CHECK(w.shows_partial(s) && same(answer(), without));
}

} // namespace

int main()
{
  test_switch();
  test_commands();
  test_runs();
  test_saved();
  test_picking();
  test_overlaps();
  return ut_test_end();
}
