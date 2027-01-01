/* ubertopo.complex.chamfer (docs/plans/2026-12-30-chamfers/stage-4.md, step 2): every input and output, undo and redo, and
 * running the last command again. What is refused is in test_dcc_chamfer_refuse.cc, and the chamfers themselves are tested in
 * test_ops_chamfer*.cc. */

#include "dcc_rig.h"

#include "chamfer_command.h"
#include "command_checks.h"

#include "../support/chamfer_sides.h"
#include "ubertopo/ops/chamfer/chamfer_corners.h"

#include "coredcc/lib/io/library_io.h"
#include "coredcc/lib/io/load.h"
#include "coredcc/scene/commands.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <set>

namespace {

using namespace chamfer_test;
using Style = ops::ChamferCornerStyle;

bool near(double a, double b, double off = 1e-9)
{
  const bool ok = std::fabs(a - b) <= off;
  if (!ok) {
    fprintf(stderr, "  %.12g instead of %.12g\n", a, b);
  }
  return ok;
}

bool contains(const Ids &ids, const PersistentId &id)
{
  return std::any_of(ids.begin(), ids.end(), [&](const PersistentId &x) { return x == id; });
}

/* One entry of the output `corners`. */
struct CornerOut {
  PersistentId vertex;
  bool stays, patch, fell_back;
  Ids verts, closing, closing_follow;
  Style style;
  std::optional<Bytes> way;
  ops::CornerMisfit why;
};
std::vector<CornerOut> corners_of(const cd::PropertyBag &out)
{
  std::vector<CornerOut> all;
  out.get("corners")->listEach([&](size_t, const V &v) {
    CornerOut c;
    UT_CHECK(dcc::parse_id_key(v.field("key")->asString().c_str(), &c.vertex));
    c.stays = v.field("vertexStays")->asBool();
    c.patch = v.field("patch")->asBool();
    c.fell_back = v.field("fellBack")->asBool();
    c.verts = ids_in(*v.field("vertIds"));
    c.closing = ids_in(*v.field("closingIds"));
    c.closing_follow = ids_in(*v.field("closingFollowIds"));
    c.style = Style(v.field("style")->asEnum());
    c.why = ops::CornerMisfit(v.field("why")->asEnum());
    if (const std::optional<V> way = v.field("way")) {
      const std::span<const uint8_t> b = way->asBytes();
      c.way = Bytes(b.begin(), b.end());
    }
    all.push_back(std::move(c));
    return true;
  });
  return all;
}
CornerOut corner_at(const cd::PropertyBag &out, PersistentId vertex)
{
  for (const CornerOut &c : corners_of(out)) {
    if (c.vertex == vertex) {
      return c;
    }
  }
  UT_CHECK(false);
  return {};
}

/* What is wrong with the outputs, going by the mesh before and after, or null. */
const char *wrong_outputs(const Picture &before, const Picture &now, const cd::PropertyBag &out, const Ids &edges)
{
  const Ids faces = ids_in(*out.get("faceIds")), sources = ids_in(*out.get("sourceIds")), follows = ids_in(*out.get("followIds")),
            closing = ids_in(*out.get("closingIds"));
  if (sources != edges || faces.size() != edges.size() || follows.size() != edges.size()) {
    return "the chamfers aren't parallel to the edges";
  }
  std::set<PersistentId> made(faces.begin(), faces.end()), ends;
  for (size_t i = 0; i < edges.size(); i++) {
    const EdgeShape &old = before.edges.at(edges[i]);
    ends.insert(old.ends, old.ends + 2);
    if (now.edges.count(edges[i]) || !now.faces.count(faces[i]) || before.faces.count(faces[i])) {
      return "an edge is still there, or its chamfer isn't new";
    }
    if (!contains(old.faces, follows[i])) {
      return "a chamfer follows a face that wasn't beside its edge";
    }
    /* it lies between the edge's two faces */
    std::set<PersistentId> beside;
    for (const auto &[id, e] : now.edges) {
      if (contains(e.faces, faces[i])) {
        beside.insert(e.faces.begin(), e.faces.end());
      }
    }
    if (!beside.count(old.faces[0]) || !beside.count(old.faces[1])) {
      return "a chamfer isn't between the faces of its edge";
    }
  }
  Ids by_corner;
  std::set<PersistentId> verts, seen;
  int64_t fell_back = 0;
  for (const CornerOut &c : corners_of(out)) {
    seen.insert(c.vertex);
    if (c.stays != (now.verts.count(c.vertex) > 0)) {
      return "vertexStays";
    }
    for (const PersistentId &v : c.verts) {
      if (!now.verts.count(v) || (before.verts.count(v) && !c.stays) || !verts.insert(v).second) {
        return "vertIds";
      }
    }
    by_corner.insert(by_corner.end(), c.closing.begin(), c.closing.end());
    if (c.closing_follow.size() != c.closing.size() ||
        !std::all_of(c.closing_follow.begin(), c.closing_follow.end(), [&](const auto &f) { return before.faces.count(f) > 0; }))
    {
      return "closingFollowIds";
    }
    made.insert(c.closing.begin(), c.closing.end());
    if (c.style == Style::Automatic || (c.style == Style::Point) != c.way.has_value()) {
      return "a corner's style and way don't fit together";
    }
    if (c.patch && c.style == Style::Point) {
      return "a patch with the style POINT";
    }
    fell_back += c.fell_back;
  }
  for (const auto &[id, p] : now.verts) {
    if (!before.verts.count(id) && !verts.count(id)) {
      return "a new vertex isn't in vertIds";
    }
  }
  if (seen != ends || by_corner != closing || out.get("fellBack")->asInt() != fell_back) {
    return "the corners, closingIds or fellBack";
  }
  std::set<PersistentId> is_new;
  for (const auto &[id, f] : now.faces) {
    if (!before.faces.count(id)) {
      is_new.insert(id);
    }
  }
  return is_new == made && made.size() == faces.size() + closing.size() ? nullptr : "the new faces";
}

/* Runs the command, and checks the outputs, that the body is valid, and that it is one undo step. */
std::optional<cd::PropertyBag> chamfer(Chamfers &t, const Ids &edges, Inputs in)
{
  in.emplace_back("ids", ids(edges));
  const Picture before = t.now();
  const PersistentId h0 = t.hash();
  const int steps = t.r.history.cursor();
  UT_CHECK(t.can_run(in).ok());
  cd::Result<cd::PropertyBag> out = t.run(in);
  UT_CHECK(out.ok());
  if (!out.ok()) {
    fprintf(stderr, "  -> %s\n", out.status().message());
    return {};
  }
  const char *why = wrong_outputs(before, t.now(), *out, edges);
  if (why) {
    fprintf(stderr, "  outputs: %s\n", why);
  }
  UT_CHECK(why == nullptr);
  UT_CHECK(uint64_t(out->get("version")->asInt()) == t.k().version());
  UT_CHECK(!t.k().regions_dirty && validate(t.k(), ValidateLevel::Global).ok());
  const PersistentId h1 = t.hash();
  UT_CHECK(t.r.history.cursor() == steps + 1 && t.r.history.size() == steps + 1 && h1 != h0);
  UT_CHECK(t.undo().ok() && t.hash() == h0);
  UT_CHECK(t.redo().ok() && t.hash() == h1 && !t.k().regions_dirty);
  return std::move(out).value();
}

double area(const Picture &p, PersistentId f)
{
  return len(p.faces.at(f).normal) / 2;
}

void test_distances()
{
  Chamfers t(box(4, 5, 6));
  const PersistentId e = t.edge({0, 0, 0}, {4, 0, 0}), far = t.edge({0, 5, 6}, {4, 5, 6});
  const PersistentId front = face_name(0), bottom = face_name(5);
  /* where the chamfer begins on the front (at x = 0), and on the bottom */
  const auto reaches = [&](double up, double in) {
    const Picture p = t.now();
    int found = 0;
    for (const auto &[id, at] : p.verts) {
      found += at == D3{0, 0, up} || at == D3{0, in, 0};
    }
    return found == 2;
  };
  if (const auto out = chamfer(t, {e}, {{"distance", num(1)}})) {
    UT_CHECK(near(t.now().volume(), 120 - 2) && near(area(t.now(), ids_in(*out->get("faceIds"))[0]), 4 * std::sqrt(2)));
    UT_CHECK(reaches(1, 1));
  }
  /* by key gives the same */
  const PersistentId h1 = t.hash();
  UT_CHECK(t.undo().ok());
  UT_CHECK(t.run({{"keys", list({key(e)})}, {"distance", num(1)}}).ok() && t.hash() == h1 && t.undo().ok());
  /* all edges: at each corner three chamfers meet in a point, and leave a quarter of the small cube there */
  if (chamfer(t, t.all_edges(), {{"distance", num(1)}})) {
    UT_CHECK(near(t.now().volume(), 120 - 24) && t.undo().ok());
  }
  /* two distances, by keys and by bytes */
  for (const bool swapped : {false, true}) {
    const PersistentId side = swapped ? bottom : front;
    PersistentId h;
    for (const Inputs &sides : {Inputs{{"sideKeys", list({key(side)})}}, Inputs{{"sideIds", ids({side})}}}) {
      Inputs in = sides;
      in.insert(in.end(), {{"distance", num(1)}, {"distanceB", num(2)}});
      if (chamfer(t, {e}, in)) {
        UT_CHECK(near(t.now().volume(), 120 - 4) && reaches(swapped ? 2 : 1, swapped ? 1 : 2));
        UT_CHECK(h == ident::kNoId || h == t.hash());
        h = t.hash();
        UT_CHECK(t.undo().ok());
      }
    }
  }
  /* without a side it is the face on the left, from the end with the smaller key */
  const Picture p = t.now();
  const EdgeShape &shape = p.edges.at(e);
  const bool front_is_a = into_face(p.faces.at(front), shape).left;
  UT_CHECK(front_is_a != into_face(p.faces.at(bottom), shape).left);
  const Inputs none[] = {{}, {{"sideKeys", list({text("")})}}, {{"sideIds", ids({ident::kNoId})}}};
  for (Inputs in : none) {
    in.insert(in.end(), {{"distance", num(1)}, {"distanceB", num(2)}});
    if (chamfer(t, {e}, in)) {
      UT_CHECK(reaches(front_is_a ? 1 : 2, front_is_a ? 2 : 1) && t.undo().ok());
    }
  }
  /* distances for each edge, and a side for the second only */
  const PersistentId back = face_name(2);
  if (chamfer(t, {far, e}, {{"distances", numbers({0.5, 0.25, 1, 2})}, {"sideKeys", list({key(back), text("")})}})) {
    UT_CHECK(near(t.now().volume(), 120 - 4 * (0.5 * 0.25 + 1 * 2) / 2));
    UT_CHECK(reaches(front_is_a ? 1 : 2, front_is_a ? 2 : 1));
    bool on_back = false, on_top = false;
    for (const auto &[id, at] : t.now().verts) {
      on_back = on_back || at == D3{0, 5, 5.5};
      on_top = on_top || at == D3{0, 4.75, 6};
    }
    UT_CHECK(on_back && on_top && t.undo().ok());
  }
  t.r.check({t.r.a, t.r.b, t.h});
}

/* styles for all corners and for one */
void test_styles()
{
  Chamfers t(box(4, 5, 6));
  const Ids all = t.all_edges();
  const PersistentId v = t.vert({4, 5, 6});
  const auto made = [&](const Inputs &more) {
    Inputs in = more;
    in.emplace_back("distances", numbers([&] {
                      std::vector<double> d;
                      for (size_t i = 0; i < all.size(); i++) {
                        d.insert(d.end(), {1, 0.75});
                      }
                      return d;
                    }()));
    std::map<PersistentId, Style> out;
    double volume = 0;
    if (const auto o = chamfer(t, all, in)) {
      for (const CornerOut &c : corners_of(*o)) {
        out[c.vertex] = c.style;
        UT_CHECK(c.patch == (c.style != Style::Point) && !c.fell_back && c.why == ops::CornerMisfit::None);
      }
      volume = t.now().volume();
      UT_CHECK(out.size() == 8 && t.undo().ok());
    }
    return std::pair(out, volume);
  };
  const auto one = [&](const Inputs &what) {
    Inputs entry = {{"key", key(v)}};
    entry.insert(entry.end(), what.begin(), what.end());
    return std::pair<const char *, V>("corners", list({fields(entry)}));
  };
  const auto everywhere = [](const std::map<PersistentId, Style> &m, Style s) {
    return std::all_of(m.begin(), m.end(), [&](const auto &x) { return x.second == s; });
  };
  const auto plain = made({}), point = made({{"style", text("POINT")}}), automatic = made({{"style", text("AUTOMATIC")}}),
             flat = made({{"style", text("FLAT")}}), square = made({{"style", text("SQUARE")}});
  UT_CHECK(everywhere(plain.first, Style::Point) && plain == point && plain == automatic);
  UT_CHECK(everywhere(flat.first, Style::Flat) && everywhere(square.first, Style::Square));
  UT_CHECK(flat.second < point.second - 0.01 && std::fabs(square.second - flat.second) > 0.01);
  /* one corner */
  const auto mixed = made({{"style", text("FLAT")}, one({{"style", text("SQUARE")}})});
  for (const auto &[id, s] : mixed.first) {
    UT_CHECK(s == (id == v ? Style::Square : Style::Flat));
  }
  UT_CHECK(made({{"style", text("FLAT")}, one({})}) == flat);
  const auto back = made({{"style", text("FLAT")}, one({{"style", text("AUTOMATIC")}})});
  UT_CHECK(back.first.count(v) && back.first.at(v) == Style::Point);
  t.r.check({t.r.a, t.r.b, t.h});
}

/* A style that doesn't fit. */
void test_fallback()
{
  Shape s;
  s.verts = {{0, 0, 0}, {0, 3, 0}, {-3, 3, 0}, {2, -3, 2}, {3, -1, -1}, {0, 0, -6}};
  s.faces = {{{0, 1, 2}}, {{0, 2, 3}}, {{0, 3, 4}}, {{0, 4, 1}}, {{5, 2, 1}}, {{5, 3, 2}}, {{5, 4, 3}}, {{5, 1, 4}}};
  Chamfers t(s);
  const Ids two = {t.edge(s.verts[0], s.verts[1]), t.edge(s.verts[0], s.verts[3])};
  const auto out = chamfer(t, two, {{"distance", num(0.25)}, {"style", text("FLAT")}});
  if (out) {
    const CornerOut c = corner_at(*out, vert_name(0));
    UT_CHECK(c.style == Style::Point && c.fell_back && c.why == ops::CornerMisfit::FacesCross);
    UT_CHECK(out->get("fellBack")->asInt() == 1);
  }
}

/* The values of a face column after a chamfer, by what the command says it made. */
void test_materials()
{
  const auto paint = [](Complex<C> &k) {
    auto *mat = k.faces.group().ensure<litestl::attr::Column<int32_t>>("mat");
    k.faces.group().ensure<litestl::attr::BoolColumn>("flag");
    k.faces.for_each_live([&](uint32_t f) {
      for (uint32_t i = 0; i < 6; i++) {
        if (k.face_id(FaceRef(f)) == face_name(i)) {
          mat->set(f, int32_t(10 + i));
        }
      }
    });
  };
  Chamfers t(box(4, 5, 6), {}, true, paint);
  const D3 at{0, 0, 0};
  const PersistentId x = t.edge(at, {4, 0, 0}), y = t.edge(at, {0, 5, 0}), z = t.edge(at, {0, 0, 6});
  const PersistentId front = face_name(0), left = face_name(3), bottom = face_name(5);
  const Ids edges = {x, y, z};
  const Inputs base = {{"distance", num(1)}, {"materialColumn", text("mat")}, {"sideIds", ids({front, bottom, left})}};
  const auto value = [&](const char *name, PersistentId f) {
    Bytes b(4);
    const auto &g = t.k().faces.group();
    g.column(uint32_t(g.index_of(name))).get_bytes(t.ed().find_id(Grp::Faces, f).row, b.data());
    int32_t out;
    std::memcpy(&out, b.data(), 4);
    return out;
  };
  /* the values of the chamfers in the order x, y, z, and of the corner's small face */
  using Values = std::vector<int32_t>;
  const auto made = [&](const Inputs &more, const char *column = "mat") {
    Inputs in = base;
    for (const auto &[name, v] : more) {
      std::erase_if(in, [&](const auto &i) { return std::string_view(i.first) == name; });
      in.emplace_back(name, v);
    }
    Values out;
    if (const auto o = chamfer(t, edges, in)) {
      for (const PersistentId &f : ids_in(*o->get("faceIds"))) {
        out.push_back(value(column, f));
      }
      for (const PersistentId &f : corner_at(*o, vert_name(0)).closing) {
        out.push_back(value(column, f));
      }
      UT_CHECK(t.undo().ok());
    }
    return out;
  };
  const auto four = [](int32_t i) { return raw<int32_t>(i); };
  /* the larger side: front 4 x 6, left 5 x 6, bottom 4 x 5 */
  UT_CHECK((made({}) == Values{10, 13, 13}));
  UT_CHECK((made({{"material", text("AUTOMATIC")}}) == Values{10, 13, 13}));
  UT_CHECK((made({{"material", text("SIDE_A")}}) == Values{10, 15, 13}));
  UT_CHECK((made({{"material", text("SIDE_B")}}) == Values{15, 13, 10}));
  const Inputs custom = {{"material", text("CUSTOM")}, {"materialValue", bytes(four(77))}};
  UT_CHECK((made(custom) == Values{77, 77, 77}));
  /* one edge, and the corner's patch */
  Inputs one = custom;
  one.emplace_back("edgeMaterials", list({fields({{"key", key(y)}, {"material", text("SIDE_A")}}),
                                          fields({{"key", key(z)}, {"material", text("CUSTOM")}, {"materialValue", bytes(four(-5))}})}));
  UT_CHECK((made(one) == Values{77, 15, -5}));
  one.emplace_back("style", text("FLAT"));
  one.emplace_back("corners", list({fields({{"key", key(vert_name(0))}, {"material", text("CUSTOM")}, {"materialValue", bytes(four(8))}})}));
  UT_CHECK((made(one) == Values{77, 15, -5, 8}));
  one.pop_back();
  one.emplace_back("corners", list({fields({{"key", key(vert_name(0))}, {"material", text("SIDE_B")}})}));
  const Values side_b = made(one);
  UT_CHECK(side_b.size() == 4 && side_b[3] >= 10 && side_b[3] <= 15);
  UT_CHECK((made({{"style", text("FLAT")}}) == Values{10, 13, 13, 13}));
  /* a bool is one byte */
  const auto flag = [&](uint8_t b) {
    return made({{"materialColumn", text("flag")}, {"material", text("CUSTOM")}, {"materialValue", bytes({b})}}, "flag");
  };
  const Values yes = flag(1), no = flag(0);
  UT_CHECK(yes.size() == 3 && no.size() == 3);
  for (size_t i = 0; i < yes.size() && i < no.size(); i++) {
    UT_CHECK((yes[i] & 255) == 1 && (no[i] & 255) == 0);
  }
  t.r.check({t.r.a, t.r.b, t.h});
}

/* The bytes of a way. */
void test_way_bytes()
{
  using Kind = ops::CornerPlaneKind;
  using dcc::chamfer_detail::read_way;
  using dcc::chamfer_detail::way_bytes;
  PersistentId low, high;
  low.hi = 0x0102030405060708u, low.lo = 0x090a0b0c0d0e0f10u;
  high.hi = 0xf0f1f2f3f4f5f6f7u, high.lo = 0xf8f9fafbfcfdfeffu;
  ops::CornerWayName empty, back;
  UT_CHECK(way_bytes(empty) == Bytes{1} && read_way(Bytes{1}, back).empty() && back.size() == 0);
  /* these numbers are stored in scripts, so they mustn't change */
  const std::pair<Kind, uint8_t> kinds[] = {{Kind::Face, 0},           {Kind::Chamfer, 1},      {Kind::EndLikeFace, 2},
                                            {Kind::EndAgainstFace, 3}, {Kind::EndAlongEdge, 4}, {Kind::EndAgainstEdge, 5},
                                            {Kind::Rim, 7}};
  for (const auto &[kind, number] : kinds) {
    ops::CornerWayName way;
    way.append({{low, kind}, {high, Kind::Chamfer}});
    Bytes want = {1, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, number};
    for (int i = 0; i < 16; i++) {
      want.push_back(uint8_t(0xf0 + i));
    }
    want.push_back(1);
    UT_CHECK(way_bytes(way) == want);
    ops::CornerWayName read;
    UT_CHECK(read_way(want, read).empty() && read.size() == 1 && read[0] == way[0]);
  }
  /* pairs and planes in another order */
  ops::CornerWayName way, mixed;
  way.append({{low, Kind::Face}, {high, Kind::Face}});
  way.append({{low, Kind::Chamfer}, {high, Kind::Face}});
  way.append({{high, Kind::Face}, {high, Kind::Rim}});
  mixed.append({way[2].b, way[2].a});
  mixed.append(way[0]);
  mixed.append({way[1].b, way[1].a});
  ops::CornerWayName read;
  UT_CHECK(read_way(way_bytes(mixed), read).empty() && read.size() == 3);
  for (size_t i = 0; i < 3 && i < read.size(); i++) {
    UT_CHECK(read[i] == way[i]);
  }
  /* wrong ones */
  const auto wrong = [](const Bytes &b, const char *what) {
    ops::CornerWayName out;
    return read_way(b, out).find(what) != std::string::npos;
  };
  Bytes good = way_bytes(way);
  UT_CHECK(wrong({}, "is empty") && wrong({0}, "starts with 0") && wrong({2}, "starts with 2"));
  UT_CHECK(good.size() == 1 + 3 * 34);
  good.pop_back();
  UT_CHECK(wrong(good, "has 102 bytes") && wrong(Bytes(18, 1), "has 18 bytes"));
  for (const uint8_t kind : {6, 8, 255}) {
    Bytes b = way_bytes(way);
    b[17 + 34] = kind;
    UT_CHECK(wrong(b, ("of the kind " + std::to_string(kind)).c_str()));
  }
}

/* Ways through the command: each one that there is, one that isn't possible, and what comes out goes in again. */
void test_ways()
{
  Chamfers t(cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}}, 4));
  const D3 at{4, 4, 4};
  const PersistentId v = t.vert(at);
  const Ids edges = {t.edge(at, {4, 4, 8}), t.edge(at, {4, 0, 4})};
  std::vector<ops::ChamferEdge> in;
  for (const PersistentId &e : edges) {
    in.push_back({EdgeRef(t.ed().find_id(Grp::Edges, e).row), {1, 1}, {}, {}});
  }
  ops::ChamferInput input;
  input.edges = in;
  ops::ChamferCorners all;
  UT_CHECK(ops::chamfer_corners<C>(t.ed(), input, all) == EditCode::Ok);
  std::vector<Bytes> ways;
  for (const auto &c : all.corners) {
    for (const auto &o : c.options) {
      if (c.vertex == v && o.style == Style::Point) {
        ways.push_back(dcc::chamfer_detail::way_bytes(o.way.name));
      }
    }
  }
  UT_CHECK(ways.size() >= 2);
  const auto with = [&](const Bytes &way, double distance, const Inputs &more = {}) {
    Inputs entry = {{"key", key(v)}, {"way", bytes(way)}};
    entry.insert(entry.end(), more.begin(), more.end());
    /* the other corners are FLAT where they can be */
    const auto o = chamfer(t, edges, {{"distance", num(distance)}, {"style", text("FLAT")}, {"corners", list({fields(entry)})}});
    CornerOut c;
    if (o) {
      c = corner_at(*o, v);
      UT_CHECK(c.style == Style::Point && c.why == ops::CornerMisfit::None && t.undo().ok());
    }
    return c;
  };
  std::set<Bytes> used;
  for (const Bytes &way : ways) {
    for (const double d : {1.0, 0.5}) {
      const CornerOut c = with(way, d);
      UT_CHECK(c.way == way && !c.fell_back);
    }
    used.insert(way);
    UT_CHECK(with(way, 1, {{"style", text("POINT")}}).way == way);
  }
  UT_CHECK(used.size() == ways.size());
  /* in another order */
  Bytes turned = ways[1];
  UT_CHECK(turned.size() > 35);
  std::rotate(turned.begin() + 1, turned.begin() + 35, turned.end());
  std::swap_ranges(turned.begin() + 1, turned.begin() + 18, turned.begin() + 18);
  UT_CHECK(turned != ways[1] && with(turned, 1).way == ways[1]);
  /* one that isn't possible: the best one is used */
  Bytes none = ways[1];
  none[17] = 4;
  const CornerOut c = with(none, 1);
  UT_CHECK(c.way == ways[0] && c.fell_back);
  t.r.check({t.r.a, t.r.b, t.h});
}

