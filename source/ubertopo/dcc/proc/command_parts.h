#pragma once

/** \file
 * What the commands of procedural blocks share: running other commands inside one, and the slots of a command that does
 * everything through them. */

#include "ubertopo/dcc/proc/generated_block.h"

#include "coredcc/api/context.h"
#include "coredcc/command/block_commands.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/commands.h"

#include "litestl/binding/binding.h"

#include <initializer_list>
#include <utility>

namespace ubertopo::dcc::detail {

inline coredcc::Status refused(const char *why)
{
  return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition, why);
}

/** Runs a sub-command. */
inline coredcc::Result<coredcc::PropertyBag>
run_sub(coredcc::Context &ctx, const char *command,
        std::initializer_list<std::pair<const char *, coredcc::PropValue>> inputs)
{
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(command);
  if (!def) {
    return coredcc::Status::error(coredcc::StatusCode::NotFound, command);
  }
  coredcc::PropertyBag in = def->newInputs();
  for (const auto &[name, value] : inputs) {
    CDCC_TRY(in.set(name, value));
  }
  return ctx.executor()->runSub(ctx, *def, std::move(in));
}

/** Sets a member of the block that @p block points to, as a sub-command. */
inline coredcc::Status set_member(coredcc::Context &ctx, const coredcc::PropValue &block, const char *member,
                                  const coredcc::PropValue &value)
{
  const coredcc::StableRef at = block.asPointer();
  const coredcc::PrefixScope scope(ctx, &at);
  return coredcc::setValueUndo(ctx, member, value);
}

inline coredcc::Status needs_scene(coredcc::Context &ctx)
{
  return ctx.library() ? coredcc::detail::sceneOf(ctx).status() : refused("there is no document open");
}

/** An object whose data is an ubertopo.Generated. */
struct GeneratedObject {
  coredcc::BlockHandle object, data;
  const Generated *block = nullptr;
};
/** What the command's input `object` points to. */
inline coredcc::Result<GeneratedObject> generated_object(coredcc::Context &ctx)
{
  CDCC_TRY(needs_scene(ctx));
  const coredcc::Library &lib = *ctx.library();
  coredcc::Result<coredcc::BlockHandle> object = coredcc::detail::blockOf(ctx, "object");
  if (!object.ok()) {
    return object.status();
  }
  if (!*object) {
    return refused("object: no object is given");
  }
  coredcc::Result<coredcc::ObjectRead> read = coredcc::readObject(lib, *object);
  if (!read.ok()) {
    return read.status();
  }
  GeneratedObject out{*object, lib.find(read->info.data), nullptr};
  out.block = generated_of(lib, out.data);
  if (!out.block) {
    return refused("object: its data isn't an ubertopo.Generated");
  }
  return out;
}

/** Everything that such a command does is a sub-command's, which undoes and redoes itself. */
struct CompositeCommand {
  void undo(coredcc::Context &) {}
  coredcc::Status redo(coredcc::Context &)
  {
    return coredcc::Status();
  }
  uint64_t byteSize() const
  {
    return sizeof(*this);
  }
  void discard() {}
};

/** Command's slots, for a class that has them all. */
template <typename T> coredcc::lbt::Struct<T> *command_slots(const char *name)
{
  auto *st = new coredcc::lbt::Struct<T>(name, sizeof(T));
  BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
  BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
  BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
  BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
  BIND_STRUCT_METHOD(st, byteSize, MARGS());
  BIND_STRUCT_METHOD(st, discard, MARGS());
  return st;
}

inline coredcc::PropertyDef pointer_def(const char *name, const char *type = nullptr)
{
  return coredcc::PropertyDef::pointerProp(name, type ? coredcc::StructId::of(type) : coredcc::StructId());
}

} // namespace ubertopo::dcc::detail
