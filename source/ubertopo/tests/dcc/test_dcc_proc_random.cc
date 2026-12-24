/* After every random edit of a document, a kept bridge has to give what a new one gives: the texts,
 * errors and warnings (plan 2026-12-23-bridge-spike, section 5). Then each reason for making something
 * again is switched off, and the same edits have to show that it is needed.
 *
 *   test_dcc_proc_random                a short run
 *   test_dcc_proc_random --long         more documents
 *   test_dcc_proc_random --documents N  this many
 *   test_dcc_proc_random --first SEED   from this document on
 *   test_dcc_proc_random --print        each edit and what came of it */

#include "proc_graph_from_text.h"

#include "coredcc/command/block_edits.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;

namespace {

using Code = dcc::ProcError::Code;

constexpr int kEditsPerDocument = 60;

/* d2 passes two values through without mixing them, and d3 passes d2's on. d4 feeds d3's first output
 * back to its second input. So a link inside d2 can close a cycle in d4, two definitions up. */
const char *const kStart = R"(ubertopo-proc 1
op curve.stations 1
op doc.curve 1
op feedback.read.float 1
op feedback.write.float 1
op math.add 1
op math.mul 1
op num.add 1
op num.clamp 1
op num.scale 2
op points.offset 1
op side.number 1
def d1 script
  in 1 float "height"
  out 2 float "width"
  text "width = height * 2 + 1;"
def d2 group
  in 1 float "a"
  in 2 float "b"
  out 3 float "p"
  out 4 float "q"
  node 10 num.add
    a = in 1
    b = value
  node 11 num.scale
    param mode up
    x = in 2
  result 3 = 10 sum
  result 4 = 11 y
def d3 group
  in 1 float "a"
  in 2 float "b"
  out 3 float "p"
  out 4 float "q"
  node 10 group d2
    1 = in 1
    2 = in 2
  result 3 = 10 3
  result 4 = 10 4
def d4 group
  in 1 float "x"
  in 2 float "limit"
  out 3 float "y"
  node 10 group d3
    1 = in 1
    2 = 10 3
  node 11 num.clamp
    x = 10 4
    limit = in 2
  result 3 = 11 y
def d5 group
  in 1 float "x"
  in 2 float "limit"
  out 3 float "y"
  node 10 group d4
    1 = in 1
    2 = in 2
  node 11 feedback.read.float
    initial = in 1
  node 12 num.add
    a = 11 value
    b = 10 3
  node 13 feedback.write.float
    pair = 11 pair
    value = 12 sum
  result 3 = 12 sum
def d6 group
  in 1 float "spacing"
  in 2 float "side"
  out 3 points "points"
  node 10 doc.curve
  node 11 curve.stations
    path = 10 path
    spacing = in 1
  node 12 points.offset
    points = 11 points
    distance = in 2
  result 3 = 12 points
def d7 group
  in 1 side "side"
  out 2 float "number"
  out 3 side "said"
  node 10 side.number
    side = in 1
    or = none
  node 11 side.number
    side = value
    or = value
  result 2 = 10 number
  result 3 = value
def d8 root
  in 1 float "height"
  in 2 float "spacing"
  out 3 float "y"
  out 4 points "points"
  node 10 group d1
    1 = in 1
  node 11 group d5
    1 = 10 2
    2 = none
  node 12 group d5
    1 = value
    2 = value
  node 13 num.scale
    param mode down
    x = 11 3
  node 14 num.add
    a = 13 y
    b = 12 3
  node 15 group d6
    1 = in 2
    2 = 14 sum
  node 16 group d7
    1 = value
  result 3 = 14 sum
  result 4 = 15 3
end
)";

/* number_table(), and an op with inputs of an enum. */
proc::OpTable random_table()
{
  using ubertopo::test::input;
  proc::OpTable t = number_table();
  proc::string why;
  proc::TypeDef side;
  side.name = "side";
  side.kind = proc::TypeKind::Enum;
  side.items = proc::Vector<proc::string>{"left", "right"};
  const proc::TypeId s = t.add_type(side, why);
  UT_CHECK(t.add_op(ubertopo::test::make_op("side.number", 1, {input("side", s), input("or", s, true)},
                                            {{"number", proc::kFloat}}),
                    why) >= 0);
  return t;
}

