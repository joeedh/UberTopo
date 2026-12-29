/* ubertopo.complex.triangulate and the option split of setPositions (plan 2026-12-27-bent-faces, stage 2): every face
 * or some, the ids, one undo step each and none for a call with nothing to split, refusals that name a live face, and
 * an option that a later run doesn't inherit. The splitting itself is tested in test_ops_triangulate.cc and
 * test_ops_split_move.cc. */

#include "dcc_rig.h"
#include "nothing_to_do.h"

#include "ubertopo/dcc/complex_positions.h"
#include "ubertopo/dcc/complex_triangulate.h"
#include "ubertopo/topo/io.h"

#include <string>
#include <vector>

namespace {

using ident::PersistentId;
using SC = cd::StatusCode;
using d3 = litestl::math::double3;

constexpr double kU = 1.0 / 256; /* the rig's box is [0, 4]^3 in these units */

cd::PropValue bytes_of(const void *data, size_t size)
{
  return cd::PropValue::ofBytes(std::span<const uint8_t>(static_cast<const uint8_t *>(data), size));
}

cd::PropValue ids_bytes(const std::vector<PersistentId> &ids)
{
  std::vector<uint8_t> b(ids.size() * 16);
  for (size_t i = 0; i < ids.size(); i++) {
    dcc::views_detail::put_id(b.data() + 16 * i, ids[i]);
  }
  return bytes_of(b.data(), b.size());
}

std::vector<PersistentId> ids_in(const cd::PropertyBag &out, const char *name)
{
  const std::span<const uint8_t> b = out.get(name)->asBytes();
  UT_CHECK(b.size() % 16 == 0);
  std::vector<PersistentId> ids;
  for (size_t i = 0; i < b.size(); i += 16) {
    PersistentId id;
    id.hi = dcc::elements_detail::get_u64_be(b.data() + i), id.lo = dcc::elements_detail::get_u64_be(b.data() + i + 8);
    ids.push_back(id);
  }
  return ids;
}

bool has(const cd::Status &s, SC code, const std::string &text)
{
  const bool ok = s.code() == code && std::string(s.message()).find(text) != std::string::npos;
  if (!ok) {
    fprintf(stderr, "  -> wanted %d with \"%s\", got %d: %s\n", int(code), text.c_str(), int(s.code()), s.message());
  }
  return ok;
}

struct Tri {
  Rig r;
  const cd::CommandDef *split = nullptr, *move = nullptr;

  Tri()
  {
    split = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexTriangulateCommand);
    move = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexSetPositionsCommand);
    UT_CHECK(split && move);
  }
  const Complex<C> &k()
  {
    return r.data(r.a).complex();
  }
  uint32_t faces()
  {
    uint32_t n = 0;
    k().faces.for_each_live([&](uint32_t) { n++; });
    return n;
  }
  bool live(const PersistentId &id)
  {
    return r.data(r.a).editor().find_id(Grp::Faces, id).count == 1;
  }
  FaceRef top()
  {
    FaceRef out;
    k().faces.for_each_live([&](uint32_t f) {
      bool all = true;
      k().for_each_loop(FaceRef(f), [&](LoopRef l) {
        k().for_each_coedge(l, [&](CoedgeRef c) { all = all && k().pos(k().start_vert(c))[2] == 4 * kU; });
      });
      out = all ? FaceRef(f) : out;
    });
    return out;
  }
  PersistentId corner(double x, double y, double z)
  {
    PersistentId out = ident::kNoId;
    k().verts.for_each_live([&](uint32_t v) {
      const d3 p = k().pos(VertRef(v));
      out = p[0] == x * kU && p[1] == y * kU && p[2] == z * kU ? k().vert_id(VertRef(v)) : out;
    });
    return out;
  }
  cd::PropertyBag inputs(const cd::CommandDef &def, const std::vector<PersistentId> *ids)
  {
    cd::PropertyBag in = def.newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, r.a)).ok());
    if (ids) {
      UT_CHECK(in.set("ids", ids_bytes(*ids)).ok());
    }
    return in;
  }
  cd::Result<cd::PropertyBag> triangulate(const std::vector<PersistentId> *ids)
  {
    return r.ex.run(r.ctx, *split, inputs(*split, ids));
  }
  /* the top's corner at the origin to @p to, in the box's units */
  cd::Result<cd::PropertyBag> raise(const std::vector<double> &to, const bool *with_split)
  {
    const std::vector<PersistentId> v{corner(0, 0, 4)};
    cd::PropertyBag in = inputs(*move, &v);
    const double p[3] = {to[0] * kU, to[1] * kU, to[2] * kU};
    UT_CHECK(in.set("positions", bytes_of(p, sizeof p)).ok());
    if (with_split) {
      UT_CHECK(in.set("split", cd::PropValue::ofBool(*with_split)).ok());
    }
    return r.ex.run(r.ctx, *move, std::move(in));
  }
};

