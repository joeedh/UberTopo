#pragma once

/* The value type `water`: the lakes and rivers on one tile of ground (docs/plans/2026-12-30-water.md; what is built:
 * the files stage-1-lakes.md, stage-2-body.md and stage-3-rivers.md in the folder 2026-12-30-water beside it). It is a
 * run part: no coredcc (DEC-027).
 *
 * A water has the samples of its terrain, each with the height of the water's surface, and a grid that is kFine times
 * as fine. Each node of the fine grid is dry or belongs to one lake or river. A node is wet if the smooth surface of the
 * ground lies below that of the water there, and if the water can get to it from the place where the lake begins, or
 * from the line of the river, along the lines of the fine grid.
 *
 * The space, the units and the order of rows are those of terrain.h. */

#include "ubertopo/gen/terrain/terrain.h"

namespace ubertopo::water {

using litestl::hash::Hash128;
using litestl::util::string;
using litestl::util::Vector;

inline constexpr const char *kWaterType = "water";
/** Gaps of the fine grid in each gap between two samples. */
inline constexpr int kFine = 4;
/** The largest number of samples of a terrain that can have water. The fine grid has 16 times as many nodes, and to
 * fill lakes takes about 300 MB for this many samples. */
inline constexpr int64_t kMostSamples = int64_t(1) << 21;
/** The largest number of lakes and rivers in one water. */
inline constexpr int kMostSources = 65000;
/** Lakes with different levels need this many gaps of the fine grid between their nearest wet nodes, along x or along y.
 * The cells of a lake's body reach 2 gaps beyond its wet nodes, and at a corner that is filled up 3 (body_cells.h). With 7
 * there is a free node between two bodies in every arrangement, if water.body has steps = 4. */
inline constexpr int kLeastGap = 7;
/** The least gap between two rivers, or between a river and a lake that another river flows into. Both waters have
 * falling surfaces, which Water::surface() gives. Each water's body needs samples up to 11 gaps beyond its wet nodes,
 * so each water needs that many samples of its own on its side. */
inline constexpr int kLeastRiverGap = 24;

/** What the water comes from. */
enum class WaterKind : uint8_t { Lake = 0, River = 1 };

struct WaterSource {
  /** The element that water.lake made for the row, or that water.river made. */
  proc::PersistentId id;
  /** The text of the row's `key`, for messages. The text may be empty, and a river's text always is. */
  string key;
  WaterKind kind = WaterKind::Lake;
  /** The height of a lake's surface, in metres. A river has 0 here. */
  double level = 0;
};

/** The value. Only water.lake, water.river and the reader of saved values make one. */
class Water : public proc::Object {
public:
  Water(curves::Heightfield surface, int margin, Hash128 ground, Vector<WaterSource> sources, Vector<uint16_t> marks)
      : surface_(std::move(surface)), margin_(margin), ground_(ground), sources_(std::move(sources)),
        marks_(std::move(marks))
  {
  }

  /** The height of the water at each sample of the terrain, in steps. A dry sample has the level of the nearest wet node
   * of the fine grid. Without any water all heights are 0.
   *
   * With one level this is a level plane. With several, the smooth surface through the samples bends on the land between
   * two lakes, and a little of that reaches into a lake that is less than two samples from another one. So the surface
   * of a lake is WaterSource::level and not this.
   *
   * For a river, and for a lake that a river flows into, the water's surface is surface() (joined.h). All samples up to
   * four gaps between samples from such a water have its height, even if a lake with one level is nearer. */
  const curves::Heightfield &surface() const
  {
    return surface_;
  }
  int rows() const
  {
    return int(surface_.ny);
  }
  int columns() const
  {
    return int(surface_.nx);
  }
  int margin() const
  {
    return margin_;
  }
  /** The hash of the terrain (ground_hash()). The shore means nothing on another ground. */
  Hash128 ground() const
  {
    return ground_;
  }
  const Vector<WaterSource> &sources() const
  {
    return sources_;
  }

  /** The nodes of the fine grid. Node (kFine r, kFine c) is the sample (r, c). */
  int fine_rows() const
  {
    return (rows() - 1) * kFine + 1;
  }
  int fine_columns() const
  {
    return (columns() - 1) * kFine + 1;
  }
  /** 0 for a dry node, and n for one of sources()[n - 1]. */
  int node(int row, int column) const
  {
    return marks_[row * fine_columns() + column];
  }
  /** The same for the cell of the fine grid whose south-western corner is that node. A cell is wet if one of its corners
   * is. If they belong to two lakes, which then have one level, the cell has the first of the corners in the order
   * south-west, south-east, north-west, north-east. */
  int cell(int row, int column) const;
  /** All nodes, row by row. */
  const Vector<uint16_t> &marks() const
  {
    return marks_;
  }

private:
  curves::Heightfield surface_;
  int margin_ = 0;
  Hash128 ground_;
  Vector<WaterSource> sources_;
  Vector<uint16_t> marks_;
};

/** What tells one terrain from another. */
Hash128 ground_hash(const terrain::Terrain &terrain);

/** The sources have ids. */
proc::TypeFns water_fns();

} // namespace ubertopo::water
