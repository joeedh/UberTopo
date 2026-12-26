#include "ubertopo/dcc/proc/height_block.h"

#include "ubertopo/dcc/complex_block.h"
#include "ubertopo/gen/terrain/terrain.h"

#include "coredcc/api/struct.h"
#include "coredcc/base/iface/owned.h"
#include "coredcc/base/iface/registry.h"
#include "coredcc/lib/block_io.h"
#include "coredcc/lib/registry.h"

#include "litestl/util/alloc.h"

#include <bit>
#include <span>

namespace ubertopo::dcc {

namespace cd = coredcc;
using proc::GridPtr;
using proc::string;
using Samples = proc::Vector<double, 1>;

Heights::Heights() : stamp_(next_stamp())
{
  string why;
  grid_ = proc::Grid::make(0, 0, Samples(), why);
}

void Heights::set_grid(GridPtr grid)
{
  grid_ = std::move(grid);
  stamp_ = next_stamp();
}

cd::lbt::Struct<Heights> *Heights::defineBindings()
{
  return new cd::lbt::Struct<Heights>("ubertopo::dcc::Heights", sizeof(Heights));
}

Heights *heights_of(const cd::Library &lib, cd::BlockHandle h)
{
  const cd::Datablock *b = lib.get(h);
  const bool is = b && b->type() == cd::TypeId::of(kHeightsType) && b->state() == cd::BlockState::Live;
  return is ? static_cast<Heights *>(b->clientData()) : nullptr;
}

UsedHeights used_heights(const cd::Library &lib, cd::BlockId id)
{
  const Heights *found = heights_of(lib, lib.find(id));
  return UsedHeights{id, found ? found->stamp() : proc::Hash128()};
}

ProcSnapshotKind heights_kind()
{
  ProcSnapshotKind kind;
  kind.type = terrain::kHeightGridType;
  kind.block = kHeightsType;
  kind.content = [](const void *data) { return static_cast<const Heights *>(data)->grid()->hash(); };
  kind.read_grid = [](const void *data, string &) { return static_cast<const Heights *>(data)->grid(); };
  kind.stamp = [](const void *data) { return static_cast<const Heights *>(data)->stamp(); };
  return kind;
}

namespace {

/* The payload, version 1: the rows and the columns as int32, then the samples, row by row. */
struct HeightsProvider {
  static Heights *of(const cd::Datablock &b)
  {
    return static_cast<Heights *>(b.clientData());
  }
  void *data(const cd::Datablock &b) const
  {
    return b.clientData();
  }
  void forEachRef(const cd::Datablock &, cd::RefVisitor &) const {}
  void destroy(const cd::Datablock &b)
  {
    litestl::alloc::Delete(of(b));
  }
  cd::Status serialize(const cd::Datablock &b, cd::BlockWriter &out) const
  {
    const proc::Grid &g = *of(b)->grid();
    out.bytes().i32(g.rows());
    out.bytes().i32(g.columns());
    out.bytes().values(std::span<const double>(g.samples().data(), g.samples().size()));
    return cd::Status();
  }
  static cd::Result<GridPtr> read(cd::BlockReader &in)
  {
    const int32_t rows = in.bytes().i32(), columns = in.bytes().i32();
    CDCC_TRY(in.bytes().ok() ? cd::Status() : in.finished());
    const auto wrong = [](const char *why) {
      return cd::Status::error(cd::StatusCode::InvalidArgument, string("ubertopo.Heights: ") + why);
    };
    if (const proc::ValueFault fault = proc::check_grid_size(rows, columns); fault != proc::ValueFault::Ok) {
      return wrong(proc::grid_size_text(fault));
    }
    /* before the memory for them is taken */
    const size_t count = size_t(rows) * size_t(columns);
    if (in.bytes().remaining() / sizeof(double) < count) {
      return wrong("there are fewer samples than rows times columns");
    }
    if (!in.charge(count * sizeof(double))) {
      return in.finished();
    }
    Samples samples;
    samples.reserve_exact(count);
    samples.resize(count);
    in.bytes().values(std::span<double>(samples.data(), count));
    string why;
    GridPtr grid = proc::Grid::make(rows, columns, std::move(samples), why);
    if (!grid) {
      return wrong(why.c_str());
    }
    return grid;
  }
  cd::Status deserialize(const cd::Datablock &, cd::BlockReader &in)
  {
    cd::Result<GridPtr> grid = read(in);
    CDCC_TRY(grid.status());
    Heights *made = litestl::alloc::New<Heights>("ubertopo::dcc::Heights");
    made->set_grid(std::move(*grid));
    in.setData(made);
    return cd::Status();
  }
  cd::Status assign(const cd::Datablock &b, cd::BlockReader &in)
  {
    if (!of(b)) {
      return cd::Status::error(cd::StatusCode::FailedPrecondition, "ubertopo.Heights: a block without data");
    }
    cd::Result<GridPtr> grid = read(in);
    CDCC_TRY(grid.status());
    CDCC_TRY(in.finished());
    of(b)->set_grid(std::move(*grid));
    return cd::Status();
  }
  /* The copy has the same grid until one of the two gets another. */
  cd::Status duplicate(const cd::Datablock &src, cd::BlockCopy &out)
  {
    Heights *made = litestl::alloc::New<Heights>("ubertopo::dcc::Heights");
    made->set_grid(of(src)->grid());
    out.setData(made);
    return cd::Status();
  }
  /* Any id will do: nothing outside the document knows it. */
  cd::BlockId rekey(const cd::Datablock &imported, const cd::RekeyContext &context) const
  {
    cd::BlockId id;
    do {
      id = cd::BlockId{imported.id().client, context.library().runtime().newLocalId()};
    } while (!context.isFree(id));
    return id;
  }
  uint64_t byteSize(const cd::Datablock &b) const
  {
    return of(b) ? sizeof(Heights) + uint64_t(of(b)->grid()->bytes()) : 0;
  }
  static cd::lbt::Struct<HeightsProvider> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<HeightsProvider>("ubertopo::dcc::HeightsProvider", sizeof(HeightsProvider));
    BIND_STRUCT_METHOD(st, data, MARGS("block"));
    BIND_STRUCT_METHOD(st, forEachRef, MARGS("block", "visitor"));
    BIND_STRUCT_METHOD(st, destroy, MARGS("block"));
    BIND_STRUCT_METHOD(st, serialize, MARGS("block", "out"));
    BIND_STRUCT_METHOD(st, deserialize, MARGS("block", "in"));
    BIND_STRUCT_METHOD(st, assign, MARGS("block", "in"));
    BIND_STRUCT_METHOD(st, duplicate, MARGS("src", "out"));
    BIND_STRUCT_METHOD(st, rekey, MARGS("imported", "context"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS("block"));
    return st;
  }
};

/* A member that only reads the grid. */
void add_reader(cd::ApiStruct &s, cd::PropertyDef def, const char *text, cd::PropValue (*get)(const proc::Grid &))
{
  cd::ValueAccessor a;
  a.get = [get](const cd::PointerRef &self, cd::Context &) {
    return get(*static_cast<const Heights *>(self.data)->grid());
  };
  s.add(std::move(def).access(cd::PropAccess::ReadOnly).description(text), std::move(a));
}

cd::ApiStruct heights_struct()
{
  static_assert(std::endian::native == std::endian::little, "`values` gives its numbers as little-endian");
  cd::ApiStruct s(kHeightsType);
  s.uiName("Heights").description("Height samples in metres, on a square grid, for the op terrain.grid.");
  cd::ValueAccessor name;
  name.get = [](const cd::PointerRef &self, cd::Context &ctx) {
    return cd::PropValue::ofString(ctx.library()->get(ctx.library()->find(self.owner.block))->name().c_str());
  };
  name.set = [](const cd::PointerRef &self, cd::Context &ctx, const cd::PropValue &v) {
    return ctx.library()->rename(ctx.library()->find(self.owner.block), v.asString().c_str());
  };
  s.add(cd::PropertyDef::stringProp("name").maxLength(64).uiName("Name"), std::move(name));
  add_reader(s, cd::PropertyDef::intProp("rows"), "How many rows there are, from south to north.",
             [](const proc::Grid &g) { return cd::PropValue::ofInt(g.rows()); });
  add_reader(s, cd::PropertyDef::intProp("columns"), "How many columns there are, from west to east.",
             [](const proc::Grid &g) { return cd::PropValue::ofInt(g.columns()); });
  add_reader(
      s, cd::PropertyDef::bytesProp("values"),
      "The samples, row by row from the south-west corner, as f64 little-endian. Empty if they are more than the "
      "64 MiB that a value can have. The command ubertopo.heights.set changes them.",
      [](const proc::Grid &g) {
        const std::span<const double> all(g.samples().data(), g.samples().size());
        if (all.size_bytes() > cd::kBytesMaxSize) {
          return cd::PropValue::ofBytes({});
        }
        return cd::PropValue::ofBytes({reinterpret_cast<const uint8_t *>(all.data()), all.size_bytes()});
      });
  return s;
}

} // namespace

cd::Status register_heights(cd::Runtime &rt)
{
  const char *impl = "ubertopo.Heights#provider";
  CDCC_TRY((cd::registerImpl<cd::BlockProvider, HeightsProvider>(rt, impl)));
  auto provider =
      cd::own<cd::BlockProvider>(rt, impl, litestl::alloc::New<HeightsProvider>("ubertopo::dcc::HeightsProvider"));
  CDCC_TRY(provider.status());
  cd::BlockTypeInfo info;
  info.name = kHeightsType;
  info.client = cd::ClientId::of(kClientName);
  info.dataStruct = cd::StructId::of(kHeightsType);
  info.payloadVersion = 1;
  info.storage = cd::BlockStorage::Payload;
  CDCC_TRY(rt.ext<cd::BlockTypeRegistry>().add(info, std::move(provider).value()).status());
  return rt.ext<cd::ApiRegistry>().add(heights_struct()).status();
}

} // namespace ubertopo::dcc
