/* ubertopo.complex.cutBands (plan 2026-12-27-mesh-bands, stage 2): every input and output, one undo step and none for a
 * call with nothing to cut, wrong calls and what they say, a twist with setPositions, saving and loading, and a mesh
 * far from its origin. The cutting itself is tested in test_ops_bands.cc and test_ops_bands_bend.cc. */

#include "dcc_rig.h"
#include "nothing_to_do.h"

#include "ubertopo/dcc/complex_cut_bands.h"
#include "ubertopo/dcc/complex_positions.h"
#include "ubertopo/topo/io.h"

#include "../support/turned.h"

#include "coredcc/lib/io/library_io.h"
#include "coredcc/lib/io/load.h"
#include "coredcc/scene/commands.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <vector>

namespace {

using ident::PersistentId;
using SC = cd::StatusCode;
using d3 = litestl::math::double3;
using Numbers = std::vector<double>;

constexpr double kU = 1.0 / 256; /* the rig's box is [0, 4]^3 in these units */

cd::PropValue bytes_of(const std::vector<uint8_t> &b)
{
  return cd::PropValue::ofBytes(std::span<const uint8_t>(b.data(), b.size()));
}
cd::PropValue ids_bytes(const std::vector<PersistentId> &ids)
{
  std::vector<uint8_t> b(ids.size() * 16);
  for (size_t i = 0; i < ids.size(); i++) {
    dcc::views_detail::put_id(b.data() + 16 * i, ids[i]);
  }
  return bytes_of(b);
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

/* a rig, and the command on its first complex */
struct Bands {
  Rig r;
  const cd::CommandDef *def = nullptr, *move = nullptr;

  Bands()
  {
    def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexCutBandsCommand);
    move = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexSetPositionsCommand);
    UT_CHECK(def && move);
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
  bool live(Grp g, const PersistentId &id)
  {
    return r.data(r.a).editor().find_id(g, id).count == 1;
  }
  cd::Result<cd::PropertyBag> run(const std::function<void(cd::PropertyBag &)> &set)
  {
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, r.a)).ok());
    UT_CHECK(in.set("along", cd::PropValue::ofVec3(0, 0, 2)).ok());
    set(in);
    return r.ex.run(r.ctx, *def, std::move(in));
  }
  cd::Result<cd::PropertyBag> count(int64_t n)
  {
    return run([&](cd::PropertyBag &in) { UT_CHECK(in.set("count", cd::PropValue::ofInt(n)).ok()); });
  }
  cd::Result<cd::PropertyBag> at(const Numbers &places)
  {
    return run([&](cd::PropertyBag &in) {
      UT_CHECK(in.set("at", cd::PropValue::ofNumbers(std::span<const double>(places.data(), places.size()))).ok());
    });
  }
  /* every vertex, by setPositions with split */
  cd::Status move_all(const std::function<d3(const d3 &)> &to)
  {
    std::vector<PersistentId> vs;
    Numbers p;
    k().verts.for_each_live([&](uint32_t v) {
      vs.push_back(k().vert_id(VertRef(v)));
      const d3 q = to(k().pos(VertRef(v)));
      p.insert(p.end(), {q[0], q[1], q[2]});
    });
    std::vector<uint8_t> b(p.size() * 8);
    std::memcpy(b.data(), p.data(), b.size());
    cd::PropertyBag in = move->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, r.a)).ok() && in.set("ids", ids_bytes(vs)).ok());
    UT_CHECK(in.set("positions", bytes_of(b)).ok() && in.set("split", cd::PropValue::ofBool(true)).ok());
    return r.ex.run(r.ctx, *move, std::move(in)).status();
  }
};

