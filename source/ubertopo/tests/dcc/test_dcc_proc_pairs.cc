/* What editing in coredcc does to a feedback pair, and what our check then says (plan
 * 2026-12-23-bridge-spike §3.7 and §6). Prints one line for each case.
 *
 * coredcc can delete nodes and duplicate a whole block. It has no command to copy, paste or
 * duplicate nodes, nor to move them into a group. GraphDef::newId() and stateOf() are there for a
 * host to write one, so paste() below is ours, written as their comments say. Those cases show what
 * such a command would give, not what coredcc does. */

#include "proc_graph_rig.h"

#include <algorithm>
#include <map>

namespace {

bool is_type(const cd::GraphNode &n, const char *part)
{
  return std::string_view(n.typeName().c_str()).starts_with(part);
}

/* The feedback nodes of a graph and their pair links: `10-12` for a pair, `10-` for a read without a
 * write, `-12` for a write without a read. */
std::string pairs(const Graph &g)
{
  struct Found {
    int64_t node, partner;
    std::string text;
  };
  std::vector<Found> found;
  g.def->forEachNode([&](const cd::GraphNode &n) {
    const std::string id = std::to_string(n.id().value);
    if (is_type(n, "proc.feedback.read.")) {
      bool any = false;
      for (const cd::GraphLink *l : n.linksOut()) {
        if (std::string_view(l->fromKey.c_str()) == "pair") {
          const int64_t write = l->to->id().value;
          found.push_back({n.id().value, write, id + "-" + std::to_string(write)});
          any = true;
        }
      }
      if (!any) {
        found.push_back({n.id().value, 0, id + "-"});
      }
    }
    else if (is_type(n, "proc.feedback.write.") && !n.linkInto("pair")) {
      found.push_back({n.id().value, 0, "-" + id});
    }
  });
  std::sort(found.begin(), found.end(), [](const Found &a, const Found &b) {
    return a.node != b.node ? a.node < b.node : a.partner < b.partner;
  });
  std::string out;
  for (const Found &f : found) {
    out += (out.empty() ? "" : " ") + f.text;
  }
  return out;
}

bool row(const char *what, const std::string &got, const std::string &says, const std::string &want,
         const std::string &want_says)
{
  printf("pair: %-48s %-14s %s\n", what, got.c_str(), says.c_str());
  return same(got, want) && same(says, want_says);
}

/* Which links into the copied nodes from nodes that aren't copied stay. */
enum class Outside { Drop, Keep };

/* Copies nodes of one graph into another, or the same one, in one undo step. Gives the new ids, in the
 * order of @p nodes. */
std::vector<int64_t> paste(Doc &d, const Graph &from, const std::vector<int64_t> &nodes, const Graph &to,
                           Outside outside = Outside::Drop)
{
  std::map<int64_t, int64_t> ids;
  std::vector<cd::NodeState> states;
  std::vector<cd::LinkState> links;
  for (int64_t id : nodes) {
    ids[id] = to.def->newId();
  }
  for (int64_t id : nodes) {
    const cd::GraphNode &n = *from.def->node(cd::NodeId{id});
    states.push_back(from.def->stateOf(n));
    states.back().id = cd::NodeId{ids[id]};
    states.back().after.reset();
    for (const cd::GraphLink *l : n.linksIn()) {
      const auto source = ids.find(l->from->id().value);
      if (source == ids.end() && (outside == Outside::Drop || from.def != to.def)) {
        continue;
      }
      cd::LinkState s = cd::GraphDef::stateOf(*l);
      s.id = cd::LinkId{to.def->newId()};
      s.from = source == ids.end() ? s.from : cd::NodeId{source->second};
      s.to = cd::NodeId{ids[id]};
      links.push_back(s);
    }
  }
  UT_CHECK(d.edit(to, "Paste", [&](cd::GraphEdit &e) {
    for (const cd::NodeState &s : states) {
      CDCC_TRY(e.insertNode(s));
    }
    for (const cd::LinkState &s : links) {
      CDCC_TRY(e.insertLink(s));
    }
    return cd::Status();
  }));
  std::vector<int64_t> out;
  for (int64_t id : nodes) {
    out.push_back(ids[id]);
  }
  return out;
}

/* A document with the sample, its text, and a check that undo gives both back. */
struct Case {
  Doc d;
  Sample s = make_sample(d);
  Text first = d.good(s.root.h);
  cd::LinkId pair = link_into(s.ramp, 12, "pair");

