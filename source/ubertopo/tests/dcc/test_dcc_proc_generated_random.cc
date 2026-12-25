/* Random edits of a document with blocks `ubertopo.Generated`: after each update every block has to be equal to the one
 * in a fresh document with the same content, which knows nothing of what was there before. The edits are values and
 * links of the graphs, deleting graphs, blocks and objects, the two members, copies, undo and redo, and saving and
 * loading in between.
 *
 *   test_dcc_proc_generated_random                a short run
 *   test_dcc_proc_generated_random --long         more documents
 *   test_dcc_proc_generated_random --documents N  this many
 *   test_dcc_proc_generated_random --first SEED   from this document on
 *   test_dcc_proc_generated_random --print        each edit and what came of it */

#include "proc_generated_rig.h"

#include "coredcc/command/block_edits.h"
#include "coredcc/draw/view.h"
#include "coredcc/scene/pick.h"

#include "litestl/math/matrix.h"

#include <cstdlib>
#include <cstring>

namespace {

constexpr int kEditsPerDocument = 60;

enum Kind {
  kValue,
  kInnerValue,
  kUnlink,
  kLink,
  kOutput,
  kOtherGraph,
  kNoGraph,
  kSetGroup,
  kRemoveGraph,
  kRemoveBlock,
  kNewObject,
  kCopy,
  kDuplicate,
  kRename,
  kUndo,
  kRedo,
  kSaveAndLoad,
  kKinds,
};
struct KindInfo {
  const char *name;
  int weight;
};
constexpr KindInfo kInfo[kKinds] = {
    {"value of the building", 14},
    {"value inside a group", 5},
    {"link removed", 2},
    {"link", 3},
    {"output", 5},
    {"another graph", 3},
    {"no graph", 1},
    {"another group", 2},
    {"graph removed", 3},
    {"object or block removed", 2},
    {"new object", 1},
    {"copy with its graph", 3},
    {"copy of the object", 3},
    {"rename", 2},
    {"undo", 12},
    {"redo", 5},
    {"save and load", 3},
};

/* load_kits(), with ids that a seed gives, so that a run can be repeated. */
uint64_t next_seed = 0;
const dcc::ProcOps &load_seeded(cd::Runtime &rt)
{
  rt.setGuidSource([ids = Random(~next_seed)]() mutable { return cd::LocalId{ids.next(), ids.next()}; });
  return load_kits(rt);
}

struct Counts {
  int64_t edits = 0, updates = 0, compared = 0, ready = 0, failed = 0, no_graph = 0, stale = 0, shared = 0, picks = 0;
  int64_t applied[kKinds] = {}, refused[kKinds] = {};
};

class Session {
public:
  Session(uint64_t seed, bool print, Counts &counts) : rng_(seed), print_(print), c_(counts)
  {
    next_seed = seed;
    w_ = std::make_unique<World>(building_recipe(), load_seeded);
    w_->lib.setAuditRelations(false); /* it takes most of the time, and is coredcc's to test */
    gens_ = std::make_unique<dcc::Generators>(w_->lib);
    w_->show("House", w_->root);
  }
  /* False at the first difference. */
  bool run()
  {
    int total = 0;
    for (const KindInfo &k : kInfo) {
      total += k.weight;
    }
    int last = kValue;
    bool good = compare("the start");
    for (int i = 0; good && i < kEditsPerDocument; i++) {
      int at = rng_.below(total), kind = 0;
      while (at >= kInfo[kind].weight) {
        at -= kInfo[kind++].weight;
      }
      /* back to something that can be seen */
      kind = broken_ && rng_.below(100) < 45 ? int(kUndo) : kind;
      kind = broken_ && kind == kUndo && !w_->history.canUndo() ? int(kSaveAndLoad) : kind;
      /* a redo is only possible after an undo */
      kind = last == kUndo && rng_.below(100) < 25 ? int(kRedo) : kind;
      last = kind;
      bool done = false;
      for (int tries = 0; tries < 4 && !done; tries++) {
        done = apply(Kind(kind));
      }
      (done ? c_.applied : c_.refused)[kind]++;
      if (!done) {
        continue;
      }
      c_.edits++;
      /* sometimes several edits before an update */
      if (rng_.below(100) < 75) {
        good = compare(kInfo[kind].name);
      }
    }
    return good && compare("the end");
  }

private:
  using Blocks = std::vector<cd::BlockHandle>;