void test_command()
{
  Bands t;
  const PersistentId h0 = content_hash(t.k());
  const int steps0 = t.r.history.size();
  const uint32_t faces = t.faces();
  const cd::Result<cd::PropertyBag> out = t.count(8);
  UT_CHECK(out.ok());
  if (!out.ok()) {
    fprintf(stderr, "  -> %s\n", out.status().message());
    return;
  }
  const std::vector<PersistentId> made = ids_in(*out, "faceIds"), from = ids_in(*out, "sourceIds"),
                                  verts = ids_in(*out, "vertIds");
  std::vector<PersistentId> sources = from;
  sources.erase(std::unique(sources.begin(), sources.end()), sources.end());
  UT_CHECK(out->get("cuts")->asInt() == 7 && out->get("reach")->component(0) == 0 &&
           out->get("reach")->component(1) == 4 * kU);
  UT_CHECK(sources.size() >= 4 && made.size() == 8 * sources.size() && from.size() == made.size());
  UT_CHECK(verts.size() >= 28 && t.faces() == faces + 7 * sources.size());
  UT_CHECK(t.r.history.size() == steps0 + 1 && !t.k().regions_dirty);
  UT_CHECK(uint64_t(out->get("version")->asInt()) == t.k().version());
  for (size_t i = 0; i < made.size(); i++) {
    UT_CHECK(t.live(Grp::Faces, made[i]) && !t.live(Grp::Faces, from[i]));
  }
  for (const PersistentId &v : verts) {
    UT_CHECK(t.live(Grp::Verts, v));
  }
  UT_CHECK(validate(t.k(), ValidateLevel::Global).ok());
  const PersistentId h1 = content_hash(t.k());

  /* the same call again */
  const uint64_t version = t.k().version();
  const cd::Result<cd::PropertyBag> again = t.count(8);
  UT_CHECK(again.ok() && again->get("cuts")->asInt() == 7 && ids_in(*again, "faceIds").empty() &&
           ids_in(*again, "sourceIds").empty() && ids_in(*again, "vertIds").empty());
  UT_CHECK(t.k().version() == version && content_hash(t.k()) == h1);
  UT_CHECK(t.r.history.size() == steps0 + 1);
  UT_CHECK(t.r.ex.undo(t.r.ctx).ok() && content_hash(t.k()) == h0);
  UT_CHECK(t.r.ex.redo(t.r.ctx).ok() && content_hash(t.k()) == h1);
  UT_CHECK(t.r.ex.undo(t.r.ctx).ok());

  /* places, and one of the faces; nothing is remembered from the calls before */
  const cd::Result<cd::PropertyBag> one = t.run([&](cd::PropertyBag &in) {
    const Numbers places{3 * kU, 0.5 * kU};
    UT_CHECK(in.set("at", cd::PropValue::ofNumbers(std::span<const double>(places.data(), places.size()))).ok());
    UT_CHECK(in.set("ids", ids_bytes({sources[0]})).ok());
  });
  UT_CHECK(one.ok() && one->get("cuts")->asInt() == 2 && ids_in(*one, "faceIds").size() == 3);
  UT_CHECK(one.ok() && ids_in(*one, "sourceIds") == std::vector<PersistentId>(3, sources[0]));
  /* a part */
  const cd::Result<cd::PropertyBag> part = t.run([&](cd::PropertyBag &in) {
    UT_CHECK(in.set("count", cd::PropValue::ofInt(2)).ok() && in.set("from", cd::PropValue::ofFloat(1 * kU)).ok() &&
             in.set("to", cd::PropValue::ofFloat(3 * kU)).ok());
  });
  UT_CHECK(part.ok() && part->get("cuts")->asInt() == 3);
  t.r.check();
}

/* the same call again, square to an axis and slanted */
void test_nothing_to_cut()
{
  for (const d3 &along : {d3(0, 0, 1), d3(1, 2, 3)}) {
    Bands t;
    int64_t cuts = 0;
    double reach[2] = {0, 0};
    const auto call = [&] {
      return t.run([&](cd::PropertyBag &in) {
        UT_CHECK(in.set("along", cd::PropValue::ofVec3(along[0], along[1], along[2])).ok() &&
                 in.set("count", cd::PropValue::ofInt(5)).ok());
      });
    };
    check_nothing_to_do(
        t.r,
        [&] {
          const cd::Result<cd::PropertyBag> out = call();
          UT_CHECK(out.ok());
          if (out.ok()) {
            cuts = out->get("cuts")->asInt();
            reach[0] = out->get("reach")->component(0), reach[1] = out->get("reach")->component(1);
          }
          UT_CHECK(cuts == 4 && reach[0] == 0 && reach[1] > 0);
        },
        [&] {
          const uint64_t version = t.k().version();
          const cd::Result<cd::PropertyBag> out = call();
          UT_CHECK(out.ok());
          if (!out.ok()) {
            return;
          }
          UT_CHECK(ids_in(*out, "faceIds").empty() && ids_in(*out, "sourceIds").empty() &&
                   ids_in(*out, "vertIds").empty());
          UT_CHECK(out->get("cuts")->asInt() == cuts && out->get("reach")->component(0) == reach[0] &&
                   out->get("reach")->component(1) == reach[1]);
          UT_CHECK(uint64_t(out->get("version")->asInt()) == version);
        });
  }
}

