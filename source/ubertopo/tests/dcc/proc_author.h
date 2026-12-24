#pragma once

/* Writes a document's graphs down as lists of nodes, and builds them in coredcc one step at a time, in
 * any order that an author could use. Ids are given, since they are part of a graph's text.
 *
 *   Recipe r("root");
 *   RecipeDef &post = r.def("post");
 *   post.in(1, "height", "float");
 *   post.out(2, "body", "body");
 *   post.node(11, "body.box", {{"size_x", lit(0.2)}, {"size_y", lit(0.2)}, {"size_z", from_in(1)}});
 *   post.result(2, at(11, "body"));
 *   r.def("root").group(20, "post", {{key(1), lit(1.2)}});  */

#include "proc_graph_rig.h"

#include <algorithm>
#include <deque>
#include <functional>
#include <map>
#include <set>

namespace {

/* What an input of a node gets. */
struct Arg {
  enum class Kind { Node, In, Literal } kind = Kind::Literal;
  int64_t node = 0;
  std::string out;
  cd::PropValue value;
};
inline Arg at(int64_t node, const char *output)
{
  return Arg{Arg::Kind::Node, node, output, {}};
}
/* An output of a group node, by the id in its interface. */
inline Arg at(int64_t node, int64_t output)
{
  return Arg{Arg::Kind::Node, node, key(output), {}};
}
inline Arg from_in(int64_t id)
{
  return Arg{Arg::Kind::In, 0, key(id), {}};
}
inline Arg lit(double v)
{
  return Arg{Arg::Kind::Literal, 0, {}, cd::PropValue::ofFloat(v)};
}
inline Arg lit(int v)
{
  return Arg{Arg::Kind::Literal, 0, {}, cd::PropValue::ofInt(v)};
}
inline Arg lit(bool v)
{
  return Arg{Arg::Kind::Literal, 0, {}, cd::PropValue::ofBool(v)};
}
inline Arg lit(const char *v)
{
  return Arg{Arg::Kind::Literal, 0, {}, cd::PropValue::ofString(v)};
}
inline Arg lit(double x, double y)
{
  return Arg{Arg::Kind::Literal, 0, {}, cd::PropValue::ofVec2(x, y)};
}
inline Arg lit(double x, double y, double z)
{
  return Arg{Arg::Kind::Literal, 0, {}, cd::PropValue::ofVec3(x, y, z)};
}
inline Arg lit(double x, double y, double z, double w)
{
  return Arg{Arg::Kind::Literal, 0, {}, cd::PropValue::ofVec4(x, y, z, w)};
}

struct NamedArg {
  std::string name;
  Arg arg;
};
/* A parameter. For an enum the text is its item. */
struct NamedValue {
  std::string name;
  cd::PropValue value;
};

struct RecipeDef {
  struct Socket {
    cd::SocketSide side;
    int64_t id;
    std::string name, type; /* as in the op table */
    bool has_default = false;
    cd::PropValue value = {};
  };
  struct Node {
    int64_t id;
    std::string op, group; /* one of the two */
    std::vector<NamedArg> inputs;
    std::vector<NamedValue> params;
  };
  std::string name, script;
  std::vector<Socket> sockets;
  std::vector<Node> nodes;
  std::vector<NamedArg> results;

  void in(int64_t id, const char *socket, const char *type)
  {
    sockets.push_back({cd::SocketSide::Input, id, socket, type});
  }
  /* With the interface's default. */
  void in(int64_t id, const char *socket, const char *type, const Arg &value)
  {
    sockets.push_back({cd::SocketSide::Input, id, socket, type, true, value.value});
  }
  void out(int64_t id, const char *socket, const char *type)
  {
    sockets.push_back({cd::SocketSide::Output, id, socket, type});
  }
  void node(int64_t id, const char *op, std::vector<NamedArg> inputs = {}, std::vector<NamedValue> params = {})
  {
    nodes.push_back({id, op, "", std::move(inputs), std::move(params)});
  }
  void group(int64_t id, const char *def, std::vector<NamedArg> inputs = {})
  {
    nodes.push_back({id, "", def, std::move(inputs), {}});
  }
  void result(int64_t id, const Arg &arg)
  {
    results.push_back({key(id), arg});
  }
};

struct Recipe {
  std::string root;
  std::deque<RecipeDef> defs; /* a deque, so that a reference from def() stays valid */

