#pragma once

/** \file
 * The keys of the table rows that made what a block shows (docs/plans/2026-12-29-clicked-rows.md, section 4;
 * docs/design/procedural-generated-block.md, "The row of a part"). The members `rowKey` and `copyRowKey` of a face
 * give them.
 *
 * - They are of one block and not of the mesh. Blocks can share a mesh although their rows have other keys, because the
 *   key of a copy's row isn't in the results from which the mesh is made.
 * - They go by the id of the placement. Its number wouldn't do: a part that two outputs give is drawn once, so the
 *   numbers of the bodies and of the placements differ.
 * - Wires have none, as nobody can ask for them. The members are those of a face. */

#include "ubertopo/proc/run/copy_row_keys.h"
#include "ubertopo/shape/draw/placed_mesh.h"

#include <span>
#include <string_view>

namespace ubertopo::dcc {

/** Doesn't change after it is made. */
class GeneratedRowKeys {
public:
  /** Of the parts that a block shows. @p bodies are in the order of the outputs, and @p copies is what the run found.
   *
   * If a placement is there more than once, the first key counts. An empty key is none, so it doesn't count. */
  GeneratedRowKeys(std::span<const shape::PlacedBody> bodies, const proc::CopyRowKeys &copies);

  /** The key of the part's own row: the text in the column `key` of its table. Empty if there is none. */
  std::string_view row_key(ident::PersistentId placement) const;
  /** The key of the row on which the copy stands that the part belongs to. Empty if there is none. */
  std::string_view copy_row_key(ident::PersistentId placement) const;

  /** How many placements have a key. */
  size_t size() const
  {
    return parts_.size();
  }
  /** An estimate of the memory. */
  int64_t bytes() const;

private:
  /** A placement with at least one key. */
  struct Part {
    ident::PersistentId placement;
    /** Places in texts_, or -1. */
    int row = -1, copy_row = -1;
  };
  std::string_view text(ident::PersistentId placement, int Part::*which) const;

  /** Going up by id, each id once. */
  proc::Vector<Part> parts_;
  /** Each different key once. */
  proc::Vector<proc::string> texts_;
};

} // namespace ubertopo::dcc
