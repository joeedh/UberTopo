#pragma once

/* What coredcc needs for the spike's op table (tests/support/proc/spike_ops.h): C++ payload types for
 * its values, the snapshot of a path from a ubertopo.Complex block, and a command that edits such a
 * block. Plan 5 writes the real ones. */

#include "proc_graph_rig.h"

#include "../support/proc/spike_ops.h"

#include "ubertopo/dcc/edit_command.h"
#include "ubertopo/dcc/proc/complex_stamp.h"
#include "ubertopo/proc/nodes/columns/number_ops.h"
#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/io.h"

#include "coredcc/graph/payload.h"

#include <algorithm>

namespace ubertopo::proc_spike {

/** What an output of coredcc's graph would hold. The evaluator's own object, which nobody changes, so
 * copying one is cheap. The bridge never makes one: coredcc only needs the types, so that sockets can
 * have them. */
template <typename T> struct Payload {
  proc::Shared<const T> value;
};

template <typename T> bool equal_payloads(const Payload<T> &a, const Payload<T> &b, const proc::TypeFns &fns)
{
  if (a.value.get() == b.value.get()) {
    return true;
  }
  if (!a.value || !b.value) {
    return false;
  }
  proc::Hasher128 x(ubertopo::ident::tag::ProcValue), y(ubertopo::ident::tag::ProcValue);
  fns.hash(*a.value, x);
  fns.hash(*b.value, y);
  return x.finish() == y.finish();
}

} // namespace ubertopo::proc_spike

/* The names are those that proc_socket_name() gives to the table's types. */
template <> struct coredcc::PayloadTraits<ubertopo::proc_spike::Payload<ubertopo::proc_spike::Body>> {
  using P = ubertopo::proc_spike::Payload<ubertopo::proc_spike::Body>;
  static constexpr const char *name = "proc.body";
  static bool equal(const P &a, const P &b)
  {
    return equal_payloads(a, b, ubertopo::proc_spike::body_fns());
  }
};
template <> struct coredcc::PayloadTraits<ubertopo::proc_spike::Payload<ubertopo::proc_spike::Points>> {
  using P = ubertopo::proc_spike::Payload<ubertopo::proc_spike::Points>;
  static constexpr const char *name = "proc.points";
  static bool equal(const P &a, const P &b)
  {
    return equal_payloads(a, b, ubertopo::proc_spike::points_fns());
  }
};
template <> struct coredcc::PayloadTraits<ubertopo::proc_spike::Payload<ubertopo::proc_spike::FaceName>> {
  using P = ubertopo::proc_spike::Payload<ubertopo::proc_spike::FaceName>;
  static constexpr const char *name = "proc.ref.face";
  static bool equal(const P &a, const P &b)
  {
    return equal_payloads(a, b, ubertopo::proc_spike::face_fns());
  }
};

