/* ubertopo.complex.chamferCorners: each shape that it lists is what ubertopo.complex.chamfer makes with it. It changes nothing,
 * tells how far the edges can be chamfered, and refuses what the command refuses before it edits. */

#include "dcc_rig.h"

#include "chamfer_command.h"
#include "command_checks.h"

#include "ubertopo/ops/chamfer/corner_log.h"

#include <cmath>
#include <set>

namespace {

using namespace chamfer_test;

struct OptionOut {
  std::string style;
  V raw_style = V::ofInt(0);
  std::optional<Bytes> way;
  bool fits = false, end_face = false;
  int64_t why = 0;
  std::vector<std::array<D3, 2>> segments;
};
struct CornerOut {
  PersistentId vertex;
  Ids faces;
  std::vector<OptionOut> options;
  int64_t choice = 0, why = 0;
  bool fell_back = false;
};

constexpr const char *kStyleNames[] = {"AUTOMATIC", "POINT", "FLAT", "SQUARE"};

PersistentId id_of(const V &key)
{
  PersistentId id;
  UT_CHECK(dcc::parse_id_key(key.asString().c_str(), &id));
  return id;
}
double f64_le(const uint8_t *b)
{
  uint64_t bits = 0;
  for (int i = 0; i < 8; i++) {
    bits |= uint64_t(b[i]) << (8 * i);
  }
  double d;
  std::memcpy(&d, &bits, 8);
  return d;
}
OptionOut option_of(const V &v)
{
  OptionOut o;
  o.raw_style = *v.field("style");
  o.style = kStyleNames[o.raw_style.asEnum()];
  if (const std::optional<V> way = v.field("way")) {
    const std::span<const uint8_t> b = way->asBytes();
    o.way = Bytes(b.begin(), b.end());
  }
  o.fits = v.field("fits")->asBool();
  o.end_face = v.field("endFace")->asBool();
  o.why = v.field("why")->asEnum();
  const std::span<const uint8_t> b = v.field("segments")->asBytes();
  UT_CHECK(b.size() % 48 == 0);
  for (size_t i = 0; i + 48 <= b.size(); i += 48) {
    std::array<D3, 2> s;
    for (size_t j = 0; j < 6; j++) {
      s[j / 3][j % 3] = f64_le(b.data() + i + 8 * j);
    }
    o.segments.push_back(s);
  }
  return o;
}
std::vector<CornerOut> corners_of(const cd::PropertyBag &out)
{
  std::vector<CornerOut> all;
  out.get("corners")->listEach([&](size_t, const V &v) {
    CornerOut c;
    c.vertex = id_of(*v.field("key"));
    v.field("faceKeys")->listEach([&](size_t, const V &f) {
      c.faces.push_back(id_of(f));
      return true;
    });
    v.field("options")->listEach([&](size_t, const V &o) {
      c.options.push_back(option_of(o));
      return true;
    });
    c.choice = v.field("choice")->asInt();
    c.fell_back = v.field("fellBack")->asBool();
    c.why = v.field("why")->asEnum();
    all.push_back(std::move(c));
    return true;
  });
  return all;
}

Inputs with(Inputs in, const Inputs &more)
{
  in.insert(in.end(), more.begin(), more.end());
  return in;
}

/* Runs the query. Nothing may change, and what could be undone or redone still can. */
cd::Result<cd::PropertyBag> ask(Chamfers &t, const Inputs &in)
{
  const cd::CommandDef *def = t.r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexChamferCornersCommand);
  UT_CHECK(def);
  cd::PropertyBag bag = def->newInputs();
  UT_CHECK(bag.set("block", block_ptr(t.r.lib, t.h)).ok());
  for (const auto &[name, v] : in) {
    UT_CHECK(bag.set(name, v).ok());
  }
  const PersistentId h0 = t.hash();
  const uint64_t version = t.k().version();
  const int steps = t.r.history.size(), cursor = t.r.history.cursor();
  const uint32_t undo = t.r.journal(t.h).undo_count(), redo = t.r.journal(t.h).redo_count();
  cd::Result<cd::PropertyBag> out = t.r.ex.run(t.r.ctx, *def, std::move(bag));
  UT_CHECK(t.hash() == h0 && t.k().version() == version);
  UT_CHECK(t.r.history.size() == steps && t.r.history.cursor() == cursor);
  UT_CHECK(t.r.journal(t.h).undo_count() == undo && t.r.journal(t.h).redo_count() == redo);
  if (out.ok()) {
    UT_CHECK(uint64_t(out->get("version")->asInt()) == version && out->get("corners"));
    UT_CHECK(given(*out, "tooLongKey") == (given(*out, "scale") && out->get("scale")->asFloat() < 1));
  }
  return out;
}

