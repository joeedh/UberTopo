#pragma once

/** \file
 * The bridge: translates a procedural GraphDef again and again, and keeps what an edit didn't change
 * (plan 2026-12-23-bridge-spike §3.6). Its result is always what a new bridge would give.
 *
 * Kept, and made again when:
 * - A definition: its topology() has another serial, or a structural parameter, a script's text, whether
 *   a literal is in use, or what is wrong with a stored key of an enum differs. The last four move only
 *   contentVersion(), so they are compared when that moved. Registering types gives another serial.
 * - What an input of a group node without a link and a literal is (`value` or `none`): looked at in
 *   every translation, since it depends on the definitions further in. So are the interfaces' defaults
 *   that are used, whose keys may not be items of their enum.
 * - A definition's text: one of the two above changed.
 * - A definition's values: its contentVersion() or that of a definition it uses directly moved, or
 *   its text was made again.
 * - The order, the labels and the check of the whole program: any text was made again, or the root is
 *   another one.
 * - A snapshot or a grid: the content hash of its block differs. The block is hashed when its kind has no
 *   stamp, or when the stamp or the address of the block's data is another one (snapshot.h).
 * - The warnings about values that have no place in their node: the definition's topology() has another serial, or its
 *   contentVersion() moved.
 * The Library's epoch isn't in this list: every reference is looked up in every translation.
 */

#include "ubertopo/dcc/proc/read_definition.h"

namespace ubertopo::dcc {

/** A reason for making something again. Tests switch them off one by one, to show that each is needed. */
enum class ProcReason : uint8_t {
  Topology,
  StructuralParam,
  ScriptText,
  LiteralInUse,
  /** A stored key isn't an item of its enum, or is one again. */
  BadKey,
  /** An inner input got a default or lost it. */
  InnerDefault,
  /** An inner input accepts `none` now, or doesn't any more. */
  InnerNone,
  /** Values: the definition's own contentVersion(). */
  OwnContent,
  /** Values: that of a definition it uses directly. */
  InnerContent,
  /** Values: its text was made again. */
  NewText,
  /** The whole program is checked although the root's own text and the list of definitions are the same. */
  InnerCheck,
  SnapshotContent,
  /** A block is hashed again: its stamp or the address of its data is another one. */
  SnapshotStamp,
  /** Names of blocks, which errors use, are read in every translation. */
  BlockName,
  Count,
};

/** What a bridge has done since it was made. */
struct ProcCounts {
  int64_t translations = 0;
  /** Definitions whose graph was read, and texts of definitions that were made. */
  int64_t definitions_read = 0;
  int64_t texts_made = 0;
  /** Definitions whose values were collected. */
  int64_t values_collected = 0;
  int64_t programs_checked = 0;
  /** Blocks that were hashed because nothing said that they are the same. The extra hashing of
   * check_stamps() doesn't count. */
  int64_t blocks_hashed = 0;
  /** Snapshots and grids. */
  int64_t snapshots_made = 0;
};

class ProcBridge {
public:
  /** @p table and @p snapshots must be those that the node types were registered from. All of them, and
   * @p lib, must outlive the bridge. The table must not change, since the bridge keeps indices of its ops and types:
   * make another bridge when ProcOps::revision has moved (kit.h). */
  ProcBridge(const coredcc::Library &lib, const proc::OpTable &table, const ProcSnapshots &snapshots,
             const proc::Limits &limits = proc::Limits());

  /** Brings the result up to date with the document. Any graph may be the root, including a different
   * graph from the last call. The bridge then forgets whatever only the previous root used. */
  bool translate(coredcc::BlockHandle root);

  /** The result. Only valid when the last translate() returned true. */
  const ProcGraph &graph() const
  {
    return out_;
  }
  ProcGraph take()
  {
    return std::move(out_);
  }
  const ProcError &error() const
  {
    return error_;
  }
  /** What the document has and the graph doesn't use, by definition (the root first): links that don't work, by link
   * id, and then values that have no place in their node, by node. After them the entries of lists that have no key, by
   * definition and node. After an error, only what was found before it. */
  const proc::Vector<ProcPlace> &warnings() const
  {
    return warnings_;
  }
  const ProcCounts &counts() const
  {
    return counts_;
  }

  /** For tests of a host's stamps: from now on every translation also hashes the blocks whose stamps say that
   * they are the same. It fails with ProcError::Code::Stamp if one isn't, until its stamp moves. */
  void check_stamps()
  {
    check_stamps_ = true;
  }