namespace {

namespace spike = ubertopo::proc_spike;
namespace topo = ubertopo::topo;
using ubertopo::ident::PersistentId;
using Path = topo::Complex<double>;
using Point = ubertopo::geom::Point<double>;

/* ---- the snapshot of a path ---- */

inline const Path &path_of(const void *data)
{
  return static_cast<const dcc::ComplexBlock<double> *>(data)->complex();
}

/** Reads a chain of straight wires, in path order: a row for each vertex, with its id and position.
 *
 * Which end is first: the one whose vertex id is smaller, as PersistentId compares (the high word,
 * then the low one). Ids are the document's, so undo, saving and the order of edits don't matter.
 * But a new vertex at an end can turn the path round, and with it the side that points.offset takes. */
inline bool read_path(const void *data, proc::Vector<proc::SnapshotRow, 1> &rows, proc::string &why)
{
  const Path &k = path_of(data);
  const ubertopo::geom::TileFrame frame;
  bool same_origin = true;
  for (int c = 0; c < 3; c++) {
    same_origin = same_origin && k.frame.origin[c] == frame.origin[c];
  }
  if (!same_origin || k.frame.quantum_log2 != frame.quantum_log2) {
    why = "the path has a tile frame that isn't the default";
    return false;
  }
  if (k.edges.live_count() == 0) {
    why = k.verts.live_count() == 0 ? "the path is empty" : "the path has no edge";
    return false;
  }
  struct At {
    int count = 0;
    uint32_t next[2] = {0, 0};
  };
  std::map<uint32_t, At> at;
  k.verts.for_each_live([&](uint32_t v) { at[v]; });
  bool faces = k.faces.live_count() > 0, curved = false, branches = false;
  k.edges.for_each_live([&](uint32_t i) {
    const topo::EdgeRef e(i);
    faces = faces || !k.edge_coedge(e).is_none();
    curved = curved || !k.edges.get<".e.curve">()[i].none();
    const auto vs = k.edge_verts(e);
    for (int end = 0; end < 2; end++) {
      At &a = at[vs[size_t(end)].i];
      if (a.count < 2) {
        a.next[a.count] = vs[size_t(1 - end)].i;
      }
      branches = branches || ++a.count > 2;
    }
  });
  int ends = 0, loose = 0;
  uint32_t first = 0;
  for (const auto &[v, a] : at) {
    loose += a.count == 0;
    if (a.count == 1 && (ends++ == 0 || k.vert_id(topo::VertRef(v)) < k.vert_id(topo::VertRef(first)))) {
      first = v;
    }
  }
  why = faces     ? "the path has faces" :
        curved    ? "the path has a curved edge" :
        branches  ? "the path branches" :
        loose     ? "the path has a vertex without an edge" :
        ends == 0 ? "the path is closed" :
        ends > 2  ? "the path is in several pieces" :
                    "";
  if (why.size() > 0) {
    return false;
  }
  uint32_t before = first, v = first;
  for (bool more = true; more;) {
    proc::SnapshotRow row;
    row.id = k.vert_id(topo::VertRef(v));
    const Point p = k.pos(topo::VertRef(v));
    for (int c = 0; c < 3; c++) {
      row.v[c] = p[c];
    }
    rows.append(row);
    const At &a = at[v];
    const uint32_t next = a.next[a.count == 2 && a.next[0] == before ? 1 : 0];
    more = v == first || a.count == 2;
    before = v;
    v = next;
  }
  if (rows.size() != at.size()) { /* one open piece, and closed ones */
    why = "the path is in several pieces";
    rows.clear();
    return false;
  }
  return true;
}

inline dcc::ProcSnapshots path_snapshots()
{
  dcc::ProcSnapshotKind kind;
  kind.type = "curve";
  kind.block = dcc::complex_type_name<double>();
  kind.content = [](const void *data) { return topo::content_hash(path_of(data)); };
  kind.read = read_path;
  kind.stamp = [](const void *data) { return dcc::complex_stamp(path_of(data)); };
  dcc::ProcSnapshots kinds;
  kinds.add(kind);
  return kinds;
}

/* ---- editing a path ---- */

enum class PathEdit { Move, Extend, Shorten, Branch, Close, Loose, Unlink, Count };

/* The high word of the ids of a path that make_path() makes. */
constexpr uint64_t kPathIds = 0xfce;

/* One transaction on the block. `n` chooses vertices and positions. */
struct EditPath : dcc::EditCommand<double, EditPath> {
  static constexpr const char *kLabel = "ut.path";

