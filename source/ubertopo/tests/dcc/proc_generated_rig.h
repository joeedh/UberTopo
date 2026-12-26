#pragma once

/* A document with a scene, the building G1 (proc_building_proof.h), and objects that show it. */

#include "proc_building_proof.h"
#include "proc_kits.h"

#include "../support/placed_mesh_check.h"

#include "ubertopo/dcc/proc/generated_commands.h"
#include "ubertopo/dcc/proc/generators.h"

#include "coredcc/api/resolve.h"
#include "coredcc/command/set_property.h"
#include "coredcc/lib/io/library_io.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/geometry_buffers.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"

#include <memory>

namespace {

using State = dcc::GeneratedState;
using ubertopo::shape::PlacedMesh;
using MeshPtr = std::shared_ptr<const PlacedMesh>;
using Runs = proc::Vector<dcc::GeneratedRun>;

struct World : Doc {
  Graph root;
  cd::BlockHandle scene;

  struct Shown {
    cd::BlockHandle object, block, graph;
    /* The block's, which a loaded document has too. */
    cd::BlockId id;
  };

  World() : World(building_recipe()) {}
  using Load = const dcc::ProcOps &(*)(cd::Runtime &);
  /* With another graph than G1. */
  explicit World(const Recipe &r, Load load = load_kits) : Doc(load)
  {
    Author a(*this, r);
    root = a.build();
    lib.setFlag(root.h, cd::BlockFlags::Root, false);
    scene = *cd::newScene(lib, "Scene");
    ctx.setScene(scene);
  }
  /* World(false) has no graph and no scene: for loading a file. */
  explicit World(bool with, Load load = load_kits) : Doc(load)
  {
    UT_CHECK(!with);
  }
  cd::BlockHandle handle(const cd::PropValue *pointer) const
  {
    const cd::StableRef *ref = pointer ? pointer->tryPointer() : nullptr;
    return ref ? lib.find(ref->owner.block) : cd::BlockHandle();
  }
  cd::PropValue any(cd::BlockHandle h) const
  {
    return pointer(lib.get(h)->id(), "");
  }
  static cd::StableRef at_block(const Shown &s)
  {
    return *pointer(s.id, dcc::kGeneratedType).tryPointer();
  }
  int objects() const
  {
    return int(cd::Scene::of(lib, scene)->objects(lib).size());
  }
  Shown outputs(const cd::Result<cd::PropertyBag> &out)
  {
    Shown s;
    if (out.ok()) {
      s = Shown{handle(out->get("object")), handle(out->get("block")), handle(out->get("graph")), cd::BlockId()};
    }
    UT_CHECK(s.object && s.block);
    s.id = lib.get(s.block)->id();
    return s;
  }
  Shown add(const char *name)
  {
    return outputs(run(dcc::kNewGeneratedCommand, {{"name", cd::PropValue::ofString(name)}}));
  }
  /* An object that shows @p g. */
  Shown show(const char *name, const Graph &g)
  {
    Shown s = add(name);
    UT_CHECK(set_graph(s, g));
    s.graph = g.h;
    return s;
  }
  /* Members of a block by the datapath, which starts at the block. */
  cd::PropValue member(const Shown &s, const char *name)
  {
    const cd::StableRef at = at_block(s);
    const cd::PrefixScope scope(ctx, &at);
    cd::Result<cd::PropValue> v = cd::getValue(ctx, name);
    UT_CHECK(ok(v.status()));
    return v.ok() ? *v : cd::PropValue();
  }
  std::string text(const Shown &s, const char *name)
  {
    return str(member(s, name).asString());
  }
  /* The names in a list, with commas. */
  std::string list(const Shown &s, const char *name)
  {
    std::string out;
    const cd::PropValue v = member(s, name);
    for (int i = 0; i < int(v.listSize()); i++) {
      out += (i ? "," : "") + str(v.listItem(size_t(i)).asString());
    }
    return out;
  }
  cd::Status set_member(const Shown &s, const char *name, const cd::PropValue &v, bool undo = true)
  {
    const cd::StableRef at = at_block(s);
    const cd::PrefixScope scope(ctx, &at);
    return undo ? cd::setValueUndo(ctx, name, v) : cd::setValue(ctx, name, v);
  }
  bool set_graph(const Shown &s, const Graph &g)
  {
    return ok(set_member(s, "graph", pointer(g)));
  }
  bool set_output(const Shown &s, const char *name)
  {
    return ok(set_member(s, "output", cd::PropValue::ofString(name)));
  }
  /* Another value for an input of the building. One undo step. */
  bool set(int64_t input, const cd::PropValue &v)
  {
    return set(root, input, v);
  }
  bool set(const Graph &site, int64_t input, const cd::PropValue &v)
  {
    return edit(site, "Change",
                [=](cd::GraphEdit &g) { return g.setLiteral(cd::NodeId{test::kGroupNode}, key(input), v); });
  }
  bool remove(cd::BlockHandle h, bool cascade)
  {
    return run(cd::kDeleteBlockCommand, {{"block", any(h)}, {"cascade", cd::PropValue::ofBool(cascade)}}).ok();
  }