void test_command()
{
  Tri t;
  const PersistentId h0 = content_hash(t.k());
  const int steps0 = t.r.history.size();
  std::vector<PersistentId> quads;
  t.k().faces.for_each_live([&](uint32_t f) {
    uint32_t n = 0;
    t.k().for_each_loop(FaceRef(f), [&](LoopRef l) { t.k().for_each_coedge(l, [&](CoedgeRef) { n++; }); });
    if (n > 3) {
      quads.push_back(t.k().face_id(FaceRef(f)));
    }
  });
  const uint32_t faces = t.faces();
  const cd::Result<cd::PropertyBag> out = t.triangulate(nullptr); /* every face */
  UT_CHECK(out.ok());
  if (!out.ok()) {
    fprintf(stderr, "  -> %s\n", out.status().message());
    return;
  }
  const std::vector<PersistentId> made = ids_in(*out, "faceIds"), from = ids_in(*out, "sourceIds");
  UT_CHECK(quads.size() >= 6 && made.size() == 2 * quads.size() && from.size() == made.size());
  UT_CHECK(t.faces() == faces + quads.size() && t.r.history.size() == steps0 + 1);
  UT_CHECK(uint64_t(out->get("version")->asInt()) == t.k().version() && !t.k().regions_dirty);
  for (size_t i = 0; i < made.size(); i++) {
    UT_CHECK(t.live(made[i]) && !t.live(from[i]) &&
             std::count_if(quads.begin(), quads.end(), [&](const PersistentId &id) { return id == from[i]; }) == 1);
  }
  UT_CHECK(validate(t.k(), ValidateLevel::Global).ok());
  const PersistentId h1 = content_hash(t.k());

  /* nothing left to split */
  const uint64_t version = t.k().version();
  const cd::Result<cd::PropertyBag> again = t.triangulate(&made);
  UT_CHECK(again.ok() && ids_in(*again, "faceIds").empty() && ids_in(*again, "sourceIds").empty());
  UT_CHECK(t.k().version() == version && content_hash(t.k()) == h1);
  UT_CHECK(t.r.history.size() == steps0 + 1);
  UT_CHECK(t.r.ex.undo(t.r.ctx).ok() && content_hash(t.k()) == h0);
  UT_CHECK(t.r.ex.redo(t.r.ctx).ok() && content_hash(t.k()) == h1);
  t.r.check();
}

/* a call with nothing to split, for every face and for a list */
void test_nothing_to_split()
{
  for (const bool listed : {false, true}) {
    Tri t;
    std::vector<PersistentId> made;
    check_nothing_to_do(
        t.r,
        [&] {
          const cd::Result<cd::PropertyBag> out = t.triangulate(nullptr);
          UT_CHECK(out.ok());
          made = out.ok() ? ids_in(*out, "faceIds") : made;
        },
        [&] {
          const uint64_t version = t.k().version();
          const cd::Result<cd::PropertyBag> out = t.triangulate(listed ? &made : nullptr);
          UT_CHECK(out.ok() && ids_in(*out, "faceIds").empty() && ids_in(*out, "sourceIds").empty());
          UT_CHECK(out.ok() && uint64_t(out->get("version")->asInt()) == version);
        });
  }
}

/* some faces are triangles already: a step like any other */
void test_some_to_split()
{
  Tri t;
  const std::vector<PersistentId> top{t.k().face_id(t.top())};
  UT_CHECK(t.triangulate(&top).ok());
  const PersistentId h1 = content_hash(t.k());
  const int steps = t.r.history.size();
  const cd::Result<cd::PropertyBag> out = t.triangulate(nullptr);
  UT_CHECK(out.ok() && ids_in(*out, "faceIds").size() >= 10);
  const PersistentId h2 = content_hash(t.k());
  UT_CHECK(!(h2 == h1) && t.r.history.size() == steps + 1);
  UT_CHECK(t.r.ex.undo(t.r.ctx).ok() && content_hash(t.k()) == h1);
  UT_CHECK(t.r.ex.redo(t.r.ctx).ok() && content_hash(t.k()) == h2);
  t.r.check();
}