  /** For tests: from now on, that isn't a reason. */
  void ignore(ProcReason reason)
  {
    ignored_ |= 1u << int(reason);
  }

private:
  /* A parameter that points to a block. */
  struct Pointer {
    int slot; /* in the definition's values */
    int64_t node;
    int param;
    coredcc::BlockId block;
    proc::Hash128 content;
    bool read = false;
  };
  struct Open : detail::ReadDefinition::Open {
    bool had_default = false;
  };
  /* What is kept of a definition. Its index is that in Program::defs. */
  struct Kept {
    coredcc::BlockId block;
    /* The last translation that reached it, and its graph then. */
    int64_t round = 0;
    const coredcc::GraphDef *graph = nullptr;

    uint64_t topology = 0;
    uint64_t content = 0;
    detail::DefinitionFacts facts;
    proc::Vector<Open> opens;
    proc::Vector<detail::Note> warnings;
    /* Of every contentVersion(). */
    proc::Vector<detail::Note> unused;
    ProcError::Code code = ProcError::Code::None;
    detail::Note why;
    /* By input, sorted as Definition::ins: whether everything it feeds accepts `none`. */
    proc::Vector<uint8_t> accepts_none;

    bool text_stale = true;

    bool collected = false, values_stale = true;
    uint64_t values_content = 0;
    proc::Vector<uint64_t> values_inner;
    proc::Vector<Pointer> pointers;
    /* About entries without a key. Made with the values. */
    proc::Vector<detail::Note> keyless;
  };
  struct KeptSnapshot {
    proc::TypeId type;
    coredcc::BlockId block;
    int64_t round = 0;
    bool ok = false;
    /* Of the content that rows or grid was made from; zero before that. */
    proc::Hash128 content;
    /* The block's data and its stamp when it was hashed last. */
    const void *data = nullptr;
    proc::Hash128 stamp;
    /* check_stamps() found other content under the same stamp. */
    bool stamp_wrong = false;
    /* One of these, by the kind of the type. */
    proc::Vector<proc::SnapshotRow, 1> rows;
    proc::GridPtr grid;
    /* why it can't be used */
    proc::string why;
  };

  bool counts_as(ProcReason reason) const
  {
    return !(ignored_ & (1u << int(reason)));
  }
  bool fail(ProcError::Code code, int def, int64_t node, proc::string message);
  bool fail(const proc::Error &e);
  bool check_default(int def, int64_t input);
  int index_of(const coredcc::GraphDef &graph);
  proc::string name_of(int def) const;

  bool walk(coredcc::BlockHandle root);
  void refresh(int def, const coredcc::GraphDef &graph, const detail::ProcSockets &sockets);
  void find_accepts_none();
  bool close_open_inputs(const detail::ProcSockets &sockets);
  bool check();
  bool collect_values(const detail::ProcSockets &sockets);
  bool collect(int def, const detail::ProcSockets &sockets);
  bool collect_inputs(const detail::ProcSockets &sockets);
  bool take_snapshots();
  KeptSnapshot &snapshot(proc::TypeId type, coredcc::BlockId block);
  void read_block(KeptSnapshot &s, const ProcSnapshotKind &kind, const void *data);
  void forget_unreached();

  const coredcc::Library &lib_;
  const proc::OpTable &table_;
  const ProcSnapshots &snapshots_;
  const proc::Limits limits_;
  uint32_t ignored_ = 0;
  bool check_stamps_ = false;

  ProcGraph out_;
  ProcError error_;
  proc::Vector<ProcPlace> warnings_;
  ProcCounts counts_;

  proc::Vector<Kept> kept_;
  proc::Vector<proc::DefinitionText> texts_; /* by the same index */
  litestl::util::Map<coredcc::BlockId, int> index_;
  proc::Vector<int> free_;
  proc::Vector<KeptSnapshot> kept_snapshots_;
  /* The definitions of this translation, the root first, each when a group node names it first. */
  proc::Vector<int> reached_;
  /* What the kept layout is of. */
  proc::Vector<int> checked_reached_;
  bool checked_ = false;
  /* Some definition was read since find_accepts_none(). */
  bool accepts_stale_ = true;
  /* The two texts, and the check of the values. */
  bool graph_stale_ = true, run_stale_ = true;
};

} // namespace ubertopo::dcc