/* What the command says about its corners. */
struct Made {
  PersistentId vertex;
  std::string style;
  std::optional<Bytes> way;
  bool fell_back;
  int64_t why;
  Ids verts;
  bool end_face;
};
std::vector<Made> made_corners(const cd::PropertyBag &out)
{
  std::vector<Made> all;
  out.get("corners")->listEach([&](size_t, const V &v) {
    Made m{id_of(*v.field("key")), kStyleNames[v.field("style")->asEnum()], {}, v.field("fellBack")->asBool(),
           v.field("why")->asEnum(), ids_in(*v.field("vertIds")),
           !v.field("patch")->asBool() && !ids_in(*v.field("closingIds")).empty()};
    if (const std::optional<V> way = v.field("way")) {
      const std::span<const uint8_t> b = way->asBytes();
      m.way = Bytes(b.begin(), b.end());
    }
    all.push_back(std::move(m));
    return true;
  });
  return all;
}

/* Whether the option's segments are edges between these vertices, and all of them that are there. */
bool are_edges(const Picture &p, const OptionOut &o, const Ids &verts)
{
  const std::set<PersistentId> mine(verts.begin(), verts.end());
  size_t between = 0;
  for (const auto &[id, e] : p.edges) {
    between += mine.count(e.ends[0]) && mine.count(e.ends[1]);
  }
  const auto same = [](const D3 &a, const D3 &b) { return len(sub(a, b)) <= 1e-12 * (1 + len(a)); };
  for (const auto &[a, b] : o.segments) {
    bool found = false;
    for (const auto &[id, e] : p.edges) {
      const D3 &q = p.verts.at(e.ends[0]), &r = p.verts.at(e.ends[1]);
      found = found || (mine.count(e.ends[0]) && mine.count(e.ends[1]) &&
                        ((same(a, q) && same(b, r)) || (same(a, r) && same(b, q))));
    }
    if (!found) {
      return false;
    }
  }
  return between == o.segments.size();
}

struct Seen {
  int corners = 0, options = 0, unfit = 0, most_ways = 0, end_faces = 0;
};

