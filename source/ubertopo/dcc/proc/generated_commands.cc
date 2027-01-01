#include "ubertopo/dcc/proc/generated_commands.h"

#include "ubertopo/dcc/proc/command_parts.h"
#include "ubertopo/dcc/proc/generated_block.h"
#include "ubertopo/dcc/proc/kind.h"

#include "coredcc/command/block_commands.h"
#include "coredcc/command/library_commands.h"
#include "coredcc/graph/commands.h"
#include "coredcc/graph/provider.h"
#include "coredcc/lib/block_list.h"
#include "coredcc/lib/pin.h"
#include "coredcc/scene/commands.h"

#include "litestl/util/alloc.h"

#include <span>
#include <utility>

namespace ubertopo::dcc {

namespace cd = coredcc;
using proc::string;
using proc::Vector;
using detail::command_slots;
using detail::generated_object;
using detail::needs_scene;
using detail::pointer_def;
using detail::refused;
using detail::run_sub;

namespace {

struct CreateGenerated {
  cd::LibraryRef lib;
  cd::CreatedBlocks created;

  cd::Status canRun(cd::Context &ctx) const
  {
    return ctx.library() ? cd::Status() : refused("there is no document open");
  }
  cd::Status exec(cd::Context &ctx)
  {
    cd::Library &l = *ctx.library();
    lib = l.ref();
    cd::Result<cd::BlockHandle> graph = cd::detail::blockOf(ctx, "graph");
    if (!graph.ok()) {
      return graph.status();
    }
    Generated *data = litestl::alloc::New<Generated>("ubertopo::dcc::Generated");
    const string name = ctx.inputs()->get("name")->asString();
    cd::Result<cd::BlockHandle> h = l.create(cd::TypeId::of(kGeneratedType), name.c_str(), data);
    if (!h.ok()) {
      litestl::alloc::Delete(data);
      return h.status();
    }
    created.add(l, *h);
    if (*graph) {
      CDCC_TRY(l.writeRef(data->refs.cell("graph"), l.get(*graph)->id()));
    }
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
  static cd::lbt::Struct<CreateGenerated> *defineBindings()
  {
    return command_slots<CreateGenerated>("ubertopo::dcc::CreateGenerated");
  }
};

struct NewGenerated : detail::CompositeCommand {
  cd::Status canRun(cd::Context &ctx) const
  {
    return needs_scene(ctx);
  }
  cd::Status exec(cd::Context &ctx)
  {
    const cd::PropertyBag &in = *ctx.inputs();
    const cd::PropValue name = *in.get("name");
    cd::Result<cd::PropertyBag> graph =
        run_sub(ctx, cd::kNewGraphCommand, {{"name", name}, {"kind", cd::PropValue::ofString(kProcKind)}});
    CDCC_TRY(graph.status());
    cd::Result<cd::PropertyBag> block =
        run_sub(ctx, kCreateGeneratedCommand, {{"name", name}, {"graph", *graph->get("graph")}});
    CDCC_TRY(block.status());
    cd::Result<cd::PropertyBag> object = run_sub(ctx, cd::kNewObjectCommand,
                                                 {{"name", name},
                                                  {"location", *in.get("location")},
                                                  {"parent", *in.get("parent")},
                                                  {"data", *block->get("block")},
                                                  {"select", *in.get("select")}});
    CDCC_TRY(object.status());
    CDCC_TRY(ctx.outputs()->set("graph", *graph->get("graph")));
    CDCC_TRY(ctx.outputs()->set("block", *block->get("block")));
    return ctx.outputs()->set("object", *object->get("object"));
  }
  static cd::lbt::Struct<NewGenerated> *defineBindings()
  {
    return command_slots<NewGenerated>("ubertopo::dcc::NewGenerated");
  }
};

struct CopyGenerated : detail::CompositeCommand {
  /* The object, its block, and the graph if there is one. */
  static cd::Result<Vector<cd::BlockHandle>> sources(cd::Context &ctx)
  {
    cd::Result<detail::GeneratedObject> from = generated_object(ctx);
    if (!from.ok()) {
      return from.status();
    }
    const cd::Library &lib = *ctx.library();
    Vector<cd::BlockHandle> out;
    out.append(from->object);
    out.append(from->data);
    if (used_graph(lib, from->block->graph()).live) {
      out.append(lib.find(from->block->graph()));
    }
    return out;
  }
  cd::Status canRun(cd::Context &ctx) const
  {
    return sources(ctx).status();
  }
  cd::Status exec(cd::Context &ctx)
  {
    cd::Result<Vector<cd::BlockHandle>> from = sources(ctx);
    if (!from.ok()) {
      return from.status();
    }
    cd::Library &lib = *ctx.library();
    /* References between blocks that are copied together point at the copies. */
    cd::Result<cd::PropertyBag> copied =
        run_sub(ctx, cd::kDuplicateBlockCommand,
                {{"blocks", cd::blockList(lib, std::span<const cd::BlockHandle>(from->data(), from->size()))}});
    CDCC_TRY(copied.status());
    cd::Result<Vector<cd::BlockId>> ids = cd::blockIdsOf(*copied->get("blocks"), "blocks");
    CDCC_TRY(ids.status());
    const auto pointer = [&](size_t i) { return cd::detail::pointerTo(lib, lib.find((*ids)[i])); };
    const cd::PropValue objects = cd::blockList(std::span<const cd::BlockId>(ids->data(), 1));
    CDCC_TRY(run_sub(ctx, cd::kLinkSceneCommand, {{"objects", objects}}).status());
    if (ctx.inputs()->get("select")->asBool()) {
      CDCC_TRY(run_sub(ctx, cd::kSelectSceneCommand, {{"objects", objects}}).status());
      CDCC_TRY(run_sub(ctx, cd::kSetSceneActiveCommand, {{"object", pointer(0)}}).status());
    }
    if (ids->size() > 2) {
      CDCC_TRY(ctx.outputs()->set("graph", pointer(2)));
    }
    CDCC_TRY(ctx.outputs()->set("block", pointer(1)));
    return ctx.outputs()->set("object", pointer(0));
  }
  static cd::lbt::Struct<CopyGenerated> *defineBindings()
  {
    return command_slots<CopyGenerated>("ubertopo::dcc::CopyGenerated");
  }
};

} // namespace

cd::Status register_generated_commands(cd::Runtime &rt)
{
  const cd::PropertyDef name =
      cd::PropertyDef::stringProp("name").defaultValue(cd::PropValue::ofString("Generated"));
  const cd::PropertyDef select = cd::PropertyDef::boolProp("select").defaultValue(cd::PropValue::ofBool(true));

  cd::CommandDef create(kCreateGeneratedCommand);
  create.uiName("Create Generated Block")
      .flags(cd::CommandFlags::Private)
      .input(name)
      .input(pointer_def("graph", cd::kGraphDefType).access(cd::PropAccess::Optional))
      .output(pointer_def("block", kGeneratedType));
  CDCC_TRY(cd::addNativeCommand<CreateGenerated>(rt, std::move(create)).status());

  cd::CommandDef add(kNewGeneratedCommand);
  add.uiName("Add Generated")
      .description("Adds an object that shows what a new procedural graph makes.")
      .input(name)
      .input(cd::PropertyDef::vecProp("location", 3)
                 .subtype(cd::PropSubtype::Distance)
                 .unit(cd::UnitFamily::Length)
                 .defaultValue(cd::PropValue::ofVec3(0, 0, 0)))
      .input(pointer_def("parent").access(cd::PropAccess::Optional | cd::PropAccess::NotRemembered))
      .input(select)
      .output(pointer_def("object"))
      .output(pointer_def("block", kGeneratedType))
      .output(pointer_def("graph", cd::kGraphDefType));
  CDCC_TRY(cd::addNativeCommand<NewGenerated>(rt, std::move(add)).status());

  cd::CommandDef copy(kCopyGeneratedCommand);
  copy.uiName("Copy Generated")
      .description("Copies an object together with the graph that makes it, so that each can be changed alone.")
      .input(pointer_def("object").access(cd::PropAccess::NotRemembered))
      .input(select)
      .output(pointer_def("object"))
      .output(pointer_def("block", kGeneratedType))
      .output(pointer_def("graph", cd::kGraphDefType).access(cd::PropAccess::Optional));
  return cd::addNativeCommand<CopyGenerated>(rt, std::move(copy)).status();
}

} // namespace ubertopo::dcc
