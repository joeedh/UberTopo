#pragma once

/* The IR in memory: definitions of nodes and links, without any parameter value that can change
 * by itself (values.h has those).
 *
 * Whoever makes a Program may add nodes, inputs and sockets in any order: check() sorts them, and
 * the text depends only on ids and content. Ids are coredcc's: 1 to 2^52 - 1, unique in a
 * definition over its nodes and interface sockets. */

#include "ubertopo/proc/graph/error.h"
#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::proc {

inline constexpr int64_t kMaxId = (int64_t(1) << 52) - 1;

/** What feeds an input or a result. */
struct Source {
  enum class Kind : uint8_t {
    /** Nothing, for an optional input. */
    None,
    /** The source is a literal, stored in the list of values instead of the graph. */
    Value,
    /** Input `id` of the definition's interface. */
    In,
    /** An output of node `id`. */
    Node,
  };
  Kind kind = Kind::None;
  int64_t id = 0;
  /** Node: the output's index in the op, or on a group node its id in the group's interface. */
  int64_t output = 0;

  static Source none()
  {
    return {};
  }
  static Source value()
  {
    return {Kind::Value, 0, 0};
  }
  static Source in(int64_t id)
  {
    return {Kind::In, id, 0};
  }
  static Source node(int64_t id, int64_t output)
  {
    return {Kind::Node, id, output};
  }
};

struct Input {
  /** The input's index in the op, or its id in the group's interface. For a result: the id of
   * the interface output. */
  int64_t key = 0;
  Source source;
};

/** A structural parameter. */
struct Param {
  /** Index into OpDef::params. */
  int index = 0;
  Value value;
};

struct Node {
  int64_t id = 0;
  /** Index into the OpTable, or -1 for a group node. */
  int op = -1;
  /** Group nodes: index into Program::defs. */
  int group = -1;
  /** All structural parameters of the op. */
  Vector<Param, 1> params;
  /** All inputs, those without a link included. */
  Vector<Input, 2> inputs;
};

struct InterfaceSocket {
  int64_t id = 0;
  TypeId type = kNoType;
  string name;
};

struct Definition {
  /** For error messages only: never written, and no part of a hash. */
  string label;
  /** A script: `script` is its text, and there are no nodes and results. The interface is its
   * signature: sockets of type int and float, whose names are identifiers and all differ
   * (proc/graph/script.h). */
  bool is_script = false;
  string script;
  Vector<InterfaceSocket, 1> ins;
  Vector<InterfaceSocket, 1> outs;
  Vector<Node, 1> nodes;
  /** One for each of `outs`. */
  Vector<Input, 1> results;
};

struct Program {
  /** In any order. Definitions that the root doesn't reach are ignored. */
  Vector<Definition> defs;
  int root = -1;
};

struct Limits {
  /** Bytes of a text. Reading takes at most about 30 times as much memory. */
  size_t max_text = size_t(8) << 20;
  /** Interface sockets on a side. Finding cycles takes time that grows with their square. */
  int max_interface = 256;
  /** How deep groups may nest. */
  int max_depth = 64;
  /** Ops, and outputs of group nodes, in one definition. */
  int max_sockets = 1 << 20;
};

/** What check() finds out about a correct program. */
struct Layout {
  /** The definitions the root reaches, in the order the text has them: depth first from the root,
   * following group nodes by id, each after those it uses. The root is the last. */
  Vector<int> order;
  /** By definition: 1 for `d1`; 0 if the root doesn't reach it. */
  Vector<int> number;
  /** By input of the root: whether `none` may be given for it. */
  Vector<uint8_t> root_accepts_none;
};

/** Sorts a definition's sockets, nodes, parameters, inputs and results. */
void sort_definition(Definition &def);

/** Checks everything about @p program but its values, whoever made it, and sorts the definitions it
 * reaches. Uses no recursion, so deep nesting and long chains are safe. */
bool check(Program &program, const OpTable &table, const Limits &limits, Layout &layout, Error &error);

/** In a sorted definition; null if there is none. */
const Node *find_node(const Definition &def, int64_t id);
const InterfaceSocket *find_socket(const Vector<InterfaceSocket, 1> &sockets, int64_t id);

} // namespace ubertopo::proc