/* Two boxes that touch in a corner: the other one keeps the vertex. */
void test_vertex_stays()
{
  Chamfers t(cells_of({2, 2, 2}, {{0, 0, 0}, {1, 1, 1}}, 4));
  const PersistentId v = t.vert({4, 4, 4});
  if (const auto out = chamfer(t, {t.edge({4, 4, 4}, {0, 4, 4})}, {{"distance", num(1)}})) {
    UT_CHECK(corner_at(*out, v).stays);
    int stay = 0;
    for (const CornerOut &c : corners_of(*out)) {
      stay += c.stays;
    }
    UT_CHECK(stay == 1);
  }
}

void test_seed()
{
  Chamfers t(box(4, 5, 6));
  const PersistentId e = t.edge({0, 0, 0}, {4, 0, 0});
  std::set<PersistentId> faces;
  for (const char *seed : {"", "a", "b", "a"}) {
    if (const auto out = chamfer(t, {e}, {{"distance", num(1)}, {"seed", text(seed)}})) {
      faces.insert(ids_in(*out->get("faceIds"))[0]);
      UT_CHECK(t.undo().ok());
    }
  }
  UT_CHECK(faces.size() == 3);
}

/* A cube with a room in it, 4 behind its walls. */
Shape hollow()
{
  return *cells({3, 3, 3}, [](int x, int y, int z) { return x != 1 || y != 1 || z != 1; }, 4);
}