/* one face is cut already: a step like any other */
void test_some_to_cut()
{
  Bands t;
  const cd::Result<cd::PropertyBag> all = t.at({2 * kU});
  UT_CHECK(all.ok());
  if (!all.ok()) {
    return;
  }
  const PersistentId side = ids_in(*all, "sourceIds")[0];
  UT_CHECK(t.r.ex.undo(t.r.ctx).ok());
  UT_CHECK(t.run([&](cd::PropertyBag &in) {
              const double p = 2 * kU;
              UT_CHECK(in.set("at", cd::PropValue::ofNumbers(std::span<const double>(&p, 1))).ok() &&
                       in.set("ids", ids_bytes({side})).ok());
            }).ok());
  const PersistentId h1 = content_hash(t.k());
  const int steps = t.r.history.size();
  const cd::Result<cd::PropertyBag> rest = t.at({2 * kU});
  UT_CHECK(rest.ok() && ids_in(*rest, "faceIds").size() == ids_in(*all, "faceIds").size() - 2);
  const PersistentId h2 = content_hash(t.k());
  UT_CHECK(!(h2 == h1) && t.r.history.size() == steps + 1);
  UT_CHECK(t.r.ex.undo(t.r.ctx).ok() && content_hash(t.k()) == h1);
  UT_CHECK(t.r.ex.redo(t.r.ctx).ok() && content_hash(t.k()) == h2);
  t.r.check();
}

void test_wrong_calls()
{
  Bands t;
  const PersistentId h0 = content_hash(t.k());
  const int steps0 = t.r.history.size();
  const auto wrong = [&](const cd::Result<cd::PropertyBag> &out, const char *words) {
    UT_CHECK(has(out.status(), SC::InvalidArgument, std::string("ubertopo.complex.cutBands: ") + words));
    UT_CHECK(content_hash(t.k()) == h0 && t.r.history.size() == steps0);
  };
  wrong(t.run([](cd::PropertyBag &) {}), "give `count`, the number of bands, or `at`, a list of places");
  wrong(t.count(0), "`count` must be at least 1");
  wrong(t.count(1), "one band from end to end needs no cut");
  wrong(t.count(int64_t(1) << 40), "more than 1000 cuts");
  wrong(t.at({}), "`at` is an empty list");
  wrong(t.at({1}), "a place in `at` is 1, but along this direction the faces reach from 0 to 0.015625");
  wrong(t.at({0}), "no cut meets these faces");
  wrong(t.run([](cd::PropertyBag &in) {
    UT_CHECK(in.set("count", cd::PropValue::ofInt(4)).ok() && in.set("to", cd::PropValue::ofFloat(4)).ok());
  }),
        "`to` is 4, but along this direction the faces reach from 0 to 0.015625");
  wrong(t.run([](cd::PropertyBag &in) {
    const double p = kU;
    UT_CHECK(in.set("count", cd::PropValue::ofInt(4)).ok() &&
             in.set("at", cd::PropValue::ofNumbers(std::span<const double>(&p, 1))).ok());
  }),
        "`at` can't be combined");
  wrong(t.run([](cd::PropertyBag &in) {
    UT_CHECK(in.set("count", cd::PropValue::ofInt(4)).ok() && in.set("ids", ids_bytes({})).ok());
  }),
        "no faces given");
  wrong(t.run([](cd::PropertyBag &in) {
    UT_CHECK(in.set("count", cd::PropValue::ofInt(4)).ok() &&
             in.set("along", cd::PropValue::ofVec3(0, 0, 0)).ok());
  }),
        "`along` has no length");
  UT_CHECK(has(t.run([&](cd::PropertyBag &in) {
                  UT_CHECK(in.set("count", cd::PropValue::ofInt(4)).ok() &&
                           in.set("expectVersion", cd::PropValue::ofInt(int64_t(t.k().version()) + 1)).ok());
                }).status(),
               SC::FailedPrecondition, "version"));

  /* a point on a cut is named by its key */
  topo::Editor<C> &ed = *dcc::test_access::mutable_editor(t.r.data(t.r.a));
  FaceRef side;
  t.k().faces.for_each_live([&](uint32_t f) {
    bool all = true;
    t.k().for_each_loop(FaceRef(f), [&](LoopRef l) {
      t.k().for_each_coedge(l, [&](CoedgeRef c) { all = all && t.k().pos(t.k().start_vert(c))[1] == 0; });
    });
    side = all ? FaceRef(f) : side;
  });
  VertRef v;
  UT_CHECK(ed.make_vertex({1.25 * kU, 0, 2 * kU}, test::pid(4242), &v) == EditCode::Ok);
  UT_CHECK(ed.embed_vertex(v, EmbedTarget::face(side)) == EditCode::Ok);
  unowned_writes()[&t.k()] += 2;
  const PersistentId h1 = content_hash(t.k());
  UT_CHECK(has(t.count(2).status(), SC::FailedPrecondition,
               "ubertopo.complex.cutBands: InclusionOnChord at vertex " + dcc::id_key(test::pid(4242)) +
                   " (a point or a wire on the face lies on a cut)"));
  UT_CHECK(content_hash(t.k()) == h1);
}

