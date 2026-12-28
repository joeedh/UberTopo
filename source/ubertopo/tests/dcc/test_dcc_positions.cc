/* ubertopo.complex.setPositions (forgedcc's script geometry plan §3.5): the
 * top face up by keys and by ids, as one undo step; expectVersion; each
 * refusal, with the face's key in a refused move's message; a box turned by its
 * corners; inputs that a later run doesn't inherit; and no undo step when every
 * vertex is at its position already. */

#include "dcc_rig.h"
#include "nothing_to_do.h"

#include "ubertopo/dcc/complex_positions.h"
#include "ubertopo/topo/io.h"

#include "coredcc/command/last_used.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/scene.h"

#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace {

using ident::PersistentId;
using d3 = litestl::math::double3;

constexpr double kU = 1.0 / 256; /* the rig's box is [0, 4]^3 in these units */

template <class T> cd::PropValue bytes_of(const std::vector<T> &v)
{
  return cd::PropValue::ofBytes(std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(v.data()), v.size() * sizeof(T)));
}

cd::PropValue ids_bytes(const std::vector<PersistentId> &ids)
{
  std::vector<uint8_t> b(ids.size() * 16);
  for (size_t i = 0; i < ids.size(); i++) {
    dcc::views_detail::put_id(b.data() + 16 * i, ids[i]);
  }
  return bytes_of(b);
}

cd::PropValue keys_of(const std::vector<std::string> &keys)
{
  litestl::util::Vector<cd::PropValue> items;
  for (const std::string &k : keys) {
    items.append(cd::PropValue::ofString(k));
  }
  return cd::PropValue::ofList(std::move(items));
}

cd::PropValue keys_of(const std::vector<PersistentId> &ids)
{
  std::vector<std::string> keys;
  for (const PersistentId &id : ids) {
    keys.push_back(dcc::id_key(id));
  }
  return keys_of(keys);
}

bool has(const cd::Status &s, cd::StatusCode code, const char *text)
{
  const bool ok = s.code() == code && std::string(s.message()).find(text) != std::string::npos;
  if (!ok) {
    fprintf(stderr, "  -> wanted %d with \"%s\", got %d: %s\n", int(code), text, int(s.code()), s.message());
  }
  return ok;
}

struct Pos {
  Rig r;
  const cd::CommandDef *def = nullptr;

  Pos()
  {
    def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexSetPositionsCommand);
    UT_CHECK(def != nullptr);
  }
  const Complex<C> &k()
  {
    return r.data(r.a).complex();
  }
  PersistentId id_at(int x, int y, int z)
  {
    PersistentId out = ident::kNoId;
    k().verts.for_each_live([&](uint32_t v) {
      const d3 p = k().pos(VertRef(v));
      if (p[0] == x * kU && p[1] == y * kU && p[2] == z * kU) {
        out = k().vert_id(VertRef(v));
      }
    });
    return out;
  }
  std::vector<PersistentId> top()
  {
    return {id_at(0, 0, 4), id_at(4, 0, 4), id_at(4, 4, 4), id_at(0, 4, 4)};
  }
  static std::vector<double> top_at(double z)
  {
    return {0, 0, z * kU, 4 * kU, 0, z * kU, 4 * kU, 4 * kU, z * kU, 0, 4 * kU, z * kU};
  }
  cd::PropertyBag inputs(const cd::PropValue *keys, const cd::PropValue *ids, const std::vector<double> &ps)
  {
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, r.a)).ok());
    if (keys) {
      UT_CHECK(in.set("keys", *keys).ok());
    }
    if (ids) {
      UT_CHECK(in.set("ids", *ids).ok());
    }
    UT_CHECK(in.set("positions", bytes_of(ps)).ok());
    return in;
  }
  cd::Result<cd::PropertyBag> run(cd::PropertyBag in)
  {
    return r.ex.run(r.ctx, *def, std::move(in));
  }
  cd::Status by_ids(const std::vector<PersistentId> &vs, const std::vector<double> &ps)
  {
    const cd::PropValue ids = ids_bytes(vs);
    return run(inputs(nullptr, &ids, ps)).status();
  }
};