  Blocks live(const char *type) const
  {
    Blocks out;
    w_->lib.forEachOfType(cd::TypeId::of(type), [&](cd::BlockHandle h) {
      if (w_->lib.get(h)->state() == cd::BlockState::Live) {
        out.push_back(h);
      }
    });
    return out;
  }
  template <typename T> const T &any(const std::vector<T> &items)
  {
    return items[size_t(rng_.below(int(items.size())))];
  }
  cd::BlockHandle any_of(const char *type)
  {
    const Blocks all = live(type);
    return all.empty() ? cd::BlockHandle() : any(all);
  }
  bool run(const char *command, std::initializer_list<Doc::Arg> args)
  {
    const cd::CommandDef *def = w_->rt.ext<cd::CommandRegistry>().find(command);
    cd::PropertyBag in = def->newInputs();
    for (const Doc::Arg &a : args) {
      UT_CHECK(ok(in.set(a.name, a.value)));
    }
    return w_->executor.run(w_->ctx, *def, std::move(in)).ok();
  }
  /* One undo step, false if coredcc refuses it. */
  bool edit(const Graph &g, cd::GraphEditFn fn)
  {
    return cd::runGraphEdit(w_->ctx, g.id, "edit", std::move(fn)).ok();
  }
  bool set(cd::BlockHandle block, const char *member, const cd::PropValue &v)
  {
    World::Shown s;
    s.block = block;
    s.id = w_->lib.get(block)->id();
    return w_->set_member(s, member, v).ok();
  }

  struct Value {
    int64_t input;
    cd::PropValue value;
  };
  Value any_value()
  {
    const auto real = [&](std::vector<double> of) { return cd::PropValue::ofFloat(any(of)); };
    const auto text = [&](std::vector<const char *> of) { return cd::PropValue::ofString(any(of)); };
    const auto whole = [&](std::vector<int> of) { return cd::PropValue::ofInt(any(of)); };
    switch (rng_.below(9)) {
    case 0:
      return {test::kStoreys, whole({1, 1, 2, 3, 0})};
    case 1:
      return {test::kStoreyHeight, real({2.8, 3, 3.5, 3.5, -1})};
    case 2:
      return {test::kDoorAt, real({0.25, 0.3, 0.5})};
    case 3:
      return {test::kDoorCorner, text({"a", "b", "z"})};
    case 4:
      return {test::kSeed, whole({1, 2, 3})};
    case 5:
      return {test::kWallMaterial, text({"brick", "stone", ""})};
    case 6:
      return {test::kDetail, whole({0, 1})};
    case 7:
      return {test::kParapet, real({0, 0.6, 1})};
    default:
      return {test::kWindowSpacing, real({2.5, 3, 4})};
    }
  }

  bool apply(Kind kind);
  bool apply_to_graph(Kind kind, const Graph &g);
  bool compare(const char *after);
  bool same_blocks(World &fresh, const Runs &runs);
  bool same_hit(const dcc::Generated &a, const dcc::Generated &b);
  void check_versions();