/* a box whose far wall leans by one rounding step: its upright edges are neither upright nor clearly slanted */
void test_leaning()
{
  for (const double to : {0.0, 1.0}) {
    Bands t;
    UT_CHECK(t.move_all([&](const d3 &p) {
                return p[0] > 0 && p[2] > 0 ? d3(std::nextafter(p[0], to), p[1], p[2]) : p;
              }).ok());
    const PersistentId h0 = content_hash(t.k());
    const cd::Result<cd::PropertyBag> out = t.count(8);
    UT_CHECK(out.ok());
    if (!out.ok()) {
      fprintf(stderr, "  -> %s\n", out.status().message());
      continue;
    }
    UT_CHECK(out->get("cuts")->asInt() == 7 && validate(t.k(), ValidateLevel::Global).ok());
    UT_CHECK(t.r.ex.undo(t.r.ctx).ok() && content_hash(t.k()) == h0);
  }
}

/* cut, twist, save and load; then the loaded mesh is cut again */
void test_twist_and_save()
{
  Bands t;
  UT_CHECK(cd::registerSceneCommands(t.r.rt).ok());
  UT_CHECK(t.count(8).ok());
  const cd::Status twisted = t.move_all([](const d3 &p) {
    const double a = p[2] / (4 * kU), x = p[0] - 2 * kU, y = p[1] - 2 * kU;
    return d3(x * std::cos(a) - y * std::sin(a), x * std::sin(a) + y * std::cos(a), p[2]);
  });
  UT_CHECK(twisted.ok() && validate(t.k(), ValidateLevel::Global).ok());
  t.r.lib.setFlag(t.r.a, cd::BlockFlags::FakeUser, true);
  const std::string name = t.r.lib.get(t.r.a)->name().c_str();
  const cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(t.r.lib);
  UT_CHECK(file.ok());
  if (!file.ok()) {
    return;
  }
  Bands u;
  UT_CHECK(cd::registerSceneCommands(u.r.rt).ok());
  cd::Library lib(&u.r.rt);
  cd::Context ctx(&u.r.rt, &lib, cd::PointerRef());
  ctx.setExecutor(&u.r.ex);
  UT_CHECK(cd::detail::loadLibrary(lib, std::span<const uint8_t>(file->data(), file->size()), {}).ok());
  cd::BlockHandle h;
  lib.forEach([&](cd::BlockHandle x, const cd::Datablock &b) {
    h = b.type() == dcc::complex_type<C>() && name == b.name().c_str() ? x : h;
  });
  UT_CHECK(h);
  if (!h) {
    return;
  }
  const Complex<C> &k = dcc::complex_block<C>(lib, h)->complex();
  const PersistentId h1 = content_hash(k);
  UT_CHECK(h1 == content_hash(t.k()) && topology_hash(k) == topology_hash(t.k()));
  cd::PropertyBag in = u.def->newInputs();
  UT_CHECK(in.set("block", block_ptr(lib, h)).ok() && in.set("along", cd::PropValue::ofVec3(1, 0, 0)).ok() &&
           in.set("count", cd::PropValue::ofInt(3)).ok());
  const cd::Result<cd::PropertyBag> out = u.r.ex.run(ctx, *u.def, std::move(in));
  UT_CHECK(out.ok() && out->get("cuts")->asInt() == 2 && validate(k, ValidateLevel::Global).ok());
  UT_CHECK(u.r.ex.undo(ctx).ok() && content_hash(k) == h1);
}

/* far from its origin for its size: cut, or refused as a whole with a message that says what to do */
void test_far()
{
  std::mt19937 rng(9);
  int cut = 0, refused = 0;
  for (int i = 0; i < 60; i++) {
    Bands t;
    ops_test::Turn turn = ops_test::random_turn(rng, std::pow(10.0, i % 6));
    if (!t.move_all([&](const d3 &p) {
           const ops_test::V3 q = turn({p[0], p[1], p[2]});
           return d3(q[0], q[1], q[2]);
         }).ok()) {
      continue; /* too far to be moved there */
    }
    const PersistentId h0 = content_hash(t.k());
    const cd::Status s = t.run([&](cd::PropertyBag &in) {
      UT_CHECK(in.set("count", cd::PropValue::ofInt(6)).ok() &&
               in.set("along", cd::PropValue::ofVec3(turn.m[0][2], turn.m[1][2], turn.m[2][2])).ok());
    }).status();
    if (s.ok()) {
      cut++;
      UT_CHECK(validate(t.k(), ValidateLevel::Global).ok());
    }
    else {
      refused++;
      UT_CHECK(i % 6 >= 3 && has(s, SC::FailedPrecondition, "too far from its origin for its size"));
      UT_CHECK(content_hash(t.k()) == h0);
    }
  }
  printf("  far away: %d cut, %d refused\n", cut, refused);
  UT_CHECK(cut > 0);
}

} // namespace

int main()
{
  test_command();
  test_nothing_to_cut();
  test_some_to_cut();
  test_wrong_calls();
  test_leaning();
  test_twist_and_save();
  test_far();
  return ut_test_end();
}
