#include "ubertopo/dcc/proc/height_commands.h"

#include "ubertopo/dcc/proc/height_block.h"

#include "coredcc/command/block_commands.h"
#include "coredcc/command/executor.h"
#include "coredcc/lib/pin.h"
#include "coredcc/scene/capabilities.h"
#include "coredcc/scene/commands.h"

#include "litestl/binding/binding.h"
#include "litestl/util/alloc.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace ubertopo::dcc {

namespace cd = coredcc;
using Samples = proc::Vector<double, 1>;

namespace {

cd::Status refused(cd::StatusCode code, const std::string &why)
{
  return cd::Status::error(code, why.c_str());
}
cd::Status no_document()
{
  return refused(cd::StatusCode::FailedPrecondition, "there is no document open");
}

/* `rows`, `columns` and `values`, checked. @p out stays empty without `values`. */
cd::Status read_samples(const cd::PropertyBag &in, int64_t &rows, int64_t &columns, Samples &out)
{
  rows = in.get("rows")->asInt();
  columns = in.get("columns")->asInt();
  if (const proc::ValueFault fault = proc::check_grid_size(rows, columns); fault != proc::ValueFault::Ok) {
    return refused(cd::StatusCode::InvalidArgument, proc::grid_size_text(fault));
  }
  const std::span<const uint8_t> bytes = in.get("values")->tryBytes().value_or(std::span<const uint8_t>());
  const size_t count = size_t(rows * columns);
  if (bytes.empty()) {
    return cd::Status();
  }
  if (bytes.size() != count * sizeof(double)) {
    return refused(cd::StatusCode::InvalidArgument, "values has " + std::to_string(bytes.size()) +
                                                        " bytes, not 8 for each of " + std::to_string(rows) + " x " +
                                                        std::to_string(columns) + " samples");
  }
  out.reserve_exact(count);
  out.resize(count);
  std::memcpy(out.data(), bytes.data(), bytes.size());
  for (size_t i = 0; i < count; i++) {
    if (!std::isfinite(out[int(i)])) {
      return refused(cd::StatusCode::InvalidArgument, "the sample in row " + std::to_string(i / size_t(columns)) +
                                                          ", column " + std::to_string(i % size_t(columns)) +
                                                          " isn't a finite number");
    }
  }
  return cd::Status();
}

template <typename T> cd::lbt::Struct<T> *command_slots(const char *name)
{
  auto *st = new cd::lbt::Struct<T>(name, sizeof(T));
  BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
  BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
  BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
  BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
  BIND_STRUCT_METHOD(st, byteSize, MARGS());
  BIND_STRUCT_METHOD(st, discard, MARGS());
  return st;
}

struct NewHeights {
  cd::LibraryRef lib;
  cd::CreatedBlocks created;

  cd::Status canRun(cd::Context &ctx) const
  {
    return ctx.library() ? cd::Status() : no_document();
  }
  cd::Status exec(cd::Context &ctx)
  {
    cd::Library &l = *ctx.library();
    lib = l.ref();
    int64_t rows = 0, columns = 0;
    Samples samples;
    CDCC_TRY(read_samples(*ctx.inputs(), rows, columns, samples));
    if (samples.size() == 0) {
      samples.reserve_exact(size_t(rows * columns));
      samples.resize(size_t(rows * columns));
      std::fill(samples.begin(), samples.end(), 0.0);
    }
    proc::string why;
    proc::GridPtr grid = proc::Grid::make(rows, columns, std::move(samples), why);
    if (!grid) {
      return refused(cd::StatusCode::InvalidArgument, why.c_str());
    }
    Heights *data = litestl::alloc::New<Heights>("ubertopo::dcc::Heights");
    data->set_grid(std::move(grid));
    const proc::string name = ctx.inputs()->get("name")->asString();
    cd::Result<cd::BlockHandle> h = l.create(cd::TypeId::of(kHeightsType), name.c_str(), data);
    if (!h.ok()) {
      litestl::alloc::Delete(data);
      return h.status();
    }
    created.add(l, *h);
    return ctx.outputs()->set("block", cd::detail::pointerTo(l, *h));
  }
  void undo(cd::Context &ctx)
  {
    created.undo(*ctx.library());
  }
  cd::Status redo(cd::Context &ctx)
  {
    return created.redo(*ctx.library());
  }
  uint64_t byteSize() const
  {
    return sizeof(*this) + created.byteSize();
  }
  void discard()
  {
    if (cd::Library *l = lib.get()) {
      created.discard(*l);
    }
  }
  static cd::lbt::Struct<NewHeights> *defineBindings()
  {
    return command_slots<NewHeights>("ubertopo::dcc::NewHeights");
  }
};

/* One undo step, or none when the rectangle has these samples already, to the last bit. The block then keeps its grid,
 * and nothing that was made from it is stale. */
struct SetHeights {
  cd::BlockId block;
  int64_t row = 0, column = 0, rows = 0, columns = 0;
  /* What was in the rectangle before, or after an undo what comes back with a redo. */
  Samples other;