/* What is solid, for each face: in front and behind. */
std::map<PersistentId, std::pair<bool, bool>> solid_sides(const Picture &p)
{
  std::map<PersistentId, std::pair<bool, bool>> out;
  for (const auto &[id, f] : p.faces) {
    out[id] = {f.solid_in_front, f.solid_behind};
  }
  return out;
}

void test_occupancy()
{
  Chamfers t(hollow(), {}, false, [](Complex<C> &k) {
    /* the walls are solid, and the room is empty */
    k.faces.for_each_live([&](uint32_t f) {
      const auto sides = k.faces.template get<".f.region">()[f];
      const FaceShape s = shape_of<C>(k, FaceRef(f));
      const bool outer = std::any_of(s.loops[0].begin(), s.loops[0].end(), [](const D3 &p) {
        return std::any_of(p.begin(), p.end(), [](double x) { return x == 0 || x == 12; });
      });
      topo::set_occupancy(k, RegionRef(sides[1]), topo::Occupancy::Solid);
      if (!outer) {
        topo::set_occupancy(k, RegionRef(sides[0]), topo::Occupancy::Empty);
      }
    });
  });
  const auto before = solid_sides(t.now());
  UT_CHECK(before.size() == 12 && std::all_of(before.begin(), before.end(), [](const auto &x) { return x.second == std::pair(false, true); }));
  const auto out = chamfer(t, t.edges_at({0, 0, 0}), {{"distance", num(2)}});
  UT_CHECK(out);
  for (const auto &[id, s] : solid_sides(t.now())) {
    UT_CHECK(s == std::pair(false, true));
  }
  uint32_t solid = 0, empty = 0, others = 0;
  t.k().regions.for_each_live([&](uint32_t i) {
    const topo::Occupancy o = topo::occupancy(t.k(), RegionRef(i));
    (o == topo::Occupancy::Solid ? solid : o == topo::Occupancy::Empty ? empty : others)++;
  });
  UT_CHECK(solid == 1 && empty == 2 && others == 0); /* the room, and the outside */
  UT_CHECK(t.undo().ok() && solid_sides(t.now()) == before);
}