/* ---- the top face up by keys, then by ids; each one undo step ---- */
void test_moves()
{
  Pos p;
  const PersistentId h0 = content_hash(p.k());
  const std::vector<PersistentId> top = p.top();
  const cd::PropValue keys = keys_of(top);
  cd::Result<cd::PropertyBag> out = p.run(p.inputs(&keys, nullptr, Pos::top_at(5)));
  UT_CHECK(out.ok());
  if (!out.ok()) {
    fprintf(stderr, "  -> %s\n", out.status().message());
    return;
  }
  UT_CHECK(uint64_t(out->get("version")->asInt()) == p.k().version());
  UT_CHECK(p.id_at(4, 4, 5) == top[2] && p.id_at(4, 4, 4) == ident::kNoId);
  UT_CHECK(validate(p.k(), ValidateLevel::Global).ok());
  const PersistentId h1 = content_hash(p.k());

  UT_CHECK(p.by_ids(top, Pos::top_at(6)).ok());
  UT_CHECK(p.id_at(0, 4, 6) == top[3]);
  const PersistentId h2 = content_hash(p.k());

  UT_CHECK(p.r.ex.undo(p.r.ctx).ok() && content_hash(p.k()) == h1);
  UT_CHECK(p.r.ex.undo(p.r.ctx).ok() && content_hash(p.k()) == h0);
  UT_CHECK(p.r.ex.redo(p.r.ctx).ok() && content_hash(p.k()) == h1);
  UT_CHECK(p.r.ex.redo(p.r.ctx).ok() && content_hash(p.k()) == h2);
  UT_CHECK(validate(p.k(), ValidateLevel::Global).ok());
  p.r.check();
}

/* ---- expectVersion ---- */
void test_expect_version()
{
  Pos p;
  const int64_t v = int64_t(p.k().version());
  const cd::PropValue ids = ids_bytes(p.top());
  cd::PropertyBag stale = p.inputs(nullptr, &ids, Pos::top_at(5));
  UT_CHECK(stale.set("expectVersion", cd::PropValue::ofInt(v - 1)).ok());
  UT_CHECK(has(p.run(std::move(stale)).status(), cd::StatusCode::FailedPrecondition, "the complex moved on: version"));
  cd::PropertyBag now = p.inputs(nullptr, &ids, Pos::top_at(5));
  UT_CHECK(now.set("expectVersion", cd::PropValue::ofInt(v)).ok());
  UT_CHECK(p.run(std::move(now)).ok());
  UT_CHECK(int64_t(p.k().version()) != v);
}