enum Kind {
  kValueParam,
  kStructuralParam,
  kScriptText,
  kFirstLiteral,
  kLiteralAgain,
  kResetLiteral,
  kUseLiteral,
  kBadKey,
  kLink,
  kLinkOntoLiteral,
  kUnlink,
  kRawLink,
  kCloseCycle,
  kBrokenLink,
  kInteriorLink,
  kAddNode,
  kRemoveNode,
  kOldNode,
  kAddInterface,
  kRemoveInterface,
  kRenameInterface,
  kRetypeInterface,
  kMoveInterface,
  kDefault,
  kResetDefault,
  kSetGroup,
  kNoGroup,
  kDuplicate,
  kNewGraph,
  kRemoveGraph,
  kRenameBlock,
  kLabel,
  kEditPath,
  kOtherPath,
  kNewPath,
  kRemovePath,
  kUndo,
  kRedo,
  kKinds,
};
struct KindInfo {
  const char *name;
  int weight;
};
constexpr KindInfo kInfo[kKinds] = {
    {"value parameter", 4},
    {"structural parameter", 3},
    {"script text", 4},
    {"first literal", 6},
    {"literal again", 3},
    {"literal back to never set", 3},
    {"useLiteral on or off", 4},
    {"key that isn't an item", 5},
    {"link", 6},
    {"link onto a literal", 3},
    {"unlink", 5},
    {"link that coredcc didn't check", 1},
    {"link through d2, d4's cycle", 2},
    {"link to no such socket", 2},
    {"link into a group", 1},
    {"node added", 5},
    {"node removed", 2},
    {"node of another version", 1},
    {"interface socket added", 3},
    {"interface socket removed", 2},
    {"interface socket renamed", 3},
    {"interface socket, other type", 2},
    {"interface socket moved", 2},
    {"interface default", 5},
    {"interface default taken away", 3},
    {"group's definition replaced", 4},
    {"group's definition set to none", 1},
    {"definition duplicated and used", 2},
    {"definition added and used", 2},
    {"definition removed", 1},
    {"block renamed", 3},
    {"label or position", 1},
    {"path edited", 5},
    {"path replaced by another block", 2},
    {"path block added and used", 1},
    {"path block removed", 1},
    {"undo", 10},
    {"redo", 5},
};

struct NodeSocket {
  int64_t node;
  std::string key, type;
};

constexpr const char *kSide = "proc.side";

struct World {
  Random rng;
  SpikeDoc d{random_table()};
  std::vector<cd::BlockId> graphs, paths;
  cd::BlockId root, two_ways;
  /* The graph that the last edit changed; null for undo and the like. */
  cd::BlockId edited;
  bool print;

  World(uint64_t seed, bool print) : rng(seed), print(print)
  {
    d.lib.setAuditRelations(false); /* it takes most of the time, and is coredcc's to test */
    d.rt.setGuidSource([ids = Random(~seed)]() mutable { return cd::LocalId{ids.next(), ids.next()}; });
    const TextGraphs t = graphs_from_text(d, kStart);
    for (const Graph &g : t.graphs) {
      graphs.push_back(g.id);
    }
    root = t.root().id;
    two_ways = t.at("d2").id;
    paths.push_back(d.add_path("path", fence_path()));
    UT_CHECK(ok(t.at("d6").def->setParam(cd::NodeId{10}, "block", SpikeDoc::path_pointer(paths[0]))));
  }

  template <typename T> const T &any(const std::vector<T> &items)
  {
    return items[size_t(rng.below(int(items.size())))];
  }
  bool chance(int percent)
  {
    return rng.below(100) < percent;
  }
  cd::GraphDef *graph(cd::BlockId id)
  {
    return cd::graphDefOf(d.lib, d.lib.find(id));
  }
  cd::BlockHandle root_handle()
  {
    return d.lib.find(root);
  }

