#pragma once

/* test_dcc_random's steps that run a command, other than World::step's own:
 * the render buffers' check, the face searches, a set, an unwrap, a layout
 * change, the occupancy marks, a drag by path and a move by positions (split
 * from test_dcc_random.cc). */

#include "world.h"

#include "ubertopo/dcc/complex_positions.h"

#include <algorithm>
#include <cstring>

namespace {

struct WorldCommands : WorldBase {
  using WorldBase::WorldBase;

  /* a block's kept buffers, brought up to date, against fresh ones: a version
   * that came back with other content would leave the kept ones stale */
  std::map<cd::BlockId, std::unique_ptr<cd::GeometryBuffers>> kept;
  static void init_render(cd::GeometryBuffers &g)
  {
    static const struct {
      const char *name;
      int n;
    } kWant[] = {{"normal", 3}, {"face", 1}, {"uv:main", 2}, {"uv:light", 2}, {"uv:UVMap.001", 2}};
    cd::GeometryAttribute want[5];
    for (int a = 0; a < 5; a++) {
      want[a].name = kWant[a].name;
      want[a].componentCount = kWant[a].n;
    }
    UT_CHECK(g.init(want).ok());
  }
  void check_render(cd::BlockHandle h)
  {
    std::unique_ptr<cd::GeometryBuffers> &g = kept[r.lib.get(h)->id()];
    if (!g) {
      g = std::make_unique<cd::GeometryBuffers>();
      init_render(*g);
    }
    cd::GeometryBuffers fresh;
    init_render(fresh);
    UT_CHECK(g->update(r.ctx, h).ok() && fresh.update(r.ctx, h).ok() && fresh.validate().ok());
    const auto same = [](const auto &x, const auto &y) {
      return x.size() == y.size() && std::equal(x.begin(), x.end(), y.begin());
    };
    bool ok = same(g->positions(), fresh.positions()) && same(g->indices(), fresh.indices()) &&
              g->skipped() == fresh.skipped() && g->approximated() == fresh.approximated();
    for (int a = 0; a < 5; a++) {
      ok = ok && same(g->attribute(a), fresh.attribute(a)) && g->attributeSource(a) == fresh.attributeSource(a);
    }
    UT_CHECK(ok);
  }

  /* every face and its distance from a corner of the bounds, by scanning the
   * faces and through the editor's face BVH (plan 2026-12-20-spatial-face-bvh) */
  using Near = std::vector<std::pair<int32_t, double>>;
  static Near near_faces(const ComplexBlock<C> &b, dcc::FaceSearch how)
  {
    const cd::Box3d box = dcc::spatial_detail::local_bounds(b);
    Near out;
    if (box.empty()) {
      return out;
    }
    cd::NearestOptions o;
    o.domain = cd::ElementDomain::Face;
    o.maxCount = 1 << 20;
    cd::mat4d w;
    w.identity();
    const cd::NearQuery q(litestl::math::double3(box.min[0], box.min[1], box.min[2]), 1e9, o, w);
    cd::NearSink sink(q);
    b.spatial_cache().face_search = how;
    dcc::spatial_detail::closest_elements(b, q, sink);
    b.spatial_cache().face_search = dcc::FaceSearch::Auto;
    for (const cd::NearHit &h : sink.hits()) {
      out.emplace_back(h.element, h.distance);
    }
    return out;
  }
  static Near faces_by_scan(const ComplexBlock<C> &b)
  {
    return near_faces(b, dcc::FaceSearch::Scan);
  }
  static Near faces_by_tree(const ComplexBlock<C> &b)
  {
    return near_faces(b, dcc::FaceSearch::Tree);
  }

  /* one complex.set, as a top-level command or into an open group */
  void set_weight(cd::BlockHandle h, uint64_t gesture, int i)
  {
    auto c = ctx_for(h);
    const cd::Status s = cd::setValueUndo(*c, weight_path(h), cd::PropValue::ofFloat(double(take_n())), gesture);
    UT_CHECK(s.ok());
    if (!s.ok()) {
      fprintf(stderr, "  step %d: set: %s\n", i, s.message());
    }
    st.sets++;
  }

