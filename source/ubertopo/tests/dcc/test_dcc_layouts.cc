/* The commands that list, delete and rename a complex's UV layouts (plan
 * 2026-12-21-uv-layout-commands): one undo step each, with the block's active
 * UV set, and what the renderer then sees. */

#include "dcc_rig.h"

#include "ubertopo/topo/freeze.h"

#include "coredcc/lib/io/load.h"
#include "coredcc/scene/active_attributes.h"
#include "coredcc/scene/geometry_buffers.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Code = cd::StatusCode;
using Names = std::vector<std::string>;
using litestl::math::float2;

/* A box, with the layouts asked for. Corner c of layout n has the UV
 * (c, 10 * n) / 128. */
struct Box {
  Rig r;
  cd::BlockHandle h;

  /* without @p scene, as in a host that has no scene: no block has active names */
  explicit Box(const Names &layouts, const std::function<void(Complex<C> &)> &prepare = {}, bool scene = true)
  {
    if (scene) {
      UT_CHECK(cd::registerSceneTypes(r.rt).ok());
    }
    test::Fixture<C> fx;
    UT_CHECK(fx.box());
    for (size_t n = 0; n < layouts.size(); n++) {
      UT_CHECK(uv::create_layout(fx.k, layouts[n]) && uv::ensure<"chart">(fx.k, layouts[n]) &&
               uv::ensure<"page">(fx.k, layouts[n]));
      auto *coord = uv::find<"coord">(fx.k, layouts[n]);
      fx.k.coedges.for_each_live([&](uint32_t c) { coord->set(c, value(c, n)); });
      uv::find<"seam">(fx.k, layouts[n])->set(uint32_t(n), 1);
    }
    if (prepare) {
      prepare(fx.k);
    }
    cd::Result<cd::BlockHandle> b = dcc::create_complex_block<C>(r.lib, "Box", std::move(fx.k));
    UT_CHECK(b.ok());
    h = *b;
    r.lib.setFlag(h, cd::BlockFlags::FakeUser, true);
  }
  static float2 value(uint32_t c, size_t n)
  {
    return float2(float(c) / 128, float(10 * n) / 128);
  }
  const Complex<C> &k()
  {
    return r.data(h).complex();
  }
  std::string active()
  {
    return std::string(cd::activeAttribute(r.lib, h, cd::GeometryRole::Uv));
  }
  void set_active(const char *name)
  {
    UT_CHECK(cd::setActiveAttribute(r.lib, h, cd::GeometryRole::Uv, name).ok());
  }
  cd::Result<cd::PropertyBag> run(const char *command, const char *layout = nullptr, const std::string *name = nullptr)
  {
    return run(command, layout ? std::string_view(layout) : std::string_view(), name);
  }
  cd::Result<cd::PropertyBag> run(const char *command, std::string_view layout, const std::string *name)
  {
    const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(command);
    UT_CHECK(def != nullptr);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok());
    if (command != dcc::kComplexListLayoutsCommand) {
      UT_CHECK(in.set("layout", cd::PropValue::ofString(layout)).ok());
    }
    if (name) {
      UT_CHECK(in.set("name", cd::PropValue::ofString(*name)).ok());
    }
    return r.ex.run(r.ctx, *def, std::move(in));
  }
  cd::Result<cd::PropertyBag> remove(const std::string &layout)
  {
    return run(dcc::kComplexDeleteLayoutCommand, layout, nullptr);
  }
  cd::Result<cd::PropertyBag> rename(const std::string &layout, const std::string &name)
  {
    return run(dcc::kComplexRenameLayoutCommand, layout, &name);
  }
  /* the list command gives these */
  void listed(const Names &want, const std::string &active_name, int unnameable = 0)
  {
    const ident::PersistentId before = content_hash(k());
    const int size = r.history.size(), cursor = r.history.cursor();
    const uint32_t undo = r.journal(h).undo_count(), redo = r.journal(h).redo_count();
    const cd::Result<cd::PropertyBag> out = run(dcc::kComplexListLayoutsCommand);
    UT_CHECK(out.ok());
    if (!out.ok()) {
      fprintf(stderr, "  list: %s\n", out.status().message());
      return;
    }
    Names got;
    out->get("layouts")->listEach([&](size_t, const cd::PropValue &v) {
      got.push_back(std::string(std::string_view(v.asString())));
      return true;
    });
    UT_CHECK(got == want && std::string_view(out->get("active")->asString()) == active_name);
    UT_CHECK(out->get("unnameable")->asInt() == unnameable);
    UT_CHECK(content_hash(k()) == before && r.history.size() == size && r.history.cursor() == cursor);
    UT_CHECK(r.journal(h).undo_count() == undo && r.journal(h).redo_count() == redo);
  }
  void refused(const cd::Result<cd::PropertyBag> &out, Code code, const char *text)
  {
    const bool as_said = !out.ok() && out.status().code() == code &&
                         std::string(out.status().message()).find(text) != std::string::npos;
    UT_CHECK(as_said);
    if (!as_said) {
      fprintf(stderr, "  expected '%s', got: %s\n", text, out.ok() ? "ok" : out.status().message());
    }
  }
};