  /* Mostly one that the root reaches. */
  cd::GraphDef *any_graph(bool script = false)
  {
    std::vector<cd::GraphDef *> live, reached{graph(root)};
    for (cd::BlockId id : graphs) {
      if (cd::GraphDef *g = graph(id)) {
        live.push_back(g);
      }
    }
    for (size_t i = 0; i < reached.size(); i++) {
      reached[i]->forEachNode([&](const cd::GraphNode &n) {
        cd::GraphDef *g = reached[i]->groupTarget(n);
        if (g && std::find(reached.begin(), reached.end(), g) == reached.end()) {
          reached.push_back(g);
        }
      });
    }
    std::vector<cd::GraphDef *> &from = chance(85) ? reached : live;
    if (script) {
      std::erase_if(from, [](cd::GraphDef *g) { return !script_node(*g); });
    }
    return from.empty() ? nullptr : any(from);
  }
  static const cd::GraphNode *script_node(const cd::GraphDef &g)
  {
    const cd::GraphNode *found = nullptr;
    g.forEachNode([&](const cd::GraphNode &n) {
      if (proc::view(n.typeName()) == dcc::kProcScript) {
        found = &n;
      }
    });
    return found;
  }
  std::vector<const cd::GraphNode *> nodes(const cd::GraphDef &g, const char *type = nullptr)
  {
    std::vector<const cd::GraphNode *> out;
    g.forEachNode([&](const cd::GraphNode &n) {
      if (!type || proc::view(n.typeName()) == type) {
        out.push_back(&n);
      }
    });
    return out;
  }
  std::vector<NodeSocket> sockets(const cd::GraphDef &g, cd::SocketSide side)
  {
    std::vector<NodeSocket> out;
    g.forEachNode([&](const cd::GraphNode &n) {
      for (const cd::SocketInfo &s : g.sockets(n, side)) {
        out.push_back({n.id().value, str(s.key), str(s.typeName)});
      }
    });
    return out;
  }
  /* The proc op of a node, or null. */
  const proc::OpDef *op(const cd::GraphNode &n)
  {
    const std::string name = str(n.typeName());
    const int i = name.compare(0, 5, dcc::kProcPrefix) == 0 ? d.table.find_op(name.substr(5)) : -1;
    return i >= 0 ? d.table.op(i) : nullptr;
  }
  static bool has_literal(const std::string &type)
  {
    return type == "float" || type == "int" || type == "bool" || type == "vec3" || type == kSide ||
           type == "string";
  }
  /* Of a socket type that has literals. */
  cd::PropValue value(const std::string &type)
  {
    const double v = chance(2) ? HUGE_VAL : any(std::vector<double>{0, 0.5, 1, 2, 3, 7.25, -1});
    return type == "float" ? cd::PropValue::ofFloat(v) :
           type == "int"   ? cd::PropValue::ofInt(rng.below(5)) :
           type == "bool"  ? cd::PropValue::ofBool(chance(50)) :
           type == "vec3"  ? cd::PropValue::ofVec3(v, 1, 2) :
           type == kSide   ? cd::PropValue::ofString(chance(50) ? "left" : "right") :
           type == "string" ? cd::PropValue::ofString(chance(50) ? "left" : "flat") :
                             cd::PropValue();
  }

  /* One undo step on a graph; false if coredcc refuses it. */
  bool edit(const cd::GraphDef &g, cd::GraphEditFn fn)
  {
    edited = g.self();
    return cd::runGraphEdit(d.ctx, g.self(), "edit", std::move(fn)).ok();
  }
  bool raw_link(const cd::GraphDef &g, const NodeSocket &from, const NodeSocket &to)
  {
    cd::LinkState l;
    l.id = cd::LinkId{rng.id()};
    l.from = cd::NodeId{from.node};
    l.fromKey = from.key.c_str();
    l.to = cd::NodeId{to.node};
    l.toKey = to.key.c_str();
    const cd::GraphNode *n = g.node(l.to);
    const cd::GraphLink *old = n ? n->linkInto(to.key) : nullptr;
    return edit(g, [&](cd::GraphEdit &e) {
      if (old) {
        CDCC_TRY(e.unlink(old->id));
      }
      return e.insertLink(l);
    });
  }
  /* An output for an input: mostly one of its own type. */
  bool link(const cd::GraphDef &g, const NodeSocket &to, bool raw = false)
  {
    std::vector<NodeSocket> from = sockets(g, cd::SocketSide::Output);
    if (chance(92)) {
      std::erase_if(from, [&](const NodeSocket &s) { return s.type != to.type; });
    }
    if (from.empty()) {
      return false;
    }
    const NodeSocket s = any(from);
    return raw ? raw_link(g, s, to) :
                 edit(g, [&](cd::GraphEdit &e) {
                   return e.link({cd::NodeId{s.node}, s.key}, {cd::NodeId{to.node}, to.key}).status();
                 });
  }
  /* A pointer input of a command. */
  bool run_on(const char *command, const char *input, cd::PropValue block)
  {
    const cd::CommandDef *def = d.rt.ext<cd::CommandRegistry>().find(command);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(ok(in.set(input, std::move(block))));
    return d.executor.run(d.ctx, *def, std::move(in)).ok();
  }
  bool use_in_group(cd::GraphDef &g, cd::BlockId inner)
  {
    const std::vector<const cd::GraphNode *> groups = nodes(g, cd::kGraphGroupType);
    if (groups.empty()) {
      return false;
    }
    const cd::NodeId id = any(groups)->id();
    return edit(g, [&](cd::GraphEdit &e) { return e.setGroup(id, inner); });
  }
  bool use_path(cd::BlockId path)
  {
    for (int i = 0; i < 20; i++) {
      cd::GraphDef *g = any_graph();
      const std::vector<const cd::GraphNode *> curves = nodes(*g, "proc.doc.curve");
      if (!curves.empty()) {
        const cd::NodeId id = any(curves)->id();
        return edit(*g, [&](cd::GraphEdit &e) { return e.setParam(id, "block", SpikeDoc::path_pointer(path)); });
      }
    }
    return false;
  }

