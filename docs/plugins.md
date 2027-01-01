# C++ plugins that use UberTopo

A plugin is a few C++ functions that are compiled and loaded while the host runs. With UberTopo's headers it can have:

- **commands** that edit a complex in ways that no other command offers, such as adding a vertex. This page is about them;
- **nodes of procedural graphs.** The start of `source/ubertopo/dcc/plugin_nodes.h` explains them with a whole example, and
  [procedural-plugin-ops.md](design/procedural-plugin-ops.md) says how they work.

- **Read coredcc's guide first,** [docs/plugins.md](https://github.com/joeedh/coredcc/blob/master/docs/plugins.md)
  in its repository: where plugins work, what every plugin needs, what not to do, building and loading.
- This page has only what UberTopo adds.

## An example

`mytools.poke` puts a corner over the middle of each face that it is given, and makes the face a fan of triangles.
The test `test_dcc_plugin` compiles and runs this text.

```cpp
#include "coredcc/plugin/plugin.h"
#include "ubertopo/dcc/complex_ops.h"

#include <cmath>
#include <vector>

namespace COREDCC_PLUGIN_NAMESPACE {

using namespace ubertopo;
using topo::EditCode;

struct Poke : dcc::EditCommand<double, Poke> {
  static constexpr const char *kLabel = "mytools.poke"; // names the command in errors

  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const { return block_input(ctx); }

  coredcc::Status edit(dcc::EditSession<double> &s, coredcc::Context &ctx)
  {
    const coredcc::PropertyBag &in = *ctx.inputs();
    const auto &block = *dcc::complex_block<double>(*ctx.library(), *target(ctx));
    const auto faces = dcc::read_elements<double>(kLabel, in, block, topo::Grp::Faces);
    if (!faces.ok()) {
      return faces.status();
    }
    const double height = in.get("height")->asFloat();
    s.on_commit(); // check the complex once, at the end
    const coredcc::Status done = s.txn("poke", [&](topo::Editor<double> &ed) {
      for (const uint32_t f : *faces) {
        if (const EditCode c = poke(ed, topo::FaceRef(f), height); c != EditCode::Ok) {
          return c;
        }
      }
      return EditCode::Ok;
    });
    return done.ok() && s.complex().regions_dirty ? s.rebuild_regions() : done;
  }

  static EditCode poke(topo::Editor<double> &ed, topo::FaceRef f, double height)
  {
    const topo::Complex<double> &k = ed.complex();
    std::vector<topo::VertRef> corners;
    int loops = 0;
    k.for_each_loop(f, [&](topo::LoopRef l) {
      loops++;
      k.for_each_coedge(l, [&](topo::CoedgeRef c) { corners.push_back(k.start_vert(c)); });
    });
    if (loops != 1) {
      return EditCode::BadArgument; // a face with a hole
    }
    const size_t n = corners.size();
    topo::Editor<double>::Point top{}, normal{};
    for (size_t i = 0; i < n; i++) {
      const auto a = k.pos(corners[i]), b = k.pos(corners[(i + 1) % n]);
      for (int c = 0; c < 3; c++) {
        top[c] += a[c] / double(n);
        normal[c] += a[(c + 1) % 3] * b[(c + 2) % 3] - a[(c + 2) % 3] * b[(c + 1) % 3];
      }
    }
    const double length = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
    for (int c = 0; c < 3; c++) {
      top[c] += normal[c] / length * height;
    }

    const ident::PersistentId was = k.face_id(f);
    topo::VertRef tip;
    EditCode e = ed.kill_face(f);
    e = e == EditCode::Ok ? ed.make_vertex(top, ident::derive_generator(was, "mytools.poke.tip"), &tip) : e;
    for (size_t i = 0; e == EditCode::Ok && i < n; i++) {
      e = ed.make_edge(corners[i], tip);
    }
    const uint32_t three = 3;
    for (size_t i = 0; e == EditCode::Ok && i < n; i++) {
      const topo::VertRef side[3] = {corners[i], corners[(i + 1) % n], tip};
      e = ed.make_face(side, {&three, 1}, ident::derive_generator(was, "mytools.poke.side", uint64_t(i)));
    }
    return e;
  }

  static coredcc::lbt::Struct<Poke> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<Poke>("mytools::Poke", sizeof(Poke));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

coredcc::Status setup(coredcc::PluginSetup &p)
{
  using coredcc::PropertyDef;
  coredcc::CommandDef def("mytools.poke");
  def.uiName("Poke").description("Makes each face a fan of triangles round a corner over its middle.");
  def.input(PropertyDef::pointerProp("block", coredcc::StructId()).access(coredcc::PropAccess::NotRemembered));
  dcc::add_element_inputs(def); // keys or ids
  def.input(PropertyDef::floatProp("height").defaultValue(coredcc::PropValue::ofFloat(0.5)));
  return p.command<Poke>(std::move(def));
}

} // namespace COREDCC_PLUGIN_NAMESPACE

COREDCC_PLUGIN("mytools", setup)
```