/* Gives each option that fits back to the command, and compares what it makes. */
Seen try_all(const char *what, Chamfers &t, const Inputs &in)
{
  Seen seen;
  const cd::Result<cd::PropertyBag> out = ask(t, in);
  if (!out.ok()) {
    fprintf(stderr, "  %s: %s\n", what, out.status().message());
    UT_CHECK(false);
    return seen;
  }
  const std::vector<CornerOut> all = corners_of(*out);
  const PersistentId h0 = t.hash();
  const auto wrong = [&](size_t corner, int option, const char *why) {
    fprintf(stderr, "  %s, corner %d, option %d: %s\n", what, int(corner), option, why);
    UT_CHECK(false);
  };
  /* as it is: `choice` is what is made */
  const cd::Result<cd::PropertyBag> plain = t.run(in);
  UT_CHECK(plain.ok());
  if (!plain.ok()) {
    return seen;
  }
  const std::vector<Made> first = made_corners(*plain);
  const Picture now = t.now();
  UT_CHECK(first.size() == all.size() && t.undo().ok());
  for (size_t i = 0; i < all.size() && i < first.size(); i++) {
    const CornerOut &c = all[i];
    const OptionOut &o = c.options.at(size_t(c.choice));
    if (c.vertex != first[i].vertex || o.style != first[i].style || o.way != first[i].way || c.fell_back != first[i].fell_back ||
        c.why != first[i].why || !are_edges(now, o, first[i].verts))
    {
      wrong(i, -1, "choice isn't what the chamfer made");
    }
  }
  for (size_t i = 0; i < all.size(); i++) {
    const CornerOut &c = all[i];
    seen.corners++;
    int ways = 0;
    std::set<std::string> styles;
    for (size_t n = 0; n < c.options.size(); n++) {
      const OptionOut &o = c.options[n];
      const bool point = o.style == "POINT";
      ways += point;
      if (o.style == "AUTOMATIC" || point != o.way.has_value() || (!point && !styles.insert(o.style).second)) {
        wrong(i, int(n), "the style, or the way with it");
      }
      if (o.fits != (o.why == 0) || o.fits == o.segments.empty()) {
        wrong(i, int(n), "fits, why and segments");
      }
      if (!o.fits) {
        seen.unfit++;
        continue;
      }
      seen.options++;
      seen.end_faces += o.end_face;
      /* unchanged from C++. A script gets the style as a number */
      Inputs entry = {{"key", key(c.vertex)}, {"style", n % 2 ? o.raw_style : V::ofInt(o.raw_style.asEnum())}};
      if (o.way) {
        entry.push_back({"way", bytes(*o.way)});
      }
      const Inputs chosen = with(in, {{"corners", list({fields(entry)})}});
      /* the query agrees with itself */
      const cd::Result<cd::PropertyBag> again = ask(t, chosen);
      UT_CHECK(again.ok());
      if (again.ok()) {
        const std::vector<CornerOut> cs = corners_of(*again);
        if (cs.size() != all.size() || cs[i].choice != int64_t(n) || cs[i].fell_back) {
          wrong(i, int(n), "the query with the option doesn't choose it");
        }
      }
      const cd::Result<cd::PropertyBag> r = t.run(chosen);
      if (!r.ok()) {
        wrong(i, int(n), r.status().message());
        continue;
      }
      const std::vector<Made> made = made_corners(*r);
      if (made.size() != all.size() || made[i].vertex != c.vertex || made[i].style != o.style || made[i].way != o.way ||
          made[i].fell_back)
      {
        wrong(i, int(n), "another shape was made");
      }
      else if (!are_edges(t.now(), o, made[i].verts)) {
        wrong(i, int(n), "the segments aren't the new edges");
      }
      if (made.size() == all.size() && made[i].end_face != o.end_face) {
        wrong(i, int(n), "the end face");
      }
      UT_CHECK(t.undo().ok() && t.hash() == h0);
    }
    seen.most_ways = std::max(seen.most_ways, ways);
  }
  printf("%s: %d corners, %d options that fit, %d that don't, up to %d ways, %d end faces\n", what, seen.corners, seen.options,
         seen.unfit, seen.most_ways, seen.end_faces);
  return seen;
}

/* Turned and moved, since the segments are in the mesh's own coordinates. */
BuildHow moved()
{
  BuildHow how;
  const Map turn = turned(0.7);
  how.map = [turn](const D3 &p) { return plus(turn(p), {10, -20, 30}); };
  return how;
}

Shape steps()
{
  return cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}}, 4);
}