/* ---- refusals: nothing moves, and no undo step ---- */
void test_refusals()
{
  Pos p;
  const PersistentId h0 = content_hash(p.k());
  const int steps0 = p.r.history.size();
  const std::vector<PersistentId> top = p.top();
  const cd::PropValue keys = keys_of(top), ids = ids_bytes(top);
  using SC = cd::StatusCode;

  /* the elements (§3.2) */
  UT_CHECK(has(p.run(p.inputs(nullptr, nullptr, Pos::top_at(5))).status(), SC::InvalidArgument, "no keys or ids given"));
  UT_CHECK(has(p.run(p.inputs(&keys, &ids, Pos::top_at(5))).status(), SC::InvalidArgument, "not both"));
  const cd::PropValue bad_key = keys_of(std::vector<std::string>{"3f2a"});
  UT_CHECK(has(p.run(p.inputs(&bad_key, nullptr, Pos::top_at(5))).status(), SC::InvalidArgument, "keys[0] isn't a key"));
  const cd::PropValue short_ids = cd::PropValue::ofBytes(std::span<const uint8_t>(ids.asBytes().data(), 20));
  UT_CHECK(has(p.run(p.inputs(nullptr, &short_ids, Pos::top_at(5))).status(), SC::InvalidArgument,
               "ids has 20 bytes, not a multiple of 16"));
  const std::vector<PersistentId> twice = {top[0], top[1], top[0], top[3]};
  UT_CHECK(has(p.by_ids(twice, Pos::top_at(5)), SC::InvalidArgument,
               ("the vertex " + dcc::id_key(top[0]) + " is given twice").c_str()));
  const PersistentId nobody = ident::derive(ident::tag::TestOnly, std::string_view("nobody"));
  UT_CHECK(has(p.by_ids({top[0], nobody}, {0, 0, 0, 0, 0, 0}), SC::NotFound,
               ("no vertex has the key " + dcc::id_key(nobody)).c_str()));
  UT_CHECK(has(p.by_ids({}, {}), SC::InvalidArgument, "no vertices given"));

  /* the positions */
  std::vector<double> few = Pos::top_at(5);
  few.pop_back();
  UT_CHECK(has(p.by_ids(top, few), SC::InvalidArgument, "positions has 88 bytes, not 24 for each of 4 vertices"));
  std::vector<double> nan = Pos::top_at(5);
  nan[7] = std::numeric_limits<double>::quiet_NaN();
  UT_CHECK(has(p.by_ids(top, nan), SC::InvalidArgument, "vertex 2's position isn't finite"));
  nan[7] = 1e61;
  UT_CHECK(has(p.by_ids(top, nan), SC::InvalidArgument, "vertex 2's position is too large"));

  /* a block that isn't a complex */
  UT_CHECK(cd::registerSceneCommands(p.r.rt).ok());
  const cd::Result<cd::BlockHandle> scene = cd::newScene(p.r.lib, "Scene");
  UT_CHECK(scene.ok());
  cd::PropertyBag other = p.inputs(nullptr, &ids, Pos::top_at(5));
  UT_CHECK(other.set("block", block_ptr(p.r.lib, *scene)).ok());
  UT_CHECK(has(p.run(std::move(other)).status(), SC::TypeMismatch, "the target isn't a complex block"));

  /* the move's own: one corner off its faces' planes names a face by key */
  const cd::Status bent = p.by_ids({top[0]}, {0, 0, 5 * kU});
  UT_CHECK(has(bent, SC::FailedPrecondition, "ubertopo.complex.setPositions: NonPlanarFace at face "));
  ident::PersistentId named;
  const std::string m = bent.message();
  const size_t at = m.find("at face ");
  UT_CHECK(at != std::string::npos && dcc::parse_id_key(std::string_view(m).substr(at + 8, 32), &named));
  UT_CHECK(p.r.data(p.r.a).editor().find_id(Grp::Faces, named).count == 1);
  /* by how much, and what to do about it: the corner is 1 grid unit up, so the face 1/4 of one off a plane */
  UT_CHECK(has(bent, SC::FailedPrecondition, " (the move would bend this face by 0.0009"));
  UT_CHECK(has(bent, SC::FailedPrecondition, "Split it first with ubertopo.complex.triangulate, or set split so that this call does it"));
  /* and a corner onto its neighbour */
  UT_CHECK(has(p.by_ids({top[0]}, {4 * kU, 0, 4 * kU}), SC::FailedPrecondition, "DegenerateLoop at face "));

  UT_CHECK(content_hash(p.k()) == h0 && p.r.history.size() == steps0);
  p.r.check();
}

