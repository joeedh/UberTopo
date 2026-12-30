#pragma once

/* For the tests of migrations: documents with nodes of older versions, made from a few words, and a graph as text. The
 * tables are made of lines like those of data/proc/all_ops.txt. */

#include "proc_graph_rig.h"

#include "../support/op_history.h"

#include "coredcc/graph/upgrade.h"

#include <algorithm>

namespace {

using ubertopo::test::table_of;
using dcc::NewNode;
using dcc::OldNode;
using StepList = std::vector<dcc::MigrationStep>;
using File = std::vector<uint8_t>;

struct NodeText {
  int64_t id;
  const char *op;
  uint32_t version = 1;
  std::vector<std::pair<std::string, dcc::StepValue>> values = {}, params = {};
};
struct LinkText {
  int64_t from;
  std::string out;
  int64_t to;
  std::string in;
};

inline cd::NodeValues values_of(const std::vector<std::pair<std::string, dcc::StepValue>> &list)
{
  cd::NodeValues out;
  for (const auto &[name, value] : list) {
    cd::NodeValue v;
    v.name = name.c_str();
    v.value = value.get();
    out.append(std::move(v));
  }
  return out;
}

/* Puts nodes and links into a graph as a file has them, whether or not the Runtime knows such an op or version. The
 * link `i` gets the id 1000 + i. */
inline void put(const Graph &g, const std::vector<NodeText> &nodes, const std::vector<LinkText> &links = {})
{
  for (const NodeText &n : nodes) {
    const std::string_view op = n.op;
    cd::NodeState s = node_state(n.id, n.op);
    if (!op.starts_with("graph.")) {
      s.typeName = (std::string(dcc::kProcPrefix) + n.op).c_str();
      s.typeVersion = n.version;
    }
    s.literals = values_of(n.values);
    s.params = values_of(n.params);
    UT_CHECK(ok(g.def->insertNode(s)));
  }
  int64_t id = 1000;
  for (const LinkText &l : links) {
    UT_CHECK(ok(g.def->insertLink(
        cd::LinkState{cd::LinkId{id++}, cd::NodeId{l.from}, l.out.c_str(), cd::NodeId{l.to}, l.in.c_str()})));
  }
}

/* A line for each node, with its id, op, version, values and parameters, both by name, and then one for each link. */
inline std::string graph_text(const cd::GraphDef &def)
{
  std::vector<cd::NodeState> nodes;
  std::vector<cd::LinkState> links;
  def.forEachNode([&](const cd::GraphNode &n) { nodes.push_back(def.stateOf(n)); });
  def.forEachLink([&](const cd::GraphLink &l) { links.push_back(cd::GraphDef::stateOf(l)); });
  std::sort(nodes.begin(), nodes.end(), [](const auto &a, const auto &b) { return a.id.value < b.id.value; });
  std::vector<std::string> lines;
  std::string out;
  const auto values = [&](const char *before, const cd::NodeValues &list) {
    std::vector<std::string> all;
    for (const cd::NodeValue &v : list) {
      all.push_back(before + str(v.name) + "=" + v.value.toString().c_str() + (v.off ? " (off)" : ""));
    }
    std::sort(all.begin(), all.end());
    for (const std::string &v : all) {
      out += v;
    }
  };
  for (const cd::NodeState &n : nodes) {
    std::string type = str(n.typeName);
    const bool op = type.starts_with(dcc::kProcPrefix);
    out += std::to_string(n.id.value) + " " +
           (op ? type.substr(std::string_view(dcc::kProcPrefix).size()) + " " + std::to_string(n.typeVersion) : type);
    values(" ", n.literals);
    values(" param ", n.params);
    for (const cd::NodeState::Ref &r : n.refs) {
      out += " block " + str(r.name);
    }
    out += "\n";
  }
  for (const cd::LinkState &l : links) {
    lines.push_back(std::to_string(l.from.value) + "." + str(l.fromKey) + " > " + std::to_string(l.to.value) + "." +
                    str(l.toKey) + "\n");
  }
  std::sort(lines.begin(), lines.end());
  for (const std::string &l : lines) {
    out += l;
  }
  return out;
}

/* The notes of the latest read. */
inline std::string notes(const Graph &g)
{
  std::string out;
  for (const cd::GraphUpgradeNote &n : g.def->upgradeReport().notes) {
    out += (n.kind == cd::GraphUpgradeNote::Kind::Failed ? "failed " : "warning ") + std::to_string(n.node.value) +
           ": " + str(n.text) + "\n";
  }
  return out;
}
inline int migrated(const Graph &g)
{
  return int(g.def->upgradeReport().nodes);
}

inline File save(Doc &d)
{
  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(d.lib);
  UT_CHECK(ok(file.status()));
  return File(file->begin(), file->end());
}
inline bool load(Doc &d, const File &file)
{
  return ok(cd::loadLibrary(d.ctx, std::span<const uint8_t>(file)).status());
}

/* A document with one graph `g`. @p table has what the program that saves it knows. */
template <typename Fill>
File document(const Fill &fill, const std::string &table = "op num.add 1 fast in a:float in b:float out sum:float")
{
  Doc d(table_of(table));
  const Graph g = d.make("g");
  d.lib.setFlag(g.h, cd::BlockFlags::Root, true);
  fill(d, g);
  return save(d);
}
inline File document(const std::vector<NodeText> &nodes, const std::vector<LinkText> &links = {})
{
  return document([&](Doc &, const Graph &g) { put(g, nodes, links); });
}

/* A program with these ops and steps, which has read a file. */
struct Program : Doc {
  Graph g;
  Program(const std::string &table, const StepList &steps, const File &file)
      : Doc(table_of(table), {}, nullptr, std::span<const dcc::MigrationStep>(steps.data(), steps.size()))
  {
    UT_CHECK(load(*this, file));
    g = named("g");
  }
  std::string graph_text() const
  {
    return ::graph_text(*g.def);
  }
};

/* The graph after the file was read, with the notes. Saving and reading it again must change nothing. */
inline std::string migrate(const std::string &table, const StepList &steps, const File &file)
{
  Program p(table, steps, file);
  const std::string text = p.graph_text(), said = notes(p.g);
  const File saved = save(p);
  Program again(table, steps, saved);
  const bool failed = said.find("failed ") != std::string::npos;
  UT_CHECK(migrated(again.g) == 0 && same(again.graph_text(), text) && save(again) == saved);
  UT_CHECK(notes(again.g).empty() || failed);
  return text + said;
}

} // namespace
