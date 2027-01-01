#include "ubertopo/dcc/proc/generated_block.h"

#include "ubertopo/dcc/complex_block.h"
#include "ubertopo/dcc/proc/generated_faces.h"
#include "ubertopo/dcc/proc/kit.h"

#include "coredcc/api/struct.h"
#include "coredcc/base/iface/owned.h"
#include "coredcc/base/iface/registry.h"
#include "coredcc/graph/provider.h"
#include "coredcc/lib/registry.h"
#include "coredcc/scene/object.h"

#include "litestl/util/alloc.h"
#include "litestl/util/map.h"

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
  const ProcOps *ops = kit_ops(lib.runtime());
  bool same = s.graph == block.graph() && s.output == block.output && s.partial_results == block.partial_results &&
              s.revision == (ops ? ops->revision : 0);
  for (const UsedGraph &u : s.used) {
    same = same && u == used_graph(lib, u.id);
  }
  for (const UsedHeights &u : s.heights) {
    same = same && u == used_heights(lib, u.id);
  }
  return same ? s.state : GeneratedState::Stale;
}

template <class Place> static Place with_present_name(const cd::Library &lib, Place place)
{
  if (const cd::Datablock *graph = lib.get(lib.find(place.block))) {
    place.graph = graph->name();
  }
  return place;
}

ProcError generated_error(const cd::Library &lib, const Generated &block)
{
  return with_present_name(lib, block.shown ? block.shown->error : ProcError());
}