/* ---- the whole box turned by its corners: rounding doesn't bend its faces ---- */
void test_turn()
{
  Pos p;
  UT_CHECK(!p.k().allows_projectable());
  const PersistentId h0 = content_hash(p.k());
  std::vector<PersistentId> ids;
  std::vector<double> to;
  const double c = std::cos(0.3), s = std::sin(0.3);
  p.k().verts.for_each_live([&](uint32_t v) {
    const d3 q = p.k().pos(VertRef(v));
    const double y = c * q[1] - s * q[2], z = s * q[1] + c * q[2];
    ids.push_back(p.k().vert_id(VertRef(v)));
    to.push_back(c * q[0] - s * y);
    to.push_back(s * q[0] + c * y);
    to.push_back(z);
  });
  const cd::Status turned = p.by_ids(ids, to);
  UT_CHECK(turned.ok());
  if (!turned.ok()) {
    fprintf(stderr, "  -> %s\n", turned.message());
  }
  uint32_t marked = 0;
  p.k().faces.for_each_live([&](uint32_t f) { marked += p.k().face_proj_axis(FaceRef(f)) >= 0; });
  UT_CHECK(marked > 0 && validate(p.k(), ValidateLevel::Global).ok());
  UT_CHECK(p.r.ex.undo(p.r.ctx).ok() && content_hash(p.k()) == h0);
  p.r.check();
}

/* ---- refused while a drag is open, or an editor transaction outside the executor ---- */
void test_busy()
{
  Pos p;
  const std::vector<PersistentId> top = p.top();
  cd::PropertyBag in = p.r.drag_def->newInputs();
  UT_CHECK(in.set("block", block_ptr(p.r.lib, p.r.a)).ok());
  UT_CHECK(in.set("n", cd::PropValue::ofInt(900)).ok());
  UT_CHECK(p.r.ex.beginInteractive(p.r.ctx, *p.r.drag_def, std::move(in)).ok());
  UT_CHECK(p.by_ids(top, Pos::top_at(5)).code() == cd::StatusCode::Busy);
  UT_CHECK(p.r.ex.cancel(p.r.ctx).ok());

  const PersistentId h0 = content_hash(p.k());
  UT_CHECK(dcc::test_access::mutable_editor(p.r.data(p.r.a))->begin("ut.open") == EditCode::Ok);
  UT_CHECK(has(p.by_ids(top, Pos::top_at(5)), cd::StatusCode::FailedPrecondition, "a transaction is open"));
  UT_CHECK(dcc::test_access::mutable_editor(p.r.data(p.r.a))->rollback() == EditCode::Ok);
  UT_CHECK(content_hash(p.k()) == h0);
  UT_CHECK(p.by_ids(top, Pos::top_at(5)).ok());
  p.r.check();
}

/* ---- the block's validation mode is back after the command's commit ---- */
void test_mode_restored()
{
  Pos p;
  const std::vector<PersistentId> top = p.top();
  UT_CHECK(p.by_ids(top, Pos::top_at(5)).ok());
  UT_CHECK(p.by_ids({top[0]}, {0, 0, 9 * kU}).code() == cd::StatusCode::FailedPrecondition);
  UT_CHECK(dcc::test_access::mutable_editor(p.r.data(p.r.a))->options().validate == ValidateMode::Local);
}

/* ---- no input is kept for the next run ---- */
void test_not_remembered()
{
  Pos p;
  const cd::PropValue keys = keys_of(p.top());
  cd::PropertyBag in = p.inputs(&keys, nullptr, Pos::top_at(5));
  UT_CHECK(in.set("expectVersion", cd::PropValue::ofInt(int64_t(p.k().version()))).ok());
  UT_CHECK(p.run(std::move(in)).ok());
  const cd::LastUsedStore &lu = p.r.rt.ext<cd::LastUsedStore>();
  for (int i = 0; i < p.def->inputCount(); i++) {
    UT_CHECK(lu.get(*p.def, std::string_view(p.def->inputDef(i).apiName().c_str())) == nullptr);
  }
}