  Random rng_;
  /* No block shows anything. */
  bool print_, broken_ = false;
  /* The last file in which one did. */
  std::vector<uint8_t> good_;
  Counts &c_;
  std::unique_ptr<World> w_;
  std::unique_ptr<dcc::Generators> gens_;
  /* What each block showed with a version, in this document. */
  std::map<double, proc::Hash128> versions_;
};

bool Session::apply_to_graph(Kind kind, const Graph &g)
{
  std::vector<const cd::GraphNode *> nodes, groups;
  g.def->forEachNode([&](const cd::GraphNode &n) {
    nodes.push_back(&n);
    if (std::string_view(n.typeName().c_str()) == cd::kGraphGroupType) {
      groups.push_back(&n);
    }
  });
  if (nodes.empty() || ((kind == kValue || kind == kSetGroup) && groups.empty())) {
    return false;
  }
  if (kind == kValue) {
    const Value v = any_value();
    const cd::NodeId id = any(groups)->id();
    return edit(g, [&](cd::GraphEdit &e) { return e.setLiteral(id, key(v.input), v.value); });
  }
  if (kind == kSetGroup) {
    const cd::NodeId id = any(groups)->id();
    const cd::BlockId to = w_->lib.get(any_of(cd::kGraphDefType))->id();
    return edit(g, [&](cd::GraphEdit &e) { return e.setGroup(id, to); });
  }
  struct Socket {
    cd::NodeId node;
    std::string key, type;
  };
  const auto sockets = [&](const cd::GraphNode &n, cd::SocketSide side) {
    std::vector<Socket> out;
    for (const cd::SocketInfo &s : g.def->sockets(n, side)) {
      out.push_back({n.id(), str(s.key), str(s.typeName)});
    }
    return out;
  };
  const cd::GraphNode &n = *any(nodes);
  const std::vector<Socket> inputs = sockets(n, cd::SocketSide::Input);
  if (inputs.empty()) {
    return false;
  }
  const Socket to = any(inputs);
  const cd::GraphLink *old = n.linkInto(to.key);
  if (kind == kInnerValue) {
    const cd::PropValue v = to.type == "float"    ? cd::PropValue::ofFloat(any(std::vector<double>{0, 0.02, 0.2, 1, 3}))
                            : to.type == "int"    ? cd::PropValue::ofInt(rng_.below(3))
                            : to.type == "string" ? cd::PropValue::ofString(rng_.below(2) ? "brick" : "door")
                                                  : cd::PropValue();
    const bool has = to.type == "float" || to.type == "int" || to.type == "string";
    return has && !old && edit(g, [&](cd::GraphEdit &e) { return e.setLiteral(to.node, to.key, v); });
  }
  if (kind == kUnlink) {
    const cd::LinkId id = old ? old->id : cd::LinkId();
    return old && edit(g, [&](cd::GraphEdit &e) { return e.unlink(id); });
  }
  std::vector<Socket> from;
  for (const cd::GraphNode *one : nodes) {
    for (const Socket &s : sockets(*one, cd::SocketSide::Output)) {
      if (s.type == to.type) {
        from.push_back(s);
      }
    }
  }
  if (from.empty()) {
    return false;
  }
  const Socket s = any(from);
  return edit(g, [&](cd::GraphEdit &e) { return e.link({s.node, s.key}, {to.node, to.key}).status(); });
}

bool Session::apply(Kind kind)
{
  World &w = *w_;
  const cd::BlockHandle graph = any_of(cd::kGraphDefType), block = any_of(dcc::kGeneratedType);
  const Blocks objects = live(cd::kObjectType);
  switch (kind) {
  case kUndo:
    return w.history.canUndo() && w.executor.undo(w.ctx).ok();
  case kRedo:
    return w.history.canRedo() && w.executor.redo(w.ctx).ok();
  case kSaveAndLoad: {
    /* a broken document isn't kept: its history would be gone, and it would stay broken */
    const std::vector<uint8_t> file = broken_ && !good_.empty() ? good_ : w.save();
    next_seed = uint64_t(rng_.below(1 << 30));
    auto next = std::make_unique<World>(false, load_seeded);
    next->lib.setAuditRelations(false);
    const bool good = next->load(file);
    const std::vector<uint8_t> again = next->save();
    if (again != file) {
      /* a graph that was set to none is a member in the first file and nothing in the second, which means the same */
      World third(false, load_seeded);
      UT_CHECK(third.load(again) && third.save() == again);
    }
    gens_.reset();
    w_ = std::move(next);
    gens_ = std::make_unique<dcc::Generators>(w_->lib);
    versions_.clear();
    UT_CHECK(good);
    return good;
  }
  case kOutput:
    return block && set(block, "output",
                        cd::PropValue::ofString(any(std::vector<const char *>{"", "items", "items", "bent", "roof"})));
  case kOtherGraph:
    return block && graph && set(block, "graph", Doc::pointer(w.graph(graph)));
  case kNoGraph:
    return block && set(block, "graph", cd::PropValue());
  case kRemoveGraph:
    return graph && run(cd::kDeleteBlockCommand, {{"block", w.any(graph)}, {"cascade", cd::PropValue::ofBool(false)}});
  case kRemoveBlock: {
    const cd::BlockHandle h = rng_.below(3) || objects.empty() ? block : any(objects);
    return h && run(cd::kDeleteBlockCommand, {{"block", w.any(h)}, {"cascade", cd::PropValue::ofBool(false)}});
  }
  case kNewObject:
    return objects.size() < 6 && run(dcc::kNewGeneratedCommand, {});
  case kCopy:
    return !objects.empty() && objects.size() < 6 && run(dcc::kCopyGeneratedCommand, {{"object", w.any(any(objects))}});
  case kDuplicate:
    return !objects.empty() && objects.size() < 6 &&
           run(cd::kDuplicateObjectCommand, {{"objects", cd::PropValue::ofList({w.any(any(objects))})},
                                             {"linkData", cd::PropValue::ofBool(rng_.below(2))}});
  case kRename: {
    const cd::BlockHandle h = rng_.below(2) ? graph : block;
    return h && w.lib.rename(h, any(std::vector<const char *>{"tower", "house", "site"})).ok();
  }
  default:
    return graph && w.graph(graph).def && apply_to_graph(kind, w.graph(graph));
  }
}

/* A number stands for one mesh, or for one that was shown before under another number. */
void Session::check_versions()
{
  for (const cd::BlockHandle h : live(dcc::kGeneratedType)) {
    const dcc::GeneratedOutput &s = *w_->data(h).shown;
    const auto [at, added] = versions_.emplace(s.version, s.shown);
    UT_CHECK(at->second == s.shown);
    UT_CHECK((s.mesh != nullptr) == (s.state == State::Ready) && (s.picking != nullptr) == (s.mesh != nullptr));
    /* blocks that show the same have one mesh */
    for (const cd::BlockHandle other : live(dcc::kGeneratedType)) {
      const dcc::GeneratedOutput &o = *w_->data(other).shown;
      if (h != other && s.mesh && o.shown == s.shown) {
        UT_CHECK(o.mesh == s.mesh);
        c_.shared++;
      }
    }
  }
}

/* A ray into the middle of the first hits the same face of both. */
bool Session::same_hit(const dcc::Generated &a, const dcc::Generated &b)
{
  using litestl::math::double3;
  const cd::Box3d box = a.localBounds();
  const double at = rng_.below(1000) / 1000.0;
  const double3 middle(box.min[0] + (0.1 + 0.8 * at) * (box.max[0] - box.min[0]), (box.min[1] + box.max[1]) / 2,
                       (box.min[2] + box.max[2]) / 2);
  cd::View view;
  view.viewport[2] = 800, view.viewport[3] = 600;
  view.depthRange = cd::DepthRange::ZeroToOne;
  view.view = litestl::math::lookAt(double3(middle[0] - 20, middle[1] - 40, middle[2] + 10), middle, double3(0, 0, 1));
  view.proj = litestl::math::perspective(0.6, 800.0 / 600.0, 0.1, 500.0, view.depthRange, false);
  cd::ViewMath math;
  UT_CHECK(ok(math.set(view)));
  const cd::PickCursor cursor(math, 400, 300, cd::PickOptions());
  const cd::PickQuery query(cursor, litestl::math::mat4d().identity());
  cd::PickSink one(query), two(query);
  a.pick(query, one);
  b.pick(query, two);
  if (!one.any() || !two.any()) {
    return one.any() == two.any();
  }
  const cd::PickHit x = one.best(), y = two.best();
  return x.instance == y.instance && x.element == y.element && x.viewDistance == y.viewDistance;
}

bool Session::same_blocks(World &fresh, const Runs &runs)
{
  const Blocks blocks = live(dcc::kGeneratedType);
  std::set<cd::BlockHandle> used;
  for (const cd::BlockHandle h : cd::Scene::of(w_->lib, w_->scene)->objects(w_->lib)) {
    used.insert(w_->lib.find(cd::readObject(w_->lib, h)->info.data));
  }
  bool same = true;
  int found = 0;
  broken_ = true;
  for (const cd::BlockHandle h : blocks) {
    const cd::BlockId id = w_->lib.get(h)->id();
    const cd::BlockHandle other = fresh.lib.find(id);
    const dcc::Generated *a = dcc::generated_of(w_->lib, h), *b = dcc::generated_of(fresh.lib, other);
    if (!b && !used.count(h)) {
      continue; /* a file has only what somebody uses */
    }
    found++;
    if (!a || !a->shown || !b || !b->shown) {
      return false;
    }
    const State state = w_->state(h);
    (state == State::Ready ? c_.ready : state == State::Failed ? c_.failed : c_.no_graph)++;
    c_.stale += state == State::Stale || state == State::NotRun;
    broken_ = broken_ && state != State::Ready;
    bool equal = state == fresh.state(other) && state != State::Stale && state != State::NotRun;
    equal = equal && a->shown->shown == b->shown->shown && a->shown->graph_text == b->shown->graph_text &&
            a->shown->values_text == b->shown->values_text;
    equal = equal && a->shown->outputs.size() == b->shown->outputs.size() &&
            std::equal(a->shown->outputs.begin(), a->shown->outputs.end(), b->shown->outputs.begin());
    const std::string error = w_->error(h), wanted = fresh.error(other);
    equal = equal && error == wanted;
    const MeshPtr mesh = w_->mesh(h), fresh_mesh = fresh.mesh(other);
    equal = equal && !mesh == !fresh_mesh && (!mesh || same_mesh(*mesh, *fresh_mesh));
    /* and a ray into the middle hits the same face */
    if (equal && mesh && mesh->faces > 0 && rng_.below(4) == 0) {
      equal = same_hit(*a, *b);
      c_.picks++;
    }
    if (!equal) {
      fprintf(stderr, "%s: %s and %s\n  %s\n  %s\n", str(w_->lib.get(h)->name()).c_str(),
              dcc::generated_state_name(state), dcc::generated_state_name(fresh.state(other)), error.c_str(),
              wanted.c_str());
    }
    same = same && equal;
  }
  for (const dcc::GeneratedRun &run : runs) {
    same = same && dcc::generated_of(w_->lib, w_->lib.find(run.block));
  }
  return same && found == fresh.count(dcc::kGeneratedType);
}

bool Session::compare(const char *after)
{
  c_.updates++;
  const Runs runs = update(*w_, *gens_);
  UT_CHECK(update(*w_, *gens_).size() == 0);
  check_versions();
  World fresh(false);
  fresh.lib.setAuditRelations(false);
  const std::vector<uint8_t> file = w_->save();
  UT_CHECK(fresh.load(file));
  dcc::Generators gens(fresh.lib);
  update(fresh, gens);
  c_.compared += int64_t(live(dcc::kGeneratedType).size());
  const bool same = same_blocks(fresh, runs);
  good_ = broken_ ? good_ : file;
  if (print_ || !same) {
    printf("%3d %-28s %d blocks, %d runs", int(c_.edits), after, int(live(dcc::kGeneratedType).size()),
           int(runs.size()));
    for (const dcc::GeneratedRun &run : runs) {
      printf("; %s %s", str(run.name).c_str(),
             run.state == State::Failed ? run.error.describe().c_str() : dcc::generated_state_name(run.state));
    }
    printf("%s\n", same ? "" : ": DIFFERENT");
  }
  return same;
}

} // namespace

