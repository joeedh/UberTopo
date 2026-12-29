#pragma once

/* What a run says about copied parts with RunOptions::copy_row_keys (docs/plans/2026-12-29-clicked-rows.md). */

#include "ubertopo/proc/value/value.h"

namespace ubertopo::proc {

/** For the copies in the outputs of a run: the key of the row on which each copied part stands, such as `yard`. The
 * key is what the string column `key` had when the op got the table with the row.
 *
 * - The id is that of the part in the output. The one in the column `copy_of` isn't enough, because two ops can get
 *   one row with two keys.
 * - A part of a copy that was copied again has the row of the last copying, like `copy_of`.
 * - A part isn't here if its row has no key or an empty one, or if no op of this run made it. A part from the state of
 *   an earlier run can be such a part. */
struct CopyRowKeys {
  struct Part {
    PersistentId id;
    /** Its place in texts. */
    int text = 0;
  };
  /** Going up by id, each id once. */
  Vector<Part> parts;
  /** Each different key once. */
  Vector<string> texts;

  /** The key for the part @p id, or null if there is none. */
  const string *find(PersistentId id) const;
};

} // namespace ubertopo::proc