  explicit Recipe(const char *root_name) : root(root_name) {}
  RecipeDef &def(const char *name)
  {
    for (RecipeDef &d : defs) {
      if (d.name == name) {
        return d;
      }
    }
    defs.emplace_back();
    defs.back().name = name;
    return defs.back();
  }
};

/* What an author does in one go. */
struct Step {
  std::string graph;
  /* What has to be there before, and what this makes: "post", "post/11" (a node), "post#2" (an interface
   * socket), "post/10=" (a group node that has its graph). */
  std::vector<std::string> needs;
  std::string makes;
  /* Null for a graph or an interface socket: the graph's undoable edits can't give a socket's id. */
  std::function<cd::Status(cd::GraphDef &)> direct;
  std::function<cd::Status(cd::GraphEdit &)> edit;
};

class Author {
public:
  Author(Doc &doc, const Recipe &recipe) : d(doc), r(recipe)
  {
    for (const RecipeDef &def : r.defs) {
      list(def);
    }
  }

  /* All steps, in the recipe's order or, with a @p seed, in a random one: each step is chosen from those
   * whose needs are met. With @p undoable, each edit of a graph is a command, and the graphs and their
   * interface sockets, which can't be, come first. Returns the root. */
  Graph build(uint64_t seed = 0, bool undoable = false)
  {
    Random rng(seed);
    std::set<std::string> there;
    std::vector<const Step *> left;
    for (const Step &s : steps) {
      left.push_back(&s);
    }
    while (!left.empty()) {
      std::vector<size_t> ready;
      const bool direct_first =
          undoable && std::any_of(left.begin(), left.end(), [](const Step *s) { return !s->edit; });
      for (size_t i = 0; i < left.size() && (seed || ready.empty()); i++) {
        bool met = !(direct_first && left[i]->edit);
        for (const std::string &need : left[i]->needs) {
          met = met && there.count(need) > 0;
        }
        if (met) {
          ready.push_back(i);
        }
      }
      if (ready.empty()) {
        fprintf(stderr, "%s needs something that nothing makes\n", left[0]->graph.c_str());
        UT_CHECK(false);
        exit(1);
      }
      const size_t i = ready[seed ? size_t(rng.below(int(ready.size()))) : 0];
      const Step &s = *left[i];
      if (!run(s, undoable)) {
        fprintf(stderr, "in %s, making %s, needing", s.graph.c_str(), s.makes.c_str());
        for (const std::string &need : s.needs) {
          fprintf(stderr, " %s", need.c_str());
        }
        fprintf(stderr, "\n");
        UT_CHECK(false);
        exit(1);
      }
      there.insert(s.makes);
      left.erase(left.begin() + ptrdiff_t(i));
    }
    d.lib.setFlag(graphs.at(r.root).h, cd::BlockFlags::Root, true);
    return graphs.at(r.root);
  }
  const Graph &graph(const char *name) const
  {
    return graphs.at(name);
  }
  /* How many steps were commands. */
  int commands = 0;

private:
  static constexpr int64_t kInputs = 900001, kOutputs = 900002; /* the graph's own two nodes */

  bool run(const Step &s, bool undoable)
  {
    if (!s.edit) {
      if (s.makes == s.graph) {
        graphs[s.graph] = d.make(s.graph.c_str());
        return true;
      }
      return ok(s.direct(*graphs.at(s.graph).def));
    }
    commands += undoable;
    return undoable ? d.edit(graphs.at(s.graph), "Step", s.edit) : ok(s.direct(*graphs.at(s.graph).def));
  }

  /* @p fn takes a GraphDef or a GraphEdit. */
  template <typename Fn> void step(const RecipeDef &def, std::string makes, std::vector<std::string> needs, Fn fn)
  {
    needs.push_back(def.name);
    steps.push_back(Step{def.name, std::move(needs), std::move(makes), [fn](cd::GraphDef &g) { return fn(g); },
                         [fn](cd::GraphEdit &g) { return fn(g); }});
  }

  static std::string node_name(const RecipeDef &def, int64_t id)
  {
    return def.name + "/" + std::to_string(id);
  }
  static std::string socket_name(const std::string &def, const std::string &socket)
  {
    return def + "#" + socket;
  }
  const RecipeDef::Node &node_of(const RecipeDef &def, int64_t id) const
  {
    for (const RecipeDef::Node &n : def.nodes) {
      if (n.id == id) {
        return n;
      }
    }
    fprintf(stderr, "%s has no node %d\n", def.name.c_str(), int(id));
    exit(1);
  }
  /* What a node's socket needs: the node, and for a group its graph and the graph's socket. */
  void need_socket(const RecipeDef &def, const RecipeDef::Node &n, const std::string &socket,
                   std::vector<std::string> &needs) const
  {
    needs.push_back(node_name(def, n.id));
    if (!n.group.empty()) {
      needs.push_back(node_name(def, n.id) + "=");
      needs.push_back(socket_name(n.group, socket));
    }
  }