/* How a distance is dragged: the last command again with other inputs. */
void test_rerun()
{
  Chamfers t(hollow());
  const PersistentId e = t.edge({0, 0, 0}, {0, 0, 12});
  const PersistentId h0 = t.hash();
  const auto with = [&](double d, const Inputs &more = {}) {
    Inputs in = {{"ids", ids({e})}, {"distance", num(d)}};
    in.insert(in.end(), more.begin(), more.end());
    return in;
  };
  UT_CHECK(t.run(with(3)).ok());
  const PersistentId h3 = t.hash();
  const int steps = t.r.history.size();
  UT_CHECK(t.r.ex.rerunHead(t.r.ctx, t.bag(with(7))).ok());
  const PersistentId h7 = t.hash();
  UT_CHECK(h7 != h3 && near(t.now().volume(), 12 * 12 * 12 - 64 - 12 * 49 / 2.0) && t.r.history.size() == steps);
  /* planning refuses the first, and the commit the second. The old run stays */
  UT_CHECK(has(t.r.ex.rerunHead(t.r.ctx, t.bag(with(13))), SC::FailedPrecondition, "TooLong at edge"));
  UT_CHECK(t.hash() == h7 && t.r.history.size() == steps);
  UT_CHECK(has(t.r.ex.rerunHead(t.r.ctx, t.bag(with(9))), SC::FailedPrecondition, "two faces cross or touch"));
  UT_CHECK(t.hash() == h7 && t.r.history.size() == steps);
  UT_CHECK(t.r.ex.rerunHead(t.r.ctx, t.bag(with(3))).ok() && t.hash() == h3);
  UT_CHECK(t.r.ex.rerunHead(t.r.ctx, t.bag(with(7, {{"style", text("SQUARE")}}))).ok());
  UT_CHECK(t.undo().ok() && t.hash() == h0 && t.redo().ok());

  /* another style, where several edges meet */
  Chamfers u(box(4, 5, 6));
  const Ids three = u.edges_at({0, 0, 0});
  const auto styled = [&](const char *style) {
    return u.bag({{"ids", ids(three)}, {"distance", num(1)}, {"style", text(style)}});
  };
  UT_CHECK(u.r.ex.run(u.r.ctx, *u.def, styled("POINT")).ok());
  const PersistentId point = u.hash();
  UT_CHECK(u.r.ex.rerunHead(u.r.ctx, styled("FLAT")).ok() && u.hash() != point);
  UT_CHECK(u.r.ex.rerunHead(u.r.ctx, styled("POINT")).ok() && u.hash() == point);
  t.r.check({t.r.a, t.r.b, t.h});
  u.r.check({u.r.a, u.r.b, u.h});
}