int main(int argc, char **argv)
{
  int documents = 2;
  uint64_t first = 1;
  bool print = false;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--long")) {
      documents = 100;
    }
    else if (!strcmp(argv[i], "--documents") && i + 1 < argc) {
      documents = atoi(argv[++i]);
    }
    else if (!strcmp(argv[i], "--first") && i + 1 < argc) {
      first = strtoull(argv[++i], nullptr, 10);
    }
    else if (!strcmp(argv[i], "--print")) {
      print = true;
    }
    else {
      fprintf(stderr, "unknown option %s\n", argv[i]);
      return 2;
    }
  }
  Counts c;
  for (int i = 0; i < documents; i++) {
    if (!Session(first + uint64_t(i), print, c).run()) {
      fprintf(stderr, "document %d differs from a fresh one\n", int(first) + i);
      UT_CHECK(false);
      break;
    }
  }
  printf(
      "%d documents, %d edits, %d updates; blocks: %d compared, %d Ready, %d Failed, %d without a graph; %d pairs with "
      "one mesh, %d picks\n",
      documents, int(c.edits), int(c.updates), int(c.compared), int(c.ready), int(c.failed), int(c.no_graph),
      int(c.shared), int(c.picks));
  for (int k = 0; k < kKinds; k++) {
    printf("  %-26s %5d  (%d not possible)\n", kInfo[k].name, int(c.applied[k]), int(c.refused[k]));
    UT_CHECK(c.applied[k] > 0 || documents < 20);
  }
  return ut_test_end();
}
