#pragma once

/** \file
 * `ubertopo.complex.drag`: a slider drag on a complex as one interactive
 * command (plan 2026-11-30-datapath-undo §3.3.7, stage D6).
 *
 * - The tool calls beginInteractive with input `block` at drag start, writes
 *   each tick through coredcc::writeInteractive (C++ or TS), and calls commit
 *   at release or cancel on Escape. Undo during the drag cancels it.
 * - The command keeps the latest value of every path written since the drag
 *   began, in the order each path was first written. Each write rolls back the
 *   previous tick's savepoint and sets every kept path again in a new one, so a
 *   drag that writes two paths per tick keeps both.
 * - The whole drag is one transaction: one undo step, no gesture folding.
 * - Every path must name a member of the dragged complex.
 */

#include "ubertopo/dcc/edit_command.h"

#include "coredcc/api/resolve.h"

#include <string>
#include <utility>
#include <vector>

namespace ubertopo::dcc {

inline constexpr const char *kComplexDragCommand = "ubertopo.complex.drag";

struct ComplexDrag : EditCommand<double, ComplexDrag> {
  static constexpr const char *kLabel = "ubertopo.complex.drag";
  static constexpr bool kInteractive = true;

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return block_input(ctx);
  }

  /** One tick: keep @p value for @p path, then set every kept path again in a
   * new savepoint. A failed write leaves the kept values as they were and
   * applies them again, so the drag stays where the last good tick left it. */
  coredcc::Status writeInteractive(coredcc::Context &ctx,
                                   const litestl::util::string &path,
                                   const coredcc::PropValue &value)
  {
    coredcc::Result<std::string> key = key_of(ctx, std::string(path.c_str()));
    if (!key.ok()) {
      return key.status();
    }
    const std::vector<Kept> before = kept_;
    bool found = false;
    for (Kept &k : kept_) {
      if (k.key == *key) {
        k.value = value;
        found = true;
      }
    }
    if (!found) {
      kept_.push_back(Kept{*key, std::string(path.c_str()), value});
    }
    coredcc::Status st = apply(ctx);
    if (!st.ok() && is_open()) {
      kept_ = before;
      apply(ctx).ignore();
    }
    return st;
  }

  /** The paths kept so far, for tests. */
  size_t kept_count() const
  {
    return kept_.size();
  }

  static coredcc::lbt::Struct<ComplexDrag> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexDrag>("ubertopo::dcc::ComplexDrag", sizeof(ComplexDrag));
    UBERTOPO_BIND_INTERACTIVE_EDIT_COMMAND(st);
    BIND_STRUCT_METHOD(st, writeInteractive, MARGS("ctx", "path", "value"));
    return st;
  }

private:
  struct Kept {
    std::string key;  /* the canonical address, as text */
    std::string path; /* as the tool wrote it */
    coredcc::PropValue value;
  };
  std::vector<Kept> kept_;

  /** The canonical address of @p path, which must be a member of the dragged
   * complex. */
  coredcc::Result<std::string> key_of(coredcc::Context &ctx, const std::string &path) const
  {
    coredcc::Result<coredcc::ResolvedPath> rp = coredcc::resolveForWrite(ctx, path);
    if (!rp.ok()) {
      return rp.status();
    }
    coredcc::Result<coredcc::BlockHandle> h = target(ctx);
    if (!h.ok()) {
      return h.status();
    }
    const coredcc::Datablock *d = ctx.library() ? ctx.library()->get(*h) : nullptr;
    const coredcc::OwnerKey &o = rp->canonical.owner;
    if (!d || o.kind != coredcc::OwnerKey::Kind::Block || o.block != d->id()) {
      return error(coredcc::StatusCode::InvalidArgument,
                   ("'" + path + "' isn't a member of the dragged complex").c_str());
    }
    return rp->canonical.toString();
  }

  coredcc::Status apply(coredcc::Context &ctx)
  {
    coredcc::Status inner;
    coredcc::Status st = update(ctx, [&](topo::Editor<double> &) {
      for (const Kept &k : kept_) {
        inner = coredcc::setValue(ctx, k.path, k.value);
        if (!inner.ok()) {
          return topo::EditCode::BadArgument;
        }
      }
      return topo::EditCode::Ok;
    });
    return inner.ok() ? st : inner;
  }
};

/** Registers `ubertopo.complex.drag` (Interactive; input `block`). */
inline coredcc::Status register_complex_drag(coredcc::Runtime &rt)
{
  return coredcc::addNativeCommand<ComplexDrag>(
             rt,
             coredcc::CommandDef(kComplexDragCommand)
                 .uiName("Drag Complex Property")
                 .flags(coredcc::CommandFlags::Interactive)
                 .input(coredcc::PropertyDef::pointerProp("block", coredcc::StructId())))
      .status();
}

} // namespace ubertopo::dcc