void test_options()
{
  const auto in = [](const Ids &edges, double d, const char *style) {
    return Inputs{{"ids", ids(edges)}, {"distance", num(d)}, {"style", text(style)}};
  };
  {
    Chamfers t(steps(), moved());
    const D3 top = moved().map({4, 4, 4}), up = moved().map({4, 4, 8}), aside = moved().map({4, 0, 4});
    const Seen mixed = try_all("convex and concave edges", t, in(t.edges_at(top), 1, "AUTOMATIC"));
    UT_CHECK(mixed.corners == int(t.edges_at(top).size()) + 1 && mixed.options > mixed.corners);
    const Seen ways = try_all("several ways", t, in({t.edge(top, up), t.edge(top, aside)}, 1, "FLAT"));
    UT_CHECK(ways.most_ways >= 2);

    t.r.check({t.r.a, t.r.b, t.h});
  }
  {
    Chamfers t(without(box(4, 5, 6), {1}), moved(), false);
    const Seen rim = try_all("an open box", t, [&] {
      Ids inner;
      for (const auto &[id, e] : t.now().edges) {
        if (e.faces.size() == 2) {
          inner.push_back(id);
        }
      }
      return in(inner, 0.5, "FLAT");
    }());
    UT_CHECK(rim.corners == 8);
  }
  {
    Shape other = box(4, 4, 4);
    for (D3 &p : other.verts) {
      p = plus(p, {4, 4, 4});
    }
    Chamfers t(joined(box(4, 4, 4), other), moved());
    const Ids edges = t.edges_at(moved().map({4, 4, 4}));
    const Seen fans = try_all("boxes that touch", t, in(edges, 0.5, "FLAT"));
    UT_CHECK(edges.size() == 6 && fans.corners == 8); /* the vertex in the middle counts twice */
    const cd::Result<cd::PropertyBag> out = ask(t, in(edges, 0.5, "FLAT"));
    std::vector<std::set<PersistentId>> faces;
    for (const CornerOut &c : corners_of(*out)) {
      if (c.vertex == t.vert(moved().map({4, 4, 4}))) {
        faces.emplace_back(c.faces.begin(), c.faces.end());
      }
    }
    UT_CHECK(faces.size() == 2 && faces[0].size() == 3 && faces[1].size() == 3 && faces[0] != faces[1]);
  }
  {
    Chamfers t(pyramid(5, 5, 2), moved());
    const Seen s = try_all("a flat pyramid", t, in(t.all_edges(), 0.2, "SQUARE"));
    UT_CHECK(s.corners == 6);
  }
  { /* two parts of one straight edge, with other distances */
    Chamfers t(box_in_line({3, 6}, {5}), moved());
    const Ids parts = {t.edge(moved().map({0, 0, 5}), moved().map({4, 0, 5})), t.edge(moved().map({4, 0, 5}), moved().map({8, 0, 5}))};
    const Seen s = try_all("a straight edge", t, {{"ids", ids(parts)}, {"distances", numbers({0.5, 0.5, 1, 1})}});
    UT_CHECK(s.corners == 3 && s.options == 3 && s.end_faces == 1);
  }
  { /* FLAT doesn't fit at one vertex */
    Shape s;
    s.verts = {{0, 0, 0}, {0, 3, 0}, {-3, 3, 0}, {2, -3, 2}, {3, -1, -1}, {0, 0, -6}};
    s.faces = {{{0, 1, 2}}, {{0, 2, 3}}, {{0, 3, 4}}, {{0, 4, 1}}, {{5, 2, 1}}, {{5, 3, 2}}, {{5, 4, 3}}, {{5, 1, 4}}};
    Chamfers t(s, moved());
    const auto at = [&](double x, double y, double z) { return moved().map({x, y, z}); };
    const Ids edges = {t.edge(at(0, 0, 0), at(0, 3, 0)), t.edge(at(0, 0, 0), at(2, -3, 2))};
    const Seen seen = try_all("a twisted vertex", t, in(edges, 0.25, "FLAT"));
    UT_CHECK(seen.unfit > 0);
    for (const CornerOut &c : corners_of(*ask(t, in(edges, 0.25, "FLAT")))) {
      UT_CHECK(c.fell_back == (c.vertex == t.vert(at(0, 0, 0))) && c.fell_back == (c.why != 0));
    }
  }
}

/* Too long isn't an error: the largest distance comes from `scale`. */
void test_scale()
{
  Chamfers t(box(4, 5, 6));
  const Ids all = t.all_edges();
  const auto at = [&](double d) { return Inputs{{"ids", ids(all)}, {"distance", num(d)}}; };
  cd::Result<cd::PropertyBag> out = ask(t, at(0.5));
  UT_CHECK(out.ok() && std::fabs(out->get("scale")->asFloat() - 4) < 1e-9 && !given(*out, "tooLongKey"));

  out = ask(t, at(2.5));
  UT_CHECK(out.ok());
  const double scale = out->get("scale")->asFloat();
  const std::string edge = out->get("tooLongKey")->asString().c_str();
  UT_CHECK(std::fabs(scale - 0.8) < 1e-9 && corners_of(*out).size() == 8);
  UT_CHECK(has(t.run(at(2.5)).status(), SC::FailedPrecondition, "TooLong at edge " + edge));
  const Picture p = t.now();
  const auto &ends = p.edges.at(id_of(text(edge))).ends;
  UT_CHECK(std::fabs(len(sub(p.verts.at(ends[0]), p.verts.at(ends[1]))) - 4) < 1e-9);
  /* with exactly `scale` nothing would be left of the edge */
  UT_CHECK(!t.run(at(2)).ok() && !t.run(at(2.5 * scale * 1.01)).ok() && t.run(at(2.5 * scale * 0.999)).ok());
}

