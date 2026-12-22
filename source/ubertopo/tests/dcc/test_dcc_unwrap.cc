/* ubertopo.complex.unwrap (plan 2026-12-20-uv-commands), against the UV API's
 * bulk path on a copy of the complex. The complex is a box, whose six faces
 * AUTO charting unwraps. With scene types, a block with no active UV set gets
 * the layout as its active one (plan 2026-12-22-unwrap-active-uv-set). */

#include "dcc_rig.h"

#include "coredcc/lib/io/load.h"
#include "coredcc/scene/active_attributes.h"
#include "coredcc/scene/builtins.h"

#include <chrono>
#include <cmath>
#include <functional>
#include <string>
#include <string_view>

namespace {

using Code = cd::StatusCode;
using litestl::math::float2;

struct Box {
  Rig r;
  cd::BlockHandle h;
  const cd::CommandDef *def = nullptr;

  /* with @p scene, a host that has coredcc's scene types, so blocks have
   * active names; without, as the rig is */
  explicit Box(const std::function<void(Complex<C> &)> &prepare = {}, bool faces = true, bool scene = false)
  {
    if (scene) {
      UT_CHECK(cd::registerSceneTypes(r.rt).ok());
    }
    Complex<C> k;
    if (faces) {
      test::GridBuilder<C> g;
      g.box({0, 0, 0}, {8, 4, 2});
      BuildReport br;
      RegionReport rr;
      UT_CHECK(g.b.build(k, br));
      UT_CHECK(build_regions(k, rr));
    }
    if (prepare) {
      prepare(k);
    }
    cd::Result<cd::BlockHandle> b = dcc::create_complex_block<C>(r.lib, "Box", std::move(k));
    UT_CHECK(b.ok());
    h = *b;
    r.lib.setFlag(h, cd::BlockFlags::FakeUser, true);
    def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexUnwrapCommand);
    UT_CHECK(def != nullptr);
  }
  const Complex<C> &k()
  {
    return r.data(h).complex();
  }
  ident::PersistentId hash()
  {
    return content_hash(k());
  }
  std::string active()
  {
    return std::string(cd::activeAttribute(r.lib, h, cd::GeometryRole::Uv));
  }
  /* sub-commands of the last step: setActive's */
  int subs()
  {
    return r.history.head() ? r.history.head()->subCount() : -1;
  }
  cd::PropertyBag inputs(std::string_view layout)
  {
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok());
    UT_CHECK(in.set("layout", cd::PropValue::ofString(layout)).ok());
    return in;
  }
  cd::Result<cd::PropertyBag> run(cd::PropertyBag in)
  {
    cd::Result<cd::PropertyBag> out = r.ex.run(r.ctx, *def, std::move(in));
    if (!out.ok()) {
      fprintf(stderr, "  unwrap: %s\n", out.status().message());
    }
    return out;
  }
  /* refused with nothing changed: not the complex, not what can be redone */
  void refused(cd::PropertyBag in, Code code, const char *text)
  {
    const ident::PersistentId before = hash();
    const int size = r.history.size(), cursor = r.history.cursor();
    const uint32_t undo = r.journal(h).undo_count(), redo = r.journal(h).redo_count();
    const cd::Status s = r.ex.run(r.ctx, *def, std::move(in)).status();
    const bool as_said = !s.ok() && s.code() == code && std::string(s.message()).find(text) != std::string::npos;
    UT_CHECK(as_said);
    if (!as_said) {
      fprintf(stderr, "  expected '%s', got: %s\n", text, s.ok() ? "ok" : s.message());
    }
    UT_CHECK(hash() == before && r.history.size() == size && r.history.cursor() == cursor);
    UT_CHECK(r.journal(h).undo_count() == undo && r.journal(h).redo_count() == redo);
  }
  /* the last command is one step, back and forth */
  void one_step(ident::PersistentId before, int size)
  {
    const ident::PersistentId after = hash();
    UT_CHECK(r.history.size() == size + 1);
    UT_CHECK(r.ex.undo(r.ctx).ok() && r.history.lastNotice().empty() && hash() == before);
    UT_CHECK(r.ex.redo(r.ctx).ok() && r.history.lastNotice().empty() && hash() == after);
  }
};