/* the layout's columns hold what Box gave layout @p n */
bool holds(const Complex<C> &k, const std::string &layout, size_t n)
{
  const auto *coord = uv::find<"coord">(k, layout);
  const auto *seam = uv::find<"seam">(k, layout);
  bool ok = coord && seam && uv::find<"pin">(k, layout) && uv::find<"chart">(k, layout) && uv::find<"page">(k, layout);
  if (ok) {
    k.coedges.for_each_live([&](uint32_t c) { ok = ok && (*coord)[c] == Box::value(c, n); });
    ok = ok && seam->get(uint32_t(n)) != 0;
  }
  return ok;
}

void test_delete_and_rename()
{
  /* active: neither, the one changed, the other */
  for (const char *active : {"", "main", "light"}) {
    for (const bool rename : {false, true}) {
      Box w({"main", "light"});
      if (*active) {
        w.set_active(active);
      }
      const bool was = std::string("main") == active;
      const ident::PersistentId before = content_hash(w.k());
      Complex<C> ref(w.k());
      if (rename) {
        for (const auto &e : uv::rename_edits(ref, "main", "a:b.1")) {
          UT_CHECK(group_of(ref, e.group).rename(e.name, e.to));
        }
      }
      else {
        UT_CHECK(uv::remove_layout(ref, "main") == 5);
      }
      w.listed({"light", "main"}, active);
      const cd::Result<cd::PropertyBag> out = rename ? w.rename("main", "a:b.1") : w.remove("main");
      UT_CHECK(out.ok());
      if (!out.ok()) {
        fprintf(stderr, "  %s\n", out.status().message());
        continue;
      }
      UT_CHECK(out->get("wasActive")->asBool() == was);
      const std::string now = !was ? active : rename ? "a:b.1" : "";
      const auto changed = [&] {
        w.listed(rename ? Names{"a:b.1", "light"} : Names{"light"}, now);
        UT_CHECK(content_hash(w.k()) == content_hash(ref) && w.active() == now && holds(w.k(), "light", 1));
        UT_CHECK(!rename || holds(w.k(), "a:b.1", 0));
      };
      changed();
      UT_CHECK(w.r.history.size() == 1 && w.r.journal(w.h).undo_count() == 1);
      for (int round = 0; round < 2; round++) {
        UT_CHECK(w.r.ex.undo(w.r.ctx).ok() && w.r.history.lastNotice().empty());
        w.listed({"light", "main"}, active);
        UT_CHECK(content_hash(w.k()) == before && w.active() == active && holds(w.k(), "main", 0));
        UT_CHECK(w.r.ex.redo(w.r.ctx).ok() && w.r.history.lastNotice().empty());
        changed();
      }
    }
  }
}

void test_refusals()
{
  Box w({"main", "light"}, [](Complex<C> &k) {
    /* no layout, but the name of one is taken */
    k.edges.group().ensure<litestl::attr::Column<float>>("uv.taken.seam");
    uv::create_layout(k, "refs");
    k.faces.group().ensure<litestl::attr::Column<litestl::attr::PoolRef>>("uv.refs.later");
  });
  w.set_active("main");
  UT_CHECK(w.remove("main").ok() && w.r.ex.undo(w.r.ctx).ok()); /* so there is something to redo */
  const ident::PersistentId before = content_hash(w.k());
  const std::string nul("ma\0in", 5);
  w.refused(w.remove(""), Code::InvalidArgument, "layout: no name");
  w.refused(w.remove("none"), Code::NotFound, "no layout of that name");
  w.refused(w.remove("taken"), Code::NotFound, "no layout of that name");
  w.refused(w.remove("refs"), Code::FailedPrecondition, "geometry references");
  w.refused(w.rename("none", "x"), Code::NotFound, "no layout of that name");
  w.refused(w.rename("none", "none"), Code::NotFound, "no layout of that name");
  w.refused(w.rename("main", ""), Code::InvalidArgument, "name: no name");
  w.refused(w.rename("main", "main"), Code::InvalidArgument, "that name already");
  w.refused(w.rename("main", "light"), Code::FailedPrecondition, "of that name");
  w.refused(w.rename("main", "taken"), Code::FailedPrecondition, "of that name");
  w.refused(w.rename("refs", "x"), Code::FailedPrecondition, "geometry references");
  UT_CHECK(!dcc::layouts_detail::check_name("t", "layout", nul).ok()); /* no PropValue can hold it */
  UT_CHECK(content_hash(w.k()) == before && w.active() == "main");
  UT_CHECK(w.r.history.size() == 1 && w.r.history.canRedo() && w.r.journal(w.h).redo_count() == 1);
  UT_CHECK(w.r.ex.redo(w.r.ctx).ok() && !uv::has_layout(w.k(), "main") && w.active().empty());

  Box ice({"main"}, [](Complex<C> &k) { UT_CHECK(topo::freeze(k) == topo::FreezeResult::Ok); });
  ice.listed({"main"}, "");
  ice.refused(ice.remove("main"), Code::FailedPrecondition, "frozen");
  ice.refused(ice.rename("main", "x"), Code::FailedPrecondition, "frozen");
}

