/* The image that plugin.test.ts loads a plugin into: coredcc and the kit ubertopo in one DLL that
 * exports its symbols, as forgedcc's is. The program (main.cc) is only a call into it. */

#include "ubertopo/dcc/complex_api.h"
#include "ubertopo/topo/io.h"

#include "coredcc/command/block_commands.h"
#include "coredcc/command/executor.h"
#include "coredcc/plugin/registry.h"
#include "coredcc/scene/builtins.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/scene.h"

#include "../../ut_test.h"

using namespace ubertopo;
namespace cd = coredcc;

namespace {

struct Host {
  cd::Runtime rt;
  cd::Library lib{&rt};
  cd::LinearHistory history;
  cd::CommandExecutor ex{&rt, &history};
  cd::Context ctx{&rt, &lib, cd::PointerRef()};
  cd::BlockHandle box;

  Host()
  {
    ctx.setExecutor(&ex);
    UT_CHECK(rt.kits().add(dcc::ubertopo_kit()).ok());
    UT_CHECK(cd::registerSceneCommands(rt).ok() && cd::registerBlockCommands(rt).ok());
    const cd::Result<cd::BlockHandle> scene = cd::newScene(lib, "Scene");
    UT_CHECK(scene.ok());
    ctx.setScene(*scene);
    const cd::Result<cd::PropertyBag> made = run(dcc::kComplexBoxCommand, [](cd::PropertyBag &) {});
    if (made.ok()) {
      box = lib.find(made->get("complex")->asPointer().owner.block);
    }
  }
  const topo::Complex<double> &k()
  {
    return dcc::complex_block<double>(lib, box)->complex();
  }
  template <typename F> cd::Result<cd::PropertyBag> run(const char *id, F &&fill)
  {
    const cd::CommandDef *def = rt.ext<cd::CommandRegistry>().find(id);
    if (!def) {
      return cd::Status::error(cd::StatusCode::NotFound, id);
    }
    cd::PropertyBag in = def->newInputs();
    fill(in);
    cd::Result<cd::PropertyBag> out = ex.run(ctx, *def, std::move(in));
    if (!out.ok()) {
      printf("%s\n", out.status().message());
    }
    return out;
  }
  void set_block(cd::PropertyBag &in)
  {
    cd::StableRef r;
    r.owner = cd::OwnerKey::ofBlock(lib.get(box)->id());
    UT_CHECK(in.set("block", cd::PropValue::ofPointer(r)).ok());
  }
  bool valid()
  {
    const cd::Result<cd::PropertyBag> out = run(dcc::kComplexValidateCommand, [&](cd::PropertyBag &in) { set_block(in); });
    return out.ok() && out->get("valid")->asBool() && out->get("openEdgeCount")->asInt() == 0;
  }
  /* mytools.poke (docs/plugins.md) on the box's first face */
  bool poke(double height)
  {
    litestl::util::Vector<cd::PropValue> keys;
    k().faces.for_each_live([&](uint32_t f) {
      if (keys.size() == 0) {
        keys.append(cd::PropValue::ofString(dcc::id_key(k().face_id(topo::FaceRef(f)))));
      }
    });
    return run("mytools.poke",
               [&](cd::PropertyBag &in) {
                 set_block(in);
                 UT_CHECK(in.set("keys", cd::PropValue::ofList(std::move(keys))).ok());
                 UT_CHECK(in.set("height", cd::PropValue::ofFloat(height)).ok());
               })
        .ok();
  }
};

} // namespace

/* Loads the plugin at argv[1], and pokes a box with it. */
extern "C" __declspec(dllexport) int ut_plugin_main(int argc, char **argv)
{
  if (argc != 2) {
    fprintf(stderr, "test_dcc_plugin_host <dll>\n");
    return 2;
  }
  {
    Host h;
    const cd::Result<const cd::Plugin *> loaded = h.rt.ext<cd::PluginRegistry>().load(argv[1]);
    if (!loaded.ok()) {
      fprintf(stderr, "refused: %s\n", loaded.status().message());
      return 1;
    }
    UT_CHECK(h.box && h.k().verts.live_count() == 8 && h.k().faces.live_count() == 6 && h.valid());
    const ident::PersistentId before = topo::content_hash(h.k());

    UT_CHECK(h.poke(0.5));
    UT_CHECK(h.k().verts.live_count() == 9 && h.k().edges.live_count() == 16 && h.k().faces.live_count() == 9);
    UT_CHECK(h.valid());
    const ident::PersistentId after = topo::content_hash(h.k());
    UT_CHECK(h.ex.undo(h.ctx).ok() && topo::content_hash(h.k()) == before);
    UT_CHECK(h.ex.redo(h.ctx).ok() && topo::content_hash(h.k()) == after);
    UT_CHECK(h.ex.undo(h.ctx).ok());

    /* The tip comes out of the other side of the box: refused at the commit, and nothing changed. */
    UT_CHECK(!h.poke(-3));
    UT_CHECK(topo::content_hash(h.k()) == before && h.valid());

    /* Its step can be undone when the plugin is gone. */
    UT_CHECK(h.poke(0.25) && h.rt.ext<cd::PluginRegistry>().remove("mytools").ok());
    UT_CHECK(h.ex.undo(h.ctx).ok() && topo::content_hash(h.k()) == before);
    UT_CHECK(!h.rt.hasStickyError());
  }
  return ut_test_end();
}