  bool apply(Kind kind);
  bool bad_key(cd::GraphDef &g);
  bool edit_values(Kind kind, cd::GraphDef &g);
  bool edit_links(Kind kind, cd::GraphDef &g);
  bool edit_interface(Kind kind, cd::GraphDef &g);
  bool edit_blocks(Kind kind, cd::GraphDef &g);
};

bool World::edit_values(Kind kind, cd::GraphDef &g)
{
  if (kind == kValueParam || kind == kStructuralParam) {
    std::vector<std::pair<cd::NodeId, const proc::ParamDef *>> params;
    for (const cd::GraphNode *n : nodes(g)) {
      if (const proc::OpDef *o = op(*n)) {
        for (const proc::ParamDef &p : o->params) {
          if (p.structural == (kind == kStructuralParam) && d.table.has_literal(p.type)) {
            params.push_back({n->id(), &p});
          }
        }
      }
    }
    if (params.empty()) {
      return false;
    }
    const auto [node, p] = any(params);
    const cd::PropValue v = kind == kStructuralParam ? cd::PropValue::ofEnum(rng.below(2)) : value("float");
    return edit(g, [&](cd::GraphEdit &e) { return e.setParam(node, proc::view(p->name), v); });
  }
  /* literals */
  std::vector<NodeSocket> inputs = sockets(g, cd::SocketSide::Input);
  std::erase_if(inputs, [&](const NodeSocket &s) {
    const cd::GraphNode &n = *g.node(cd::NodeId{s.node});
    const cd::SocketType *type = d.rt.ext<cd::SocketTypeRegistry>().find(s.type);
    const bool set = type && n.literal(s.key, *type) != nullptr;
    return !has_literal(s.type) || n.linkInto(s.key) || set != (kind != kFirstLiteral);
  });
  if (inputs.empty()) {
    return false;
  }
  const NodeSocket s = any(inputs);
  const cd::NodeId id{s.node};
  if (kind == kUseLiteral) {
    const bool on = !g.usesLiteral(*g.node(id), s.key);
    return edit(g, [&](cd::GraphEdit &e) { return e.useLiteral(id, s.key, on); });
  }
  const cd::PropValue v = kind == kResetLiteral ? cd::PropValue() : value(s.type);
  return edit(g, [&](cd::GraphEdit &e) { return e.setLiteral(id, s.key, v); });
}

/* An output that was a string with a text, and is an enum now. coredcc refuses to set such a key. */
bool World::bad_key(cd::GraphDef &g)
{
  std::vector<int64_t> outputs;
  for (const cd::InterfaceSocket &s : g.interfaceSockets(cd::SocketSide::Output)) {
    if (str(s.typeName) == kSide && g.node(cd::NodeId{kOutputNode})) {
      outputs.push_back(s.id);
    }
  }
  if (outputs.empty()) {
    return false;
  }
  const int64_t id = any(outputs);
  return edit(g, [&](cd::GraphEdit &e) {
    CDCC_TRY(e.setInterfaceType(id, "string"));
    CDCC_TRY(e.setLiteral(cd::NodeId{kOutputNode}, key(id), cd::PropValue::ofString("flat")));
    return e.setInterfaceType(id, kSide);
  });
}

