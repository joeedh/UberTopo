/* Grids of samples in the bridge, and the stamps that save hashing a block in every translation
 * (docs/plans/2026-12-23-evaluator-core/grids.md). Every kept bridge here also hashes the blocks whose stamps
 * haven't moved, unless it says otherwise.
 *
 * It writes files into a folder of its own in the build tree and removes the folder at the end. */

#include "proc_generators.h"

#include "ubertopo/proc/data_source.h"
#include "ubertopo/proc/run.h"

#include <cmath>
#include <filesystem>
#include <memory>
#include <set>
#include <thread>

using namespace ubertopo;

namespace {

using Code = dcc::ProcError::Code;
const char *const kFolder = UT_PROC_GRID_DIR;
const cd::NodeId n10{10}, n20{20};

/* ---- a document with ops on grids ---- */

/* The calls of content(), counted here and not by the bridge. */
int g_hashed = 0;
proc::Hash128 counted_content(const void *data)
{
  g_hashed++;
  return gen::height_content(data);
}

proc::Hash128 empty_stamp(const void *)
{
  return proc::Hash128();
}
proc::Hash128 constant_stamp(const void *)
{
  return proc::Hash128{1, 1};
}

/* With @p number, the parameter of grid.stats is a number, as in a document from another version. */
proc::OpTable grid_table(bool number)
{
  using ubertopo::test::make_op;
  proc::OpTable t = number_table();
  proc::string why;
  proc::TypeDef def;
  def.kind = proc::TypeKind::Grid;
  def.name = "samples";
  const proc::TypeId samples = t.add_type(def, why);
  def.name = "mask";
  const proc::TypeId mask = t.add_type(def, why);
  proc::OpDef stats = make_op("grid.stats", 1, {}, {{"sum", proc::kFloat}, {"rows", proc::kFloat}, {"columns", proc::kFloat}},
                              {{"heights", number ? proc::kFloat : samples, false, proc::Value()}});
  stats.fn = [](proc::OpCall &c) {
    const proc::Grid &g = c.grid(0);
    double sum = 0;
    for (double v : g.samples()) {
      sum += v;
    }
    c.give_number(0, sum);
    c.give_number(1, g.rows());
    c.give_number(2, g.columns());
  };
  UT_CHECK(t.add_op(stats, why) >= 0);
  /* the first sample of one type, and the last of another */
  proc::OpDef two = make_op("grid.two", 1, {}, {{"y", proc::kFloat}},
                            {{"a", samples, false, proc::Value()}, {"b", mask, false, proc::Value()}});
  two.fn = [](proc::OpCall &c) {
    const proc::Grid &a = c.grid(0), &b = c.grid(1);
    c.give_number(0, a.at(0, 0) * 1000 + b.at(b.rows() - 1, b.columns() - 1));
  };
  UT_CHECK(t.add_op(two, why) >= 0);
  return t;
}

dcc::ProcSnapshots grid_kinds(proc::Hash128 (*stamp)(const void *) = gen::height_kind("samples").stamp)
{
  dcc::ProcSnapshots kinds;
  for (const char *type : {"samples", "mask"}) {
    dcc::ProcSnapshotKind kind = gen::height_kind(type);
    kind.content = counted_content;
    kind.stamp = stamp;
    kinds.add(kind);
  }
  return kinds;
}

cd::Status register_grids(cd::Runtime &rt)
{
  CDCC_TRY(dcc::register_complex_type<double>(rt)); /* it also registers UberTopo as a client */
  return register_height_grid(rt);
}

struct GridDoc : Doc {
  Graph main;

  explicit GridDoc(bool number = false) : Doc(grid_table(number), grid_kinds(), register_grids) {}

