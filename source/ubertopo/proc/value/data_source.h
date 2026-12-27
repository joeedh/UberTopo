#pragma once

/* Where a run gets the grids that its values text only names (PD-012;
 * docs/plans/2026-12-23-evaluator-core/grids.md). A saved run is a graph text, a values text and a folder
 * with a file for each large grid. */

#include "ubertopo/proc/value/grid.h"

namespace ubertopo::proc {

/** What RunOptions::data points to. The runner asks for a grid when it calls an op that has it, once for
 * each hash in a run, and compares the hash and the size of what it gets. */
class DataSource {
public:
  virtual ~DataSource() = default;
  /** The grid with that hash. Null, with a reason, if there is none. */
  virtual GridPtr find(Hash128 hash, string &why) const = 0;
};

/** Grids that the program has. For one thread, as the grids are shared. */
class MemoryData : public DataSource {
public:
  /** @p grid isn't null. */
  void add(const GridPtr &grid)
  {
    grids_.add_overwrite(grid->hash(), grid);
  }
  void clear()
  {
    grids_ = {};
  }
  size_t size() const
  {
    return grids_.size();
  }
  GridPtr find(Hash128 hash, string &why) const override;

private:
  litestl::util::Map<Hash128, GridPtr> grids_;
};

/** The files of a folder, read again each time. */
class FolderData : public DataSource {
public:
  explicit FolderData(string folder) : folder_(std::move(folder)) {}
  /** Reads HASH.grid. The name follows from the hash alone, so a text can't name another file. */
  GridPtr find(Hash128 hash, string &why) const override;

private:
  string folder_;
};

/** Writes HASH.grid in a folder that exists, over a file with that name. False, with a reason, if that
 * fails; a file that was written in part is removed. The bytes are the same on every platform:
 *
 *   ubertopo-grid 1
 *   size ROWS COLUMNS
 *
 * and then the samples row by row, 8 bytes each, little-endian, with nothing after them. Both lines end
 * with a newline. */
bool write_grid(const string &folder, const Grid &grid, string &why);

} // namespace ubertopo::proc