void test_refusals()
{
  Tri t;
  const PersistentId h0 = content_hash(t.k()), top = t.k().face_id(t.top());
  const int steps0 = t.r.history.size();
  const std::vector<PersistentId> none, twice{top, top},
      nobody{ident::derive(ident::tag::TestOnly, std::string_view("nobody"))};
  UT_CHECK(has(t.triangulate(&none).status(), SC::InvalidArgument, "no faces given"));
  UT_CHECK(has(t.triangulate(&twice).status(), SC::InvalidArgument, "is given twice"));
  UT_CHECK(has(t.triangulate(&nobody).status(), SC::NotFound, "no face has the key"));
  UT_CHECK(content_hash(t.k()) == h0 && t.r.history.size() == steps0);

  /* a point in the middle of the top, on both of its diagonals */
  topo::Editor<C> &ed = *dcc::test_access::mutable_editor(t.r.data(t.r.a));
  VertRef v;
  UT_CHECK(ed.make_vertex({2 * kU, 2 * kU, 4 * kU}, test::pid(4242), &v) == EditCode::Ok);
  UT_CHECK(ed.embed_vertex(v, EmbedTarget::face(t.top())) == EditCode::Ok);
  unowned_writes()[&t.k()] += 2;
  const PersistentId h1 = content_hash(t.k());
  UT_CHECK(has(t.triangulate(nullptr).status(), SC::FailedPrecondition,
               "ubertopo.complex.triangulate: InclusionOnChord at face " + dcc::id_key(top) + " (a point or a wire"));
  UT_CHECK(content_hash(t.k()) == h1);
}

void test_split_and_move()
{
  Tri t;
  const PersistentId h0 = content_hash(t.k()), top = t.k().face_id(t.top());
  const int steps0 = t.r.history.size();
  const bool yes = true, no = false;
  UT_CHECK(
      has(t.raise({0, 0, 5}, nullptr).status(), SC::FailedPrecondition, "NonPlanarFace at face " + dcc::id_key(top)));
  UT_CHECK(has(t.raise({0, 0, 5}, &no).status(), SC::FailedPrecondition, "or set split"));
  const cd::Result<cd::PropertyBag> out = t.raise({0, 0, 5}, &yes);
  UT_CHECK(out.ok());
  if (!out.ok()) {
    fprintf(stderr, "  -> %s\n", out.status().message());
    return;
  }
  const std::vector<PersistentId> made = ids_in(*out, "faceIds"), from = ids_in(*out, "sourceIds");
  UT_CHECK(made.size() == 2 && from == std::vector<PersistentId>({top, top}) && t.live(made[0]) && t.live(made[1]));
  UT_CHECK(t.r.history.size() == steps0 + 1 && validate(t.k(), ValidateLevel::Global).ok());
  UT_CHECK(uint64_t(out->get("version")->asInt()) == t.k().version());
  const PersistentId h1 = content_hash(t.k());
  UT_CHECK(t.r.ex.undo(t.r.ctx).ok() && content_hash(t.k()) == h0);

  /* the option isn't remembered */
  UT_CHECK(has(t.raise({0, 0, 5}, nullptr).status(), SC::FailedPrecondition, "NonPlanarFace at face "));

  /* through the bottom: the message names faces that are there after the refusal */
  const cd::Status through = t.raise({2, 2, -1}, &yes).status();
  UT_CHECK(has(through, SC::FailedPrecondition, "ubertopo.complex.setPositions: Invalid (FaceIntersection) at faces "));
  const std::string m = through.message();
  const size_t at = m.find("at faces ");
  PersistentId named, other;
  UT_CHECK(at != std::string::npos && dcc::parse_id_key(std::string_view(m).substr(at + 9, 32), &named) &&
           t.live(named));
  UT_CHECK(at != std::string::npos && dcc::parse_id_key(std::string_view(m).substr(at + 46, 32), &other) &&
           t.live(other) && !(named == other));
  UT_CHECK(content_hash(t.k()) == h0);
  UT_CHECK(t.r.ex.redo(t.r.ctx).ok() && content_hash(t.k()) == h1);

  /* without a face to split, it is a move like any other */
  const cd::Result<cd::PropertyBag> plain = t.raise({0, 0, 4}, &yes);
  UT_CHECK(!plain.ok()); /* no corner is there any more */
  UT_CHECK(t.r.ex.undo(t.r.ctx).ok());
  const cd::Result<cd::PropertyBag> same = t.raise({0, 0, 4}, &yes);
  UT_CHECK(same.ok() && ids_in(*same, "faceIds").empty());
  t.r.check();
}

} // namespace

int main()
{
  test_command();
  test_nothing_to_split();
  test_some_to_split();
  test_refusals();
  test_split_and_move();
  return ut_test_end();
}
