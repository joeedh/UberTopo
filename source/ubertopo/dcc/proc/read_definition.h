#pragma once

/** \file
 * One GraphDef as one proc::Definition. For bridge.cc, which puts definitions together and knows
 * which have to be read again.
 */

#include "ubertopo/dcc/proc/translate.h"

#include "coredcc/graph/def.h"
#include "coredcc/graph/topology.h"

#include "litestl/util/function.h"

namespace ubertopo::dcc::detail {

/** The socket types of the types in an op table. */
class ProcSockets {
public:
  ProcSockets(const coredcc::SocketTypeRegistry &registry, const proc::OpTable &table);
  /** kNoType if the table hasn't got it. */
  proc::TypeId type_of(const coredcc::SocketType *socket) const;
  /** Null if the type has none. */
  const coredcc::SocketType *socket_of(proc::TypeId type) const;

private:
  struct Pair {
    const coredcc::SocketType *socket;
    proc::TypeId type;
  };
  proc::Vector<Pair> pairs_;
};

struct Note {
  int64_t node = 0;
  proc::string message;
};

/** What a definition's text is made from besides the topology of its graph. An edit of it moves only
 * GraphDef::contentVersion(), like that of any value. */
struct DefinitionFacts {
  /** The structural parameters of ops, by node and parameter. */
  proc::Vector<proc::Value> params;
  /** What read_param() said about those, and a script's text, that don't fit their definition. */
  proc::Vector<proc::string> misfits;
  /** By input without a link: whether a literal is in use. Only the inputs where that is in the text:
   * the optional ones of ops, and those of group nodes. */
  proc::Vector<uint8_t> literals;
  /** The stored keys that aren't items of their enum (bad_key()), at any input without a link. */
  proc::Vector<Note> bad_keys;
  /** Of a script. */
  proc::string script;
};
bool same_params(const DefinitionFacts &a, const DefinitionFacts &b);
bool same_literals(const DefinitionFacts &a, const DefinitionFacts &b);
bool same_bad_keys(const DefinitionFacts &a, const DefinitionFacts &b);

DefinitionFacts read_facts(const coredcc::GraphDef &graph, const coredcc::GraphTopology &topology,
                           const proc::OpTable &table);

/** The values of nodes that no input or parameter of their op uses, each with the reason (unused_values.cc): one with a
 * name that the op doesn't have, and one whose type isn't the input's. They stay in the document. A value that waits
 * under a link isn't one, nor one that is off. In the order of the nodes. */
proc::Vector<Note> unused_values(const coredcc::GraphTopology &topology, const proc::OpTable &table);

struct ReadDefinition {
  /** An input of a group node with neither a link nor a literal. The definition has `none` there; what
   * it has to be depends on the group's own definition. */
  struct Open {
    int64_t node = 0;
    /** The id in the group's interface. */
    int64_t input = 0;
  };
  /** Without a label, and sorted. */
  proc::Definition def;
  proc::Vector<Open> opens;
  proc::Vector<Note> warnings;
  /** None if the graph could be read. Otherwise only `why` counts. */
  ProcError::Code code = ProcError::Code::None;
  Note why;
};

/** @p index_of gives the index in Program::defs of the graph that a group node uses. */
ReadDefinition read_definition(const coredcc::GraphDef &graph, const coredcc::GraphTopology &topology,
                               const proc::OpTable &table, const ProcSockets &sockets,
                               litestl::util::function<int(const coredcc::GraphDef &)> index_of);

/** A coredcc value as one of type @p id, a list included. An enum's is an Enum from a parameter, and from a
 * socket the item's name; the index is -1 for a name that the type hasn't got. */
proc::Value value_of(const coredcc::PropValue &v, const proc::OpTable &table, proc::TypeId id);

/** Whether a parameter of this type points to a block, which is read by a ProcSnapshotKind. */
inline bool is_block(const proc::TypeDef &type)
{
  return type.kind == proc::TypeKind::Snapshot || type.kind == proc::TypeKind::Grid;
}

/** The value of a parameter that doesn't point to a block (is_block()): the stored one, or the default if
 * there is none. False if the stored one doesn't fit the definition (PD-016), and @p why then names the
 * parameter. */
bool read_param(const coredcc::GraphNode &node, const proc::string &name, const proc::OpTable &table, proc::TypeId type,
                proc::Value &out, proc::string &why);

} // namespace ubertopo::dcc::detail