  cd::Status canRun(cd::Context &ctx) const
  {
    if (!ctx.library()) {
      return no_document();
    }
    cd::Result<cd::BlockHandle> h = cd::detail::blockOf(ctx, "block");
    CDCC_TRY(h.status());
    return heights_of(*ctx.library(), *h) ?
               cd::Status() :
               refused(cd::StatusCode::FailedPrecondition, "block: it isn't an ubertopo.Heights");
  }
  cd::Status exec(cd::Context &ctx)
  {
    CDCC_TRY(canRun(ctx));
    const cd::PropertyBag &in = *ctx.inputs();
    const cd::BlockHandle h = *cd::detail::blockOf(ctx, "block");
    const proc::Grid &grid = *heights_of(*ctx.library(), h)->grid();
    row = in.get("row")->asInt();
    column = in.get("column")->asInt();
    CDCC_TRY(read_samples(in, rows, columns, other));
    if (other.size() == 0) {
      return refused(cd::StatusCode::InvalidArgument, "no samples are given");
    }
    if (row < 0 || column < 0 || row > grid.rows() - rows || column > grid.columns() - columns) {
      return refused(cd::StatusCode::InvalidArgument, std::to_string(rows) + " x " + std::to_string(columns) +
                                                          " samples from row " + std::to_string(row) + ", column " +
                                                          std::to_string(column) + " on don't fit into the grid of " +
                                                          std::to_string(grid.rows()) + " x " +
                                                          std::to_string(grid.columns()));
    }
    block = ctx.library()->get(h)->id();
    if (is_there(grid)) {
      ctx.setChangedNothing(true);
      return cd::Status();
    }
    return swap(ctx);
  }
  void undo(cd::Context &ctx)
  {
    swap(ctx).ignore(); /* the block is as exec left it */
  }
  cd::Status redo(cd::Context &ctx)
  {
    return swap(ctx);
  }
  uint64_t byteSize() const
  {
    return sizeof(*this) + other.size() * sizeof(double);
  }
  void discard() {}
  static cd::lbt::Struct<SetHeights> *defineBindings()
  {
    return command_slots<SetHeights>("ubertopo::dcc::SetHeights");
  }

private:
  /* Whether the rectangle of `grid` has the samples of `other`, compared as bits. */
  bool is_there(const proc::Grid &grid) const
  {
    for (int64_t j = 0; j < rows; j++) {
      const double *in_grid = grid.samples().data() + (row + j) * grid.columns() + column;
      if (std::memcmp(in_grid, other.data() + j * columns, size_t(columns) * sizeof(double)) != 0) {
        return false;
      }
    }
    return true;
  }
  /* A new grid, with `other` in the rectangle. `other` gets what was there. */
  cd::Status swap(cd::Context &ctx)
  {
    const cd::BlockHandle h = ctx.library()->find(block);
    Heights *data = heights_of(*ctx.library(), h);
    if (!data) {
      return refused(cd::StatusCode::NotFound, "ubertopo.heights.set: the block is gone");
    }
    const proc::Grid &old = *data->grid();
    Samples next, before;
    next.reserve_exact(old.samples().size());
    next.resize(old.samples().size());
    std::memcpy(next.data(), old.samples().data(), old.samples().size() * sizeof(double));
    before.reserve_exact(other.size());
    before.resize(other.size());
    for (int64_t j = 0; j < rows; j++) {
      double *in_grid = next.data() + (row + j) * old.columns() + column;
      const size_t bytes = size_t(columns) * sizeof(double);
      std::memcpy(before.data() + j * columns, in_grid, bytes);
      std::memcpy(in_grid, other.data() + j * columns, bytes);
    }
    proc::string why;
    proc::GridPtr grid = proc::Grid::make(old.rows(), old.columns(), std::move(next), why);
    if (!grid) {
      return refused(cd::StatusCode::Internal, why.c_str());
    }
    data->set_grid(std::move(grid));
    other = std::move(before);
    return cd::invalidateData(ctx, h, cd::InvalidateKinds::Attributes);
  }
};

cd::PropertyDef size_def(const char *name, int64_t least)
{
  return cd::PropertyDef::intProp(name)
      .range(least, proc::kMaxGridSamples)
      .defaultValue(cd::PropValue::ofInt(least))
      .access(cd::PropAccess::NotRemembered);
}
cd::PropertyDef values_def(cd::PropAccess access)
{
  return cd::PropertyDef::bytesProp("values")
      .description("The samples in metres, row by row from the south-west corner, as f64 little-endian.")
      .access(access);
}

} // namespace

cd::Status register_height_commands(cd::Runtime &rt)
{
  const auto pointer = [] { return cd::PropertyDef::pointerProp("block", cd::StructId::of(kHeightsType)); };
  cd::CommandDef create(kNewHeightsCommand);
  create.uiName("New Heights")
      .description("Makes a block with height samples, for the op terrain.grid. Without values all of them are 0.")
      .input(cd::PropertyDef::stringProp("name").defaultValue(cd::PropValue::ofString("Heights")))
      .input(size_def("rows", 1))
      .input(size_def("columns", 1))
      .input(values_def(cd::PropAccess::NotRemembered | cd::PropAccess::Optional))
      .output(pointer());
  CDCC_TRY(cd::addNativeCommand<NewHeights>(rt, std::move(create)).status());

  cd::CommandDef set(kSetHeightsCommand);
  set.uiName("Set Heights")
      .description("Writes a rectangle of samples into a block with heights. Its size stays. When the samples are "
                   "there already, it adds no undo step.")
      .input(pointer().access(cd::PropAccess::NotRemembered))
      .input(size_def("row", 0))
      .input(size_def("column", 0))
      .input(size_def("rows", 1))
      .input(size_def("columns", 1))
      .input(values_def(cd::PropAccess::NotRemembered));
  return cd::addNativeCommand<SetHeights>(rt, std::move(set)).status();
}

} // namespace ubertopo::dcc