  /* ubertopo.complex.unwrap into one of three layouts, on a small page */
  void unwrap(cd::BlockHandle h, int i)
  {
    static const char *const kNames[] = {"main", "light", "UVMap.001"};
    const char *name = kNames[rng.below(3)];
    const bool had = uv::has_layout(r.data(h).complex(), name);
    const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexUnwrapCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok());
    UT_CHECK(in.set("layout", cd::PropValue::ofString(name)).ok());
    UT_CHECK(in.set("charting", cd::PropValue::ofEnum(int64_t(rng.below(3)))).ok());
    UT_CHECK(in.set("pack", cd::PropValue::ofEnum(int64_t(rng.below(3)))).ok());
    UT_CHECK(in.set("resolution", cd::PropValue::ofInt(64)).ok());
    UT_CHECK(in.set("padding", cd::PropValue::ofFloat(1)).ok());
    const std::string was(cd::activeAttribute(r.lib, h, cd::GeometryRole::Uv));
    Probe p;
    p.probe_start(r.data(h).complex());
    cd::Result<cd::PropertyBag> out = r.ex.run(r.ctx, *def, std::move(in));
    UT_CHECK(out.ok());
    if (!out.ok()) {
      fprintf(stderr, "  step %d: unwrap: %s\n", i, out.status().message());
      return;
    }
    p.post = content_hash(r.data(h).complex());
    p.has_post = true;
    r.occupancy_probes[r.history.head()->command().as<dcc::ComplexUnwrap>()] = p;
    UT_CHECK(out->get("created")->asBool() == !had && uv::has_layout(r.data(h).complex(), name));
    /* a block with no active UV set gets this layout as its active one */
    UT_CHECK(out->get("madeActive")->asBool() == was.empty());
    UT_CHECK(cd::activeAttribute(r.lib, h, cd::GeometryRole::Uv) == (was.empty() ? std::string(name) : was));
    st.unwraps++;
    st.unwraps_created += !had;
  }