int64_t num(const cd::PropertyBag &b, const char *name)
{
  return b.get(name)->asInt();
}

/* set and unset corners; false if a set one is outside 0 to 1 */
bool in_unit(const Complex<C> &k, std::string_view layout, int &set, int &unset)
{
  const uv::LayoutView v = uv::LayoutView::of(k, layout);
  bool ok = bool(v);
  set = unset = 0;
  k.coedges.for_each_live([&](uint32_t c) {
    if (!v || !v.has_uv(c)) {
      unset++;
      return;
    }
    const float2 p = v.uv(c);
    set++;
    ok = ok && p[0] >= 0 && p[0] <= 1 && p[1] >= 0 && p[1] <= 1;
  });
  return ok;
}

void test_as_the_api()
{
  for (const uv::ChartingMode mode : {uv::ChartingMode::Seams, uv::ChartingMode::Auto, uv::ChartingMode::SeamsThenAuto}) {
    for (const uv::PackMode pack : {uv::PackMode::None, uv::PackMode::Texture, uv::PackMode::Lightmap}) {
      Box w;
      Complex<C> ref(w.k());
      UT_CHECK(uv::create_layout(ref, "main"));
      uv::UnwrapOptions o;
      o.layout = "main";
      o.charting.mode = mode;
      o.charting.charting.max_angle = 0.5;
      o.pack.mode = pack;
      o.pack.pages = uv::PageKind::Plain;
      o.pack.density_mode = uv::DensityMode::Fixed;
      o.pack.density = 20 * 256; /* the grid's unit is 1/256 */
      o.pack.resolution = 128;
      o.pack.padding = 3;
      o.pack.max_pages = 0;
      o.clear_unplaced = true;
      uv::UnwrapReport rep;
      UT_CHECK(uv::unwrap(ref, o, rep) == uv::UnwrapCode::Ok);

      cd::PropertyBag in = w.inputs("main");
      UT_CHECK(in.set("charting", cd::PropValue::ofEnum(int64_t(mode))).ok());
      UT_CHECK(in.set("maxAngle", cd::PropValue::ofFloat(0.5)).ok());
      UT_CHECK(in.set("pack", cd::PropValue::ofEnum(int64_t(pack))).ok());
      UT_CHECK(in.set("pageLayout", cd::PropValue::ofEnum(int64_t(uv::PageKind::Plain))).ok());
      UT_CHECK(in.set("density", cd::PropValue::ofFloat(20 * 256)).ok());
      UT_CHECK(in.set("resolution", cd::PropValue::ofInt(128)).ok());
      UT_CHECK(in.set("padding", cd::PropValue::ofFloat(3)).ok());
      const ident::PersistentId before = w.hash();
      const int size = w.r.history.size();
      cd::Result<cd::PropertyBag> out = w.run(std::move(in));
      UT_CHECK(out.ok());
      if (!out.ok()) {
        continue;
      }
      UT_CHECK(w.hash() == content_hash(ref));
      UT_CHECK(out->get("created")->asBool());
      UT_CHECK(num(*out, "charts") == rep.charts && num(*out, "faces") == 6 && num(*out, "excluded") == 0);
      UT_CHECK(num(*out, "failed") == rep.seam.failed && num(*out, "shrunk") == rep.pack.shrunk);
      UT_CHECK(num(*out, "unplaced") == int64_t(rep.pack.overflow) + rep.pack.zero_area);
      UT_CHECK(num(*out, "pageCount") == int64_t(rep.pack.page.size()));
      UT_CHECK(out->get("texelDensity")->asFloat() == (pack == uv::PackMode::None ? 0.0 : 20.0 * 256));
      if (pack != uv::PackMode::None) {
        UT_CHECK(num(*out, "pageCount") > 1); /* so the page column matters */
      }
      w.one_step(before, size);
    }
  }
}