Vector<UnshownError> generated_unshown_errors(const cd::Library &lib)
{
  /* A graph with failed outputs. Every block that names it has the same ones. */
  struct Graph {
    const GeneratedOutput *any;
    Vector<const string *> wanted; /* the member `output` of each block */
  };
  Vector<Graph> graphs;
  litestl::util::Map<cd::BlockId, size_t> places;
  Vector<const ProcError *> reported;
  lib.forEachOfType(cd::TypeId::of(kGeneratedType), [&](cd::BlockHandle h) {
    const Generated *g = generated_of(lib, h);
    const GeneratedOutput *shown = g ? g->shown.get() : nullptr;
    if (!shown || shown->failures.size() == 0) {
      return;
    }
    const size_t *place = places.lookup_ptr(shown->graph);
    if (!place) {
      places.add(shown->graph, graphs.size());
      graphs.append(Graph{shown, {}});
    }
    graphs[place ? *place : graphs.size() - 1].wanted.append(&shown->output);
    if (shown->state == GeneratedState::Failed) {
      reported.append(&shown->error);
    }
  });
  Vector<UnshownError> out;
  for (const Graph &graph : graphs) {
    const size_t first = out.size();
    for (const FailedOutput &f : graph.any->failures) {
      const auto shows = [&](const string *output) { return f.shown_by(*output); };
      const auto same = [&](const ProcError *e) { return same_error(*e, f.error); };
      if (std::any_of(graph.wanted.begin(), graph.wanted.end(), shows) ||
          std::any_of(reported.begin(), reported.end(), same)) {
        continue;
      }
      size_t i = 0;
      while (i < out.size() && !same_error(out[i].error, f.error)) {
        i++;
      }
      if (i == out.size()) {
        out.append(UnshownError{graph.any->graph, {}, with_present_name(lib, f.error)});
      }
      if (i >= first) {
        out[i].outputs.append(f.name);
      }
    }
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
  if (shown && shown->copies) {
    const cd::Box3d &c = shown->copies->bounds();
    box.include(c.min[0], c.min[1], c.min[2]);
    box.include(c.max[0], c.max[1], c.max[2]);
  }
  return box;
}

void Generated::pick(const cd::PickQuery &query, cd::PickSink &sink) const
{
  if (!shown || !shown->picking) {
    return;
  }
  /* the wires after the faces, so that nothing is spent on those behind them */
  if (shown->mesh->copies.size() == 0) {
    shown->picking->pick(query, sink);
    if (shown->wires) {
      shown->wires->pick(query, sink);
    }
    return;
  }
  /* A body goes before a wire that is hit in the same place, so its instance is stated last. All shapes are triangles
   * of one domain, so there is one hit at most. */
  cd::PickSink all(query);
  const int32_t copy = shown->picking->pick(query, all);
  if (shown->wires) {
    shown->wires->pick(query, all);
  }
  const int32_t wire = all.any() ? all.kept()[0].hit.instance : -1;
  sink.add(all, wire >= 0 || copy < 0 ? wire : int32_t(shown->copies->wire_count()) + copy);
}

Vector<int32_t> Generated::elementsInRegion(const cd::RegionQuery &query, cd::ElementDomain domain) const
{
  if (domain == cd::ElementDomain::Face && shown && shown->picking) {
    return shown->picking->faces_in(query);
  }
  if (domain == cd::ElementDomain::Instance && shown && shown->copies) {
    Vector<int32_t> out = shown->wires ? shown->wires->in_region(query) : Vector<int32_t>();
    const int32_t wires = int32_t(shown->copies->wire_count());
    for (const int32_t copy : shown->picking->copies_in(query)) {
      out.append(wires + copy);
    }
    return out;
  }
  return {};
}

cd::Status Generated::fill(cd::GeometrySink &sink) const
{
  if (!shown || !shown->mesh) {
    return sink.begin(0, 0);
  }
  const shape::PlacedMesh &m = *shown->mesh;
  CDCC_TRY(sink.begin(m.vertex_count(), uint32_t(m.indices.size())));
  sink.setSkipped(m.skipped);
  return write_faces(m, sink);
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
  if (shown && shown->copies) {
    shown->copies->read(out);
  }
  return cd::Status();
}

cd::Status Generated::fillPrototype(int32_t prototype, cd::GeometrySink &sink) const
{
  if (!shown || !shown->copies) {
    return cd::Status::error(cd::StatusCode::OutOfRange, "ubertopo.Generated: the block shows no copies");
  }
  return shown->copies->fill(prototype, sink);
}

cd::Hash128 Generated::instanceKey(int32_t place) const
{
  return shown && shown->copies ? shown->copies->key(place) : cd::Hash128();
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

cd::PropertyDef partial_def()
{
  return cd::PropertyDef::boolProp("partialResults")
      .defaultValue(cd::PropValue::ofBool(false))
      .uiName("Partial Results")
      .description("If the output that is shown fails, show what the failed node had made until then. The state stays "
                   "Failed, and no other node gets it. `partialAvailable` says whether there is something to show.");
}

/* The writer and the reader take the graph from Generated::refs. */
cd::PropertyBag bag_of(const Generated *g)
{
  cd::PropertyBag bag;
  CDCC_CHECK(bag.add(output_def()).ok() && bag.add(graph_def()).ok() && bag.add(partial_def()).ok(),
             "ubertopo.Generated: the members' defs");
  if (g) {
    CDCC_CHECK(bag.set("output", cd::PropValue::ofString(g->output.c_str())).ok(), "ubertopo.Generated: output");
    /* Only if it is on, so that files without it stay the same to the byte. */
    if (g->partial_results) {
      CDCC_CHECK(bag.set("partialResults", cd::PropValue::ofBool(true)).ok(), "ubertopo.Generated: partialResults");
    }
  }
  return bag;
}

void read(cd::BlockReader &in, Generated &out)
{
  cd::PropertyBag bag = bag_of(nullptr);
  in.bag(bag, out.refs, out.unread);
  out.output = bag.get("output")->asString();
  out.partial_results = bag.get("partialResults")->asBool();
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
    of(b)->partial_results = next.partial_results;
    of(b)->unread = std::move(next.unread);
    return cd::Status();
  }
  /* The copy is NotRun. The next update finds its results in the cache. */
  cd::Status duplicate(const cd::Datablock &src, cd::BlockCopy &out)
  {
    Generated *g = litestl::alloc::New<Generated>("ubertopo::dcc::Generated");
    g->refs = of(src)->refs;
    g->output = of(src)->output;
    g->partial_results = of(src)->partial_results;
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
               g->shown->heights.size() * sizeof(UsedHeights) + g->shown->failures.size() * sizeof(FailedOutput) +
               g->shown->warnings.size() * sizeof(ProcPlace);
      for (const OutputText &one : g->shown->texts) {
        bytes += sizeof(OutputText) + one.name.size() + one.text.size();
      }
      bytes += g->shown->mesh ? uint64_t(g->shown->mesh->bytes()) : 0;
      bytes += g->shown->picking ? uint64_t(g->shown->picking->bytes()) : 0;
      bytes += g->shown->copies ? uint64_t(g->shown->copies->bytes(*g->shown->mesh)) : 0;
      bytes += g->shown->row_keys ? uint64_t(g->shown->row_keys->bytes()) : 0;
      bytes += g->shown->tables ? uint64_t(g->shown->tables->bytes()) : 0;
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

/* The names that faces, wires and other copies have, sorted, each once. The empty name stands for those without one. */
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
  }
  if (s.copies) {
    for (const shape::BodyKind &kind : s.copies->bodies().kinds) {
      for (uint32_t m = 0; m < uint32_t(kind.mesh->materials.size()); m++) {
        names.append(kind.material_name(m));
      }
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
  s.addField(partial_def(), &Generated::partial_results);

  add_reader(s, cd::PropertyDef::stringProp("state"),
             "NotRun, NoGraph, Failed, Stale (the document or a plugin's nodes changed since the last update) or Ready.",
             [](const cd::Library &lib, const Generated &g) {
               return cd::PropValue::ofString(generated_state_name(generated_state(lib, g)));
             });
  add_reader(s, cd::PropertyDef::stringProp("error"),
             "Why it Failed: the graph, the node and the reason. Errors in outputs that it doesn't show aren't told.",
             [](const cd::Library &lib, const Generated &g) {
               const ProcError e = generated_error(lib, g);
               return cd::PropValue::ofString(e.code == ProcError::Code::None ? "" : e.describe().c_str());
             });
  add_reader(s, cd::PropertyDef::boolProp("partialAvailable"),
             "Whether the node that the error is about can show what it had made until then, with `partialResults`.",
             [](const cd::Library &, const Generated &g) {
               return cd::PropValue::ofBool(g.shown && g.shown->partial_available);
             });
  add_reader(s, cd::PropertyDef::listProp("warnings", cd::PropertyDef::stringProp("text")),
             "What the graph has and doesn't use, as of the last update: links and values without a place in their node.",
             [](const cd::Library &lib, const Generated &g) {
               Vector<string> texts;
               for (size_t i = 0; g.shown && i < g.shown->warnings.size(); i++) {
                 texts.append(with_present_name(lib, g.shown->warnings[i]).describe());
               }
               return names_value(texts);
             });
  add_reader(s, cd::PropertyDef::listProp("outputs", cd::PropertyDef::stringProp("name")),
             "The outputs of the graph that can be drawn, as of the last update. One with an error is listed too.",
             [](const cd::Library &, const Generated &g) {
               return names_value(g.shown ? g.shown->outputs : Vector<string>());
             });
  Vector<cd::PropertyDef> text_fields;
  text_fields.append(cd::PropertyDef::stringProp("name"));
  text_fields.append(cd::PropertyDef::stringProp("text"));
  add_reader(s, cd::PropertyDef::listProp("texts", cd::PropertyDef::structProp("text", std::move(text_fields))),
             "The outputs of the graph that are text or a number, as of the last update, such as the report of an "
             "implicit model.",
             [](const cd::Library &, const Generated &g) {
               Vector<cd::PropValue> items;
               for (size_t i = 0; g.shown && i < g.shown->texts.size(); i++) {
                 const OutputText &one = g.shown->texts[i];
                 Vector<cd::PropValue::Field> fields;
                 fields.append({"name", cd::PropValue::ofString(proc::view(one.name))});
                 fields.append({"text", cd::PropValue::ofString(proc::view(one.text))});
                 items.append(cd::PropValue::ofStruct(std::move(fields)));
               }
               return cd::PropValue::ofList(std::move(items));
             });
  add_reader(s, cd::PropertyDef::listProp("materials", cd::PropertyDef::stringProp("name")),
             "The names of the materials that are shown. An empty name stands for faces, wires and copies without one.",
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