  const dcc::Generated &data(cd::BlockHandle h) const
  {
    const dcc::Generated *g = dcc::generated_of(lib, h);
    UT_CHECK(g != nullptr);
    if (!g) {
      exit(1);
    }
    return *g;
  }
  State state(cd::BlockHandle h) const
  {
    return dcc::generated_state(lib, data(h));
  }
  double version(cd::BlockHandle h) const
  {
    return data(h).version();
  }
  MeshPtr mesh(cd::BlockHandle h) const
  {
    return data(h).shown ? data(h).shown->mesh : nullptr;
  }
  int triangles(cd::BlockHandle h) const
  {
    const MeshPtr m = mesh(h);
    return m ? int(m->indices.size() / 3) : 0;
  }
  std::string error(cd::BlockHandle h) const
  {
    return str(dcc::generated_error(lib, data(h)).describe());
  }
  int count(const char *type) const
  {
    int n = 0;
    lib.forEachOfType(cd::TypeId::of(type),
                      [&](cd::BlockHandle h) { n += lib.get(h)->state() == cd::BlockState::Live; });
    return n;
  }
  std::vector<uint8_t> save() const
  {
    cd::SaveReport report;
    auto file = cd::saveLibrary(lib, &report);
    UT_CHECK(ok(file.status()) && report.issues.total == 0);
    return file.ok() ? std::vector<uint8_t>(file->begin(), file->end()) : std::vector<uint8_t>();
  }
  /* The file becomes the document. Its scene is the Context's. */
  bool load(const std::vector<uint8_t> &file)
  {
    const bool good = ok(cd::loadLibrary(ctx, std::span<const uint8_t>(file)).status());
    lib.forEachOfType(cd::TypeId::of(cd::kSceneType), [&](cd::BlockHandle h) { scene = h; });
    ctx.setScene(scene);
    return good;
  }
};

/* An update that must work. */
inline Runs update(World &w, dcc::Generators &gens)
{
  cd::Result<Runs> r = gens.update(w.ctx);
  UT_CHECK(ok(r.status()));
  return r.ok() ? std::move(*r) : Runs();
}
/* The one block that an update ran. */
inline dcc::GeneratedRun one_run(World &w, dcc::Generators &gens)
{
  Runs runs = update(w, gens);
  UT_CHECK(runs.size() == 1);
  return runs.size() > 0 ? std::move(runs[0]) : dcc::GeneratedRun();
}

inline bool same_mesh(const PlacedMesh &a, const PlacedMesh &b)
{
  const auto same = [](const auto &x, const auto &y) { return std::equal(x.begin(), x.end(), y.begin(), y.end()); };
  return same(a.positions, b.positions) && same(a.normals, b.normals) && same(a.indices, b.indices) &&
         same(a.materials, b.materials);
}

} // namespace