  std::string says()
  {
    return d.says(s.root.h);
  }
  /* Undoes, and then redoes and undoes again, looking each time. */
  void undo_redo(int steps = 1)
  {
    const std::string pairs_after = pairs(s.ramp), says_after = says();
    for (int round = 0; round < 2; round++) {
      for (int i = 0; i < steps; i++) {
        UT_CHECK(d.undo());
      }
      UT_CHECK(same(pairs(s.ramp), "10-12") && link_into(s.ramp, 12, "pair") == pair);
      const Text t = d.good(s.root.h);
      UT_CHECK(t.graph == first.graph && t.run == first.run);
      if (round == 0) {
        for (int i = 0; i < steps; i++) {
          UT_CHECK(d.redo());
        }
        UT_CHECK(same(pairs(s.ramp), pairs_after) && same(says(), says_after));
      }
    }
  }
};

void test_delete()
{
  {
    Case c;
    UT_CHECK(c.d.remove(c.s.ramp, 10));
    UT_CHECK(row("delete the read", pairs(c.s.ramp), c.says(), "-12",
                 "ramp/12: input pair isn't linked to a feedback read"));
    c.undo_redo();
  }
  {
    Case c;
    UT_CHECK(c.d.remove(c.s.ramp, 12));
    UT_CHECK(row("delete the write", pairs(c.s.ramp), c.says(), "10-", "ramp/10: the feedback read has no write"));
    c.undo_redo();
  }
  {
    Case c;
    UT_CHECK(c.d.remove(c.s.ramp, 10) && c.d.remove(c.s.ramp, 12));
    UT_CHECK(row("delete both", pairs(c.s.ramp), c.says(), "", "ok"));
    c.undo_redo(2);
  }
  {
    Case c;
    UT_CHECK(ok(c.d.run(cd::kRemoveGraphLinkCommand, {{"graph", Doc::pointer(c.s.ramp)},
                                                      {"link", cd::PropValue::ofInt(c.pair.value)}}).status()));
    UT_CHECK(row("unlink the pair", pairs(c.s.ramp), c.says(), "10- -12",
                 "ramp/12: input pair isn't linked to a feedback read"));
    c.undo_redo();
  }
}

void test_paste()
{
  {
    Case c;
    const std::vector<int64_t> ids = paste(c.d, c.s.ramp, {10, 12}, c.s.ramp);
    const std::string copy = std::to_string(ids[0]) + "-" + std::to_string(ids[1]);
    UT_CHECK(row("paste both", pairs(c.s.ramp), c.says(), "10-12 " + copy, "ok"));
    /* also saved and loaded, with the same ids */
    cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(c.d.lib);
    Doc e;
    UT_CHECK(ok(cd::loadLibrary(e.ctx, std::span<const uint8_t>(file->data(), file->size())).status()));
    UT_CHECK(same(pairs(e.named("ramp")), "10-12 " + copy) &&
             e.good(e.named("main").h).graph == c.d.good(c.s.root.h).graph);
    c.undo_redo();
  }
  {
    Case c;
    const std::string id = std::to_string(paste(c.d, c.s.ramp, {10}, c.s.ramp)[0]);
    UT_CHECK(row("paste the read alone", pairs(c.s.ramp), c.says(), "10-12 " + id + "-",
                 "ramp/" + id + ": the feedback read has no write"));
    c.undo_redo();
  }
  {
    Case c;
    const std::string id = std::to_string(paste(c.d, c.s.ramp, {12}, c.s.ramp)[0]);
    UT_CHECK(row("paste the write alone, its links dropped", pairs(c.s.ramp), c.says(), "10-12 -" + id,
                 "ramp/" + id + ": input pair isn't linked to a feedback read"));
    c.undo_redo();
  }
  {
    Case c;
    const std::string id = std::to_string(paste(c.d, c.s.ramp, {12}, c.s.ramp, Outside::Keep)[0]);
    UT_CHECK(row("paste the write alone, its links kept", pairs(c.s.ramp), c.says(), "10-12 10-" + id,
                 "ramp/" + id + ": feedback read 10 has a second write"));
    c.undo_redo();
  }
}

void test_duplicate_block()
{
  Case c;
  cd::Result<cd::PropertyBag> out = c.d.run(cd::kDuplicateBlockCommand, {{"block", Doc::pointer(c.s.ramp)}});
  const Graph copy = c.d.graph(c.d.lib.find(out->get("block")->asPointer().owner.block));
  UT_CHECK(row("duplicate the group's block", pairs(copy), c.d.says(copy.h), "10-12", "ok"));
  UT_CHECK(copy.id != c.s.ramp.id && c.d.good(c.s.root.h).graph == c.first.graph);
  /* the copy's own text is the original's */
  UT_CHECK(c.d.good(copy.h).graph == c.d.good(c.s.ramp.h).graph);
  UT_CHECK(c.d.undo() && c.d.redo());
  UT_CHECK(same(pairs(copy), "10-12") && c.d.says(copy.h) == "ok");
  UT_CHECK(c.d.undo() && c.d.good(c.s.root.h).graph == c.first.graph);
}

/* A new graph with some of the ramp's nodes, and a group node for it in the ramp. */
struct Moved {
  Graph inner;
  std::vector<int64_t> ids;
  int64_t group = 0;
};
Moved move_into_group(Case &c, const std::vector<int64_t> &nodes)
{
  Moved m;
  m.inner = c.d.make("inner");
  m.ids = paste(c.d, c.s.ramp, nodes, m.inner);
  m.group = c.s.ramp.def->newId();
  UT_CHECK(c.d.edit(c.s.ramp, "Group", [&](cd::GraphEdit &e) {
    for (int64_t id : nodes) {
      CDCC_TRY(e.removeNode(cd::NodeId{id}));
    }
    cd::NodeState n = node_state(m.group, cd::kGraphGroupType);
    n.group = m.inner.id;
    return e.insertNode(n);
  }));
  return m;
}

void test_move_into_group()
{
  {
    Case c;
    const Moved m = move_into_group(c, {12});
    const std::string id = std::to_string(m.ids[0]);
    UT_CHECK(row("move the write into a group: outside", pairs(c.s.ramp), c.says(), "10-",
                 "inner/" + id + ": input pair isn't linked to a feedback read"));
    UT_CHECK(row("  inside", pairs(m.inner), c.d.says(m.inner.h), "-" + id,
                 "inner/" + id + ": input pair isn't linked to a feedback read"));
    /* the ramp's edit, and the paste into the inner graph */
    c.undo_redo(2);
  }
  {
    Case c;
    const Moved m = move_into_group(c, {10});
    const std::string id = std::to_string(m.ids[0]);
    UT_CHECK(row("move the read into a group: outside", pairs(c.s.ramp), c.says(), "-12",
                 "inner/" + id + ": the feedback read has no write"));
    c.undo_redo(2);
  }
  {
    /* The pair link kept, through the group's interface: coredcc takes it, our check doesn't. */
    Case c;
    const Moved m = move_into_group(c, {12});
    const int64_t socket = 900, in = 901;
    UT_CHECK(ok(m.inner.def->addInterface(cd::SocketSide::Input, "pair", "proc.pair", -1, socket).status()));
    UT_CHECK(ok(m.inner.def->insertNode(node_state(in, cd::kGraphInputType))));
    UT_CHECK(ok(m.inner.def->link({cd::NodeId{in}, key(socket)}, {cd::NodeId{m.ids[0]}, "pair"}).status()));
    UT_CHECK(ok(c.s.ramp.def->link({cd::NodeId{10}, "pair"}, {cd::NodeId{m.group}, key(socket)}).status()));
    UT_CHECK(row("  the pair link through the interface", pairs(c.s.ramp),
                 c.says(), "10-" + std::to_string(m.group),
                 "inner: interface socket 900 is a pair: both feedback nodes have to be in one definition"));
    c.d.history.clear(); /* the last edits weren't commands */
  }
  {
    /* Both: the loop now goes through the group node, whose output doesn't depend on that input. */
    Case c;
    const Moved m = move_into_group(c, {10, 12});
    const int64_t initial = 900, next = 901, value = 902, in = 903, out = 904;
    cd::GraphDef &g = *m.inner.def;
    UT_CHECK(ok(g.addInterface(cd::SocketSide::Input, "initial", "float", -1, initial).status()) &&
             ok(g.addInterface(cd::SocketSide::Input, "next", "float", -1, next).status()) &&
             ok(g.addInterface(cd::SocketSide::Output, "value", "float", -1, value).status()));
    UT_CHECK(ok(g.insertNode(node_state(in, cd::kGraphInputType))) &&
             ok(g.insertNode(node_state(out, cd::kGraphOutputType))));
    const cd::NodeId read{m.ids[0]}, write{m.ids[1]}, group{m.group};
    UT_CHECK(ok(g.link({cd::NodeId{in}, key(initial)}, {read, "initial"}).status()) &&
             ok(g.link({cd::NodeId{in}, key(next)}, {write, "value"}).status()) &&
             ok(g.link({read, "value"}, {cd::NodeId{out}, key(value)}).status()));
    cd::GraphDef &ramp = *c.s.ramp.def;
    UT_CHECK(ok(ramp.link({cd::NodeId{9}, key(5)}, {group, key(initial)}).status()) &&
             ok(ramp.link({group, key(value)}, {cd::NodeId{11}, "a"}).status()) &&
             ok(ramp.link({cd::NodeId{11}, "sum"}, {group, key(next)}).status()));
    UT_CHECK(row("move both into a group", pairs(m.inner), c.says(),
                 std::to_string(m.ids[0]) + "-" + std::to_string(m.ids[1]), "ok"));
    c.d.history.clear();
  }
}

/* The other ways to make a pair that isn't one. */
void test_wrong_links()
{
  {
    Case c;
    UT_CHECK(ok(c.s.ramp.def->insertNode(node_state(50, "proc.feedback.write.int"))));
    UT_CHECK(ok(c.s.ramp.def->link({cd::NodeId{10}, "pair"}, {cd::NodeId{50}, "pair"}).status()));
    UT_CHECK(ok(c.s.ramp.def->removeNode(cd::NodeId{12})));
    UT_CHECK(row("a read of a float to a write of an int", pairs(c.s.ramp), c.says(), "10-50",
                 "ramp/50: the feedback read it is paired with has another type"));
  }
  {
    /* only a pair fits a pair socket */
    Case c;
    UT_CHECK(!c.s.ramp.def->link({cd::NodeId{11}, "sum"}, {cd::NodeId{12}, "pair"}).ok());
    UT_CHECK(!c.s.ramp.def->link({cd::NodeId{10}, "pair"}, {cd::NodeId{12}, "value"}).ok());
    UT_CHECK(link_into(c.s.ramp, 12, "pair") == c.pair && c.says() == "ok");
  }
}

} // namespace

int main()
{
  test_delete();
  test_paste();
  test_duplicate_block();
  test_move_into_group();
  test_wrong_links();
  return ut_test_end();
}