  cd::Result<cd::BlockHandle> target(cd::Context &ctx) const
  {
    return block_input(ctx);
  }
  static topo::EditCode apply(topo::Editor<double> &ed, PathEdit what, uint64_t n)
  {
    const Path &k = ed.complex();
    std::vector<std::pair<PersistentId, uint32_t>> verts, ends, edges;
    std::map<uint32_t, int> degree;
    k.edges.for_each_live([&](uint32_t e) {
      edges.push_back({k.edge_id(topo::EdgeRef(e)), e});
      for (topo::VertRef v : k.edge_verts(topo::EdgeRef(e))) {
        degree[v.i]++;
      }
    });
    k.verts.for_each_live([&](uint32_t v) { verts.push_back({k.vert_id(topo::VertRef(v)), v}); });
    std::sort(verts.begin(), verts.end());
    std::sort(edges.begin(), edges.end());
    for (const auto &v : verts) {
      if (degree[v.second] == 1) {
        ends.push_back(v);
      }
    }
    const PersistentId id{ubertopo::test::Random(n).next(), n};
    const Point p(double(n % 97) + 40, double(n % 89) - 200, double(n % 7));
    auto add_from = [&](const std::vector<std::pair<PersistentId, uint32_t>> &list) {
      topo::VertRef made;
      if (topo::EditCode c = ed.make_vertex(p, id, &made); c != topo::EditCode::Ok || list.empty()) {
        return c;
      }
      return ed.make_edge(topo::VertRef(list[n % list.size()].second), made, PersistentId{id.lo + 1, id.hi});
    };
    switch (what) {
    case PathEdit::Move:
      return verts.empty() ? topo::EditCode::BadArgument :
                             ed.set_position(topo::VertRef(verts[n % verts.size()].second), p);
    case PathEdit::Extend:
      return add_from(ends);
    case PathEdit::Branch:
      return add_from(verts);
    case PathEdit::Loose:
      return add_from({});
    case PathEdit::Close:
      return ends.size() < 2 || verts.size() < 3 ? topo::EditCode::BadArgument :
                                                   ed.make_edge(topo::VertRef(ends[0].second),
                                                                topo::VertRef(ends[1].second), id);
    case PathEdit::Shorten: {
      if (ends.empty()) {
        return topo::EditCode::BadArgument;
      }
      const uint32_t end = ends[n % ends.size()].second;
      for (const auto &e : edges) {
        const auto vs = k.edge_verts(topo::EdgeRef(e.second));
        if (vs[0].i == end || vs[1].i == end) {
          const topo::EditCode c = ed.kill_edge(topo::EdgeRef(e.second));
          return c == topo::EditCode::Ok ? ed.kill_vertex(topo::VertRef(end)) : c;
        }
      }
      return topo::EditCode::BadArgument;
    }
    default:
      return edges.empty() ? topo::EditCode::BadArgument : ed.kill_edge(topo::EdgeRef(edges[n % edges.size()].second));
    }
  }
  cd::Status edit(dcc::EditSession<double> &s, cd::Context &ctx)
  {
    const PathEdit what = PathEdit(ctx.inputs()->get("what")->asInt());
    const uint64_t n = uint64_t(ctx.inputs()->get("n")->asInt());
    return s.txn("path", [&](topo::Editor<double> &ed) { return apply(ed, what, n); });
  }
  static cd::lbt::Struct<EditPath> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<EditPath>("ut::EditPath", sizeof(EditPath));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

/* Moves vertex `vertex_id(vertex)` of a path. */
struct MovePathPoint : dcc::EditCommand<double, MovePathPoint> {
  static constexpr const char *kLabel = "ut.path.move";