bool World::edit_links(Kind kind, cd::GraphDef &g)
{
  std::vector<NodeSocket> inputs = sockets(g, cd::SocketSide::Input);
  auto linked = [&](const NodeSocket &s) { return g.node(cd::NodeId{s.node})->linkInto(s.key); };
  if (kind == kLinkOntoLiteral) {
    std::erase_if(inputs, [&](const NodeSocket &s) {
      const cd::SocketType *type = d.rt.ext<cd::SocketTypeRegistry>().find(s.type);
      return linked(s) || !type || !g.node(cd::NodeId{s.node})->literal(s.key, *type);
    });
  }
  else if (kind == kUnlink || kind == kBrokenLink) {
    std::erase_if(inputs, [&](const NodeSocket &s) { return (linked(s) != nullptr) != (kind == kUnlink); });
  }
  if (inputs.empty()) {
    return false;
  }
  const NodeSocket to = any(inputs);
  if (kind == kUnlink) {
    const cd::LinkId id = linked(to)->id;
    return edit(g, [&](cd::GraphEdit &e) { return e.unlink(id); });
  }
  if (kind == kBrokenLink) {
    const int64_t from = any(nodes(g))->id().value;
    return chance(50) ? raw_link(g, {from, "gone", ""}, to) :
                        raw_link(g, {from, chance(50) ? "gone" : key(3), ""}, {to.node, "gone", ""});
  }
  if (kind == kInteriorLink) {
    const std::vector<const cd::GraphNode *> groups = nodes(g, cd::kGraphGroupType);
    return !groups.empty() && raw_link(g, {any(groups)->id().value, "@10.sum", ""}, to);
  }
  return link(g, to, kind == kRawLink);
}

bool World::edit_interface(Kind kind, cd::GraphDef &g)
{
  const char *const types[] = {"float", "float", "float", "int", "proc.points", "vec3", kSide, "string"};
  const char *const names[] = {"x", "y", "height", "width", "limit"};
  const cd::SocketSide side = chance(60) ? cd::SocketSide::Input : cd::SocketSide::Output;
  if (kind == kAddInterface) {
    return g.interfaceSockets(side).size() < 5 && edit(g, [&](cd::GraphEdit &e) {
             return e.addInterface(side, names[rng.below(5)], types[rng.below(8)]).status();
           });
  }
  std::vector<cd::InterfaceSocket> all;
  for (const cd::InterfaceSocket &s : g.interfaceSockets(kind == kDefault || kind == kResetDefault ? cd::SocketSide::Input : side)) {
    all.push_back(s);
  }
  if (all.empty()) {
    return false;
  }
  const cd::InterfaceSocket &s = any(all);
  if (kind == kDefault && !has_literal(str(s.typeName))) {
    return false;
  }
  const cd::PropValue v = value(str(s.typeName));
  return edit(g, [&](cd::GraphEdit &e) {
    return kind == kRemoveInterface ? e.removeInterface(s.id) :
           kind == kRenameInterface ? e.setInterfaceName(s.id, names[rng.below(5)]) :
           kind == kRetypeInterface ? e.setInterfaceType(s.id, types[rng.below(8)]) :
           kind == kMoveInterface   ? e.moveInterface(s.id, rng.below(int(all.size()))) :
           kind == kDefault         ? e.setInterfaceDefault(s.id, v) :
                                      e.setInterfaceDefault(s.id, cd::PropValue());
  });
}