/* ---- every vertex is there already: no step, with split and without ---- */
void test_nothing_to_do()
{
  for (const bool split : {false, true}) {
    Pos p;
    const std::vector<PersistentId> top = p.top();
    /* with split, one corner goes up and its faces are split */
    const std::vector<double> to = split ? std::vector<double>{0, 0, 5 * kU} : Pos::top_at(5);
    const std::vector<PersistentId> moved = split ? std::vector<PersistentId>{top[0]} : top;
    const auto run = [&](const std::vector<PersistentId> &vs, const std::vector<double> &ps) {
      const cd::PropValue ids = ids_bytes(vs);
      cd::PropertyBag in = p.inputs(nullptr, &ids, ps);
      UT_CHECK(in.set("split", cd::PropValue::ofBool(split)).ok());
      return p.run(std::move(in));
    };
    const auto again = [&](const std::vector<PersistentId> &vs, const std::vector<double> &ps) {
      const uint64_t version = p.k().version();
      const cd::Result<cd::PropertyBag> out = run(vs, ps);
      UT_CHECK(out.ok() && uint64_t(out->get("version")->asInt()) == version && p.k().version() == version);
      UT_CHECK(out.ok() && out->get("faceIds")->asBytes().empty() && out->get("sourceIds")->asBytes().empty());
    };
    check_nothing_to_do(
        p.r,
        [&] {
          const cd::Result<cd::PropertyBag> out = run(moved, to);
          UT_CHECK(out.ok() && out->get("faceIds")->asBytes().empty() == !split);
        },
        [&] {
          again(moved, to);
          /* a corner that never moved. A size below 2^-150 is stored as 0 */
          again({p.id_at(0, 0, 0)}, {0, 1e-60, 0});
        });
  }
}

/* ---- one bit of one vertex among several is a move ---- */
void test_small_changes()
{
  for (const bool split : {false, true}) {
    Pos p;
    UT_CHECK(cd::registerSceneCommands(p.r.rt).ok());
    UT_CHECK(p.r.run(p.r.add, p.r.a, 1).ok()); /* a vertex on its own, the newest */
    const uint32_t row = dcc::datapath_detail::nth_live(p.k(), Grp::Verts, int(p.k().verts.live_count()) - 1);
    const d3 at = p.k().pos(VertRef(row));
    std::vector<PersistentId> vs = p.top();
    vs.push_back(p.k().vert_id(VertRef(row)));
    const auto run = [&](double x, double y) {
      std::vector<double> ps = Pos::top_at(4);
      ps.insert(ps.end(), {x, y, at[2]});
      const cd::PropValue ids = ids_bytes(vs);
      cd::PropertyBag in = p.inputs(nullptr, &ids, ps);
      UT_CHECK(in.set("split", cd::PropValue::ofBool(split)).ok());
      return p.run(std::move(in)).status();
    };
    check_untouched(p.r, [&] { UT_CHECK(run(at[0], at[1]).ok()); });
    UT_CHECK(at[1] == 0 && !std::signbit(at[1]));
    const double next = std::nextafter(at[0], 1e9);
    for (const d3 &to : {d3(next, at[1], 0), d3(at[0], -0.0, 0)}) {
      const int size = p.r.history.size();
      const uint64_t version = p.k().version();
      UT_CHECK(run(to[0], to[1]).ok() && p.r.history.size() == size + 1 && p.k().version() != version);
      const auto is = [&](const d3 &want) {
        const d3 now = p.k().pos(VertRef(row));
        return now[0] == want[0] && std::signbit(now[1]) == std::signbit(want[1]);
      };
      UT_CHECK(is(to));
      check_untouched(p.r, [&] { UT_CHECK(run(to[0], to[1]).ok()); });
      UT_CHECK(p.r.undo().ok() && is(at) && p.r.redo().ok() && is(to) && p.r.undo().ok() && is(at));
      p.r.history.clear();
    }
  }
}

} // namespace

int main()
{
  test_moves();
  test_expect_version();
  test_refusals();
  test_turn();
  test_busy();
  test_mode_restored();
  test_not_remembered();
  test_nothing_to_do();
  test_small_changes();
  UT_CHECK(live_commands().empty());
  return ut_test_end();
}
