/* ubertopo.complex.chamfer: what it refuses, with which status, text and element. The mesh, its version and what can be undone
 * stay as they were. */

#include "dcc_rig.h"

#include "chamfer_command.h"

#include "../support/curve_fixture.h"
#include "ubertopo/ops/chamfer/corner_log.h"

#include <cmath>
#include <limits>
#include <set>

namespace {

using namespace chamfer_test;
using Refusal = ops::ChamferRefusal;

std::set<Refusal> g_seen;

/* Runs the command and expects this status and text. @p planned: the commit didn't refuse it, so the version stays too. */
bool wrong(Chamfers &t, const Inputs &in, SC code, const std::string &what, bool planned = true)
{
  const PersistentId h0 = t.hash();
  const uint64_t version = t.k().version();
  const int steps = t.r.history.size(), cursor = t.r.history.cursor();
  const uint32_t undo = t.outside ? 0 : t.r.journal(t.h).undo_count();
  t.outside = false;
  const cd::Status s = t.run(in).status();
  const bool same = t.hash() == h0 && t.r.history.size() == steps && t.r.history.cursor() == cursor &&
                    t.r.journal(t.h).undo_count() == undo && (!planned || t.k().version() == version);
  if (!same) {
    fprintf(stderr, "  the mesh, its version or the history changed\n");
  }
  return has(s, code, "ubertopo.complex.chamfer: " + what) && same;
}

/* The same for a refusal with a name: "Name at edge K: text". @p canRun finds it, if @p early. */
bool refuse(Chamfers &t, const Inputs &in, SC code, Refusal r, const char *kind, PersistentId id, const std::string &text,
            bool early = false)
{
  g_seen.insert(r);
  const std::string at = id == ident::kNoId ? "" : std::string(" at ") + kind + " " + dcc::id_key(id).c_str();
  const bool can = t.can_run(in).ok();
  if (can == early) {
    fprintf(stderr, "  canRun %s this\n", can ? "allows" : "refuses");
  }
  return wrong(t, in, code, ops::chamfer_refusal_name(r) + at + ": " + text) && can != early;
}

Inputs operator+(Inputs a, const Inputs &b)
{
  a.insert(a.end(), b.begin(), b.end());
  return a;
}

constexpr SC kArg = SC::InvalidArgument, kState = SC::FailedPrecondition;

/* What the command finds itself. */
void test_reader()
{
  Chamfers t(box(4, 5, 6));
  const PersistentId e = t.edge({0, 0, 0}, {4, 0, 0}), other = t.edge({0, 5, 0}, {4, 5, 0}), v = t.vert({0, 0, 0}),
                     none = vert_name(77);
  const PersistentId front = face_name(0);
  const Inputs edge = {{"ids", ids({e})}}, one = edge + Inputs{{"distance", num(1)}}, d1 = {{"distance", num(1)}};
  const std::string none_key = dcc::id_key(none).c_str();
  const double inf = std::numeric_limits<double>::infinity();

  /* edges */
  UT_CHECK(refuse(t, d1 + Inputs{{"ids", ids({})}}, kArg, Refusal::NoEdges, "", ident::kNoId, "no edges to chamfer", true));
  UT_CHECK(refuse(t, d1 + Inputs{{"keys", list({})}}, kArg, Refusal::NoEdges, "", ident::kNoId, "no edges to chamfer", true));
  UT_CHECK(wrong(t, d1, kArg, "no keys or ids given"));
  UT_CHECK(wrong(t, d1 + Inputs{{"ids", ids({none})}}, SC::NotFound, "no edge has the key " + none_key));
  UT_CHECK(wrong(t, one + Inputs{{"expectVersion", V::ofInt(int64_t(t.k().version()) + 1)}}, kState, "the complex moved on"));
  UT_CHECK(t.can_run(one + Inputs{{"expectVersion", V::ofInt(int64_t(t.k().version()))}}).ok());

  /* distances */
  UT_CHECK(wrong(t, edge, kArg, "no distance given: give distance, or distances with two numbers for each edge"));
  UT_CHECK(wrong(t, one + Inputs{{"distances", numbers({1, 1})}}, kArg, "give distance or distances, not both"));
  UT_CHECK(wrong(t, edge + Inputs{{"distances", numbers({1, 1})}, {"distanceB", num(1)}}, kArg, "distanceB is only for use with"));
  UT_CHECK(wrong(t, edge + Inputs{{"distances", numbers({1})}}, kArg, "distances has 1 numbers, but it takes 2"));
  UT_CHECK(wrong(t, edge + Inputs{{"distances", numbers({1, 1, 1, 1})}}, kArg, "distances has 4 numbers, but it takes 2"));
  for (const double bad : {0.0, -1.0, inf}) {
    const std::string is = " is " + dcc::short_number(bad) + ": a distance has to be larger than 0, and finite";
    UT_CHECK(refuse(t, edge + Inputs{{"distance", num(bad)}}, kArg, Refusal::BadDistance, "", ident::kNoId, "distance" + is, true));
    UT_CHECK(refuse(t, one + Inputs{{"distanceB", num(bad)}}, kArg, Refusal::BadDistance, "", ident::kNoId, "distanceB" + is, true));
    UT_CHECK(refuse(t, {{"ids", ids({e, other})}, {"distances", numbers({1, 1, 1, bad})}}, kArg, Refusal::BadDistance, "edge", other,
                    "distances[3]" + is, true));
  }

  /* sides */
  UT_CHECK(wrong(t, one + Inputs{{"sideKeys", list({key(front)})}, {"sideIds", ids({front})}}, kArg, "give sideKeys or sideIds, not both"));
  UT_CHECK(wrong(t, one + Inputs{{"sideKeys", list({})}}, kArg, "sideKeys has 0 faces, but 1 edge is given"));
  UT_CHECK(wrong(t, d1 + Inputs{{"ids", ids({e, other})}, {"sideIds", ids({front})}}, kArg, "sideIds has 1 faces, but 2 edges are given"));
  UT_CHECK(wrong(t, one + Inputs{{"sideIds", bytes(Bytes(15))}}, kArg, "sideIds has 15 bytes, not a multiple of 16"));
  UT_CHECK(wrong(t, one + Inputs{{"sideKeys", list({key(none)})}}, SC::NotFound, "sideKeys[0]: no face has the key " + none_key));
  UT_CHECK(wrong(t, one + Inputs{{"sideIds", ids({none})}}, SC::NotFound, "sideIds[0]: no face has the key " + none_key));
  UT_CHECK(wrong(t, one + Inputs{{"sideKeys", list({text("front")})}}, kArg, "sideKeys[0] isn't a key: a key is 32"));

  /* materials of edges */
  const auto edges = [&](const std::vector<V> &v) { return one + Inputs{{"edgeMaterials", list(v)}}; };
  const auto side = [&](PersistentId id) { return fields({{"key", key(id)}, {"material", text("SIDE_A")}}); };
  UT_CHECK(refuse(t, edges({side(other)}), kArg, Refusal::BadOverride, "edge", other, "edgeMaterials[0] is for an edge that isn't", true));
  UT_CHECK(refuse(t, edges({side(e), side(e)}), kArg, Refusal::BadOverride, "edge", e, "edgeMaterials[1] is the second one", true));
  UT_CHECK(wrong(t, edges({side(none)}), SC::NotFound, "edgeMaterials[0].key: no edge has the key " + none_key));
  UT_CHECK(wrong(t, edges({side(e), fields({{"key", text("x")}, {"material", text("SIDE_A")}})}), kArg, "edgeMaterials[1].key isn't a key"));

  /* corners */
  const auto corner = [&](const Inputs &what) { return one + Inputs{{"corners", list({fields(Inputs{{"key", key(v)}} + what)})}}; };
  UT_CHECK(wrong(t, one + Inputs{{"corners", list({fields({{"key", key(none)}})})}}, SC::NotFound, "corners[0].key: no vertex has the key"));
  UT_CHECK(refuse(t, one + Inputs{{"corners", list({fields({{"key", key(v)}}), fields({{"key", key(v)}})})}}, kArg, Refusal::BadChoice,
                  "vertex", v, "corners[1] is the second one for this vertex", true));
  for (const auto &[way, what] : {std::pair(Bytes{}, "is empty"), {Bytes{2}, "starts with 2"}, {Bytes(7, 1), "has 7 bytes"}}) {
    UT_CHECK(refuse(t, corner({{"way", bytes(way)}}), kArg, Refusal::BadChoice, "vertex", v, std::string("corners[0].way ") + what, true));
  }
  Bytes patch(35);
  patch[0] = 1, patch[17] = 6;
  UT_CHECK(refuse(t, corner({{"way", bytes(patch)}}), kArg, Refusal::BadChoice, "vertex", v, "corners[0].way has a plane of the kind 6", true));

  /* a value and CUSTOM need each other */
  const Inputs custom = {{"material", text("CUSTOM")}}, value = {{"materialValue", bytes(Bytes(4))}};
  const auto of_edge = [&](const Inputs &what) { return edges({fields(Inputs{{"key", key(e)}} + what)}); };
  UT_CHECK(wrong(t, one + custom, kArg, "material is CUSTOM, but there is no materialValue"));
  UT_CHECK(wrong(t, one + value, kArg, "materialValue is only for the material CUSTOM"));
  UT_CHECK(wrong(t, of_edge(custom), kArg, "edgeMaterials[0].material is CUSTOM, but"));
  UT_CHECK(wrong(t, of_edge(Inputs{{"material", text("SIDE_B")}} + value), kArg, "edgeMaterials[0].materialValue is only for"));
  UT_CHECK(wrong(t, corner(custom), kArg, "corners[0].material is CUSTOM, but"));
  UT_CHECK(wrong(t, corner(value), kArg, "corners[0].materialValue is only for"));

  /* what the property system refuses by itself */
  cd::PropertyBag bag = t.def->newInputs();
  UT_CHECK(!bag.set("style", text("ROUND")).ok() && !bag.set("material", text("SIDE_C")).ok());
  UT_CHECK(!bag.set("corners", list({fields({{"key", key(v)}, {"stlye", text("FLAT")}})})).ok());
  UT_CHECK(!bag.set("distance", num(std::nan(""))).ok());
  UT_CHECK(!t.run(edges({fields({{"key", key(e)}})})).ok()); /* without a material */
  UT_CHECK(!t.r.ex.run(t.r.ctx, *t.def, t.def->newInputs()).ok());
  t.r.check({t.r.a, t.r.b, t.h});
}

/* What the operator says about the inputs. */
void test_input()
{
  Chamfers t(box(4, 5, 6), {}, true, [](Complex<C> &k) {
    k.faces.group().ensure<litestl::attr::Column<int32_t>>("mat");
    k.faces.group().ensure<litestl::attr::BoolColumn>("flag");
    k.edges.group().ensure<litestl::attr::Column<int32_t>>("crease");
  });
  const PersistentId e = t.edge({0, 0, 0}, {4, 0, 0}), v = t.vert({0, 0, 0}), away = t.vert({0, 5, 0});
  const Inputs one = {{"ids", ids({e})}, {"distance", num(1)}};
  UT_CHECK(wrong(t, {{"ids", ids({e, e})}, {"distance", num(1)}}, kArg, "the edge " + std::string(dcc::id_key(e).c_str()) + " is given twice"));
  UT_CHECK(refuse(t, one + Inputs{{"sideIds", ids({face_name(4)})}}, kArg, Refusal::NotASide, "edge", e, "side A isn't one of the edge's"));
  const auto corner = [&](PersistentId id, const Inputs &what) {
    return one + Inputs{{"corners", list({fields(Inputs{{"key", key(id)}} + what)})}};
  };
  for (const Inputs &what : {Inputs{}, Inputs{{"style", text("FLAT")}}}) {
    UT_CHECK(refuse(t, corner(away, what), kArg, Refusal::BadChoice, "vertex", away, "there is a choice for a vertex where no chamfer ends"));
  }
  UT_CHECK(refuse(t, corner(away, {{"material", text("SIDE_A")}}), kArg, Refusal::BadOverride, "vertex", away,
                  "a material is set for a vertex where no chamfer ends"));
  for (const char *style : {"AUTOMATIC", "FLAT", "SQUARE"}) {
    UT_CHECK(refuse(t, corner(v, {{"style", text(style)}, {"way", bytes({1})}}), kArg, Refusal::BadChoice, "vertex", v,
                    "a way can only be chosen for a corner of the style Point"));
  }
  const auto column = [&](const char *name, size_t size) {
    return one + Inputs{{"materialColumn", text(name)}, {"material", text("CUSTOM")}, {"materialValue", bytes(Bytes(size))}};
  };
  const Inputs automatic = one + Inputs{{"materialColumn", text("nope")}};
  UT_CHECK(refuse(t, column("nope", 4), SC::NotFound, Refusal::NoColumn, "", ident::kNoId, "faces have no column \"nope\""));
  UT_CHECK(refuse(t, automatic, SC::NotFound, Refusal::NoColumn, "", ident::kNoId, "faces have no column \"nope\""));
  UT_CHECK(refuse(t, column("crease", 4), kState, Refusal::ColumnGroup, "", ident::kNoId, "the column \"crease\" belongs to another kind"));
  UT_CHECK(refuse(t, column(".f.flags", 1), kState, Refusal::BadColumn, "", ident::kNoId, "the column \".f.flags\" is UberTopo's own"));
  UT_CHECK(refuse(t, column("mat", 3), kArg, Refusal::ValueSize, "", ident::kNoId, "a custom value has 3 bytes, but the column's values have 4"));
  UT_CHECK(refuse(t, one + Inputs{{"material", text("CUSTOM")}, {"materialValue", bytes(Bytes(4))}}, kArg, Refusal::CustomWithoutColumn, "",
                  ident::kNoId, "a custom value is given, but no column"));
  /* a bool is 0 or 1 */
  Inputs two = column("flag", 1);
  two.back().second = bytes({2});
  UT_CHECK(wrong(t, two, kArg, "materialValue[0] is 2: a bool is 0 or 1") && !t.can_run(two).ok());
  UT_CHECK(has(t.can_run(one + Inputs{{"materialColumn", text("flag")},
                                      {"corners", list({fields({{"key", key(v)}, {"material", text("CUSTOM")}, {"materialValue", bytes({2})}})})}}),
               kArg, "corners[0].materialValue"));
  t.r.check({t.r.a, t.r.b, t.h});
}

/* Changes the body without a command. */
template <typename F> void edit(Chamfers &t, F &&fn)
{
  auto open = dcc::test_access::mutable_editor(t.r.data(t.h));
  fn(*open);
  unowned_writes()[&t.k()]++;
  t.outside = true;
}

void test_frozen()
{
  Chamfers t(box(4, 5, 6), {}, true, [](Complex<C> &k) { UT_CHECK(topo::freeze(k) == topo::FreezeResult::Ok); });
  const Inputs in = {{"ids", ids({t.edge({0, 0, 0}, {4, 0, 0})})}, {"distance", num(1)}};
  UT_CHECK(t.k().frozen() && !t.can_run(in).ok());
  UT_CHECK(wrong(t, in, kState, "the complex is frozen"));
}

/* What an edge or a face at a corner can be. */
void test_kinds()
{
  {
    Chamfers t(box(4, 5, 6));
    const PersistentId beside = t.edge({0, 0, 0}, {0, 5, 0});
    edit(t, [&](topo::Editor<C> &ed) {
      const EdgeRef e(ed.find_id(Grp::Edges, beside).row);
      const auto vs = ed.complex().edge_verts(e);
      litestl::attr::PoolRef arc;
      double s = 0;
      UT_CHECK(test::arc_carrier<C>(ed, vs[0], vs[1], 0.01, &arc, &s) == EditCode::Ok);
      const topo::ValidateMode mode = ed.options().validate;
      ed.options().validate = topo::ValidateMode::None; /* the faces beside it are flat */
      UT_CHECK(ed.set_edge_curve(e, arc, 0, s) == EditCode::Ok);
      ed.options().validate = mode;
    });
    UT_CHECK(refuse(t, {{"ids", ids({t.edge({0, 0, 0}, {4, 0, 0})})}, {"distance", num(1)}}, kState, Refusal::CurvedEdge, "edge", beside,
                    "an edge at a corner of the chamfer is curved"));
  }
  {
    Chamfers t(box(4, 5, 6));
    PersistentId wire;
    edit(t, [&](topo::Editor<C> &ed) {
      VertRef v;
      EdgeRef w;
      UT_CHECK(ed.make_vertex(to_point<C>({-3, -3, -3}), vert_name(99), &v) == EditCode::Ok);
      UT_CHECK(ed.make_edge(VertRef(ed.find_id(Grp::Verts, vert_name(0)).row), v, ident::kNoId, &w) == EditCode::Ok);
      wire = ed.complex().edge_id(w);
    });
    UT_CHECK(refuse(t, {{"ids", ids({t.edge({0, 0, 0}, {4, 0, 0})})}, {"distance", num(1)}}, kState, Refusal::WireEdge, "edge", wire,
                    "an edge at a corner of the chamfer has no faces"));
  }
  {
    Chamfers t(cells_of({2, 2, 1}, {{0, 0, 0}, {1, 1, 0}}, 4));
    UT_CHECK(refuse(t, {{"ids", ids({t.edge({4, 4, 0}, {0, 4, 0})})}, {"distance", num(1)}}, kState, Refusal::ManyFaces, "edge",
                    t.edge({4, 4, 0}, {4, 4, 4}), "an edge at a corner of the chamfer has more than two faces"));
  }
  {
    BuildHow how;
    how.flags = [&](uint32_t f) { return f == 0 ? uint8_t(topo::face_flags::Virtual) : uint8_t(0); };
    Chamfers t(box(4, 5, 6), how);
    UT_CHECK(refuse(t, {{"ids", ids({t.edge({0, 0, 0}, {0, 5, 0})})}, {"distance", num(1)}}, kState, Refusal::VirtualFace, "face",
                    face_name(0), "a face at a corner of the chamfer is virtual or fills an opening"));
  }
  {
    BuildHow how;
    how.projectable = true;
    Shape s = box(4, 5, 6);
    s.verts[6][2] = 7;
    Chamfers t(s, how);
    UT_CHECK(refuse(t, {{"ids", ids({t.edge({0, 0, 0}, {0, 0, 6})})}, {"distance", num(1)}}, kState, Refusal::BentFace, "face",
                    face_name(4), "a face at a corner of the chamfer isn't flat"));
  }
  {
    Shape s;
    s.verts = {{0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {0, 4, 0}, {0, 0, 4}, {2, 0, 4}, {4, 0, 4}, {4, 4, 4}, {2, 4, 4}, {0, 4, 4}};
    s.faces = {{{3, 2, 1, 0}}, {{4, 5, 8, 9}}, {{5, 6, 7, 8}}, {{0, 1, 6, 5, 4}}, {{2, 3, 9, 8, 7}}, {{0, 4, 9, 3}}, {{1, 2, 7, 6}}};
    Chamfers t(s);
    const PersistentId flat = t.edge({2, 0, 4}, {2, 4, 4});
    UT_CHECK(refuse(t, {{"ids", ids({flat})}, {"distance", num(0.5)}}, kState, Refusal::FlatEdge, "edge", flat, ""));
  }
  {
    Shape s;
    s.verts = {{0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {0, 4, 0}, {4, 0, 4}, {4, 4, 4}};
    s.faces = {{{0, 1, 2, 3}}, {{1, 4, 5, 2}}};
    Chamfers t(s, {}, false);
    const PersistentId rim = t.edge({4, 0, 0}, {4, 0, 4});
    UT_CHECK(refuse(t, {{"ids", ids({rim})}, {"distance", num(1)}}, kState, Refusal::OpenEdge, "edge", rim,
                    "an edge to chamfer has a face on one side only"));
  }
  {
    Shape s = box(4, 5, 6);
    s.verts.push_back({0, 0, 3});
    s.faces[0][0].push_back(8);
    s.faces[3][0] = {3, 0, 8, 4, 7};
    Chamfers t(s);
    const PersistentId low = t.edge({0, 0, 0}, {0, 0, 3}), high = t.edge({0, 0, 3}, {0, 0, 6}), front = face_name(0);
    UT_CHECK(refuse(t, {{"ids", ids({low, high})}, {"distances", numbers({1.5, 1, 1, 1.5})}, {"sideIds", ids({front, front})}}, kState,
                    Refusal::EdgesInLine, "vertex", t.vert({0, 0, 3}), ""));
  }
}

void test_corners()
{
  {
    Shape s;
    s.verts = {{0, 0, 0}, {8, 0, 0}, {0, 8, 0}, {2, 2, 0}};
    s.faces = {{{2, 1, 0}}, {{0, 1, 3}}, {{1, 2, 3}}, {{2, 0, 3}}};
    Chamfers t(s, {}, false);
    g_seen.insert(Refusal::FoldedFaces);
    UT_CHECK(wrong(t, {{"ids", ids({t.edge({0, 0, 0}, {8, 0, 0})})}, {"distance", num(0.5)}}, kState, "FoldedFaces at edge "));
  }
  {
    Shape s;
    for (int i = 0; i < 5; i++) {
      const double a = 2 * 3.14159265358979 * (2 * i) / 5;
      s.verts.push_back({4 * std::cos(a), 4 * std::sin(a), 0});
    }
    s.verts.push_back({0, 0, 4});
    s.verts.push_back({0, 0, -4});
    for (uint32_t i = 0; i < 5; i++) {
      s.faces.push_back({{i, (i + 1) % 5, 5}});
      s.faces.push_back({{(i + 1) % 5, i, 6}});
    }
    Chamfers t(s, {}, false);
    UT_CHECK(refuse(t, {{"ids", ids({t.edge(s.verts[0], {0, 0, 4})})}, {"distance", num(0.5)}}, kState, Refusal::FacesCross, "vertex",
                    vert_name(5), ""));
  }
  {
    Shape s;
    std::vector<uint32_t> bottom;
    for (uint32_t i = 0; i < 14; i++) {
      const double a = 2 * 3.14159265358979 * i / 14, r = i % 2 ? 3 : 6;
      s.verts.push_back({r * std::cos(a), r * std::sin(a), 0});
      bottom.push_back(13 - i);
      s.faces.push_back({{i, (i + 1) % 14, 14}});
    }
    s.verts.push_back({0, 0, 6});
    s.faces.push_back({bottom});
    BuildHow how;
    how.projectable = true;
    Chamfers t(s, how);
    UT_CHECK(refuse(t, {{"ids", ids(t.edges_at({0, 0, 6}))}, {"distance", num(0.25)}, {"style", text("POINT")}}, kState,
                    Refusal::TooManyPlanes, "vertex", vert_name(14), ""));
  }
  {
    Chamfers t(box(4, 5, 6));
    g_seen.insert(Refusal::BadCorner);
    UT_CHECK(wrong(t, {{"ids", ids({t.edge({0, 0, 0}, {4, 0, 0})})}, {"distance", num(1e-15)}}, kState, "BadCorner at "));
  }
}

/* The message says how long it can be, and that fits. */
void test_too_long()
{
  Chamfers t(box(4, 5, 6));
  const PersistentId x = t.edge({0, 0, 0}, {0, 5, 0}), y = t.edge({4, 0, 0}, {4, 5, 0}), z = t.edge({0, 0, 0}, {0, 0, 6});
  const PersistentId front = t.edge({0, 0, 0}, {4, 0, 0});
  const Inputs two = {{"ids", ids({x, y})}};
  const auto fits = [](const char *s) { return std::string("The edges are long enough for at most ") + s + " times these distances."; };
  g_seen.insert(Refusal::TooLong);
  UT_CHECK(wrong(t, two + Inputs{{"distance", num(2.5)}}, kState, "TooLong at edge "));
  UT_CHECK(has(t.run(two + Inputs{{"distance", num(2.5)}}).status(), kState, fits("0.799")));
  UT_CHECK(t.run(two + Inputs{{"distance", num(2.5 * 0.799)}}).ok() && t.undo().ok());
  /* 4 / 5.5 = 0.7272… */
  const Inputs three = {{"ids", ids({x, y, z})}, {"distances", numbers({2.5, 2.5, 2.5, 2.5, 3, 3})}};
  const std::string key = dcc::id_key(front).c_str();
  UT_CHECK(wrong(t, three, kState, "TooLong at edge " + key + ": an edge isn't long enough for the chamfers at its ends"));
  UT_CHECK(has(t.run(three).status(), kState, fits("0.727")));

  /* never rounded up, and never a digit too low */
  using dcc::chamfer_detail::rounded_down;
  for (const auto &[from, want] : {std::pair(0.7999, "0.799"), {0.8, "0.8"}, {0.0012399, "0.00123"}, {0.99999, "0.999"},
                                   {0.5, "0.5"}, {0.12345, "0.123"}, {1.0e-7, "1e-07"}})
  {
    const std::string s = rounded_down(from);
    if (s != want) {
      fprintf(stderr, "  %g: %s instead of %s\n", from, s.c_str(), want);
      UT_CHECK(false);
    }
  }
  t.r.check({t.r.a, t.r.b, t.h});
}

/* A new key that exists already. */
void test_ids()
{
  Chamfers t(box(4, 5, 6));
  const PersistentId e = t.edge({0, 0, 0}, {4, 0, 0});
  const Inputs one = {{"ids", ids({e})}, {"distance", num(1)}};
  cd::Result<cd::PropertyBag> out = t.run(one);
  UT_CHECK(out.ok() && t.undo().ok());
  if (!out.ok()) {
    return;
  }
  PersistentId vertex, taken;
  out->get("corners")->listEach([&](size_t, const V &c) {
    taken = ids_in(*c.field("vertIds"))[0];
    UT_CHECK(dcc::parse_id_key(c.field("key")->asString().c_str(), &vertex));
    return false;
  });
  edit(t, [&](topo::Editor<C> &ed) { UT_CHECK(ed.make_vertex(to_point<C>({20, 20, 20}), taken) == EditCode::Ok); });
  UT_CHECK(refuse(t, one, kState, Refusal::IdTaken, "vertex", vertex,
                  "an id of the chamfer is used already: chamfer it with another seed"));
  UT_CHECK(t.run(one + Inputs{{"seed", text("another")}}).ok());
}

/* What only the editor and its validation find. */
void test_edit()
{
  const auto said = [](const cd::Status &s, const char *kind, PersistentId id) {
    return std::string(s.message()).find(std::string(kind) + " " + dcc::id_key(id).c_str()) != std::string::npos;
  };
  g_seen.insert(Refusal::Edit);
  {
    /* a room behind the edge */
    Chamfers t(*cells({3, 3, 3}, [](int x, int y, int z) { return x != 1 || y != 1 || z != 1; }, 4));
    const PersistentId e = t.edge({0, 0, 0}, {0, 0, 12});
    const Inputs in = {{"ids", ids({e})}, {"distance", num(9)}};
    UT_CHECK(wrong(t, in, kState, "Edit at ", false));
    const cd::Status s = t.run(in).status();
    UT_CHECK(has(s, kState, ": a chamfer would make two faces cross or touch. Use a smaller distance."));
    UT_CHECK(said(s, "edge", e) && has(s, kState, ", with "));
    t.r.check({t.r.a, t.r.b, t.h});
  }
  {
    /* a wire in front of a concave edge: both are named */
    Chamfers t(prism({{0, 0}, {8, 0}, {8, 4}, {4, 4}, {4, 8}, {0, 8}}, 4));
    PersistentId wire;
    edit(t, [&](topo::Editor<C> &ed) {
      VertRef v[2];
      EdgeRef w;
      UT_CHECK(ed.make_vertex(to_point<C>({4.25, 4.25, 1}), vert_name(50), &v[0]) == EditCode::Ok);
      UT_CHECK(ed.make_vertex(to_point<C>({6, 6, 3}), vert_name(51), &v[1]) == EditCode::Ok);
      UT_CHECK(ed.make_edge(v[0], v[1], ident::kNoId, &w) == EditCode::Ok);
      wire = ed.complex().edge_id(w);
    });
    const PersistentId e = t.edge({4, 4, 0}, {4, 4, 4});
    const std::string names = std::string(dcc::id_key(wire).c_str()) + ", with edge " + dcc::id_key(e).c_str();
    UT_CHECK(wrong(t, {{"ids", ids({e})}, {"distance", num(1)}}, kState,
                   "Edit at edge " + names + ": a chamfer would make a wire cross or touch a face", false));
  }
  {
    /* the top of a frame is 4 wide */
    Chamfers t(*cells({3, 3, 1}, [](int x, int y, int) { return x != 1 || y != 1; }, 4));
    const PersistentId e = t.edge({0, 0, 4}, {0, 12, 4});
    const Picture p = t.now();
    PersistentId top;
    for (const PersistentId &f : p.edges.at(e).faces) {
      top = std::fabs(p.faces.at(f).normal[2]) > 1 ? f : top;
    }
    const auto in = [&](double d) {
      return Inputs{{"ids", ids({e})}, {"distances", numbers({d, 1})}, {"sideIds", ids({top})}};
    };
    UT_CHECK(wrong(t, in(5), kState, "Edit at face " + std::string(dcc::id_key(top).c_str()) + ": a chamfer doesn't fit on this face", false));
    UT_CHECK(t.run(in(3)).ok());
  }
  {
    /* a point on the face */
    Chamfers t(box(4, 5, 6));
    edit(t, [&](topo::Editor<C> &ed) {
      VertRef v;
      UT_CHECK(ed.make_vertex(to_point<C>({2, 2, 6}), vert_name(50), &v) == EditCode::Ok);
      UT_CHECK(ed.embed_vertex(v, topo::EmbedTarget::face(FaceRef(ed.find_id(Grp::Faces, face_name(4)).row))) == EditCode::Ok);
    });
    UT_CHECK(wrong(t, {{"ids", ids({t.edge({0, 0, 6}, {4, 0, 6})})}, {"distance", num(1)}}, kState,
                   "Edit at face " + std::string(dcc::id_key(face_name(4)).c_str()) + ": a face at a corner of the chamfer has points or wires", false));
  }
}

/* Each refusal is here, apart from those that no body or call leads to. */
void test_all_seen()
{
  /* NoWay and SurfacedFace have no body yet (test_ops_chamfer_refuse.cc). read_elements() refuses edges that don't exist or are
   * given twice. */
  const std::set<Refusal> without = {Refusal::None, Refusal::NoWay, Refusal::SurfacedFace, Refusal::DeadEdge, Refusal::EdgeTwice};
  for (int i = 0; i <= int(Refusal::Edit); i++) {
    if (g_seen.count(Refusal(i)) == without.count(Refusal(i))) {
      fprintf(stderr, "  %s\n", ops::chamfer_refusal_name(Refusal(i)));
      UT_CHECK(false);
    }
  }
}

} // namespace

int main()
{
  ops::set_corner_log([](std::string_view) {});
  test_reader();
  test_input();
  test_frozen();
  test_kinds();
  test_corners();
  test_too_long();
  test_ids();
  test_edit();
  test_all_seen();
  return ut_test_end();
}
