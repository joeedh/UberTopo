#include "ubertopo/dcc/proc/generated_block.h"

#include "ubertopo/dcc/complex_block.h"
#include "ubertopo/dcc/proc/generated_faces.h"

#include "coredcc/api/struct.h"
#include "coredcc/base/iface/owned.h"
#include "coredcc/base/iface/registry.h"
#include "coredcc/graph/provider.h"
#include "coredcc/lib/registry.h"
#include "coredcc/scene/object.h"

#include "litestl/util/alloc.h"

#include <algorithm>
#include <cstring>

namespace ubertopo::dcc {

namespace cd = coredcc;
using proc::string;
using proc::Vector;

const char *generated_state_name(GeneratedState state)
{
  static const char *const names[] = {"NotRun", "NoGraph", "Failed", "Stale", "Ready"};
  return names[int(state)];
}

/* ---- the state ---- */

UsedGraph used_graph(const cd::Library &lib, cd::BlockId id)
{
  UsedGraph out;
  out.id = id;
  const cd::BlockHandle h = lib.find(id);
  const cd::Datablock *block = lib.get(h);
  const cd::GraphDef *def = block && block->state() == cd::BlockState::Live ? cd::graphDefOf(lib, h) : nullptr;
  if (def) {
    out.live = true;
    out.serial = def->serial();
    out.content = def->contentVersion();
  }
  return out;
}

const Generated *generated_of(const cd::Library &lib, cd::BlockHandle h)
{
  const cd::Datablock *b = lib.get(h);
  const bool is = b && b->type() == cd::TypeId::of(kGeneratedType) && b->state() == cd::BlockState::Live;
  return is ? static_cast<const Generated *>(b->clientData()) : nullptr;
}

GeneratedState generated_state(const cd::Library &lib, const Generated &block)
{
  if (!block.shown) {
    return GeneratedState::NotRun;
  }
  const GeneratedOutput &s = *block.shown;
  bool same = s.graph == block.graph() && s.output == block.output;
  for (const UsedGraph &u : s.used) {
    same = same && u == used_graph(lib, u.id);
  }
  for (const UsedHeights &u : s.heights) {
    same = same && u == used_heights(lib, u.id);
  }
  return same ? s.state : GeneratedState::Stale;
}

ProcError generated_error(const cd::Library &lib, const Generated &block)
{
  ProcError out = block.shown ? block.shown->error : ProcError();
  if (const cd::Datablock *graph = lib.get(lib.find(out.block))) {
    out.graph = graph->name();
  }
  return out;
}

/* ---- the data ---- */

cd::BlockId Generated::graph() const
{
  const cd::RefCell *cell = refs.find("graph");
  return cell ? cell->target : cd::BlockId();
}

cd::Box3d Generated::localBounds() const
{
  cd::Box3d box;
  if (shown && shown->mesh && shown->mesh->vertex_count() > 0) {
    const shape::PlacedMesh &m = *shown->mesh;
    box.include(m.lo[0], m.lo[1], m.lo[2]);
    box.include(m.hi[0], m.hi[1], m.hi[2]);
  }
  if (shown && shown->wires) {
    const cd::Box3d &w = shown->wires->bounds();
    box.include(w.min[0], w.min[1], w.min[2]);
    box.include(w.max[0], w.max[1], w.max[2]);
  }
  return box;
}

void Generated::pick(const cd::PickQuery &query, cd::PickSink &sink) const
{
  if (shown && shown->picking) {
    shown->picking->pick(query, sink);
  }
  /* after the faces, so that nothing is spent on the wires behind them */
  if (shown && shown->wires) {
    shown->wires->pick(query, sink);
  }
}

Vector<int32_t> Generated::elementsInRegion(const cd::RegionQuery &query, cd::ElementDomain domain) const
{
  if (domain == cd::ElementDomain::Face && shown && shown->picking) {
    return shown->picking->faces_in(query);
  }
  if (domain == cd::ElementDomain::Instance && shown && shown->wires) {
    return shown->wires->in_region(query);
  }
  return {};
}

cd::Status Generated::fill(cd::GeometrySink &sink) const
{
  if (!shown || !shown->mesh) {
    return sink.begin(0, 0);
  }
  const shape::PlacedMesh &m = *shown->mesh;
  const uint32_t vertices = m.vertex_count(), indices = uint32_t(m.indices.size());
  CDCC_TRY(sink.begin(vertices, indices));
  sink.setSkipped(m.skipped);
  if (vertices == 0) {
    return cd::Status();
  }
  CDCC_TRY(sink.writePositions(0, std::span<const float>(m.positions.data(), m.positions.size())));
  CDCC_TRY(sink.writeIndices(0, std::span<const uint32_t>(m.indices.data(), m.indices.size())));
  /* an empty span is a run that the sink refused; it remembers why */
  const auto refused = [] { return cd::Status::error(cd::StatusCode::Internal, "ubertopo.Generated: a refused run"); };
  const std::span<uint32_t> materials = sink.materialsOut(0, indices / 3);
  if (materials.empty()) {
    return refused();
  }
  for (size_t p = 0; p < m.parts.size(); p++) {
    std::fill(materials.begin() + m.parts[p].first_index / 3, materials.begin() + m.index_end(p) / 3,
              m.parts[p].material);
  }
  for (int a = 0; a < sink.attributeCount(); a++) {
    const cd::GeometryName name = cd::parseGeometryName(sink.attributeName(a));
    const bool normal = name.role == cd::GeometryRole::Normal && name.set.empty();
    if (!normal && name.role != cd::GeometryRole::Face) {
      continue; /* coredcc fills it */
    }
    const std::span<float> out = sink.attributeOut(a, 0, vertices);
    if (out.empty()) {
      return refused();
    }
    if (normal) {
      std::copy(m.normals.begin(), m.normals.end(), out.begin());
      continue;
    }
    for (size_t p = 0; p < m.parts.size(); p++) {
      std::fill(out.begin() + m.parts[p].first_vertex, out.begin() + m.vertex_end(p), float(m.parts[p].face));
    }
  }
  return cd::Status();
}

void Generated::materialNames(cd::MaterialNames &out) const
{
  if (shown && shown->mesh) {
    for (const string &name : shown->mesh->materials) {
      out.add(std::string_view(name.c_str(), name.size())).ignore(); /* coredcc reports it */
    }
  }
}

cd::Status Generated::readInstances(cd::InstanceList &out) const
{
  if (shown && shown->wires) {
    shown->wires->read(out);
  }
  return cd::Status();
}

cd::Status Generated::fillPrototype(int32_t prototype, cd::GeometrySink &sink) const
{
  if (!shown || !shown->wires) {
    return cd::Status::error(cd::StatusCode::OutOfRange, "ubertopo.Generated: the block shows no wires");
  }
  return shown->wires->fill(prototype, sink);
}

cd::Hash128 Generated::instanceKey(int32_t place) const
{
  return shown && shown->wires ? shown->wires->key(place) : cd::Hash128();
}

cd::lbt::Struct<Generated> *Generated::defineBindings()
{
  auto *st = new cd::lbt::Struct<Generated>("ubertopo::dcc::Generated", sizeof(Generated));
  BIND_STRUCT_METHOD(st, localBounds, MARGS());
  BIND_STRUCT_METHOD(st, domains, MARGS());
  BIND_STRUCT_METHOD(st, closestElements, MARGS("query", "sink"));
  BIND_STRUCT_METHOD(st, pick, MARGS("query", "sink"));
  BIND_STRUCT_METHOD(st, elementsInRegion, MARGS("query", "domain"));
  BIND_STRUCT_METHOD(st, invalidate, MARGS("kinds"));
  BIND_STRUCT_METHOD(st, version, MARGS());
  BIND_STRUCT_METHOD(st, fill, MARGS("sink"));
  BIND_STRUCT_METHOD(st, materialNames, MARGS("out"));
  BIND_STRUCT_METHOD(st, instancesVersion, MARGS());
  BIND_STRUCT_METHOD(st, readInstances, MARGS("out"));
  BIND_STRUCT_METHOD(st, fillPrototype, MARGS("prototype", "sink"));
  BIND_STRUCT_METHOD(st, instanceKey, MARGS("place"));
  return st;
}

/* ---- saving ---- */

namespace {

cd::PropertyDef graph_def()
{
  return cd::PropertyDef::pointerProp("graph", cd::StructId::of(cd::kGraphDefType))
      .access(cd::PropAccess::Optional)
      .uiName("Graph")
      .description("The procedural graph that makes what is shown.");
}
cd::PropertyDef output_def()
{
  return cd::PropertyDef::stringProp("output")
      .defaultValue(cd::PropValue::ofString(""))
      .uiName("Output")
      .description("The output of the graph that is shown. Empty shows all that can be drawn; `outputs` lists them.");
}

/* The writer and the reader take the graph from Generated::refs. */
cd::PropertyBag bag_of(const Generated *g)
{
  cd::PropertyBag bag;
  CDCC_CHECK(bag.add(output_def()).ok() && bag.add(graph_def()).ok(), "ubertopo.Generated: the members' defs");
  if (g) {
    CDCC_CHECK(bag.set("output", cd::PropValue::ofString(g->output.c_str())).ok(), "ubertopo.Generated: output");
  }
  return bag;
}

void read(cd::BlockReader &in, Generated &out)
{
  cd::PropertyBag bag = bag_of(nullptr);
  in.bag(bag, out.refs, out.unread);
  out.output = bag.get("output")->asString();
}

struct GeneratedProvider {
  static Generated *of(const cd::Datablock &b)
  {
    return static_cast<Generated *>(b.clientData());
  }
  void *data(const cd::Datablock &b) const
  {
    return b.clientData();
  }
  void forEachRef(const cd::Datablock &b, cd::RefVisitor &v) const
  {
    if (Generated *g = of(b)) {
      g->refs.forEachRef(v);
      for (cd::BlockEntry &e : g->unread) {
        for (cd::RefCell &cell : e.refs) {
          v.visit(cell);
        }
      }
    }
  }
  void destroy(const cd::Datablock &b)
  {
    litestl::alloc::Delete(of(b));
  }
  cd::Status serialize(const cd::Datablock &b, cd::BlockWriter &out) const
  {
    const Generated &g = *of(b);
    out.bag(bag_of(&g), g.refs, std::span<const cd::BlockEntry>(g.unread.data(), g.unread.size()));
    return cd::Status();
  }
  cd::Status deserialize(const cd::Datablock &, cd::BlockReader &in)
  {
    Generated *g = litestl::alloc::New<Generated>("ubertopo::dcc::Generated");
    in.setData(g);
    read(in, *g);
    return cd::Status();
  }
  /* Only what is saved. What is shown stays, and generated_state() finds it Stale if it is of another graph. */
  cd::Status assign(const cd::Datablock &b, cd::BlockReader &in)
  {
    if (!of(b)) {
      return cd::Status::error(cd::StatusCode::FailedPrecondition, "ubertopo.Generated: a block without data");
    }
    Generated next;
    read(in, next);
    CDCC_TRY(in.finished());
    of(b)->refs = std::move(next.refs);
    of(b)->output = std::move(next.output);
    of(b)->unread = std::move(next.unread);
    return cd::Status();
  }
  /* The copy is NotRun. The next update finds its results in the cache. */
  cd::Status duplicate(const cd::Datablock &src, cd::BlockCopy &out)
  {
    Generated *g = litestl::alloc::New<Generated>("ubertopo::dcc::Generated");
    g->refs = of(src)->refs;
    g->output = of(src)->output;
    g->unread = of(src)->unread;
    out.setData(g);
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
  /* What is shown counts whole, also if other blocks show it too. */
  uint64_t byteSize(const cd::Datablock &b) const
  {
    const Generated *g = of(b);
    if (!g) {
      return 0;
    }
    uint64_t bytes = sizeof(Generated) + g->output.size() + g->face_items.size() * sizeof(GeneratedFace);
    if (g->shown) {
      bytes += sizeof(GeneratedOutput) + g->shown->used.size() * sizeof(UsedGraph) +
               g->shown->heights.size() * sizeof(UsedHeights);
      bytes += g->shown->mesh ? uint64_t(g->shown->mesh->bytes()) : 0;
      bytes += g->shown->picking ? uint64_t(g->shown->picking->bytes()) : 0;
      bytes += g->shown->wires ? uint64_t(g->shown->wires->bytes()) : 0;
    }
    return bytes;
  }
  static cd::lbt::Struct<GeneratedProvider> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<GeneratedProvider>("ubertopo::dcc::GeneratedProvider", sizeof(GeneratedProvider));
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

/* ---- the members ---- */

Generated &block_of(const cd::PointerRef &self)
{
  return *static_cast<Generated *>(self.data);
}

cd::PropValue names_value(const Vector<string> &names)
{
  Vector<cd::PropValue> out;
  for (const string &name : names) {
    out.append(cd::PropValue::ofString(name.c_str()));
  }
  return cd::PropValue::ofList(std::move(out));
}

/* The names that faces and wires have, sorted, each once. The empty name stands for those without one. */
Vector<string> shown_materials(const GeneratedOutput &s)
{
  Vector<string> names;
  if (s.mesh) {
    for (const string &one : s.mesh->materials) {
      names.append(one);
    }
  }
  if (s.wires) {
    const shape::WireList &wires = s.wires->list();
    for (const string &one : wires.materials) {
      names.append(one);
    }
    if (std::find(wires.material.begin(), wires.material.end(), -1) != wires.material.end()) {
      names.append(string());
    }
    std::sort(names.begin(), names.end(),
              [](const string &a, const string &b) { return std::strcmp(a.c_str(), b.c_str()) < 0; });
    names.resize(size_t(std::unique(names.begin(), names.end()) - names.begin()));
  }
  return names;
}

/* A member that only reads. @p get takes the Library and the block. */
template <typename Get> void add_reader(cd::ApiStruct &s, cd::PropertyDef def, const char *text, Get get)
{
  cd::ValueAccessor a;
  a.get = [get](const cd::PointerRef &self, cd::Context &ctx) { return get(*ctx.library(), block_of(self)); };
  s.add(std::move(def).access(cd::PropAccess::ReadOnly).description(text), std::move(a));
}

cd::ApiStruct generated_struct()
{
  cd::ApiStruct s(kGeneratedType);
  s.parent(cd::StructId::of(cd::kObjectDataStruct))
      .uiName("Generated")
      .description("What a procedural graph makes: a building, a fence, a power line.");
  cd::ValueAccessor name;
  name.get = [](const cd::PointerRef &self, cd::Context &ctx) {
    return cd::PropValue::ofString(ctx.library()->get(ctx.library()->find(self.owner.block))->name().c_str());
  };
  name.set = [](const cd::PointerRef &self, cd::Context &ctx, const cd::PropValue &v) {
    return ctx.library()->rename(ctx.library()->find(self.owner.block), v.asString().c_str());
  };
  s.add(cd::PropertyDef::stringProp("name").maxLength(64).uiName("Name"), std::move(name));

  cd::PointerAccessor graph;
  graph.target = cd::StructId::of(cd::kGraphDefType);
  graph.get = [](const cd::PointerRef &self, cd::Context &ctx) {
    const cd::RefCell *cell = block_of(self).refs.find("graph");
    return cell ? cd::detail::blockRoot(ctx, ctx.library()->resolveRef(*cell)) : cd::PointerRef();
  };
  graph.set = [](const cd::PointerRef &self, cd::Context &ctx, const cd::PointerRef &to) {
    return ctx.library()->writeRef(block_of(self).refs.cell("graph"), to.owner.block);
  };
  graph.cell = [](const cd::PointerRef &self, cd::Context &) { return &block_of(self).refs.cell("graph"); };
  s.addPointer(graph_def(), std::move(graph));
  s.addField(output_def(), &Generated::output);

  add_reader(s, cd::PropertyDef::stringProp("state"),
             "NotRun, NoGraph, Failed, Stale (the document changed since the last update) or Ready.",
             [](const cd::Library &lib, const Generated &g) {
               return cd::PropValue::ofString(generated_state_name(generated_state(lib, g)));
             });
  add_reader(s, cd::PropertyDef::stringProp("error"), "Why it Failed: the graph, the node and the reason.",
             [](const cd::Library &lib, const Generated &g) {
               const ProcError e = generated_error(lib, g);
               return cd::PropValue::ofString(e.code == ProcError::Code::None ? "" : e.describe().c_str());
             });
  add_reader(s, cd::PropertyDef::listProp("outputs", cd::PropertyDef::stringProp("name")),
             "The outputs of the graph that can be drawn, as of the last update.",
             [](const cd::Library &, const Generated &g) {
               return names_value(g.shown ? g.shown->outputs : Vector<string>());
             });
  add_reader(s, cd::PropertyDef::listProp("materials", cd::PropertyDef::stringProp("name")),
             "The names of the materials that are shown. An empty name stands for faces and wires without one.",
             [](const cd::Library &, const Generated &g) {
               return names_value(g.shown ? shown_materials(*g.shown) : Vector<string>());
             });
  add_reader(s, cd::PropertyDef::intProp("wires"), "How many wires are shown.",
             [](const cd::Library &, const Generated &g) {
               return cd::PropValue::ofInt(g.shown && g.shown->wires ? int64_t(g.shown->wires->list().count()) : 0);
             });
  add_reader(s, cd::PropertyDef::floatProp("version"), "Another number whenever another mesh is shown.",
             [](const cd::Library &, const Generated &g) { return cd::PropValue::ofFloat(g.version()); });
  return s;
}

} // namespace

cd::Status register_generated(cd::Runtime &rt)
{
  const cd::ClientId client = cd::ClientId::of(kClientName);
  const char *impl = "ubertopo.Generated#provider";
  CDCC_TRY((cd::registerImpl<cd::BlockProvider, GeneratedProvider>(rt, impl)));
  auto provider =
      cd::own<cd::BlockProvider>(rt, impl, litestl::alloc::New<GeneratedProvider>("ubertopo::dcc::GeneratedProvider"));
  CDCC_TRY(provider.status());
  cd::BlockTypeInfo info;
  info.name = kGeneratedType;
  info.client = client;
  info.dataStruct = cd::StructId::of(kGeneratedType);
  info.payloadVersion = 1;
  info.storage = cd::BlockStorage::Payload;
  CDCC_TRY(rt.ext<cd::BlockTypeRegistry>().add(info, std::move(provider).value()).status());
  CDCC_TRY((cd::registerImpl<cd::Spatial, Generated>(rt, kGeneratedType)));
  CDCC_TRY((cd::registerImpl<cd::Invalidation, Generated>(rt, kGeneratedType)));
  CDCC_TRY((cd::registerImpl<cd::RenderGeometry, Generated>(rt, kGeneratedType)));
  CDCC_TRY((cd::registerImpl<cd::RenderInstances, Generated>(rt, kGeneratedType)));
  cd::ApiStruct block = generated_struct();
  CDCC_TRY(add_generated_faces(rt, block));
  return rt.ext<cd::ApiRegistry>().add(std::move(block)).status();
}

} // namespace ubertopo::dcc