void test_defaults_and_undo()
{
  Box w;
  const ident::PersistentId h0 = w.hash();
  cd::Result<cd::PropertyBag> out = w.run(w.inputs("main"));
  UT_CHECK(out.ok() && out->get("created")->asBool() && num(*out, "charts") > 1 && num(*out, "pageCount") == 1);
  UT_CHECK(w.r.journal(w.h).undo_count() == 2); /* the columns and the values */
  int set = 0, unset = 0;
  UT_CHECK(in_unit(w.k(), "main", set, unset) && set == 24 && unset == 0);
  w.one_step(h0, 0);

  /* again, coarser: no column to add */
  const ident::PersistentId h1 = w.hash();
  cd::PropertyBag in = w.inputs("main");
  UT_CHECK(in.set("resolution", cd::PropValue::ofInt(64)).ok());
  out = w.run(std::move(in));
  UT_CHECK(out.ok() && !out->get("created")->asBool());
  UT_CHECK(w.r.journal(w.h).undo_count() == 3);
  w.one_step(h1, 1);

  /* a second layout leaves the first alone */
  const ident::PersistentId h2 = w.hash();
  UT_CHECK(w.run(w.inputs("light")).ok());
  w.one_step(h2, 2);
  UT_CHECK(uv::layouts(w.k()).size() == 2);
  for (int i = 0; i < 3; i++) {
    UT_CHECK(w.r.ex.undo(w.r.ctx).ok());
  }
  UT_CHECK(w.hash() == h0 && uv::layouts(w.k()).size() == 0);
  const auto &c = w.r.data(w.h).journal_cell().clears;
  UT_CHECK(c.uncommanded == 0 && c.refused == 0);
}

void test_refusals()
{
  Box w;
  UT_CHECK(w.run(w.inputs("main")).ok());
  UT_CHECK(w.r.ex.undo(w.r.ctx).ok()); /* so there is something to redo */
  UT_CHECK(w.r.journal(w.h).redo_count() == 2);
  w.refused(w.inputs(""), Code::InvalidArgument, "no name");
  cd::PropertyBag in = w.inputs("main");
  UT_CHECK(in.set("resolution", cd::PropValue::ofInt(4)).ok());
  w.refused(std::move(in), Code::InvalidArgument, "padding");
  in = w.inputs("main");
  UT_CHECK(in.set("resolution", cd::PropValue::ofInt(256)).ok());
  UT_CHECK(in.set("padding", cd::PropValue::ofFloat(256)).ok());
  w.refused(std::move(in), Code::InvalidArgument, "padding");
  cd::PropertyBag none = w.def->newInputs();
  UT_CHECK(none.set("block", block_ptr(w.r.lib, w.h)).ok());
  w.refused(std::move(none), Code::FailedPrecondition, "needs input 'layout'");
  UT_CHECK(w.r.ex.redo(w.r.ctx).ok() && uv::has_layout(w.k(), "main"));

  /* each role's name taken by a column of another kind */
  const std::function<void(Complex<C> &)> taken[] = {
      [](Complex<C> &k) { k.coedges.group().ensure<litestl::attr::Column<float2>>("uv.main.coord"); },
      [](Complex<C> &k) { k.edges.group().ensure<litestl::attr::Column<float>>("uv.main.seam"); },
      [](Complex<C> &k) { k.coedges.group().ensure<litestl::attr::Column<float>>("uv.main.pin"); },
      [](Complex<C> &k) { k.faces.group().ensure<litestl::attr::Column<uint32_t>>("uv.main.chart"); },
      [](Complex<C> &k) { k.faces.group().ensure<litestl::attr::Column<float>>("uv.main.page"); }};
  for (const auto &t : taken) {
    Box x(t);
    x.refused(x.inputs("main"), Code::FailedPrecondition, "of another kind");
    UT_CHECK(x.run(x.inputs("other")).ok());
  }
  Box empty({}, false);
  empty.refused(empty.inputs("main"), Code::FailedPrecondition, "no faces");
}