/* The command's refusals, with the same status and text, under the query's own name. */
void test_refused()
{
  const auto both = [](Chamfers &t, const Inputs &in, SC code, const std::string &what) {
    const cd::Status made = t.run(in).status(), asked = ask(t, in).status();
    std::string text = made.message();
    const std::string from = "ubertopo.complex.chamfer: ";
    UT_CHECK(text.compare(0, from.size(), from) == 0);
    text = "ubertopo.complex.chamferCorners: " + text.substr(from.size());
    UT_CHECK(has(made, code, what) && has(asked, code, what) && text == asked.message());
  };
  Chamfers t(steps());
  const Ids one = {t.edge({0, 0, 0}, {8, 0, 0})};
  const V d = num(0.5);
  both(t, {{"distance", d}}, SC::InvalidArgument, "");
  both(t, {{"ids", ids({vert_name(77)})}, {"distance", d}}, SC::NotFound, "");
  both(t, {{"ids", ids(one)}}, SC::InvalidArgument, "no distance given");
  both(t, {{"ids", ids(one)}, {"distance", num(-1)}}, SC::InvalidArgument, "BadDistance");
  both(t, {{"ids", ids(one)}, {"distance", d}, {"expectVersion", V::ofInt(int64_t(t.k().version()) + 1)}},
       SC::FailedPrecondition, "");
  both(t, {{"ids", ids(one)}, {"distance", d}, {"materialColumn", text("nothing")}}, SC::NotFound, "NoColumn");
  both(t, {{"ids", ids(one)}, {"distance", d}, {"corners", list({fields({{"key", key(t.vert({4, 4, 8}))}})})}},
       SC::InvalidArgument, "BadChoice at vertex");
  Chamfers open(without(box(4, 5, 6), {1}), {}, false);
  Ids rim;
  for (const auto &[id, e] : open.now().edges) {
    if (e.faces.size() == 1) {
      rim.push_back(id);
    }
  }
  both(open, {{"ids", ids({rim.at(0)})}, {"distance", d}}, SC::FailedPrecondition, "OpenEdge at edge");

  /* canRun finds what can be told without planning */
  const cd::CommandDef *def = t.r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexChamferCornersCommand);
  cd::PropertyBag bag = def->newInputs();
  UT_CHECK(bag.set("block", block_ptr(t.r.lib, t.h)).ok() && bag.set("ids", ids(one)).ok());
  UT_CHECK(has(t.r.ex.canRun(t.r.ctx, *def, bag), SC::InvalidArgument, "chamferCorners: no distance given"));
  UT_CHECK(bag.set("distance", d).ok() && t.r.ex.canRun(t.r.ctx, *def, bag).ok());

  /* faces that cross away from the corners are only found by the chamfer: here a chamfer reaches the room inside */
  Chamfers hollow(*cells({3, 3, 3}, [](int x, int y, int z) { return x != 1 || y != 1 || z != 1; }, 4));
  const Inputs deep = {{"ids", ids({hollow.edge({0, 0, 0}, {0, 0, 12})})}, {"distance", num(9)}};
  UT_CHECK(ask(hollow, deep).ok() && !hollow.run(deep).ok());
}

void test_only_some()
{
  Chamfers t(box(4, 5, 6));
  const PersistentId a = t.vert({0, 0, 0}), b = t.vert({4, 5, 6});
  const Inputs in = {{"ids", ids(t.edges_at({0, 0, 0}))}, {"distance", num(1)}};
  const std::vector<CornerOut> all = corners_of(*ask(t, in));
  UT_CHECK(all.size() == 4 && corners_of(*ask(t, with(in, {{"vertexKeys", list({})}}))).size() == 4);
  const std::vector<CornerOut> one = corners_of(*ask(t, with(in, {{"vertexKeys", list({key(a)})}})));
  UT_CHECK(one.size() == 1 && one[0].vertex == a && one[0].options.size() == 3);
  const auto refuse = [&](const V &v, const std::string &what) {
    return has(ask(t, with(in, {{"vertexKeys", list({key(a), v})}})).status(), SC::InvalidArgument,
               "ubertopo.complex.chamferCorners: vertexKeys[1]" + what);
  };
  UT_CHECK(refuse(text("abc"), " isn't a key"));
  UT_CHECK(refuse(key(b), ": no edge that is to be chamfered ends at a vertex with the key " + dcc::id_key(b)));

  /* what was undone can still be redone */
  UT_CHECK(t.run(in).ok());
  const PersistentId h1 = t.hash();
  UT_CHECK(t.undo().ok() && ask(t, in).ok() && t.redo().ok() && t.hash() == h1);
}