  void feed(const RecipeDef &def, int64_t to, const NamedArg &in, std::vector<std::string> needs)
  {
    const std::string what = node_name(def, to) + "." + in.name;
    if (in.arg.kind == Arg::Kind::Literal) {
      step(def, what, std::move(needs), [to, in](auto &g) { return g.setLiteral(cd::NodeId{to}, in.name, in.arg.value); });
      return;
    }
    int64_t from = kInputs;
    if (in.arg.kind == Arg::Kind::Node) {
      from = in.arg.node;
      need_socket(def, node_of(def, from), in.arg.out, needs);
    }
    else {
      needs.push_back(node_name(def, kInputs));
      needs.push_back(socket_name(def.name, in.arg.out));
    }
    step(def, what, std::move(needs), [from, to, in](auto &g) {
      return g.link({cd::NodeId{from}, in.arg.out}, {cd::NodeId{to}, in.name}).status();
    });
  }

  void list(const RecipeDef &def)
  {
    steps.push_back(Step{def.name, {}, def.name, nullptr, nullptr});
    for (const RecipeDef::Socket &s : def.sockets) {
      const std::string type = str(dcc::proc_socket_name(*d.table.type(d.table.find_type(s.type))));
      steps.push_back(Step{def.name, {def.name}, socket_name(def.name, key(s.id)),
                           [s, type](cd::GraphDef &g) { return g.addInterface(s.side, s.name, type, -1, s.id).status(); },
                           nullptr});
      if (s.has_default) {
        step(def, socket_name(def.name, key(s.id)) + "=", {socket_name(def.name, key(s.id))},
             [s](auto &g) { return g.setInterfaceDefault(s.id, s.value); });
      }
    }
    if (!def.script.empty()) {
      step(def, node_name(def, 10), {}, [](auto &g) { return g.insertNode(node_state(10, dcc::kProcScript)); });
      step(def, node_name(def, 10) + ".text", {node_name(def, 10)}, [text = def.script](auto &g) {
        return g.setParam(cd::NodeId{10}, dcc::kProcScriptText, cd::PropValue::ofString(text));
      });
      return;
    }
    for (const auto &[id, type] : {std::pair{kInputs, cd::kGraphInputType}, std::pair{kOutputs, cd::kGraphOutputType}}) {
      step(def, node_name(def, id), {}, [id = id, type = type](auto &g) { return g.insertNode(node_state(id, type)); });
    }
    for (const RecipeDef::Node &n : def.nodes) {
      const cd::NodeId id{n.id};
      if (!n.group.empty()) {
        step(def, node_name(def, n.id), {}, [id](auto &g) { return g.insertNode(node_state(id.value, cd::kGraphGroupType)); });
        step(def, node_name(def, n.id) + "=", {node_name(def, n.id), n.group},
             [this, id, group = n.group](auto &g) { return g.setGroup(id, graphs.at(group).id); });
      }
      else {
        const int op = d.table.find_op(n.op);
        if (op < 0) {
          fprintf(stderr, "no op %s\n", n.op.c_str());
          exit(1);
        }
        cd::NodeState state = node_state(n.id, (dcc::kProcPrefix + n.op).c_str());
        state.typeVersion = d.table.op(op)->version;
        step(def, node_name(def, n.id), {}, [state](auto &g) { return g.insertNode(state); });
        for (const NamedValue &p : n.params) {
          step(def, node_name(def, n.id) + ":" + p.name, {node_name(def, n.id)},
               [id, p](auto &g) { return g.setParam(id, p.name, p.value); });
        }
      }
      for (const NamedArg &in : n.inputs) {
        std::vector<std::string> needs;
        need_socket(def, n, in.name, needs);
        feed(def, n.id, in, std::move(needs));
      }
    }
    for (const NamedArg &out : def.results) {
      feed(def, kOutputs, out, {node_name(def, kOutputs), socket_name(def.name, out.name)});
    }
  }

  Doc &d;
  const Recipe &r;
  std::vector<Step> steps;
  std::map<std::string, Graph> graphs;
};

} // namespace