  /* "main": node 10 is grid.stats, and its three outputs are the results. */
  const Graph &make_main()
  {
    main = make("main");
    lib.setFlag(main.h, cd::BlockFlags::Root, true);
    UT_CHECK(ok(main.def->insertNode(node_state(10, "proc.grid.stats"))) &&
             ok(main.def->insertNode(node_state(90, cd::kGraphOutputType))));
    int64_t id = 1;
    for (const char *name : {"sum", "rows", "columns"}) {
      UT_CHECK(ok(main.def->addInterface(cd::SocketSide::Output, name, "float", -1, id).status()) &&
               ok(main.def->link({n10, name}, {cd::NodeId{90}, key(id)}).status()));
      id++;
    }
    return main;
  }
  void point(cd::BlockHandle h, cd::NodeId node = n10, const char *param = "heights")
  {
    UT_CHECK(ok(main.def->setParam(node, param, pointer(lib.get(h)->id(), gen::kHeightGrid))));
  }
};

double sum_of(const gen::HeightGrid &g)
{
  double sum = 0;
  for (double v : g.heights) {
    sum += v;
  }
  return sum;
}

bool has(const std::string &text, const std::string &part)
{
  if (text.find(part) != std::string::npos) {
    return true;
  }
  fprintf(stderr, "--- not there\n%s\n--- in\n%s\n---\n", part.c_str(), text.substr(0, 4000).c_str());
  return false;
}

/* The results of the bridge's program, without a source of data. */
std::vector<double> run(const dcc::ProcGraph &g, const proc::OpTable &table)
{
  proc::Cache cache;
  proc::RunResult r;
  std::vector<double> out;
  if (!proc::run(g.program, table, g.layout, g.values, proc::State(), cache, proc::RunOptions(), r)) {
    fprintf(stderr, "%s\n", r.error.describe().c_str());
    UT_CHECK(false);
  }
  for (const proc::Datum &d : r.outputs) {
    out.push_back(d.value().f[0]);
  }
  return out;
}

/* ---- the values ---- */

/* The bridge's own runs need no source of data, at any size. */
void test_runs()
{
  GridDoc d;
  d.make_main();
  KeptBridge k(d);
  UT_CHECK(k.did_only(d.main.h, 1, 1, 1, 0) && k.good && k.did.blocks_hashed == 0);
  /* no block: the grid without samples, and it is up to the op whether that is an error */
  UT_CHECK((run(k.b.graph(), d.table) == std::vector<double>{0, 0, 0}));
  proc::string line = "grid d1/10.heights samples ";
  proc::append_hash(line, proc::empty_grid_hash());
  UT_CHECK(has(k.got, str(line) + " 0 0\nend\n"));

  for (const auto &[rows, columns] : {std::pair{5, 9}, {64, 64}, {64, 65}, {1, 5000}}) {
    const cd::BlockHandle h = add_heights(d, rows, columns);
    d.point(h);
    UT_CHECK(k.did_only(d.main.h, 0, 0, 1, 1) && k.good && k.did.blocks_hashed == 1);
    UT_CHECK((run(k.b.graph(), d.table) == std::vector<double>{sum_of(heights_of(d, h)), double(rows), double(columns)}));
    UT_CHECK((k.got.find("\n  row ") != std::string::npos) == (rows * columns <= proc::kMaxGridInText));
  }
  /* a block without samples */
  d.point(add_heights(d, 0, 0));
  UT_CHECK(k.translate(d.main.h) && k.good && has(k.got, str(line) + " 0 0\nend\n"));
  UT_CHECK((run(k.b.graph(), d.table) == std::vector<double>{0, 0, 0}));
}

/* One block as two types, and as one type in two places. */
void test_shared_block()
{
  GridDoc d;
  d.make_main();
  const cd::BlockHandle one = add_heights(d, 5, 9), other = add_heights(d, 90, 50);
  UT_CHECK(ok(d.main.def->insertNode(node_state(20, "proc.grid.two"))));
  UT_CHECK(ok(d.main.def->addInterface(cd::SocketSide::Output, "y", "float", -1, 4).status()) &&
           ok(d.main.def->link({n20, "y"}, {cd::NodeId{90}, key(4)}).status()));
  d.point(one);
  d.point(one, n20, "a");
  d.point(other, n20, "b");
  KeptBridge k(d);
  /* the block is hashed once for its two places */
  UT_CHECK(k.did_only(d.main.h, 1, 1, 1, 2) && k.good && k.did.blocks_hashed == 2);
  auto y = [&] { return run(k.b.graph(), d.table)[3]; };
  const double first = gen::terrain_height(0, 0), last = gen::terrain_height(89, 49), last_one = gen::terrain_height(4, 8);
  UT_CHECK(y() == first * 1000 + last);
  d.point(one, n20, "b");
  /* and once more as the other type */
  UT_CHECK(k.did_only(d.main.h, 0, 0, 1, 1) && k.did.blocks_hashed == 1 && y() == first * 1000 + last_one);
  UT_CHECK(k.did_only(d.main.h, 0, 0, 0, 0) && k.did.blocks_hashed == 0);
}

/* ---- stamps ---- */

/* When content() is called, by a bridge that doesn't check stamps. */
void test_when_hashed()
{
  GridDoc d;
  d.make_main();
  const cd::BlockHandle h = add_heights(d, 100, 100);
  gen::HeightGrid &grid = heights_of(d, h);
  d.point(h);
  dcc::ProcBridge b(d.lib, d.table, d.snapshots);
  /* translates, and gives the calls of content() and the grids made */
  auto did = [&](dcc::ProcBridge &bridge) {
    const int hashed = g_hashed;
    const int64_t counted = bridge.counts().blocks_hashed, made = bridge.counts().snapshots_made;
    UT_CHECK(bridge.translate(d.main.h));
    UT_CHECK(bridge.counts().blocks_hashed - counted == g_hashed - hashed);
    return std::pair<int, int>(g_hashed - hashed, int(bridge.counts().snapshots_made - made));
  };
  using Did = std::pair<int, int>;
  UT_CHECK((did(b) == Did{1, 1}));
  const std::string first = str(b.graph().run);
  /* two translations of an unchanged grid hash it once */
  UT_CHECK((did(b) == Did{0, 0}) && (did(b) == Did{0, 0}) && str(b.graph().run) == first);
  /* nor does an edit of the graph, though the definition's values are collected again */
  UT_CHECK(ok(d.main.def->insertNode(node_state(30, "proc.num.add"))) && ok(d.main.def->setLiteral(cd::NodeId{30}, "a", number(4))));
  const int64_t collected = b.counts().values_collected;
  UT_CHECK((did(b) == Did{0, 0}) && b.counts().values_collected == collected + 1);
  UT_CHECK(d.remove(d.main, 30) && (did(b) == Did{0, 0}) && str(b.graph().run) == first);
  /* a new stamp for the same samples */
  grid.changed();
  UT_CHECK((did(b) == Did{1, 0}) && (did(b) == Did{0, 0}) && str(b.graph().run) == first);
  /* a change */
  grid.heights[5000] += 1;
  grid.changed();
  UT_CHECK((did(b) == Did{1, 1}) && (did(b) == Did{0, 0}) && str(b.graph().run) != first);
  UT_CHECK(str(b.graph().run) == d.good(d.main.h).run && run(b.graph(), d.table)[0] == sum_of(grid));

  /* a kind without stamps, and one whose stamps say nothing */
  using Stamp = proc::Hash128 (*)(const void *);
  for (const Stamp stamp : {Stamp(nullptr), Stamp(empty_stamp)}) {
    const dcc::ProcSnapshots kinds = grid_kinds(stamp);
    dcc::ProcBridge every(d.lib, d.table, kinds);
    UT_CHECK((did(every) == Did{1, 1}) && (did(every) == Did{1, 0}) && (did(every) == Did{1, 0}));
    grid.heights[5000] += 1;
    UT_CHECK((did(every) == Did{1, 1}));
    grid.changed(); /* for the other bridge */
  }
}

/* Another payload in a block, at a new address and at the old one. */
void test_replaced()
{
  GridDoc d;
  d.make_main();
  const cd::BlockHandle h = add_heights(d, 100, 50);
  d.point(h);
  KeptBridge k(d);
  UT_CHECK(k.translate(d.main.h) && k.good);
  const std::string first = k.got;
  std::unique_ptr<gen::HeightGrid> &slot = gen::height_block(*d.lib.get(h)).grid;

  auto another = std::make_unique<gen::HeightGrid>();
  fill_heights(*another, 100, 50);
  another->heights[7] = -1;
  std::swap(slot, another); /* both exist, so the addresses differ */
  UT_CHECK(k.did_only(d.main.h, 0, 0, 0, 1) && k.good && k.got != first && run(k.b.graph(), d.table)[0] == sum_of(*slot));

  /* The next one is made where the last one was. */
  gen::HeightGrid *const place = slot.get();
  for (int round = 0; round < 3; round++) {
    const std::string before = k.got;
    const proc::Hash128 old = place->stamp;
    std::destroy_at(place);
    std::construct_at(place);
    fill_heights(*place, 100, 50);
    place->heights[7] = round;
    UT_CHECK(place->stamp != old && slot.get() == place);
    UT_CHECK(k.did_only(d.main.h, 0, 0, 0, 1) && k.good && k.got != before && run(k.b.graph(), d.table)[0] == sum_of(*place));
  }
  /* the same samples again, in the first payload */
  std::swap(slot, another);
  UT_CHECK(k.did_only(d.main.h, 0, 0, 0, 1) && k.good && k.got == first);
}

/* A host that forgets to take a new stamp, or that counts in each payload. The checked mode finds it. */
void test_wrong_stamps()
{
  GridDoc d;
  d.make_main();
  const cd::BlockHandle h = add_heights(d, 100, 50);
  d.point(h);
  std::unique_ptr<gen::HeightGrid> &slot = gen::height_block(*d.lib.get(h)).grid;
  const dcc::ProcSnapshots kinds = grid_kinds(constant_stamp);
  dcc::ProcBridge plain(d.lib, d.table, kinds), checked(d.lib, d.table, kinds);
  checked.check_stamps();
  UT_CHECK(plain.translate(d.main.h) && checked.translate(d.main.h) && checked.translate(d.main.h));
  const std::string first = str(plain.graph().run);
  UT_CHECK(checked.counts().blocks_hashed == 1);

  slot->heights[0] += 1;
  UT_CHECK(plain.translate(d.main.h) && str(plain.graph().run) == first); /* the old samples */
  for (int i = 0; i < 2; i++) {
    UT_CHECK(!checked.translate(d.main.h) && checked.error().code == Code::Stamp && checked.error().node == 10);
    UT_CHECK(same(str(checked.error().describe()),
                  "main/10: parameter heights: the block's content is another one, and its stamp is the same"));
  }
  slot->heights[0] -= 1;
  UT_CHECK(checked.translate(d.main.h) && str(checked.graph().run) == first);

  /* Another payload that has counted as far: seen at another address, and not at the same one. */
  auto another = std::make_unique<gen::HeightGrid>();
  fill_heights(*another, 100, 50);
  another->heights[0] = 7;
  std::swap(slot, another);
  UT_CHECK(plain.translate(d.main.h) && checked.translate(d.main.h));
  const std::string second = str(plain.graph().run);
  UT_CHECK(second != first && str(checked.graph().run) == second);
  gen::HeightGrid *const place = slot.get();
  std::destroy_at(place);
  std::construct_at(place);
  fill_heights(*place, 100, 50);
  UT_CHECK(plain.translate(d.main.h) && str(plain.graph().run) == second);
  UT_CHECK(!checked.translate(d.main.h) && checked.error().code == Code::Stamp);
}

void test_next_stamp()
{
  constexpr int kEach = 5000;
  std::vector<std::vector<proc::Hash128>> made(4);
  std::vector<std::thread> threads;
  for (std::vector<proc::Hash128> &mine : made) {
    threads.emplace_back([&mine] {
      for (int i = 0; i < kEach; i++) {
        mine.push_back(dcc::next_stamp());
      }
    });
  }
  std::set<proc::Hash128> all;
  for (size_t i = 0; i < threads.size(); i++) {
    threads[i].join();
    all.insert(made[i].begin(), made[i].end());
  }
  UT_CHECK(all.size() == threads.size() * kEach && !all.count(proc::Hash128()));
}

/* ---- blocks that can't be used ---- */

void test_errors()
{
  GridDoc d;
  d.make_main();
  const cd::BlockHandle h = add_heights(d, 5, 9);
  gen::HeightGrid &grid = heights_of(d, h);
  d.point(h);
  KeptBridge k(d);
  UT_CHECK(k.translate(d.main.h) && k.good);
  const std::string first = k.got;
  auto refused = [&](const std::string &why) {
    grid.changed();
    return k.translate(d.main.h) && !k.good && k.b.error().code == Code::Snapshot && has(k.got, "main/10: parameter heights: " + why) &&
           k.translate(d.main.h) && !k.good && k.did.blocks_hashed == 0;
  };
  const double was = grid.heights[3];
  grid.heights[3] = std::nan("");
  UT_CHECK(refused("a sample isn't finite"));
  grid.heights[3] = was;
  grid.columns = 0;
  UT_CHECK(refused("a grid needs both"));
  grid.columns = 8;
  UT_CHECK(refused("the number of samples isn't rows times columns"));
  grid.columns = 9;
  grid.changed();
  UT_CHECK(k.translate(d.main.h) && k.good && k.got == first);

  /* the block deleted, and back again */
  UT_CHECK(d.run(cd::kDeleteBlockCommand, {{"block", Doc::pointer(d.lib.get(h)->id(), gen::kHeightGrid)}}).ok());
  UT_CHECK(k.translate(d.main.h) && !k.good && k.b.error().code == Code::Snapshot);
  UT_CHECK(has(k.got, "main/10: parameter heights: the block is gone"));
  UT_CHECK(d.undo());
  UT_CHECK(k.translate(d.main.h) && k.good && k.got == first);

  /* the pointer taken away and set, as undo steps */
  UT_CHECK(d.edit(d.main, "no heights", [](cd::GraphEdit &e) { return e.setParam(n10, "heights", cd::PropValue()); }));
  UT_CHECK(k.translate(d.main.h) && k.good && has(k.got, " 0 0\nend\n"));
  UT_CHECK(d.undo() && k.translate(d.main.h) && k.good && k.got == first);
  UT_CHECK(d.redo() && k.translate(d.main.h) && k.good && has(k.got, " 0 0\nend\n"));
}

void load(const Doc &from, Doc &to)
{
  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(from.lib);
  UT_CHECK(ok(file.status()));
  UT_CHECK(ok(cd::loadLibrary(to.ctx, std::span<const uint8_t>(file->data(), file->size())).status()));
}

/* PD-016: a stored number isn't taken for "no block", which would be a value. */
void test_stored_number()
{
  GridDoc from(true), d;
  from.make_main();
  UT_CHECK(ok(from.main.def->setParam(n10, "heights", number(2))));
  load(from, d);
  d.main = d.named("main");
  KeptBridge k(d);
  UT_CHECK(k.translate(d.main.h) && !k.good && k.b.error().code == Code::Param);
  UT_CHECK(has(k.got, "main/10: parameter heights: it holds a value, and its definition is a block now"));
  d.point(add_heights(d, 5, 9));
  UT_CHECK(k.translate(d.main.h) && k.good && run(k.b.graph(), d.table)[1] == 5);
}

/* ---- files ---- */

/* Blocks with more samples than a text holds. */
void test_document_files()
{
  GridDoc from;
  from.make_main();
  const cd::BlockHandle h = add_heights(from, 300, 200);
  from.point(h);
  const Text want = from.good(from.main.h);
  GridDoc d;
  load(from, d);
  const Text got = d.good(d.named("main").h);
  UT_CHECK(got.graph == want.graph && got.run == want.run);
  UT_CHECK(run(got.all, d.table)[0] == sum_of(heights_of(from, h)));

  /* A file whose grid has fewer samples than it says: no memory is asked for, and the block has no data. */
  GridDoc wrong;
  wrong.make_main();
  const cd::BlockHandle small = add_heights(wrong, 5, 9);
  heights_of(wrong, small).rows = 4096;
  heights_of(wrong, small).columns = 4096;
  wrong.point(small);
  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(wrong.lib);
  UT_CHECK(ok(file.status()));
  GridDoc e;
  UT_CHECK(ok(cd::loadLibrary(e.ctx, std::span<const uint8_t>(file->data(), file->size())).status()));
  UT_CHECK(same(e.says(e.named("main").h), "main/10: parameter heights: the block is gone"));
}

std::string read_file(const std::string &path)
{
  std::string out;
  FILE *f = fopen(path.c_str(), "rb");
  if (!f) {
    fprintf(stderr, "no file %s\n", path.c_str());
    UT_CHECK(false);
    return out;
  }
  char buffer[4096];
  for (size_t n; (n = fread(buffer, 1, sizeof(buffer), f)) > 0;) {
    out.append(buffer, n);
  }
  fclose(f);
  return out;
}

/* G3 with 1,000 x 1,000 samples: translated, saved as two texts and a folder, and read back with nothing but
 * those. test_proc_run reads the same texts in a program without coredcc. */
void test_large_terrain()
{
  constexpr int kSide = 1000;
  GeneratorDoc d;
  const Recipe recipe = g3_recipe();
  Author author(d, recipe);
  const Graph root = author.build();
  const gen::HeightGrid &heights = heights_of(d, d.give_samples(root, 10, kSide, kSide));
  const std::string data = UT_PROC_DATA_DIR;
  dcc::ProcBridge bridge(d.lib, d.table, d.snapshots);
  UT_CHECK(bridge.translate(root.h));
  const std::string graph = str(bridge.graph().graph.text), text = str(bridge.graph().run);
  UT_CHECK(same(graph, read_file(data + "/g3.graph.txt")) && same(text, read_file(data + "/g3.large.values.txt")));

  proc::string why;
  int written = 0;
  for (const auto &values : bridge.graph().values.defs) {
    for (const proc::Value &v : values) {
      if (d.table.type(v.type)->kind == proc::TypeKind::Grid) {
        UT_CHECK(proc::write_grid(kFolder, *proc::as_grid(v.object.get()), why));
        written++;
      }
    }
  }
  UT_CHECK(written == 1);

  const proc::OpTable table = gen::make_table();
  proc::Program program;
  proc::Layout layout;
  proc::RunValues values;
  proc::Error error;
  UT_CHECK(proc::read_graph(graph, table, proc::Limits(), program, layout, error));
  UT_CHECK(proc::read_values(text, program, table, layout, proc::hash_graph_text(graph), proc::Limits(), values, error));
  UT_CHECK(proc::write_graph(program, table, layout).text == bridge.graph().graph.text);
  UT_CHECK(same(str(proc::write_values(program, table, layout, values, bridge.graph().graph.hash)), text));
  int read = 0;
  for (const auto &list : values.defs) {
    for (const proc::Value &v : list) {
      if (table.type(v.type)->kind != proc::TypeKind::Grid) {
        continue;
      }
      read++;
      UT_CHECK(!v.object && v.grid.rows == kSide && v.grid.columns == kSide);
      const proc::GridPtr g = proc::FolderData(kFolder).find(v.grid.hash, why);
      UT_CHECK(g && g->hash() == v.grid.hash && g->rows() == kSide && g->columns() == kSide);
      UT_CHECK(g && std::equal(heights.heights.begin(), heights.heights.end(), g->samples().data()));
    }
  }
  UT_CHECK(read == 1);
}

} // namespace

int main()
{
  std::error_code error;
  std::filesystem::remove_all(kFolder, error);
  std::filesystem::create_directories(kFolder, error);
  UT_CHECK(!error);
  test_runs();
  test_shared_block();
  test_when_hashed();
  test_replaced();
  test_wrong_stamps();
  test_next_stamp();
  test_errors();
  test_stored_number();
  test_document_files();
  test_large_terrain();
  std::filesystem::remove_all(kFolder, error);
  UT_CHECK(!error && !std::filesystem::exists(kFolder));
  return ut_test_end();
}