/* numbers past their ranges are clamped, and the ends of the ranges are cheap */
void test_extremes()
{
  struct Case {
    double density, padding;
    int64_t resolution, pages;
  };
  for (const Case &c : {Case{1e300, -1, 4096, 0}, Case{1e6, 256, 16384, 0}, Case{0, 256, 4096, 0},
                        Case{0, -1, 1024, 4096}, Case{1e-9, 0, 1, 0}, Case{1e6, -1, 64, 1}, Case{0, -5, 5, -3}})
  {
    for (const uv::PageKind kind : {uv::PageKind::Udim, uv::PageKind::Plain}) {
      Box w;
      cd::PropertyBag in = w.inputs("main");
      UT_CHECK(in.set("density", cd::PropValue::ofFloat(c.density)).ok());
      UT_CHECK(in.set("padding", cd::PropValue::ofFloat(c.padding)).ok());
      UT_CHECK(in.set("resolution", cd::PropValue::ofInt(c.resolution)).ok());
      UT_CHECK(in.set("maxPages", cd::PropValue::ofInt(c.pages)).ok());
      UT_CHECK(in.set("pageLayout", cd::PropValue::ofEnum(int64_t(kind))).ok());
      const auto t0 = std::chrono::steady_clock::now();
      cd::Result<cd::PropertyBag> out = w.run(std::move(in));
      const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      UT_CHECK(out.ok());
      if (out.ok()) {
        printf("density %g padding %g resolution %lld maxPages %lld: %.2f s, %lld pages, %lld shrunk, %lld unplaced\n",
               c.density, c.padding, (long long)c.resolution, (long long)c.pages, secs, (long long)num(*out, "pageCount"),
               (long long)num(*out, "shrunk"), (long long)num(*out, "unplaced"));
        int set = 0, unset = 0;
        in_unit(w.k(), "main", set, unset);
        UT_CHECK((num(*out, "unplaced") > 0) == (unset > 0)); /* only charts without a place have no UVs */
      }
    }
  }
}

void test_names_and_files()
{
  Box w;
  const std::string names[] = {"UVMap.001", "a:b", "\xC3\xA9t\xC3\xA9", "50%", std::string(1000, 'x')};
  for (const std::string &n : names) {
    UT_CHECK(w.run(w.inputs(n)).ok());
    UT_CHECK(uv::has_layout(w.k(), n));
  }
  const auto got = uv::layouts(w.k());
  UT_CHECK(got.size() == 5);
  for (const std::string &n : names) {
    bool found = false;
    for (const auto &g : got) {
      found = found || std::string_view(g) == n;
    }
    UT_CHECK(found);
  }
  cd::Result<cd::BlockPayload> p = cd::writePayload(w.r.lib, w.h);
  UT_CHECK(p.ok());
  const cd::Result<cd::BlockHandle> to = w.r.lib.create(dcc::complex_type<C>(), "To", nullptr);
  UT_CHECK(to.ok() && cd::readPayload(w.r.lib, *to, *p).ok());
  const Complex<C> &read = w.r.data(*to).complex();
  UT_CHECK(content_hash(read) == w.hash() && uv::layouts(read).size() == 5);
}