  /* a layout deleted or renamed, half the time after it was made active. It
   * succeeds exactly if the layout exists and the new name is free */
  void change_layout(cd::BlockHandle h, int i)
  {
    static const char *const kNames[] = {"main", "light", "UVMap.001"};
    const std::string name = kNames[rng.below(3)], to = kNames[rng.below(3)];
    const bool rename = rng.below(2) == 0;
    const auto has = [&](const std::string &n) { return uv::has_layout(r.data(h).complex(), n); };
    const auto active = [&] { return std::string(cd::activeAttribute(r.lib, h, cd::GeometryRole::Uv)); };
    const cd::CommandRegistry &reg = r.rt.ext<cd::CommandRegistry>();
    const bool had = has(name), free = !has(to);
    if (had && active() != name && rng.below(2) == 0) {
      const cd::CommandDef *set = reg.find(cd::kSetActiveAttributeCommand);
      cd::PropertyBag in = set->newInputs();
      UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok() && in.set("set", cd::PropValue::ofString(name)).ok());
      UT_CHECK(r.ex.run(r.ctx, *set, std::move(in)).ok());
    }
    const std::string was = active();
    const cd::CommandDef *def = reg.find(rename ? dcc::kComplexRenameLayoutCommand : dcc::kComplexDeleteLayoutCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok() && in.set("layout", cd::PropValue::ofString(name)).ok());
    if (rename) {
      UT_CHECK(in.set("name", cd::PropValue::ofString(to)).ok());
    }
    const bool want = had && (!rename || free);
    Probe p;
    p.probe_start(r.data(h).complex());
    const int size = r.history.size(), cursor = r.history.cursor();
    cd::Result<cd::PropertyBag> out = r.ex.run(r.ctx, *def, std::move(in));
    UT_CHECK(out.ok() == want);
    if (out.ok() != want) {
      fprintf(stderr, "  step %d: %s: %s\n", i, def->name().c_str(), out.ok() ? "ok" : out.status().message());
    }
    const ident::PersistentId after = content_hash(r.data(h).complex());
    if (!out.ok()) {
      UT_CHECK(after == p.pre && active() == was && r.history.size() == size && r.history.cursor() == cursor);
      st.layout_refused++;
      return;
    }
    p.post = after;
    p.has_post = true;
    cd::Command c = r.history.head()->command();
    r.occupancy_probes[rename ? static_cast<const void *>(c.as<dcc::ComplexRenameLayout>()) :
                                static_cast<const void *>(c.as<dcc::ComplexDeleteLayout>())] = p;
    UT_CHECK(!has(name) && (!rename || has(to)) && out->get("wasActive")->asBool() == (was == name));
    UT_CHECK(active() == (was != name ? was : rename ? to : std::string()));
    (rename ? st.layout_renames : st.layout_deletes)++;
    st.layout_active += was == name;
  }

  /* ubertopo.complex.setOccupancy on a random side. Box faces have four
   * vertices and point outwards. Sheet faces have three vertices and have the
   * outside on both sides. */
  void mark(cd::BlockHandle h, int i)
  {
    const Complex<C> &k = r.data(h).complex();
    uint32_t row = dcc::datapath_detail::nth_live(k, Grp::Faces, int64_t(rng.below(k.faces.live_count())));
    if (rng.below(2) == 0) {
      row = dcc::datapath_detail::nth_live(k, Grp::Faces, int64_t(rng.below(6)));
    }
    int corners = 0;
    k.for_each_loop(FaceRef(row), [&](LoopRef l) { k.for_each_coedge(l, [&](CoedgeRef) { corners++; }); });
    const int side = int(rng.below(4) != 0); /* mostly the back */
    const bool inside = corners == 4 && side == 1;
    const topo::Occupancy v = topo::Occupancy(rng.below(3));
    const bool dirty = k.regions_dirty;
    const ident::PersistentId before = content_hash(k);
    const ident::PersistentId id = k.faces.template get<".id">()[row];
    const cd::Status s = r.run_occupancy(h, id, side, v);
    UT_CHECK(s.ok() == inside);
    if (s.ok() != inside) {
      fprintf(stderr, "  step %d: mark: %s\n", i, s.ok() ? "ok" : s.message());
    }
    if (s.ok()) {
      auto c = ctx_for(h);
      const cd::Result<cd::PropValue> got = cd::getValue(*c, "faces[\"" + dcc::id_key(id) + "\"].occupancyBack");
      UT_CHECK(got.ok() && got->asEnum() == int64_t(v));
      st.marks++;
      st.marks_dirty += dirty;
    }
    else {
      UT_CHECK(content_hash(k) == before && k.regions_dirty == dirty);
      st.marks_refused++;
      st.marks_refused_dirty_redo += dirty && r.history.canRedo() && r.journal(h).redo_count() > 0;
    }
  }

  /* ubertopo.complex.setOccupancyAt at a random point of the box's
   * neighbourhood: on half-integer grid points mostly, on integer ones (often on
   * faces) sometimes. The object's transform is the identity. Checked against
   * the oracle over the regions (rebuilt on a copy when dirty):
   *  - a success marks the region the oracle finds, through the output face
   *    side, and nothing claims the point twice;
   *  - the outside, a face and a point two regions claim are refused;
   *  - a refusal changes no hash and costs no redo. */
  void mark_at(cd::BlockHandle h, int i)
  {
    const Complex<C> &k = r.data(h).complex();
    const double u = test::unit<C>();
    d3 g;
    for (int j = 0; j < 3; j++) {
      g[j] = double(int64_t(rng.below(7)) - 1) + (rng.below(4) == 0 ? 0.0 : 0.5);
    }
    const d3 world(g[0] * u, g[1] * u, g[2] * u);
    const topo::Occupancy v = topo::Occupancy(rng.below(3));
    const bool dirty = k.regions_dirty;
    const ident::PersistentId before = content_hash(k);
    /* the oracle, on clean regions */
    Complex<C> copy(k);
    bool built = true;
    if (copy.regions_dirty) {
      RegionReport rr;
      built = build_regions(copy, rr);
    }
    uint32_t want = NONE;
    bool touching = false;
    if (built) {
      const test::Oracle<C> o(copy);
      const geom::Point<C> p(world[0], world[1], world[2]);
      touching = !o.touching(p).empty();
      want = touching ? NONE : o.region(p);
    }
    const ident::PersistentId want_id = want == NONE ? ident::kNoId : copy.regions.template get<".id">()[want];
    ident::PersistentId face{};
    int side = -1;
    const cd::Status s = r.run_occupancy_at(h, world, v, &face, &side);
    const bool may = built && !touching && want != NONE && want != 0;
    UT_CHECK(!s.ok() || may);
    if (s.ok() && !may) {
      fprintf(stderr, "  step %d: mark at (%g, %g, %g): ok, the oracle says %u\n", i, g[0], g[1], g[2], want);
    }
    if (s.ok()) {
      const topo::IdLookup l = r.data(h).editor().find_id(Grp::Faces, face);
      UT_CHECK(l.count == 1 && (side == 0 || side == 1));
      if (l.count == 1) {
        const RegionRef rg = r.data(h).complex().region(FaceRef(l.row), uint32_t(side));
        UT_CHECK(r.data(h).complex().regions.template get<".id">()[rg.i] == want_id);
        auto c = ctx_for(h);
        const cd::Result<cd::PropValue> got = cd::getValue(
            *c, "faces[\"" + dcc::id_key(face) + "\"]." + (side == 0 ? "occupancyFront" : "occupancyBack"));
        UT_CHECK(got.ok() && got->asEnum() == int64_t(v));
      }
      st.at_marks++;
      st.at_dirty += dirty;
    }
    else {
      UT_CHECK(content_hash(k) == before && k.regions_dirty == dirty);
      st.at_refused++;
      st.at_refused_dirty_redo += dirty && r.history.canRedo() && r.journal(h).redo_count() > 0;
      /* inside one region, off every face: only nearness may refuse it */
      if (may) {
        st.at_inside_refused++;
        const bool near = std::string(s.message()).find("too near a face") != std::string::npos;
        UT_CHECK(near);
        if (!near) {
          fprintf(stderr, "  step %d: mark at (%g, %g, %g): %s\n", i, g[0], g[1], g[2], s.message());
        }
      }
    }
  }

  /* ubertopo.complex.drag: 1-4 ticks writing one or two paths; commit,
   * cancel, or an undo (which cancels) */
  void drag_by_path(cd::BlockHandle h, int i)
  {
    auto c = ctx_for(h);
    const std::string p1 = weight_path(h), p2 = weight_path(h);
    const bool two = p1 != p2 && rng.below(2) == 0;
    const ident::PersistentId h0 = content_hash(r.data(h).complex());
    const int size0 = r.history.size();
    const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexDragCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok());
    const cd::Status b = r.ex.beginInteractive(*c, *def, std::move(in));
    UT_CHECK(b.ok());
    if (!b.ok()) {
      fprintf(stderr, "  step %d: drag by path: %s\n", i, b.message());
      return;
    }
    /* begin cleared a journal an outside write made stale: this is the hash a
     * cancel comes back to */
    const ident::PersistentId h1 = content_hash(r.data(h).complex());
    (void)h0;
    double v1 = 0, v2 = 0;
    const int ticks = 1 + int(rng.below(4));
    for (int t = 0; t < ticks; t++) {
      v1 = double(take_n());
      UT_CHECK(cd::writeInteractive(*c, p1, cd::PropValue::ofFloat(v1)).ok());
      if (two) {
        v2 = double(take_n());
        UT_CHECK(cd::writeInteractive(*c, p2, cd::PropValue::ofFloat(v2)).ok());
      }
    }
    const uint64_t e = rng.below(20);
    if (e < 12) {
      UT_CHECK(r.ex.commit(*c).ok());
      /* every path it wrote, at its last value */
      UT_CHECK(get_f(*c, p1) == v1 && (!two || get_f(*c, p2) == v2));
      UT_CHECK(r.history.cursor() == r.history.size());
      st.path_drags++;
      st.path_drags_two += two;
    }
    else {
      UT_CHECK((e < 17 ? r.ex.cancel(*c) : r.ex.undo(*c)).ok());
      UT_CHECK(content_hash(r.data(h).complex()) == h1 && r.history.size() == size0);
    }
    UT_CHECK(!r.ex.interactiveOpen());
  }

  /* ubertopo.complex.setPositions (forgedcc's script geometry plan §3.5). Half
   * the time every live vertex, by whole units that put the bounds' low corner
   * (the box's) back near the origin, so that mark_at's points still reach the
   * box: a translation keeps every face exactly planar, so it succeeds. Else
   * one vertex a unit along an axis, which bends its faces (refused) unless
   * none is at it; or that vertex given twice, refused before the exec. The
   * translation can be by nothing, which is no undo step. */
  void move_positions(cd::BlockHandle h, int i)
  {
    const Complex<C> &k = r.data(h).complex();
    std::vector<uint32_t> rows;
    k.verts.for_each_live([&](uint32_t v) { rows.push_back(v); });
    if (rows.empty()) {
      return;
    }
    const double u = test::unit<C>();
    const int mode = int(rng.below(8)); /* 0-3 every vertex, 4-6 one, 7 one twice */
    std::vector<uint32_t> moved;
    std::vector<double> ps;
    if (mode < 4) {
      d3 lo = k.pos(VertRef(rows[0]));
      for (const uint32_t v : rows) {
        const d3 p = k.pos(VertRef(v));
        for (int j = 0; j < 3; j++) {
          lo[j] = std::min(lo[j], p[j]);
        }
      }
      d3 d;
      for (int j = 0; j < 3; j++) {
        const int64_t t = int64_t(rng.below(3)) - 1;
        d[j] = double(t) * u - lo[j];
      }
      moved = rows;
      for (const uint32_t v : rows) {
        const d3 p = k.pos(VertRef(v));
        ps.insert(ps.end(), {p[0] + d[0], p[1] + d[1], p[2] + d[2]});
      }
    }
    else {
      const uint32_t v = rows[rng.below(rows.size())];
      const int axis = int(rng.below(3));
      const double by = rng.below(2) == 0 ? -u : u;
      d3 p = k.pos(VertRef(v));
      p[axis] += by;
      moved = {v};
      ps = {p[0], p[1], p[2]};
      if (mode == 7) {
        moved.push_back(v);
        ps.insert(ps.end(), {p[0], p[1], p[2]});
      }
    }
    std::vector<uint8_t> ids(16 * moved.size());
    for (size_t j = 0; j < moved.size(); j++) {
      dcc::views_detail::put_id(ids.data() + 16 * j, k.vert_id(VertRef(moved[j])));
    }
    const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexSetPositionsCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok());
    UT_CHECK(in.set("ids", cd::PropValue::ofBytes(std::span<const uint8_t>(ids.data(), ids.size()))).ok());
    UT_CHECK(in.set("positions", cd::PropValue::ofBytes(std::span<const uint8_t>(
                                     reinterpret_cast<const uint8_t *>(ps.data()), ps.size() * sizeof(double))))
                 .ok());
    bool still = true; /* every vertex is there already, to the last bit */
    for (size_t j = 0; j < moved.size(); j++) {
      const d3 at = k.pos(VertRef(moved[j]));
      for (int c = 0; c < 3; c++) {
        const double was = at[c];
        still = still && std::memcmp(&was, &ps[3 * j + size_t(c)], sizeof(double)) == 0;
      }
    }
    const ident::PersistentId before = content_hash(k);
    const int steps0 = r.history.size();
    const uint64_t serial0 = r.history.state().serial, version0 = k.version();
    Probe p;
    p.probe_start(k);
    const cd::Result<cd::PropertyBag> out = r.ex.run(r.ctx, *def, std::move(in));
    if (mode < 4) {
      UT_CHECK(out.ok());
      if (!out.ok()) {
        fprintf(stderr, "  step %d: a translation: %s\n", i, out.status().message());
      }
    }
    if (mode == 7) {
      UT_CHECK(!out.ok() && out.status().code() == cd::StatusCode::InvalidArgument);
    }
    if (out.ok() && still) {
      UT_CHECK(r.history.state().serial == serial0 && k.version() == version0 && content_hash(k) == before);
      UT_CHECK(uint64_t(out->get("version")->asInt()) == version0);
      st.moves_still++;
    }
    else if (out.ok()) {
      p.post = content_hash(r.data(h).complex());
      p.has_post = true;
      r.occupancy_probes[r.history.head()->command().as<dcc::ComplexSetPositions<C>>()] = p;
      UT_CHECK(uint64_t(out->get("version")->asInt()) == r.data(h).complex().version());
      st.moves++;
    }
    else {
      UT_CHECK(content_hash(r.data(h).complex()) == before && r.history.size() == steps0);
      st.moves_refused++;
    }
  }
};

} // namespace
