#pragma once

/* The two texts of a program (docs/plans/2026-12-23-bridge-spike.md, section 3.3).
 *
 * There is exactly one text for a program: the reader refuses any other order, spacing or form of a
 * number. So a text that was read and is written again has the same bytes, and its hash can stand for
 * the graph. The grammar, with examples: docs/design/procedural-ir-text.md.
 *
 *   graph   = "ubertopo-proc 1"  op*  def+  "end"
 *   op      = "op" NAME VERSION                       the ops that are used, by name
 *   def     = "def" LABEL ("group" | "root")          each after those it uses; the root last
 *             in* out* node* result*                  each kind by id
 *           | "def" LABEL "script"  in* out* text
 *   in      =   "in" ID TYPE STRING                   (indented by 2)
 *   out     =   "out" ID TYPE STRING
 *   node    =   "node" ID (NAME | "group" LABEL)  param*  input*
 *   param   =     "param" NAME literal                structural ones, in the op table's order
 *   input   =     (NAME | ID) "=" source              (indented by 4) by the op table, or by id
 *   result  =   "result" ID "=" source
 *   text    =   "text" STRING                         a script; the ops it needs have `op` lines too
 *   source  = "in" ID | ID (NAME | ID) | "value" | "none"
 *
 *   run     = "ubertopo-run 1"  "graph" HASH  (value | list)*  input*  (snapshot | grid)*  "end"
 *   value   = "value" ADDRESS literal                 in the graph text's order, with the lists
 *   list    = "list" ADDRESS TYPE COUNT FIELD+  entry*    a parameter; the fields as the type has them
 *   entry   =   "row" literal+                        (indented by 2) COUNT of them, a literal by field
 *   input   = "input" ID (literal | "none")           every input of the root
 *   snapshot = TYPE ADDRESS HASH  row*                snapshot parameters, in the graph text's order
 *   row     =   NAME HASH number+                     (indented by 2) one element: its id, its numbers
 *   grid    = "grid" ADDRESS TYPE HASH ROWS COLUMNS  line*    among the snapshots
 *   line    =   "row" number+                         (indented by 2) ROWS of them, a number by column;
 *                                                     none for a grid of more than 4096 samples
 *   ADDRESS = LABEL "/" ID "." (NAME | ID)            a parameter or input of a node
 *           | LABEL "/" ID                            a result
 *
 * Tokens are separated by one space. Every line ends with a newline. Labels are d1, d2, ... */

#include "ubertopo/proc/graph/values.h"

namespace ubertopo::proc {

/** A definition's text without anything that depends on the rest of the program: its first line,
 * and the labels of the groups it uses. It stays valid while the definition does. */
struct DefinitionText {
  struct Label {
    /** Where the label goes in `body`. */
    size_t at = 0;
    /** Index into Program::defs. */
    int def = 0;
  };
  string body;
  Vector<Label> labels;
  /** Indices of the ops it uses, each once. */
  Vector<int> ops;
};

/** @p def is sorted and correct (check()). */
DefinitionText write_definition(const Definition &def, const OpTable &table);

struct GraphText {
  string text;
  /** Of the exact text. The values text names it. */
  Hash128 hash;
  /** By definition: a hash without labels, in which a group stands for its definition's hash. It
   * covers the versions of the ops. Null for a definition that the root doesn't reach. */
  Vector<Hash128> defs;
};

/** Puts the text together. @p texts is by definition; those the root doesn't reach aren't read. */
GraphText assemble(const Program &program, const OpTable &table, const Layout &layout,
                   const Vector<DefinitionText> &texts);
/** Writes all definitions and puts them together. @p layout is check()'s for this program. */
GraphText write_graph(const Program &program, const OpTable &table, const Layout &layout);

Hash128 hash_graph_text(std::string_view text);

/** Reads a graph text that anyone may have written, and checks the program. Gives the definitions
 * in the text's order, labelled as there. */
bool read_graph(std::string_view text, const OpTable &table, const Limits &limits, Program &program,
                Layout &layout, Error &error);

/** @p values are correct (check_values()). */
string write_values(const Program &program, const OpTable &table, const Layout &layout,
                    const RunValues &values, Hash128 graph);
/** Reads and checks the values for a program. @p graph is the hash of its text. */
bool read_values(std::string_view text, const Program &program, const OpTable &table, const Layout &layout,
                 Hash128 graph, const Limits &limits, RunValues &values, Error &error);

/** Adds @p v, which is a correct value of its type. False, and nothing is added, if the type has no
 * literals; the callers have checked that. */
bool append_literal(string &out, const OpTable &table, const Value &v);

} // namespace ubertopo::proc