/* What could be redone still can after a refusal. */
void test_redo_after_refusal()
{
  Chamfers t(hollow());
  const PersistentId e = t.edge({0, 0, 0}, {0, 0, 12});
  UT_CHECK(t.run({{"ids", ids({e})}, {"distance", num(1)}}).ok());
  const PersistentId h1 = t.hash();
  UT_CHECK(t.undo().ok());
  for (const double d : {0.0, 13.0, 9.0}) { /* refused by canRun, by planning and by the commit */
    UT_CHECK(!t.run({{"ids", ids({e})}, {"distance", num(d)}}).ok());
    UT_CHECK(t.r.history.canRedo());
  }
  UT_CHECK(t.redo().ok() && t.hash() == h1);
  t.r.check({t.r.a, t.r.b, t.h});
}

/* Far from the origin. At 10^6 the regions can't always be rebuilt, and then the chamfer is taken back. Most such boxes can't
 * even be built there, for the same reason, so this tries many. */
void test_far()
{
  std::mt19937 rng(3);
  for (const double away : {1e3, 1e5, 1e6}) {
    const bool too_far = away == 1e6;
    int made = 0, refused = 0;
    for (int i = 0; i < 400 && (too_far ? made == 0 || refused == 0 : i < 3); i++) {
      const Map turn = turned(0.1 + double(rng() % 1000) / 200);
      const D3 to = {away * (0.5 + double(rng() % 100) / 100), away, -away * double(rng() % 100) / 100};
      BuildHow how;
      how.map = [&](const D3 &p) { return plus(turn(p), to); };
      Chamfers t(box(8, 10, 12), how, true, {}, !too_far);
      if (!t.h) {
        continue;
      }
      PersistentId e;
      for (const auto &[id, s] : t.now().edges) {
        e = contains(s.faces, face_name(0)) && contains(s.faces, face_name(5)) ? id : e;
      }
      const PersistentId h0 = t.hash();
      const int steps = t.r.history.size();
      const cd::Status s = t.run({{"ids", ids({e})}, {"distance", num(1)}}).status();
      if (s.ok()) {
        made++;
        UT_CHECK(!t.k().regions_dirty && t.hash() != h0);
      }
      else {
        refused++;
        UT_CHECK(too_far && has(s, SC::FailedPrecondition, "move its vertices closer to the origin first"));
        UT_CHECK(t.hash() == h0 && t.r.history.size() == steps && !t.k().regions_dirty);
        UT_CHECK(!t.r.history.canRedo());
      }
      t.r.check({t.r.a, t.r.b, t.h});
    }
    UT_CHECK(made > 0 && (refused > 0) == too_far);
  }
}