- **`dcc::EditCommand`** gives the command its undo and redo: it keeps the transactions that `edit` made, and binds
  with `UBERTOPO_BIND_EDIT_COMMAND`. Its rules are at the top of `ubertopo/dcc/edit_command.h`.
- **`block_input`** is the complex that the input `block` points to. **`read_elements`** gives the rows of the elements
  that the inputs `keys` or `ids` name (`add_element_inputs`).
- **Rows change, keys don't.** Don't keep a `FaceRef` or `VertRef` between runs.
- **Give new elements ids that come from what they were made of,** as `derive_generator` does here. Running the
  command again after an undo then gives the same keys. An id that a live element has is refused.
- **More examples** are the commands in `ubertopo/dcc/complex_ops.h`. If a plugin proves useful, it can move into UberTopo:
  the operator into `ops/` as a plain function, and the command into `dcc/`.

## Validation

- **`EditSession` checks every edit** made in its `txn`, around what it touched. What isn't valid is refused, and the
  transaction is rolled back, so the complex is as it was:
  - after `on_commit()`: once, when the transaction commits. The intermediate steps may leave the complex invalid. If
    the check fails, the error describes the problem and names an element;
  - without it: after each call that changes the topology or a position.
- **An open shell is valid.** An operator that forgets a face is not refused. `ubertopo.complex.validate` counts the
  edges that are open (`openEdgeCount`).
- **Faces that cross are refused** unless both have a mark for it and neither bounds a solid. `Editor::set_may_cross` sets the
  mark, or the command `ubertopo.complex.setCrossing`. The error says which faces cross and what to do.
- **Anything else isn't checked.** This is so for a new complex made with `topo::Builder`, for an editor whose
  `options().validate` was changed, and for a write past the editor. Such a write also clears the complex's undo history, and the command that made it
  can't be undone: undo stops there and says why.
- **Call `ubertopo.complex.validate` then,** and look at its outputs `valid` and `issues`. It checks the whole complex, which
  no edit does, so run it after the first tries of a new operator too.

## Building

The process that calls coredcc's `buildPlugin` registers UberTopo's build handler once. It doesn't need to load coredcc:

```ts
import {addPluginBuildHandler, buildPlugin} from '<coredcc>/source/coredcc/bind/ts/plugin_build/index.ts'
import {addUbertopoBuildHandler} from '<ubertopo>/source/ubertopo/dcc/ts/plugin_build.ts'

addUbertopoBuildHandler(addPluginBuildHandler)
```

- The precompiled header contains `ubertopo/dcc/complex_ops.h` and everything that this header includes. A plugin can include any other
  header of UberTopo's too, and compiles slower for it.
- **The host's image needs UberTopo's include folders** in the flags that it gives to plugins (`FLAGS_FROM` in coredcc's
  guide), and has to export UberTopo's symbols.