/* the layout becomes the active UV set, if the block has none and can keep one */
void test_active_set()
{
  const auto scene = [](std::function<void(Complex<C> &)> prepare = {}) { return Box(prepare, true, true); };
  {
    Box w(scene());
    const ident::PersistentId h0 = w.hash();
    cd::Result<cd::PropertyBag> out = w.run(w.inputs("main"));
    UT_CHECK(out.ok() && out->get("created")->asBool() && out->get("madeActive")->asBool() && w.active() == "main");
    /* one step: the columns and the values in the journal, the name a sub-command */
    UT_CHECK(w.r.history.size() == 1 && w.r.journal(w.h).undo_count() == 2 && w.subs() == 1);
    const ident::PersistentId h1 = w.hash();
    UT_CHECK(w.r.ex.undo(w.r.ctx).ok() && w.hash() == h0 && w.active().empty() && !uv::has_layout(w.k(), "main"));
    UT_CHECK(w.r.ex.redo(w.r.ctx).ok() && w.hash() == h1 && w.active() == "main");
    /* another layout, or the same again, doesn't take over */
    for (const char *layout : {"light", "main"}) {
      out = w.run(w.inputs(layout));
      UT_CHECK(out.ok() && !out->get("madeActive")->asBool() && w.active() == "main" && w.subs() == 0);
    }
    /* deleted, it is no longer active; undo and redo put the name back and take it again */
    const cd::CommandDef *del = w.r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexDeleteLayoutCommand);
    cd::PropertyBag in = del->newInputs();
    UT_CHECK(in.set("block", block_ptr(w.r.lib, w.h)).ok() && in.set("layout", cd::PropValue::ofString("main")).ok());
    out = w.r.ex.run(w.r.ctx, *del, std::move(in));
    UT_CHECK(out.ok() && out->get("wasActive")->asBool() && w.active().empty());
    UT_CHECK(w.r.ex.undo(w.r.ctx).ok() && w.active() == "main");
    for (int i = 0; i < 3; i++) {
      UT_CHECK(w.r.ex.undo(w.r.ctx).ok());
    }
    UT_CHECK(w.hash() == h0 && w.active().empty());
    for (int i = 0; i < 3; i++) {
      UT_CHECK(w.r.ex.redo(w.r.ctx).ok() && w.active() == "main");
    }
    UT_CHECK(w.r.ex.redo(w.r.ctx).ok() && w.active().empty());
  }
  {
    /* a name already set stays, even one no layout has */
    Box w(scene());
    UT_CHECK(cd::setActiveAttribute(w.r.lib, w.h, cd::GeometryRole::Uv, "ghost").ok());
    cd::Result<cd::PropertyBag> out = w.run(w.inputs("main"));
    UT_CHECK(out.ok() && !out->get("madeActive")->asBool() && w.active() == "ghost" && w.subs() == 0);
  }
  {
    /* a layout that exists, unwrapped on a block with no name */
    Box w(scene([](Complex<C> &k) { UT_CHECK(uv::create_layout(k, "main")); }));
    cd::Result<cd::PropertyBag> out = w.run(w.inputs("main"));
    UT_CHECK(out.ok() && !out->get("created")->asBool() && out->get("madeActive")->asBool() && w.active() == "main");
  }
  {
    /* refused: no name */
    Box w(scene());
    w.refused(w.inputs(""), Code::InvalidArgument, "no name given");
    UT_CHECK(w.active().empty());
  }
  {
    /* names this build can't read are kept, and the unwrap still works */
    Box w(scene());
    cd::OpaqueAttachment unread;
    unread.typeName = cd::kActiveAttributesType;
    unread.payload.version = 99;
    UT_CHECK(w.r.lib.attachOpaque(w.h, unread).ok());
    cd::Result<cd::PropertyBag> out = w.run(w.inputs("main"));
    const cd::TypeId t = cd::TypeId::of(cd::kActiveAttributesType);
    UT_CHECK(out.ok() && !out->get("madeActive")->asBool() && w.subs() == 0);
    UT_CHECK(w.r.lib.hasAttachment(w.h, t) && !w.r.lib.attachment(w.h, t));
  }
  {
    /* a host without scene types: no name, and the unwrap works */
    Box w;
    cd::Result<cd::PropertyBag> out = w.run(w.inputs("main"));
    UT_CHECK(out.ok() && !out->get("madeActive")->asBool() && w.active().empty() && w.subs() == 0);
  }
}

} // namespace

int main()
{
  topo::register_column_types();
  test_as_the_api();
  test_defaults_and_undo();
  test_refusals();
  test_extremes();
  test_names_and_files();
  test_active_set();
  return ut_test_end();
}