bool World::edit_blocks(Kind kind, cd::GraphDef &g)
{
  const Graph self{d.lib.find(g.self()), g.self(), &g};
  switch (kind) {
  case kDuplicate: {
    if (graphs.size() > 14 || !run_on(cd::kDuplicateBlockCommand, "block", Doc::pointer(self))) {
      return false;
    }
    break;
  }
  case kNewGraph: {
    if (graphs.size() > 14) {
      return false;
    }
    const cd::CommandDef *def = d.rt.ext<cd::CommandRegistry>().find(cd::kNewGraphCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(ok(in.set("name", cd::PropValue::ofString("new"))) &&
             ok(in.set("kind", cd::PropValue::ofString(dcc::kProcKind))));
    if (!d.executor.run(d.ctx, *def, std::move(in)).ok()) {
      return false;
    }
    break;
  }
  case kRemoveGraph:
    return !(g.self() == root) && run_on(cd::kDeleteBlockCommand, "block", Doc::pointer(self));
  default: {
    const cd::CommandDef *def = d.rt.ext<cd::CommandRegistry>().find(cd::kRenameBlockCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(ok(in.set("block", Doc::pointer(self))) &&
             ok(in.set("name", cd::PropValue::ofString("name" + std::to_string(rng.below(100))))));
    return d.executor.run(d.ctx, *def, std::move(in)).ok();
  }
  }
  /* the block that was made, and a group that uses it */
  cd::BlockId made;
  d.lib.forEach([&](cd::BlockHandle h, const cd::Datablock &b) {
    const bool known = std::any_of(graphs.begin(), graphs.end(), [&](const cd::BlockId &id) { return id == b.id(); });
    if (b.state() == cd::BlockState::Live && cd::graphDefOf(d.lib, h) && !known) {
      made = b.id();
    }
  });
  if (made.isNull()) {
    return false;
  }
  graphs.push_back(made);
  if (kind == kNewGraph) {
    edit(*graph(made), [&](cd::GraphEdit &e) {
      cd::Result<int64_t> in = e.addInterface(cd::SocketSide::Input, "x", "float");
      cd::Result<int64_t> out = e.addInterface(cd::SocketSide::Output, "y", "float");
      CDCC_TRY(e.insertNode(node_state(kInputNode, cd::kGraphInputType)));
      CDCC_TRY(e.insertNode(node_state(kOutputNode, cd::kGraphOutputType)));
      return e.link({cd::NodeId{kInputNode}, key(*in)}, {cd::NodeId{kOutputNode}, key(*out)}).status();
    });
  }
  use_in_group(kind == kDuplicate && chance(50) ? *graph(root) : g, made);
  return true;
}

bool World::apply(Kind kind)
{
  edited = cd::BlockId();
  if (kind == kUndo) {
    return d.history.canUndo() && d.executor.undo(d.ctx).ok();
  }
  if (kind == kRedo) {
    return d.history.canRedo() && d.executor.redo(d.ctx).ok();
  }
  cd::GraphDef *found = any_graph(kind == kScriptText);
  if (!found) {
    return false;
  }
  cd::GraphDef &g = *found;
  switch (kind) {
  case kScriptText: {
    const char *const texts[] = {"width = height * 2;",
                                 "width = 3;",
                                 "a = height / 4; width = a - 1;",
                                 "width = height + height * 0.5;",
                                 "width = ;"};
    const cd::NodeId id = script_node(g)->id();
    return edit(g, [&](cd::GraphEdit &e) {
      return e.setParam(id, dcc::kProcScriptText, cd::PropValue::ofString(texts[rng.below(5)]));
    });
  }
  case kBadKey:
    return bad_key(g);
  case kCloseCycle: {
    cd::GraphDef *two = graph(two_ways);
    return two && two->node(cd::NodeId{kInputNode}) && two->node(cd::NodeId{10}) &&
           raw_link(*two, {kInputNode, key(2), ""}, {10, chance(50) ? "a" : "b", ""});
  }
  case kAddNode:
  case kOldNode: {
    const char *const types[] = {"proc.num.add",  "proc.num.scale",     "proc.num.clamp",
                                 "proc.math.div", "proc.points.offset", "proc.points.follow",
                                 "proc.side.number", cd::kGraphGroupType};
    cd::NodeState s = node_state(rng.id(), types[rng.below(8)]);
    s.typeVersion = kind == kOldNode ? 9 : 0;
    if (g.nodeCount() > 12 || script_node(g)) {
      return false;
    }
    return edit(g, [&](cd::GraphEdit &e) {
      CDCC_TRY(e.insertNode(s));
      return proc::view(s.typeName) == cd::kGraphGroupType ? e.setGroup(s.id, any(graphs)) : cd::Status();
    });
  }
  case kRemoveNode:
  case kLabel: {
    if (g.nodeCount() == 0) {
      return false;
    }
    const cd::NodeId id = any(nodes(g))->id();
    return edit(g, [&](cd::GraphEdit &e) {
      return kind == kRemoveNode ? e.removeNode(id) :
             chance(50)          ? e.setLabel(id, "label") :
                                   e.setPosition(id, rng.below(9), rng.below(9));
    });
  }
  case kSetGroup:
    return use_in_group(g, any(graphs));
  case kNoGroup:
    return use_in_group(g, cd::BlockId());
  case kEditPath:
    return d.edit_path(any(paths), chance(70) ? any(std::vector<PathEdit>{PathEdit::Move, PathEdit::Extend}) :
                                                PathEdit(rng.below(int(PathEdit::Count))),
                       uint64_t(rng.below(1 << 20)) + 1000);
  case kOtherPath:
    return use_path(any(paths));
  case kNewPath:
    if (paths.size() > 4) {
      return false;
    }
    paths.push_back(d.add_path("another path", fence_path()));
    return use_path(paths.back());
  case kRemovePath:
    return run_on(cd::kDeleteBlockCommand, "block", SpikeDoc::path_pointer(any(paths)));
  case kDuplicate:
  case kNewGraph:
  case kRemoveGraph:
  case kRenameBlock:
    return edit_blocks(kind, g);
  default:
    return kind <= kUseLiteral  ? edit_values(kind, g) :
           kind <= kInteriorLink ? edit_links(kind, g) :
                                   edit_interface(kind, g);
  }
}

/* ---- running ---- */

struct Counts {
  int64_t documents = 0, edits = 0, wandered = 0;
  int64_t applied[kKinds] = {}, refused[kKinds] = {};
  int64_t good = 0, failed = 0, warned = 0;
  std::map<std::string, int64_t> errors;
  /* Edits that closed a cycle in another definition, and in one that doesn't use the edited one directly. */
  int64_t cycles_up = 0, cycles_two_up = 0;
  /* What the kept bridge did, and what a new one did each time. */
  dcc::ProcCounts kept, fresh;
  int64_t nothing_read = 0, no_text = 0, no_values = 0;
};

const char *const kReasons[] = {"topology()",
                                "a structural parameter",
                                "a script's text",
                                "whether a literal is in use",
                                "a stored key that isn't an item",
                                "an inner input's default",
                                "whether an inner input accepts none",
                                "values: the definition's contentVersion",
                                "values: that of one it uses",
                                "values: its text was made again",
                                "the check, after a change further in",
                                "a block's content hash",
                                "a block's stamp",
                                "a block's name"};
static_assert(sizeof(kReasons) / sizeof(kReasons[0]) == size_t(dcc::ProcReason::Count));

void add(dcc::ProcCounts &sum, const dcc::ProcCounts &c)
{
  sum.definitions_read += c.definitions_read;
  sum.texts_made += c.texts_made;
  sum.values_collected += c.values_collected;
  sum.programs_checked += c.programs_checked;
  sum.blocks_hashed += c.blocks_hashed;
  sum.snapshots_made += c.snapshots_made;
}

/* What an edit led to a difference; empty if none did. */
struct Difference {
  std::string after;
  std::string kept, fresh;
};

std::string error_name(const dcc::ProcError &e)
{
  using Ir = proc::ErrorCode;
  switch (e.code) {
  case Code::OpVersion:
    return "op version";
  case Code::MissingGroup:
    return "missing group";
  case Code::Script:
    return "script beside others";
  case Code::InteriorLink:
    return "link into a group";
  case Code::Snapshot:
    return "path";
  case Code::Param:
    return "stored value";
  case Code::Key:
    return "stored key";
  default:
    break;
  }
  return e.ir == Ir::Cycle          ? "cycle" :
         e.ir == Ir::NoConversion   ? "no conversion" :
         e.ir == Ir::NoneNotAllowed ? "input not linked" :
         e.ir == Ir::NotFinite      ? "not finite" :
         e.ir == Ir::FeedbackPair   ? "feedback pair" :
         e.ir == Ir::Script         ? "script text" :
                                      "code " + std::to_string(int(e.code)) + ", ir " + std::to_string(int(e.ir));
}

bool uses_directly(World &w, cd::BlockId outer, cd::BlockId inner)
{
  bool found = false;
  if (cd::GraphDef *g = w.graph(outer)) {
    g->forEachNode([&](const cd::GraphNode &n) {
      cd::GraphDef *t = g->groupTarget(n);
      found = found || (t && t->self() == inner);
    });
  }
  return found;
}

/* One document. Stops at the first difference. */
Difference run_document(uint64_t seed, const dcc::ProcReason *ignored, bool print, Counts &c)
{
  World w(seed, print);
  KeptBridge main(w.d), wandering(w.d);
  if (ignored) {
    main.b.ignore(*ignored);
    wandering.b.ignore(*ignored);
  }
  c.documents++;
  int total = 0;
  for (const KindInfo &k : kInfo) {
    total += k.weight;
  }
  Difference diff;
  /* False when there is a difference. */
  auto compare = [&](const char *after) {
    const bool was_good = main.good;
    if (!main.translate(w.root_handle())) {
      diff = {after, main.got, main.want};
      return false;
    }
    (main.good ? c.good : c.failed)++;
    c.warned += main.b.warnings().size() > 0;
    add(c.kept, main.did);
    add(c.fresh, main.new_did);
    c.nothing_read += main.did.definitions_read == 0;
    c.no_text += main.did.texts_made == 0;
    c.no_values += main.did.values_collected == 0;
    if (!main.good) {
      const dcc::ProcError &e = main.b.error();
      c.errors[error_name(e)]++;
      if (e.ir == proc::ErrorCode::Cycle) {
        if (was_good && !w.edited.isNull() && !(w.edited == e.block)) {
          c.cycles_up++;
          c.cycles_two_up += !uses_directly(w, e.block, w.edited);
        }
      }
    }
    if (print) {
      printf("%3d %-32s %s", int(c.edits), after, main.good ? "ok\n" : main.got.c_str());
    }
    /* another bridge sees only some of the edits, and other roots */
    if (w.chance(25)) {
      const cd::BlockId root = w.any(w.graphs);
      c.wandered++;
      if (!wandering.translate(w.d.lib.find(root))) {
        diff = {std::string(after) + ", with other roots", wandering.got, wandering.want};
        return false;
      }
    }
    return true;
  };
  if (!compare("the start")) {
    return diff;
  }
  UT_CHECK(ignored || main.good);
  if (!main.good) {
    fprintf(stderr, "%s", main.got.c_str());
  }
  for (int i = 0; i < kEditsPerDocument; i++) {
    if (!main.good && w.chance(35)) {
      for (int back = 0; !main.good && back < 12 && w.apply(kUndo); back++) {
        c.applied[kUndo]++;
        c.edits++;
        if (!compare(kInfo[kUndo].name)) {
          return diff;
        }
      }
      continue;
    }
    int at = w.rng.below(total), kind = 0;
    while (at >= kInfo[kind].weight) {
      at -= kInfo[kind++].weight;
    }
    bool applied = false;
    for (int tries = 0; tries < 6 && !applied; tries++) { /* each looks at another definition */
      applied = w.apply(Kind(kind));
    }
    if (!applied) {
      c.refused[kind]++;
      continue;
    }
    c.applied[kind]++;
    c.edits++;
    if (!compare(kInfo[kind].name)) {
      return diff;
    }
  }
  return diff;
}

void print_counts(const Counts &c)
{
  printf("%d documents, %d edits, %d comparisons with other roots\n", int(c.documents), int(c.edits), int(c.wandered));
  for (int k = 0; k < kKinds; k++) {
    printf("  %-34s %6d  (%d not possible)\n", kInfo[k].name, int(c.applied[k]), int(c.refused[k]));
  }
  printf("valid %d, with an error %d, with a warning %d\n", int(c.good), int(c.failed), int(c.warned));
  for (const auto &[what, n] : c.errors) {
    printf("  error: %-21s %d\n", what.c_str(), int(n));
  }
  printf("  cycles closed in another definition than the edited one: %d, two or more up: %d\n", int(c.cycles_up), int(c.cycles_two_up));
  printf("made by the kept bridge, and by new ones: definitions read %d of %d, texts %d of %d, values %d of %d, "
         "programs checked %d of %d, blocks hashed %d of %d, snapshots %d of %d\n",
         int(c.kept.definitions_read), int(c.fresh.definitions_read), int(c.kept.texts_made), int(c.fresh.texts_made),
         int(c.kept.values_collected), int(c.fresh.values_collected), int(c.kept.programs_checked),
         int(c.fresh.programs_checked), int(c.kept.blocks_hashed), int(c.fresh.blocks_hashed), int(c.kept.snapshots_made), int(c.fresh.snapshots_made));
  printf("translations that read nothing %d, made no text %d, collected no values %d\n", int(c.nothing_read),
         int(c.no_text), int(c.no_values));
}

} // namespace

int main(int argc, char **argv)
{
  int documents = 25;
  uint64_t first = 1;
  bool print = false;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--long")) {
      documents = 2000;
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
    const Difference diff = run_document(first + uint64_t(i), nullptr, print, c);
    if (!diff.after.empty()) {
      fprintf(stderr, "document %d, after %s\n--- kept\n%s--- new\n%s---\n", int(first) + i, diff.after.c_str(),
              diff.kept.c_str(), diff.fresh.c_str());
      UT_CHECK(false);
      break;
    }
  }
  print_counts(c);

  /* Each reason, switched off: how many edits until that shows. */
  for (int r = 0; !print && r < int(dcc::ProcReason::Count); r++) {
    const dcc::ProcReason reason = dcc::ProcReason(r);
    Counts without;
    Difference diff;
    for (int i = 0; i < 200 && diff.after.empty(); i++) {
      diff = run_document(first + uint64_t(i), &reason, false, without);
    }
    printf("without %-40s %s %d edits: %s\n", kReasons[r], diff.after.empty() ? "no difference in" : "differs after",
           int(without.edits), diff.after.c_str());
    UT_CHECK(!diff.after.empty());
  }
  return ut_test_end();
}