  cd::Result<cd::BlockHandle> target(cd::Context &ctx) const
  {
    return block_input(ctx);
  }
  cd::Status edit(dcc::EditSession<double> &s, cd::Context &ctx)
  {
    const auto number = [&](const char *name) { return ctx.inputs()->get(name)->asFloat(); };
    const Point p(number("x"), number("y"), number("z"));
    const PersistentId id{uint64_t(ctx.inputs()->get("vertex")->asInt()), kPathIds};
    return s.txn("move", [&](topo::Editor<double> &ed) {
      topo::EditCode code = topo::EditCode::BadArgument;
      ed.complex().verts.for_each_live([&](uint32_t v) {
        if (ed.complex().vert_id(topo::VertRef(v)) == id) {
          code = ed.set_position(topo::VertRef(v), p);
        }
      });
      return code;
    });
  }
  static cd::lbt::Struct<MovePathPoint> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<MovePathPoint>("ut::MovePathPoint", sizeof(MovePathPoint));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

/* ---- a document for the spike's ops ---- */

inline cd::Status register_spike(cd::Runtime &rt)
{
  CDCC_TRY(dcc::register_complex_type<double>(rt));
  cd::SocketTypeRegistry &sockets = rt.ext<cd::SocketTypeRegistry>();
  CDCC_TRY(sockets.addPayloadType<spike::Payload<spike::Body>>().status());
  CDCC_TRY(sockets.addPayloadType<spike::Payload<spike::Points>>().status());
  CDCC_TRY(sockets.addPayloadType<spike::Payload<spike::FaceName>>().status());
  CDCC_TRY(cd::addNativeCommand<MovePathPoint>(rt, cd::CommandDef("ut.path.move")
                                                      .input(cd::PropertyDef::pointerProp("block", cd::StructId()))
                                                      .input(cd::PropertyDef::intProp("vertex"))
                                                      .input(cd::PropertyDef::floatProp("x"))
                                                      .input(cd::PropertyDef::floatProp("y"))
                                                      .input(cd::PropertyDef::floatProp("z")))
               .status());
  return cd::addNativeCommand<EditPath>(rt, cd::CommandDef("ut.path")
                                                .input(cd::PropertyDef::pointerProp("block", cd::StructId()))
                                                .input(cd::PropertyDef::intProp("what"))
                                                .input(cd::PropertyDef::intProp("n")))
      .status();
}

/* The spike's ops and math.*, after the ops of @p start. */
inline proc::OpTable spike_ops_table(proc::OpTable start = {})
{
  spike::SpikeTypes types;
  proc::string why;
  if (!proc::add_number_ops(start, why) || !spike::add_spike_ops(start, types, why)) {
    fprintf(stderr, "%s\n", why.c_str());
    UT_CHECK(false);
  }
  return start;
}

struct Wire {
  uint64_t from, to;
};
/* Vertices 1, 2, … at these points, their ids `vertex_id(i)`, and wires between them. */
inline PersistentId vertex_id(uint64_t i)
{
  return PersistentId{i, kPathIds};
}
inline Path make_path(const std::vector<Point> &points, const std::vector<Wire> &wires)
{
  topo::Builder<double> b;
  std::vector<uint32_t> keys;
  for (size_t i = 0; i < points.size(); i++) {
    keys.push_back(b.vertex(vertex_id(i + 1), points[i]));
  }
  for (size_t i = 0; i < wires.size(); i++) {
    b.wire(PersistentId{100 + i, kPathIds}, keys[wires[i].from - 1], keys[wires[i].to - 1]);
  }
  Path k;
  topo::BuildReport report;
  UT_CHECK(b.build(k, report));
  return k;
}
/* tests/data/proc/fence.frame1.values.txt */
inline Path fence_path()
{
  return make_path({{0, 0, 0}, {12, 0, 0}, {20, 6, 0}, {30, 6, 1}}, {{1, 2}, {2, 3}, {3, 4}});
}

struct SpikeDoc : Doc {
  explicit SpikeDoc(proc::OpTable start = {})
      : Doc(spike_ops_table(std::move(start)), path_snapshots(), register_spike)
  {
  }
  /* With exactly the ops of @p table, which has the spike's. */
  struct Table {
    proc::OpTable table;
  };
  explicit SpikeDoc(Table t) : Doc(std::move(t.table), path_snapshots(), register_spike) {}
  cd::BlockId add_path(const char *name, Path k)
  {
    cd::Result<cd::BlockHandle> h = dcc::create_complex_block<double>(lib, name, std::move(k));
    UT_CHECK(ok(h.status()));
    return lib.get(*h)->id();
  }
  static cd::PropValue path_pointer(cd::BlockId id)
  {
    return pointer(id, dcc::complex_type_name<double>());
  }
  /* A command, as when someone drags the vertex. */
  bool move_point(cd::BlockId id, int vertex, const Point &to)
  {
    return run("ut.path.move", {{"block", path_pointer(id)},
                                {"vertex", cd::PropValue::ofInt(vertex)},
                                {"x", number(to[0])},
                                {"y", number(to[1])},
                                {"z", number(to[2])}})
        .ok();
  }
  /* False if the path refuses the edit. */
  bool edit_path(cd::BlockId id, PathEdit what, uint64_t n)
  {
    const cd::CommandDef *def = rt.ext<cd::CommandRegistry>().find("ut.path");
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(ok(in.set("block", path_pointer(id))) && ok(in.set("what", cd::PropValue::ofInt(int(what)))) &&
             ok(in.set("n", cd::PropValue::ofInt(int64_t(n)))));
    return executor.run(ctx, *def, std::move(in)).ok();
  }
};

/* ---- a kept bridge against a new one ---- */

inline std::string outcome(const dcc::ProcBridge &b, bool good, const proc::OpTable &table)
{
  std::string out = lines(b.warnings());
  if (!good) {
    return out + "error " + std::to_string(int(b.error().code)) + " " + std::to_string(int(b.error().ir)) + " " +
           str(b.error().describe()) + "\n";
  }
  const dcc::ProcGraph &g = b.graph();
  out += str(g.graph.text) + str(g.run);
  /* The evaluator receives the compiled program instead of the text. */
  if (!(proc::write_graph(g.program, table, g.layout).text == g.graph.text) ||
      !(proc::write_values(g.program, table, g.layout, g.values, g.graph.hash) == g.run))
  {
    out += "the program isn't what the texts say\n";
  }
  return out;
}

/* It also hashes the blocks whose stamps haven't moved, so a wrong stamp is an error here. */
struct KeptBridge {
  const Doc &d;
  dcc::ProcBridge b;
  bool good = false;
  std::string got, want;
  /* What the last translate() did, and what the new bridge did. */
  dcc::ProcCounts did, new_did;