/* names to escape, one no string can hold, columns of a later version, and an
 * active name that no layout has */
void test_names()
{
  const std::string odd[] = {"UVMap.001", "a:b", "\xC3\xA9t\xC3\xA9", "50%", std::string(1000, 'x')};
  const std::string nul("ma\0in", 5);
  Box w({"main", nul}, [](Complex<C> &k) { k.verts.group().ensure<litestl::attr::Column<float>>("uv.main.later", 2.0f); });
  w.listed({"main"}, "", 1);
  std::string at = "main";
  for (const std::string &n : odd) {
    UT_CHECK(w.rename(at, n).ok() && holds(w.k(), n, 0) && !uv::has_layout(w.k(), at));
    w.listed({n}, "", 1);
    at = n;
  }
  UT_CHECK(w.rename(at, "main").ok() && w.k().verts.group().find_any("uv.main.later"));
  w.set_active("ghost");
  w.listed({"main"}, "", 1);
  /* renaming to it makes the layout the active one */
  const cd::Result<cd::PropertyBag> out = w.rename("main", "ghost");
  UT_CHECK(out.ok() && !out->get("wasActive")->asBool());
  w.listed({"ghost"}, "ghost", 1);
  UT_CHECK(w.remove("ghost").ok() && !w.k().verts.group().find_any("uv.ghost.later"));
  w.listed({}, "", 1);
  UT_CHECK(uv::has_layout(w.k(), nul));
}

void test_files()
{
  Box w({"main"});
  UT_CHECK(w.rename("main", "UVMap.001").ok());
  cd::Result<cd::BlockPayload> p = cd::writePayload(w.r.lib, w.h);
  const cd::Result<cd::BlockHandle> to = w.r.lib.create(dcc::complex_type<C>(), "To", nullptr);
  UT_CHECK(p.ok() && to.ok() && cd::readPayload(w.r.lib, *to, *p).ok());
  const Complex<C> &read = w.r.data(*to).complex();
  UT_CHECK(content_hash(read) == content_hash(w.k()) && holds(read, "UVMap.001", 0));
}

/* what a renderer asking for the two names gets */
void test_render()
{
  Box w({"main"});
  cd::GeometryAttribute want[2];
  want[0].name = "uv:main";
  want[1].name = "uv:other";
  want[0].componentCount = want[1].componentCount = 2;
  cd::GeometryBuffers g;
  UT_CHECK(g.init(want).ok());
  const auto given = [&](bool main, bool other) {
    UT_CHECK(g.update(w.r.ctx, w.h).ok() && g.valid());
    using S = cd::AttributeSource;
    UT_CHECK(g.attributeSource(0) == (main ? S::Given : S::Default));
    UT_CHECK(g.attributeSource(1) == (other ? S::Given : S::Default));
  };
  given(true, false);
  const std::vector<float> values(g.attribute(0).begin(), g.attribute(0).end());
  UT_CHECK(w.rename("main", "other").ok());
  given(false, true);
  UT_CHECK(values == std::vector<float>(g.attribute(1).begin(), g.attribute(1).end()));
  UT_CHECK(w.remove("other").ok());
  given(false, false);
  UT_CHECK(w.r.ex.undo(w.r.ctx).ok() && w.r.ex.undo(w.r.ctx).ok());
  given(true, false);
  UT_CHECK(values == std::vector<float>(g.attribute(0).begin(), g.attribute(0).end()));
}

/* a host with no scene types and no scene commands */
void test_no_scene()
{
  Box w({"main"}, {}, false);
  w.listed({"main"}, "");
  const cd::Result<cd::PropertyBag> out = w.rename("main", "x");
  UT_CHECK(out.ok() && !out->get("wasActive")->asBool());
  UT_CHECK(w.remove("x").ok() && w.r.ex.undo(w.r.ctx).ok() && w.r.ex.undo(w.r.ctx).ok());
  w.listed({"main"}, "");
}

} // namespace

int main()
{
  topo::register_column_types();
  test_delete_and_rename();
  test_refusals();
  test_names();
  test_files();
  test_render();
  test_no_scene();
  return ut_test_end();
}
