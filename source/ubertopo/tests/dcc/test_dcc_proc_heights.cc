/* Ground in a document: the block `ubertopo.Heights` (dcc/proc/height_block.h), its commands, and what an
 * `ubertopo.Generated` shows of a graph with `terrain.grid` and `terrain.body`.
 *
 *   test_dcc_proc_heights           all tests
 *   test_dcc_proc_heights --times   what 421 x 421 samples cost in a document, in an undo step and in a run */

#include "proc_generated_rig.h"

#include "../support/terrain_ground.h"

#include "ubertopo/dcc/proc/height_commands.h"

#include "coredcc/command/snapshot_audit.h"

#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>

using namespace ubertopo;
using test::Heights;

namespace {

cd::PropValue bytes_of(const std::vector<double> &v)
{
  return cd::PropValue::ofBytes({reinterpret_cast<const uint8_t *>(v.data()), v.size() * sizeof(double)});
}
cd::PropValue integer(int64_t v)
{
  return cd::PropValue::ofInt(v);
}

/* A document with a scene and no graph. */
struct Land : World {
  explicit Land(bool with_scene = true) : World(false)
  {
    if (with_scene) {
      scene = *cd::newScene(lib, "Scene");
      ctx.setScene(scene);
    }
  }
  cd::PropValue at(cd::BlockId id) const
  {
    return pointer(id, dcc::kHeightsType);
  }
  cd::BlockId heights(const Heights &h, const char *name = "Heights")
  {
    const cd::BlockHandle made = handle(run(dcc::kNewHeightsCommand, {{"name", cd::PropValue::ofString(name)},
                                                                      {"rows", integer(h.rows)},
                                                                      {"columns", integer(h.columns)},
                                                                      {"values", bytes_of(h.z)}})
                                            ->get("block"));
    UT_CHECK(dcc::heights_of(lib, made) != nullptr);
    return lib.get(made)->id();
  }
  const proc::Grid &grid(cd::BlockId id) const
  {
    return *dcc::heights_of(lib, lib.find(id))->grid();
  }
  bool set(cd::BlockId id, int row, int column, int rows, int columns, const std::vector<double> &values)
  {
    return run(dcc::kSetHeightsCommand, {{"block", at(id)},
                                         {"row", integer(row)},
                                         {"column", integer(column)},
                                         {"rows", integer(rows)},
                                         {"columns", integer(columns)},
                                         {"values", bytes_of(values)}})
        .ok();
  }
  /* A command that must be refused with a text that has @p part. */
  bool refuses(const char *command, const char *part, std::initializer_list<Arg> args)
  {
    const cd::CommandDef *def = rt.ext<cd::CommandRegistry>().find(command);
    cd::PropertyBag in = def->newInputs();
    for (const Arg &a : args) {
      if (const cd::Status s = in.set(a.name, a.value); !s.ok()) {
        return says(s, part);
      }
    }
    return says(executor.run(ctx, *def, std::move(in)).status(), part);
  }
  static bool says(const cd::Status &s, const char *part)
  {
    const bool good = !s.ok() && std::string(s.toString().c_str()).find(part) != std::string::npos;
    if (!good) {
      fprintf(stderr, "%s\n  wanted: %s\n", s.toString().c_str(), part);
    }
    return good;
  }
  /* An object that shows a tile. Its graph has the nodes that test::GroundBench has. */
  Shown ground(const char *name, cd::BlockId samples, const test::GroundOptions &o = {})
  {
    const Shown s = add(name);
    UT_CHECK(edit(graph(s.graph), "Ground", [&](cd::GraphEdit &g) {
      const cd::NodeId grid{1}, body{2}, out{90};
      CDCC_TRY(g.insertNode(node_state(1, "proc.terrain.grid")));
      CDCC_TRY(g.insertNode(node_state(2, "proc.terrain.body")));
      CDCC_TRY(g.insertNode(node_state(90, cd::kGraphOutputType)));
      CDCC_TRY(g.setParam(grid, "heights", at(samples)));
      CDCC_TRY(g.setLiteral(grid, "spacing", number(o.spacing)));
      CDCC_TRY(g.setLiteral(grid, "margin", integer(o.margin)));
      CDCC_TRY(g.setLiteral(body, "block", integer(o.block)));
      CDCC_TRY(g.setLiteral(body, "material", cd::PropValue::ofString(o.material)));
      CDCC_TRY(g.setLiteral(body, "depth", number(o.depth)));
      cd::Result<int64_t> socket = g.addInterface(cd::SocketSide::Output, "ground", "proc.body");
      CDCC_TRY(socket.status());
      CDCC_TRY(g.link({grid, "terrain"}, {body, "terrain"}).status());
      return g.link({body, "body"}, {out, key(*socket)}).status();
    }));
    return s;
  }
};

/* ---- the block and its commands ---- */

void test_commands()
{
  Land w;
  Heights h(5, 7, test::hill);
  const cd::BlockId id = w.heights(h, "Valley");
  const auto same = [&] {
    const proc::Grid &g = w.grid(id);
    return g.rows() == 5 && g.columns() == 7 && std::equal(h.z.begin(), h.z.end(), g.samples().begin());
  };
  UT_CHECK(same() && str(w.lib.get(w.lib.find(id))->name()) == "Valley");
  /* a rectangle, there and back */
  const Heights before = h;
  UT_CHECK(w.set(id, 1, 3, 2, 3, {1, 2, 3, 4, 5, 6}));
  for (int i = 0; i < 6; i++) {
    h.at(1 + i / 3, 3 + i % 3) = i + 1;
  }
  UT_CHECK(same());
  const Heights after = h;
  h = before;
  UT_CHECK(w.undo() && same());
  h = after;
  UT_CHECK(w.redo() && same());
  UT_CHECK(w.undo() && w.undo() && !dcc::heights_of(w.lib, w.lib.find(id)));
  UT_CHECK(w.redo() && w.redo() && same());

  /* the members, by the datapath */
  const cd::StableRef block = *w.at(id).tryPointer();
  const cd::PrefixScope scope(w.ctx, &block);
  UT_CHECK(cd::getValue(w.ctx, "rows")->asInt() == 5 && cd::getValue(w.ctx, "columns")->asInt() == 7);
  const cd::PropValue values = *cd::getValue(w.ctx, "values");
  UT_CHECK(values.asBytes().size() == 35 * 8 && !std::memcmp(values.asBytes().data(), h.z.data(), 35 * 8));
  UT_CHECK(ok(cd::setValueUndo(w.ctx, "name", cd::PropValue::ofString("Hill"))));
  UT_CHECK(!cd::setValueUndo(w.ctx, "rows", integer(3)).ok());

  /* without values: zeros */
  const cd::BlockHandle flat =
      w.handle(w.run(dcc::kNewHeightsCommand, {{"rows", integer(3)}, {"columns", integer(2)}})->get("block"));
  UT_CHECK(dcc::heights_of(w.lib, flat)->grid()->samples().size() == 6 &&
           dcc::heights_of(w.lib, flat)->grid()->at(2, 1) == 0);

  /* what is refused, and then nothing has changed */
  const char *add = dcc::kNewHeightsCommand, *set = dcc::kSetHeightsCommand;
  const cd::PropValue two = integer(2), four = bytes_of({1, 2, 3, 4});
  UT_CHECK(w.refuses(add, "values has 32 bytes, not 8 for each of 2 x 1 samples", {{"rows", two}, {"values", four}}));
  UT_CHECK(w.refuses(add, "the sample in row 1, column 0 isn't a finite number",
                     {{"rows", two}, {"columns", two}, {"values", bytes_of({1, 2, NAN, 4})}}));
  UT_CHECK(w.refuses(add, "a grid can't have more than 16777216 samples",
                     {{"rows", integer(4097)}, {"columns", integer(4096)}}));
  UT_CHECK(w.refuses(set, "2 x 2 samples from row 4, column 0 on don't fit into the grid of 5 x 7",
                     {{"block", w.at(id)}, {"row", integer(4)}, {"rows", two}, {"columns", two}, {"values", four}}));
  UT_CHECK(w.refuses(set, "from row 0, column 6 on",
                     {{"block", w.at(id)}, {"column", integer(6)}, {"rows", two}, {"columns", two}, {"values", four}}));
  UT_CHECK(w.refuses(set, "no samples are given", {{"block", w.at(id)}, {"values", bytes_of({})}}));
  UT_CHECK(w.refuses(set, "block: the pointer's target is of another struct type",
                     {{"block", w.pointer(w.lib.get(w.scene)->id(), "")}, {"values", four}}));
  UT_CHECK(same());
}

/* ---- a tile that a graph makes of it ---- */

void test_changes()
{
  Land w;
  dcc::Generators gens(w.lib);
  Heights h(13, 13, test::hill);
  const cd::BlockId samples = w.heights(h);
  const Land::Shown a = w.ground("a", samples);
  test::GroundOptions other;
  other.depth = 25;
  const Land::Shown b = w.ground("b", samples, other);
  UT_CHECK(update(w, gens).size() == 2 && w.state(a.block) == State::Ready && w.state(b.block) == State::Ready);
  UT_CHECK(w.list(a, "materials") == "earth,grass" || w.list(a, "materials") == "grass,earth");
  const double version = w.version(a.block);
  const MeshPtr mesh = w.mesh(a.block);
  /* nothing changed: nothing is translated */
  const int64_t translations = gens.counts().translations;
  UT_CHECK(update(w, gens).size() == 0 && gens.counts().translations == translations);

  /* one sample: both tiles are made again */
  UT_CHECK(w.set(samples, 6, 6, 1, 1, {h.at(6, 6) + 3}));
  UT_CHECK(w.state(a.block) == State::Stale && w.state(b.block) == State::Stale);
  Runs runs = update(w, gens);
  UT_CHECK(runs.size() == 2 && runs[0].op_runs + runs[1].op_runs == 3 && runs[0].cache_hits + runs[1].cache_hits == 1);
  UT_CHECK(w.version(a.block) > version && !same_mesh(*mesh, *w.mesh(a.block)));
  /* back: every result is still there */
  UT_CHECK(w.undo() && w.state(a.block) == State::Stale);
  runs = update(w, gens);
  UT_CHECK(runs.size() == 2 && runs[0].op_runs + runs[1].op_runs == 0 && same_mesh(*mesh, *w.mesh(a.block)));
  UT_CHECK(w.redo() && w.state(a.block) == State::Stale && update(w, gens).size() == 2 && w.undo());
  UT_CHECK(update(w, gens).size() == 2);

  /* the same samples written again: nothing is stale */
  UT_CHECK(w.set(samples, 0, 0, 1, 1, {h.at(0, 0)}) && w.state(a.block) == State::Ready && update(w, gens).size() == 0);
  /* another sample and back before the update: another stamp, but no run */
  UT_CHECK(w.set(samples, 0, 0, 1, 1, {h.at(0, 0) + 1}) && w.set(samples, 0, 0, 1, 1, {h.at(0, 0)}));
  UT_CHECK(w.state(a.block) == State::Stale);
  UT_CHECK(update(w, gens).size() == 0 && w.state(a.block) == State::Ready);
  /* a block that no graph uses */
  const cd::BlockId alone = w.heights(h, "Alone");
  update(w, gens);
  UT_CHECK(w.set(alone, 0, 0, 1, 1, {5}) && w.state(a.block) == State::Ready && update(w, gens).size() == 0);

  /* the stamps are right: every translation compares them with the content */
  dcc::ProcBridge bridge(w.lib, w.table, w.snapshots);
  bridge.check_stamps();
  for (int i = 0; i < 4; i++) {
    UT_CHECK(bridge.translate(a.graph));
    UT_CHECK(i == 0 ? w.set(samples, 2, 2, 1, 1, {7}) : i == 1 ? w.undo() : i == 2 ? w.redo() : w.undo());
  }
}

/* Samples that are there already are no undo step, and the block keeps its grid. */
void test_nothing_to_do()
{
  Land w;
  const Heights h(5, 7, test::hill);
  const cd::BlockId id = w.heights(h);
  const auto part = [&](int row, int column, int rows, int columns) {
    std::vector<double> v;
    for (int j = 0; j < rows; j++) {
      for (int i = 0; i < columns; i++) {
        v.push_back(w.grid(id).samples()[size_t((row + j) * w.grid(id).columns() + column + i)]);
      }
    }
    return v;
  };
  cd::SnapshotAudit &audit = w.rt.ext<cd::SnapshotAudit>();
  const auto nothing = [&](int row, int column, int rows, int columns) {
    const proc::Grid *grid = &w.grid(id);
    const cd::HistoryState s0 = w.history.state();
    audit.setEnabled(true);
    UT_CHECK(w.set(id, row, column, rows, columns, part(row, column, rows, columns)));
    audit.setEnabled(false);
    const cd::HistoryState s1 = w.history.state();
    UT_CHECK(s1.serial == s0.serial && s1.undoId == s0.undoId && s1.redoId == s0.redoId && &w.grid(id) == grid);
  };
  /* one step, and one that is undone, which must stay */
  UT_CHECK(w.set(id, 2, 3, 1, 2, {0.0, 8.0}) && w.set(id, 0, 0, 1, 1, {5.0}) && w.undo() && w.history.canRedo());
  nothing(0, 0, 5, 7);
  nothing(2, 3, 1, 2);
  nothing(4, 6, 1, 1);
  UT_CHECK(audit.findings() == 0);
  UT_CHECK(w.redo() && w.grid(id).samples()[0] == 5.0 && w.undo());

  /* the last sample of a rectangle differs; -0 in place of 0 */
  const uint64_t step = w.history.state().undoId;
  const std::vector<double> from = part(1, 2, 2, 3);
  std::vector<double> to = from;
  to[5] += 1;
  UT_CHECK(w.set(id, 1, 2, 2, 3, to) && w.history.state().undoId != step && part(1, 2, 2, 3) == to);
  UT_CHECK(w.undo() && part(1, 2, 2, 3) == from && w.redo() && part(1, 2, 2, 3) == to && w.undo());
  UT_CHECK(w.set(id, 2, 3, 1, 1, {-0.0}) && w.history.state().undoId != step && std::signbit(part(2, 3, 1, 1)[0]));
  UT_CHECK(w.undo() && w.history.state().undoId == step && !std::signbit(part(2, 3, 1, 1)[0]));
}

void test_deleted()
{
  Land w;
  dcc::Generators gens(w.lib);
  const cd::BlockId samples = w.heights(Heights(13, 13, test::hill));
  const Land::Shown a = w.ground("a", samples);
  UT_CHECK(one_run(w, gens).state == State::Ready);
  const MeshPtr mesh = w.mesh(a.block);
  UT_CHECK(w.remove(w.lib.find(samples), true) && w.state(a.block) == State::Stale);
  UT_CHECK(one_run(w, gens).state == State::Failed && !w.mesh(a.block));
  const std::string error = w.error(a.block);
  UT_CHECK(error.find("a/1") != std::string::npos && error.find("heights") != std::string::npos);
  UT_CHECK(update(w, gens).size() == 0);
  UT_CHECK(w.undo() && w.state(a.block) == State::Stale && one_run(w, gens).state == State::Ready);
  UT_CHECK(same_mesh(*mesh, *w.mesh(a.block)));
  /* a node that points to nothing */
  UT_CHECK(w.edit(w.graph(a.graph), "Clear", [](cd::GraphEdit &g) {
    return g.setParam(cd::NodeId{1}, "heights", cd::PropValue::ofPointer(cd::StableRef()));
  }));
  UT_CHECK(one_run(w, gens).state == State::Failed);
  UT_CHECK(w.error(a.block).find("terrain.grid: there are no heights") != std::string::npos);
}

/* More samples than a values text holds: the document and a run without coredcc give the same body. */
void test_same_as_without()
{
  Land w;
  const Heights h(65, 65, test::hill);
  test::GroundOptions o;
  o.margin = 2;
  o.block = 15;
  const Land::Shown a = w.ground("a", w.heights(h), o);
  dcc::ProcBridge bridge(w.lib, w.table, w.snapshots);
  UT_CHECK(bridge.translate(a.graph));
  proc::Cache cache;
  proc::RunOptions strict;
  strict.tier = proc::RunTier::Strict;
  proc::RunResult r;
  const dcc::ProcGraph &g = bridge.graph();
  UT_CHECK(proc::run(g.program, w.table, g.layout, g.values, proc::State(), cache, strict, r));
  test::GroundBench plain(h, o);
  plain.run_ok();
  UT_CHECK(r.outputs[0].content_hash() == plain.r.outputs[1].content_hash());

  /* saved and loaded: the same block, and the same body */
  const std::vector<uint8_t> file = w.save();
  Land loaded(false);
  UT_CHECK(loaded.load(file) && loaded.count(dcc::kHeightsType) == 1);
  UT_CHECK(loaded.save() == file);
  dcc::Generators gens(loaded.lib), old(w.lib);
  UT_CHECK(one_run(loaded, gens).state == State::Ready && one_run(w, old).state == State::Ready);
  const cd::BlockHandle there = loaded.lib.find(a.id);
  UT_CHECK(same_mesh(*loaded.mesh(there), *w.mesh(a.block)));
  UT_CHECK(loaded.data(there).shown->shown == w.data(a.block).shown->shown);
}

/* Payloads that are cut off or have wrong numbers are refused, and the block keeps what it has. */
void test_damaged()
{
  Land w;
  const cd::BlockHandle h = w.lib.find(w.heights(Heights(4, 5, test::hill)));
  const cd::Result<cd::BlockPayload> good = cd::writePayload(w.lib, h);
  UT_CHECK(good.ok() && good->bytes.size() == 8 + 20 * 8);
  const proc::Hash128 content = dcc::heights_of(w.lib, h)->grid()->hash();
  const auto refused = [&](const std::function<void(cd::BlockPayload &)> &damage) {
    cd::BlockPayload bad = *good;
    damage(bad);
    return !cd::assignPayload(w.lib, h, bad).ok() && dcc::heights_of(w.lib, h)->grid()->hash() == content;
  };
  const auto number_at = [](cd::BlockPayload &p, size_t at, auto v) {
    std::memcpy(p.bytes.data() + at, &v, sizeof(v));
  };
  UT_CHECK(ok(cd::assignPayload(w.lib, h, *good)));
  for (const size_t size : {size_t(0), size_t(3), size_t(8), size_t(167)}) {
    UT_CHECK(refused([=](cd::BlockPayload &p) { p.bytes.resize(size); }));
  }
  UT_CHECK(refused([](cd::BlockPayload &p) { p.bytes.append(0); }));
  UT_CHECK(refused([&](cd::BlockPayload &p) { number_at(p, 0, int32_t(-4)); }));
  UT_CHECK(refused([&](cd::BlockPayload &p) { number_at(p, 0, int32_t(0)); }));
  UT_CHECK(refused([&](cd::BlockPayload &p) { number_at(p, 0, int32_t(4000)); }));
  UT_CHECK(refused([&](cd::BlockPayload &p) { number_at(p, 0, INT32_MAX), number_at(p, 4, INT32_MAX); }));
  UT_CHECK(refused([&](cd::BlockPayload &p) { number_at(p, 8, double(INFINITY)); }));
}

/* A copy of the block is another one, with the same grid until one of them is changed. */
void test_copy()
{
  Land w;
  const cd::BlockId first = w.heights(Heights(4, 4, test::hill));
  const auto copied =
      w.run(cd::kDuplicateBlockCommand, {{"blocks", cd::blockList(std::span<const cd::BlockId>(&first, 1))}});
  const cd::BlockId second = (*cd::blockIdsOf(*copied->get("blocks"), "blocks"))[0];
  UT_CHECK(second != first && &w.grid(first) == &w.grid(second));
  UT_CHECK(dcc::used_heights(w.lib, first).stamp != dcc::used_heights(w.lib, second).stamp);
  const double was = w.grid(first).at(1, 1);
  UT_CHECK(w.set(second, 1, 1, 1, 1, {99}) && w.grid(first).at(1, 1) == was && w.grid(second).at(1, 1) == 99);
}

/* ---- times ---- */

void times(const char *title, double (*height)(int row, int column))
{
  printf("%s\n", title);
  const auto now = [] { return std::chrono::steady_clock::now(); };
  const auto ms = [&](auto from) { return std::chrono::duration<double, std::milli>(now() - from).count(); };
  Land w;
  dcc::Generators gens(w.lib);
  const Heights h(421, 421, height);
  auto t = now();
  const cd::BlockId samples = w.heights(h);
  printf("make the block: %.1f ms, %.2f MB\n", ms(t), double(w.grid(samples).bytes()) / 1e6);
  test::GroundOptions o;
  o.margin = o.block = 10;
  w.ground("a", samples, o);
  dcc::GeneratedRun run = one_run(w, gens);
  printf("first update: translate %.1f, run %.1f, mesh %.1f ms\n", run.translate_ms, run.run_ms, run.mesh_ms);
  t = now();
  w.set(samples, 200, 200, 1, 1, {50});
  printf("set one sample: %.2f ms, the undo step has %.0f bytes\n", ms(t), double(w.history.head()->byteSize()));
  run = one_run(w, gens);
  printf("update after it: translate %.1f, run %.1f, mesh %.1f ms\n", run.translate_ms, run.run_ms, run.mesh_ms);
  t = now();
  w.set(samples, 0, 0, 421, 421, h.z);
  printf("set all: %.2f ms, the undo step has %.2f MB\n", ms(t), double(w.history.head()->byteSize()) / 1e6);
  t = now();
  w.undo();
  printf("undo of it: %.2f ms\n", ms(t));
  t = now();
  update(w, gens);
  t = now();
  update(w, gens);
  printf("an update without a change: %.4f ms\n", ms(t));
  t = now();
  const std::vector<uint8_t> file = w.save();
  printf("save: %.1f ms, %.2f MB\n", ms(t), double(file.size()) / 1e6);
  Land loaded(false);
  t = now();
  loaded.load(file);
  printf("load: %.1f ms\n", ms(t));
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    times("421 x 421 samples of smooth hills", test::wide_hills);
    times("421 x 421 samples with bumps of up to 0.6 m between neighbours", test::hill);
    return ut_test_end();
  }
  test_commands();
  test_changes();
  test_nothing_to_do();
  test_deleted();
  test_same_as_without();
  test_damaged();
  test_copy();
  return ut_test_end();
}