/* What a tool does (docs/design/chamfer-commands.md): ask, choose a shape, chamfer, drag the distance. */
void test_tool()
{
  Chamfers t(steps());
  const PersistentId v = t.vert({4, 4, 4});
  const Inputs in = {{"ids", ids({t.edge({4, 4, 4}, {4, 4, 8}), t.edge({4, 4, 4}, {4, 0, 4})})}, {"distance", num(1)}};
  Inputs entry;
  Bytes way;
  for (const CornerOut &c : corners_of(*ask(t, in))) {
    if (c.vertex == v) {
      const OptionOut &o = c.options.at(1); /* the second way, which isn't what the chamfer would do by itself */
      UT_CHECK(c.choice != 1 && o.fits && o.way);
      entry = {{"key", key(v)}, {"style", o.raw_style}, {"way", bytes(*o.way)}};
      way = *o.way;
    }
  }
  const auto way_at = [&](const cd::PropertyBag &out) {
    for (const Made &m : made_corners(out)) {
      if (m.vertex == v) {
        return m.fell_back ? Bytes() : m.way.value_or(Bytes());
      }
    }
    return Bytes();
  };
  const PersistentId h0 = t.hash();
  const int steps = t.r.history.size();
  const cd::Result<cd::PropertyBag> out = t.run(with(in, {{"corners", list({fields(entry)})}}));
  UT_CHECK(out.ok() && way_at(*out) == way);
  /* asking about other edges doesn't get in the way */
  UT_CHECK(ask(t, {{"ids", ids(t.edges_at({8, 8, 4}))}, {"distance", num(0.5)}}).ok());
  const Inputs dragged_to = {in[0], {"distance", num(1.5)}, {"corners", list({fields(entry)})}};
  UT_CHECK(t.r.ex.rerunHead(t.r.ctx, t.bag(dragged_to)).ok() && t.r.history.size() == steps + 1);
  const PersistentId dragged = t.hash();
  UT_CHECK(t.undo().ok() && t.hash() == h0);
  const cd::Result<cd::PropertyBag> again = t.run(dragged_to);
  UT_CHECK(again.ok() && way_at(*again) == way && t.hash() == dragged);
  /* the edges are gone, so the query can't be asked about them any more */
  UT_CHECK(has(ask(t, in).status(), SC::NotFound, "no edge has the key"));
}

void test_described()
{
  Chamfers t(box(4, 5, 6));
  UT_CHECK(described(t.r.rt, dcc::kComplexChamferCornersCommand, true));
  /* described() doesn't look into a list inside a list */
  const cd::CommandDef *def = t.r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexChamferCornersCommand);
  int fields_seen = 0;
  for (int i = 0; i < def->outputCount(); i++) {
    const cd::ListMeta *corners = def->outputDef(i).listMeta();
    const cd::StructMeta *corner = corners ? corners->item->structMeta() : nullptr;
    for (int j = 0; corner && j < corner->count(); j++) {
      const cd::ListMeta *options = corner->at(j).listMeta();
      const cd::StructMeta *option = options ? options->item->structMeta() : nullptr;
      for (int n = 0; option && n < option->count(); n++) {
        UT_CHECK(option->at(n).description().size() > 0);
        fields_seen++;
      }
    }
  }
  UT_CHECK(fields_seen == 6);
}

} // namespace

int main()
{
  ops::set_corner_log([](std::string_view) {}); /* a style that doesn't fit is logged */
  test_options();
  test_scale();
  test_refused();
  test_only_some();
  test_tool();
  test_described();
  return ut_test_end();
}
