#pragma once

/* A block type with samples, for the tests of grids in the bridge (test_dcc_proc_grids). It is the least that a host
 * needs for a parameter of a grid type. The product's block for heights is `ubertopo.Heights`
 * (dcc/proc/height_block.h). */

#include "proc_spike_dcc.h"
#include "proc_steps.h"

#include "coredcc/lib/block_io.h"

namespace ubertopo::height_grids {

/* A sample of the grids that add_heights() makes: the same in every program and on every machine. */
inline double sample_at(int64_t row, int64_t column)
{
  return 100 + 0.25 * double((row * 7 + column * column) % 23);
}

struct HeightGrid {
  int32_t rows = 0, columns = 0;
  std::vector<double> heights; /* row by row */
  /* A new one for each new grid, also for one that is loaded. */
  proc::Hash128 stamp = dcc::next_stamp();

  /* To be called after every change. */
  void changed()
  {
    stamp = dcc::next_stamp();
  }
};
/* What the block has: a grid that can be replaced by another one. */
struct HeightBlock {
  std::unique_ptr<HeightGrid> grid = std::make_unique<HeightGrid>();
};
inline HeightBlock *new_height_block()
{
  return litestl::alloc::New<HeightBlock>("ut HeightBlock");
}
inline HeightBlock &height_block(const coredcc::Datablock &b)
{
  return *static_cast<HeightBlock *>(b.clientData());
}
inline constexpr const char *kHeightGrid = "ut.HeightGrid";

struct HeightGridProvider {
  void *data(const coredcc::Datablock &b) const
  {
    return height_block(b).grid.get();
  }
  void forEachRef(const coredcc::Datablock &, coredcc::RefVisitor &) const {}
  void destroy(const coredcc::Datablock &b)
  {
    litestl::alloc::Delete(&height_block(b));
  }
  coredcc::Status serialize(const coredcc::Datablock &b, coredcc::BlockWriter &out) const
  {
    const HeightGrid &g = *height_block(b).grid;
    out.bytes().i32(g.rows);
    out.bytes().i32(g.columns);
    out.bytes().values(std::span<const double>(g.heights));
    return coredcc::Status();
  }
  coredcc::Status deserialize(const coredcc::Datablock &, coredcc::BlockReader &in)
  {
    HeightBlock *block = new_height_block();
    in.setData(block);
    HeightGrid &g = *block->grid;
    g.rows = in.bytes().i32();
    g.columns = in.bytes().i32();
    /* the size first, so that a damaged file can't ask for more memory than it has bytes */
    if (proc::check_grid_size(g.rows, g.columns) != proc::ValueFault::Ok ||
        in.bytes().remaining() / sizeof(double) < size_t(int64_t(g.rows) * g.columns))
    {
      return coredcc::Status::error(coredcc::StatusCode::InvalidArgument, "the height grid's size is wrong");
    }
    g.heights.resize(size_t(g.rows) * size_t(g.columns));
    in.bytes().values(std::span<double>(g.heights));
    return in.bytes().status();
  }
  static coredcc::lbt::Struct<HeightGridProvider> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<HeightGridProvider>("ut::HeightGridProvider", sizeof(HeightGridProvider));
    BIND_STRUCT_METHOD(st, data, MARGS("block"));
    BIND_STRUCT_METHOD(st, forEachRef, MARGS("block", "visitor"));
    BIND_STRUCT_METHOD(st, destroy, MARGS("block"));
    BIND_STRUCT_METHOD(st, serialize, MARGS("block", "out"));
    BIND_STRUCT_METHOD(st, deserialize, MARGS("block", "in"));
    return st;
  }
};

inline proc::Hash128 height_content(const void *data)
{
  const HeightGrid &g = *static_cast<const HeightGrid *>(data);
  proc::Hasher128 h(ident::tag::ProcSnapshot);
  h.str(kHeightGrid).i32(g.rows).i32(g.columns);
  h.raw_bytes(g.heights.data(), g.heights.size() * sizeof(double));
  return h.finish();
}
inline proc::GridPtr read_heights(const void *data, proc::string &why)
{
  const HeightGrid &g = *static_cast<const HeightGrid *>(data);
  proc::Vector<double, 1> samples;
  samples.resize(g.heights.size());
  std::copy(g.heights.begin(), g.heights.end(), samples.data());
  return proc::Grid::make(g.rows, g.columns, std::move(samples), why);
}
/* A height grid as a value of the grid type @p type. */
inline dcc::ProcSnapshotKind height_kind(const char *type)
{
  dcc::ProcSnapshotKind kind;
  kind.type = type;
  kind.block = kHeightGrid;
  kind.content = height_content;
  kind.read_grid = read_heights;
  kind.stamp = [](const void *data) { return static_cast<const HeightGrid *>(data)->stamp; };
  return kind;
}

} // namespace ubertopo::height_grids

namespace {

namespace grids = ubertopo::height_grids;

/* The block type of a height grid. */
inline cd::Status register_height_grid(cd::Runtime &rt)
{
  CDCC_TRY((cd::registerImpl<cd::BlockProvider, grids::HeightGridProvider>(rt, "ut.HeightGrid#provider")));
  cd::Result<cd::Owned<cd::BlockProvider>> provider = cd::own<cd::BlockProvider>(
      rt, "ut.HeightGrid#provider", litestl::alloc::New<grids::HeightGridProvider>("ut HeightGridProvider"));
  CDCC_TRY(provider.status());
  cd::BlockTypeInfo info;
  info.name = grids::kHeightGrid;
  info.client = cd::ClientId::of(dcc::kClientName);
  info.dataStruct = cd::StructId::of(grids::kHeightGrid);
  info.payloadVersion = 1;
  return rt.ext<cd::BlockTypeRegistry>().add(info, std::move(provider).value()).status();
}

inline void fill_heights(grids::HeightGrid &grid, int rows, int columns)
{
  grid.rows = rows;
  grid.columns = columns;
  grid.heights.resize(size_t(rows) * size_t(columns));
  for (size_t i = 0; i < grid.heights.size(); i++) {
    grid.heights[i] = grids::sample_at(int64_t(i) / columns, int64_t(i) % columns);
  }
  grid.changed();
}
/* A new block of that size. */
inline cd::BlockHandle add_heights(Doc &d, int rows, int columns)
{
  grids::HeightBlock *block = grids::new_height_block();
  fill_heights(*block->grid, rows, columns);
  cd::Result<cd::BlockHandle> h = d.lib.create(cd::TypeId::of(grids::kHeightGrid), "samples", block);
  UT_CHECK(ok(h.status()));
  return *h;
}
inline grids::HeightGrid &heights_of(Doc &d, cd::BlockHandle h)
{
  return *grids::height_block(*d.lib.get(h)).grid;
}

} // namespace
