#pragma once

/** \file
 * Bringing the nodes of saved graphs up to date after an op has changed
 * (docs/design/procedural-migrations.md; plan 2026-12-30-graph-migrations).
 *
 * coredcc saves every node with the version of its op. When a graph is read, each node of an older version is changed
 * into the present form, so nothing else in the program knows old ones. Most changes of an op need nothing here but a
 * higher version. The others need a step: a function that turns a node of version N into one of version N + 1.
 */

#include "ubertopo/proc/graph/op_table.h"

#include "coredcc/base/runtime.h"
#include "coredcc/graph/def.h"
#include "coredcc/props/value.h"

#include <span>
#include <string_view>

namespace ubertopo::dcc {

namespace detail {
class MigratedNode;
}

/** A value in a step: a number, a bool, a string (also the name of an enum's item), or any coredcc::PropValue. */
class StepValue {
public:
  StepValue(int v) : value_(coredcc::PropValue::ofInt(v)) {}
  StepValue(int64_t v) : value_(coredcc::PropValue::ofInt(v)) {}
  StepValue(double v) : value_(coredcc::PropValue::ofFloat(v)) {}
  StepValue(bool v) : value_(coredcc::PropValue::ofBool(v)) {}
  StepValue(const char *v) : value_(coredcc::PropValue::ofString(v)) {}
  StepValue(coredcc::PropValue v) : value_(std::move(v)) {}

  const coredcc::PropValue &get() const
  {
    return value_;
  }

private:
  coredcc::PropValue value_;
};

/** A node that a step works on. The names of ops are those of the op table, without `proc.`. */
class StepNode {
public:
  /** Gives an input a value and puts it in use. A link into the input still comes first. */
  void set_input(std::string_view name, const StepValue &value);
  /** The same, unless the input has a value that is in use. One that is switched off counts as unset. */
  void set_input_if_unset(std::string_view name, const StepValue &value);
  void set_param(std::string_view name, const StepValue &value);
  void set_param_if_unset(std::string_view name, const StepValue &value);
  /** Links @p output of @p from to an input of this node, instead of the link that the input has. */
  void link(std::string_view input, const StepNode &from, std::string_view output);

protected:
  StepNode(detail::MigratedNode &work, coredcc::NodeId id) : work_(&work), id_(id) {}

  detail::MigratedNode *work_;
  coredcc::NodeId id_;
};

/** A node that a step has added. */
class NewNode : public StepNode {
private:
  friend class OldNode;
  using StepNode::StepNode;
};

/**
 * A saved node that a step changes, with its values and links. It is a copy: nothing in the graph changes until all steps
 * of the node have run and what they gave is checked. A step can't see other nodes.
 *
 * - Naming something that the node doesn't have raises no error. An input that was never set has nothing to rename.
 * - The op table has only the current defaults, so a step has to supply any old default itself.
 * - A saved node's enum items and list fields already use their current names when a step runs (proc::FormerName).
 */
class OldNode : public StepNode {
public:
  /** Moves the link, the value and one that is switched off. Whatever was under the new name is dropped, with a
   * warning. */
  void rename_input(std::string_view old_name, std::string_view name);
  /** Two renames can't do this: the second one would find both under one name. */
  void swap_inputs(std::string_view a, std::string_view b);
  /** Also a parameter that refers to a block. */
  void rename_param(std::string_view old_name, std::string_view name);
  /** With its links. */
  void rename_output(std::string_view old_name, std::string_view name);
  /** The parameter's value becomes the input's. */
  void param_to_input(std::string_view param, std::string_view input);

  /** The value of an input that is in use where no link goes in, or @p otherwise if there is none. */
  coredcc::PropValue input(std::string_view name, const StepValue &otherwise) const;
  coredcc::PropValue param(std::string_view name, const StepValue &otherwise) const;
  /** Another type or unit for the value of the input or the parameter of that name, also for one that is switched off.
   * Not called if it was never set. It can't change what comes through a link. */
  void convert(std::string_view name, coredcc::PropValue (*function)(const coredcc::PropValue &));
  /** Removes an input or a parameter, with its value and its link. What a step doesn't drop is dropped with a warning
   * if the present op has no such name. */
  void drop(std::string_view name);

  /** Makes the node one of another op, or of a later version. The names of everything stay. Later steps of that op run
   * after this one. */
  void become(std::string_view op, uint32_t version);
  /** Adds a node beside this one. It gets the later steps of its op. Its id is made from this node's, the step and
   * @p name, so every load of the file gives the same one. In a split, the node that makes the faces should be the old
   * one, whose id they have. */
  NewNode add(std::string_view op, uint32_t version, std::string_view name);
  /** What read @p output of this node reads @p to_output of @p to instead. */
  void move_links(std::string_view output, const NewNode &to, std::string_view to_output);
  /** The node can't be brought up to date, and stays as it was saved. @p text is what the user sees, such as
   * "place.joint was removed; use place.mate". */
  void fail(std::string_view text);

private:
  friend class detail::MigratedNode;
  using StepNode::StepNode;
};

/** Turns a node of an op's @p version into one of the next version, or of what OldNode::become says. */
struct MigrationStep {
  const char *op;
  uint32_t version;
  void (*run)(OldNode &node);
};

/** The steps for the ops of the product (migrations.cc). A step is kept forever. */
std::span<const MigrationStep> proc_migrations();

} // namespace ubertopo::dcc