void test_save()
{
  Chamfers t(box(4, 5, 6));
  UT_CHECK(cd::registerSceneCommands(t.r.rt).ok());
  UT_CHECK(chamfer(t, t.edges_at({0, 0, 0}), {{"distance", num(1)}, {"style", text("FLAT")}}));
  t.r.lib.setFlag(t.h, cd::BlockFlags::FakeUser, true);
  const cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(t.r.lib);
  UT_CHECK(file.ok());
  if (!file.ok()) {
    return;
  }
  Chamfers u(box(1, 1, 1));
  UT_CHECK(cd::registerSceneCommands(u.r.rt).ok());
  cd::Library lib(&u.r.rt);
  cd::Context ctx(&u.r.rt, &lib, cd::PointerRef());
  ctx.setExecutor(&u.r.ex);
  UT_CHECK(cd::detail::loadLibrary(lib, std::span<const uint8_t>(file->data(), file->size()), {}).ok());
  cd::BlockHandle h;
  lib.forEach([&](cd::BlockHandle x, const cd::Datablock &b) {
    h = b.type() == dcc::complex_type<C>() && std::string(b.name().c_str()) == "Body" ? x : h;
  });
  UT_CHECK(h);
  if (!h) {
    return;
  }
  const Complex<C> &k = dcc::complex_block<C>(lib, h)->complex();
  const PersistentId h1 = content_hash(k), far = t.edge({4, 5, 0}, {4, 5, 6});
  UT_CHECK(h1 == t.hash() && topology_hash(k) == topology_hash(t.k()));
  cd::PropertyBag in = u.def->newInputs();
  UT_CHECK(in.set("block", block_ptr(lib, h)).ok() && in.set("ids", ids({far})).ok() && in.set("distance", num(1)).ok());
  UT_CHECK(u.r.ex.run(ctx, *u.def, std::move(in)).ok() && validate(k, ValidateLevel::Global).ok());
  UT_CHECK(u.r.ex.undo(ctx).ok() && content_hash(k) == h1);
}

void test_described()
{
  Rig r;
  UT_CHECK(described(r.rt, dcc::kComplexChamferCommand, true));
  const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexChamferCommand);
  for (int i = 0; i < def->inputCount(); i++) {
    UT_CHECK(def->inputDef(i).hasAccess(cd::PropAccess::NotRemembered));
  }
}

} // namespace

int main()
{
  test_distances();
  test_styles();
  test_fallback();
  test_materials();
  test_way_bytes();
  test_ways();
  test_vertex_stays();
  test_seed();
  test_occupancy();
  test_rerun();
  test_redo_after_refusal();
  test_far();
  test_save();
  test_described();
  return ut_test_end();
}