  explicit KeptBridge(const Doc &doc) : d(doc), b(doc.lib, doc.table, doc.snapshots)
  {
    b.check_stamps();
  }

  /* Whether it gives what a new bridge gives. */
  bool translate(cd::BlockHandle root)
  {
    const dcc::ProcCounts before = b.counts();
    good = b.translate(root);
    did = b.counts();
    did.translations -= before.translations;
    did.definitions_read -= before.definitions_read;
    did.texts_made -= before.texts_made;
    did.values_collected -= before.values_collected;
    did.programs_checked -= before.programs_checked;
    did.blocks_hashed -= before.blocks_hashed;
    did.snapshots_made -= before.snapshots_made;
    got = outcome(b, good, d.table);
    dcc::ProcBridge fresh(d.lib, d.table, d.snapshots);
    const bool fresh_good = fresh.translate(root);
    want = outcome(fresh, fresh_good, d.table);
    new_did = fresh.counts();
    return got == want;
  }
  /* The same, and exactly this work: definitions read, texts made, values collected, snapshots. */
  bool did_only(cd::BlockHandle root, int64_t read, int64_t texts, int64_t values, int64_t snapshots = 0)
  {
    const bool equal = translate(root);
    const bool counted = did.definitions_read == read && did.texts_made == texts && did.values_collected == values &&
                         did.snapshots_made == snapshots;
    if (!equal) {
      fprintf(stderr, "--- kept\n%s--- new\n%s---\n", got.c_str(), want.c_str());
    }
    if (!counted) {
      fprintf(stderr, "  read %d, texts %d, values %d, snapshots %d; wanted %d %d %d %d\n", int(did.definitions_read),
              int(did.texts_made), int(did.values_collected), int(did.snapshots_made), int(read), int(texts),
              int(values), int(snapshots));
    }
    return equal && counted;
  }
};

} // namespace
