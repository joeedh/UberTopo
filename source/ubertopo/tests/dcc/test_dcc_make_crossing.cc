/* What ubertopo.complex.make says about faces that cross in the new mesh, without the option crossing (plan
 * 2026-12-28-crossing-sheets, question 3): one warning with the first faces, and what it says where it didn't look. The mesh
 * is made as it would be without the search. */

#include "crossing_world.h"

#include "ubertopo/dcc/complex_make.h"
#include "ubertopo/dcc/complex_validate.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

using Bag = cd::Result<cd::PropertyBag>;
using Texts = std::vector<std::string>;
using Pairs = std::vector<std::pair<int, int>>; /* faces by their places in the input */

const std::string kSheets =
    " (Two faces cross or touch where they share no edge or vertex. If these sheets are meant to cross, such as leaves or "
    "cloth, allow it for both with ubertopo.complex.setCrossing (for a new face: the option crossing). Else leave a gap or "
    "make them share edges.)";
const std::string kMore = ". There are more: ubertopo.complex.validate counts them.";
const std::string kPart = "Only a part of the mesh was checked for faces that cross, as very many triangles lie close "
                          "together. ubertopo.complex.validate checks all of it.";
const std::string kFaulty =
    " can't be checked for crossing other faces, as the outline is faulty. ubertopo.complex.validate says how.";

std::string with_solid()
{
  return std::string(" (") + validate_code_text(ValidateCode::FaceIntersection) +
         ". Crossing can't be allowed for a face that bounds a solid. A sheet can cross a solid if it is an object of its "
         "own.)";
}

struct Arrays {
  std::vector<double> positions;
  std::vector<uint32_t> loops, sizes, face_loops;

  /* corners of its own; more loops than one are holes */
  void face(const std::vector<std::vector<std::array<double, 3>>> &outlines)
  {
    for (const auto &corners : outlines) {
      for (const auto &p : corners) {
        loops.push_back(uint32_t(positions.size() / 3));
        positions.insert(positions.end(), {p[0], p[1], p[2]});
      }
      sizes.push_back(uint32_t(corners.size()));
    }
    face_loops.push_back(uint32_t(outlines.size()));
  }
  /* six faces: -z, +z, -y, +y, -x, +x, with their corners shared */
  void box(double at, double size)
  {
    const uint32_t first = uint32_t(positions.size() / 3);
    for (int i = 0; i < 8; i++) {
      positions.insert(positions.end(), {at + (i & 1) * size, at + ((i >> 1) & 1) * size, at + ((i >> 2) & 1) * size});
    }
    for (const auto &f : {std::array<uint32_t, 4>{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}}) {
      for (const uint32_t v : f) {
        loops.push_back(first + v);
      }
      sizes.push_back(4);
      face_loops.push_back(1);
    }
  }
  /* a level sheet, and one that stands in its middle */
  void crossed(double x, double z = 0)
  {
    face({{{x, 0, z}, {x + 16, 0, z}, {x + 16, 16, z}, {x, 16, z}}});
    face({{{x + 4, 8, z - 8}, {x + 12, 8, z - 8}, {x + 12, 8, z + 8}, {x + 4, 8, z + 8}}});
  }
  /* a level face with @p n corners on a circle */
  void round(int n, double z)
  {
    std::vector<std::array<double, 3>> p;
    for (int i = 0; i < n; i++) {
      const double a = 6.283185307179586 * i / n;
      p.push_back({std::cos(a), std::sin(a), z});
    }
    face({p});
  }
};

struct Maker {
  Rig r;

  Maker()
  {
    UT_CHECK(cd::registerSceneCommands(r.rt).ok());
    cd::Result<cd::BlockHandle> s = cd::newScene(r.lib, "Scene");
    UT_CHECK(s.ok());
    r.ctx.setScene(*s);
  }
  Bag run(const Arrays &a, const char *option = nullptr, bool value = true, const char *command = dcc::kComplexMakeCommand)
  {
    const auto bytes = [](const auto &v) {
      return cd::PropValue::ofBytes(
          std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(v.data()), v.size() * sizeof(v[0])));
    };
    const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(command);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("positions", bytes(a.positions)).ok() && in.set("loops", bytes(a.loops)).ok() &&
             in.set("loopSizes", bytes(a.sizes)).ok() && in.set("faceLoops", bytes(a.face_loops)).ok() &&
             in.set("name", cd::PropValue::ofString("Made")).ok());
    if (option) {
      UT_CHECK(in.set(option, cd::PropValue::ofBool(value)).ok());
    }
    Bag out = r.ex.run(r.ctx, *def, std::move(in));
    UT_CHECK(out.ok());
    if (!out.ok()) {
      fprintf(stderr, "  %s\n", out.status().message());
    }
    return out;
  }
  const Complex<C> &made(const cd::PropertyBag &out)
  {
    return r.data(r.lib.find(out.get("complex")->asPointer().owner.block)).complex();
  }
  size_t live()
  {
    size_t n = 0;
    r.lib.forEach([&](cd::BlockHandle, const cd::Datablock &b) { n += b.state() == cd::BlockState::Live; });
    return n;
  }
  size_t crossings_by_validate(const cd::PropertyBag &out)
  {
    const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexValidateCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", *out.get("complex")).ok());
    const Bag v = r.ex.run(r.ctx, *def, std::move(in));
    UT_CHECK(v.ok());
    const ValidationReport rep = validate(made(out), ValidateLevel::Global);
    size_t n = 0;
    for (const ValidationIssue &i : rep.issues) {
      n += i.code == ValidateCode::FaceIntersection;
    }
    UT_CHECK(v.ok() && v->get("valid")->asBool() == rep.ok());
    return n;
  }
};

Texts warnings(const cd::PropertyBag &out)
{
  Texts t;
  const cd::PropValue &w = *out.get("warnings");
  for (size_t i = 0; i < w.listSize(); i++) {
    t.push_back(w.listItem(i).asString().c_str());
  }
  return t;
}

/* the id of the face at a place in the input, from the output faceIds */
PersistentId face_at(const cd::PropertyBag &out, int place)
{
  const std::span<const uint8_t> b = out.get("faceIds")->asBytes();
  const uint8_t *d = b.data() + 16 * place;
  PersistentId id;
  id.hi = dcc::make_detail::get_u64_be(d);
  id.lo = dcc::make_detail::get_u64_be(d + 8);
  return id;
}

/* the pairs as a warning lists them: by the faces' rows */
std::string listed(const Complex<C> &k, const cd::PropertyBag &out, const Pairs &pairs)
{
  std::vector<std::array<uint32_t, 2>> rows;
  for (const auto &[a, b] : pairs) {
    std::array<uint32_t, 2> p{topo::NONE, topo::NONE};
    k.faces.for_each_live([&](uint32_t f) {
      p[0] = k.face_id(topo::FaceRef(f)) == face_at(out, a) ? f : p[0];
      p[1] = k.face_id(topo::FaceRef(f)) == face_at(out, b) ? f : p[1];
    });
    std::sort(p.begin(), p.end());
    rows.push_back(p);
  }
  std::sort(rows.begin(), rows.end());
  std::string s;
  for (const auto &p : rows) {
    s += (s.empty() ? "" : ", ") + dcc::id_key(k.face_id(topo::FaceRef(p[0]))) + " and " +
         dcc::id_key(k.face_id(topo::FaceRef(p[1])));
  }
  return s;
}

void check_warnings(const cd::PropertyBag &out, const Texts &want)
{
  const Texts got = warnings(out);
  UT_CHECK(got == want);
  if (got != want) {
    for (const std::string &s : got) {
      fprintf(stderr, "  got:  %s\n", s.c_str());
    }
    for (const std::string &s : want) {
      fprintf(stderr, "  want: %s\n", s.c_str());
    }
  }
}

size_t count_of(const std::string &s, const std::string &part)
{
  size_t n = 0;
  for (size_t at = s.find(part); at != std::string::npos; at = s.find(part, at + 1)) {
    n++;
  }
  return n;
}

const std::string kAt = "FaceIntersection at faces ";

void test_sheets()
{
  Maker d;
  Arrays a;
  a.crossed(0);
  const size_t blocks = d.live();
  const int steps = d.r.history.size();
  const Bag out = d.run(a);
  if (!out.ok()) {
    return;
  }
  check_warnings(*out, {kAt + listed(d.made(*out), *out, {{0, 1}}) + kSheets});

  /* made exactly as without the search, in one step */
  const PersistentId hash = content_hash(d.made(*out));
  UT_CHECK(d.r.history.size() == steps + 1);
  Maker plain;
  const Bag bare = plain.run(a, nullptr, true, dcc::kComplexCreateCommand);
  if (bare.ok()) {
    UT_CHECK(content_hash(plain.made(*bare)) == hash);
    UT_CHECK(warnings(*bare).empty());
  }
  const size_t made = d.live();
  UT_CHECK(made > blocks);
  const bool undone = d.r.undo().ok();
  UT_CHECK(undone && d.live() == blocks);
  const bool redone = d.r.redo().ok();
  UT_CHECK(redone && d.live() == made && content_hash(d.made(*out)) == hash);

  /* the keys are such that the advice can be followed */
  const cd::CommandDef *set = d.r.rt.ext<cd::CommandRegistry>().find("ubertopo.complex.setCrossing");
  cd::PropertyBag in = set->newInputs();
  UT_CHECK(in.set("block", *out->get("complex")).ok() && in.set("keys", keys_of({face_at(*out, 0), face_at(*out, 1)})).ok());
  const Bag allowed = d.r.ex.run(d.r.ctx, *set, std::move(in));
  UT_CHECK(allowed.ok());
  const size_t left = d.crossings_by_validate(*out);
  UT_CHECK(left == 0);

  /* without ids, and without an object */
  const Bag no_ids = d.run(a, "returnIds", false);
  UT_CHECK(no_ids.ok() && warnings(*no_ids).size() == 1);
  const Bag no_object = d.run(a, "object", false);
  UT_CHECK(no_object.ok() && warnings(*no_object).size() == 1);
}

/* sheets of different sizes on each other, in one plane */
void test_flat()
{
  Maker d;
  Arrays a;
  a.face({{{0, 0, 0}, {16, 0, 0}, {16, 16, 0}, {0, 16, 0}}});
  a.face({{{4, 4, 0}, {12, 4, 0}, {12, 12, 0}, {4, 12, 0}}});
  const Bag out = d.run(a);
  if (out.ok()) {
    check_warnings(*out, {kAt + listed(d.made(*out), *out, {{0, 1}}) + kSheets});
  }
}

void test_solids()
{
  /* a card in a solid's side +x; two leaves beside it get the other advice, in the same warning */
  {
    Maker d;
    Arrays a;
    a.box(0, 16);
    a.face({{{12, 4, 7}, {24, 4, 7}, {24, 12, 7}, {12, 12, 7}}});
    const Bag out = d.run(a);
    if (out.ok()) {
      check_warnings(*out, {kAt + listed(d.made(*out), *out, {{5, 6}}) + with_solid()});
    }
    a.crossed(100);
    const Bag both = d.run(a);
    if (both.ok()) {
      const Complex<C> &k = d.made(*both);
      check_warnings(*both, {kAt + listed(k, *both, {{7, 8}}) + kSheets + ", and at faces " + listed(k, *both, {{5, 6}}) +
                             with_solid()});
    }
  }
  /* two solids in each other: six pairs of faces, of which four are named */
  {
    Maker d;
    Arrays a;
    a.box(0, 16);
    a.box(8, 16);
    const Bag out = d.run(a);
    if (out.ok()) {
      const Texts w = warnings(*out);
      UT_CHECK(w.size() == 1);
      if (w.size() == 1) {
        UT_CHECK(count_of(w[0], " and ") == 4 + count_of(with_solid(), " and "));
        UT_CHECK(count_of(w[0], "object of its own") == 1);
        UT_CHECK(w[0].ends_with(with_solid() + kMore));
      }
    }
  }
}

void test_many()
{
  for (const int n : {4, 5, 300}) {
    Maker d;
    Arrays a;
    for (int i = 0; i < n; i++) {
      a.crossed(40 * i);
    }
    const Bag out = d.run(a);
    if (!out.ok()) {
      continue;
    }
    const Texts w = warnings(*out);
    UT_CHECK(w.size() == 1);
    if (w.size() == 1) {
      UT_CHECK(count_of(w[0], " and ") == 4 && count_of(w[0], "setCrossing") == 1);
      UT_CHECK(w[0].ends_with(n == 4 ? kSheets : kSheets + kMore));
    }
  }
}

void test_nothing_crosses()
{
  Maker d;
  Arrays a;
  for (int i = 0; i < 20; i++) {
    a.box(40 * i, 16);
  }
  a.box(4, 8); /* a solid within the first one touches nothing */
  const Bag out = d.run(a);
  UT_CHECK(out.ok() && warnings(*out).empty());
}

/* with the option crossing it is allowed or refused, and nothing is said */
void test_with_the_option()
{
  Maker d;
  Arrays a;
  a.crossed(0);
  const Bag out = d.run(a, "crossing");
  UT_CHECK(out.ok() && warnings(*out).empty());
}

void test_faults()
{
  /* an outline that crosses itself: that face isn't compared, and the others are */
  {
    Maker d;
    Arrays a;
    a.face({{{0, 0, 50}, {16, 16, 50}, {16, 0, 50}, {0, 8, 50}}});
    a.crossed(0);
    const Bag out = d.run(a);
    if (out.ok()) {
      check_warnings(*out, {kAt + listed(d.made(*out), *out, {{1, 2}}) + kSheets,
                            "Face " + dcc::id_key(face_at(*out, 0)) + kFaulty});
    }
    /* a hole outside of its face */
    a.face({{{0, 0, 70}, {16, 0, 70}, {16, 16, 70}, {0, 16, 70}}, {{20, 0, 70}, {20, 4, 70}, {24, 4, 70}, {24, 0, 70}}});
    const Bag two = d.run(a);
    if (two.ok()) {
      const Texts w = warnings(*two);
      UT_CHECK(w.size() == 2 && w[1].ends_with(" and 1 more" + kFaulty));
      for (const std::string &s : w) {
        if (w.size() != 2) {
          fprintf(stderr, "  %s\n", s.c_str());
        }
      }
    }
  }
  /* two faces of one plane at the same side of their edge: the Builder's warning names the edge, and that is enough */
  {
    Maker d;
    Arrays a;
    a.positions = {0, 0, 0, 10, 0, 0, 10, 10, 0, 0, 10, 0, 5, 5, 0};
    a.loops = {0, 1, 2, 3, 0, 1, 4};
    a.sizes = {4, 3};
    a.face_loops = {1, 1};
    const Bag out = d.run(a);
    if (out.ok()) {
      const Texts w = warnings(*out);
      UT_CHECK(w.size() == 1 && w[0].starts_with("RadialTie at edge "));
      const size_t crossing = d.crossings_by_validate(*out);
      UT_CHECK(crossing == 1);
    }
  }
}

void test_limits()
{
  Maker d;
  Arrays a;
  a.crossed(0); /* 4 triangles */
  const Bag out = d.run(a);
  if (!out.ok()) {
    return;
  }
  const Complex<C> &k = d.made(*out);
  const uint64_t any = 1000000;
  const auto said = [&](const dcc::CrossingLimits &limits) {
    std::vector<std::string> t;
    dcc::warn_of_crossing<C>(k, {}, t, limits);
    UT_CHECK(t.size() == 1);
    return t.size() == 1 ? t[0] : std::string();
  };
  UT_CHECK(said({4, 4, any}).starts_with(kAt));
  UT_CHECK(said({3, 4, any}) == "The mesh wasn't checked for faces that cross: it has 4 triangles, and make checks up to 3. "
                           "ubertopo.complex.validate checks it.");
  const std::string corners = said({4, 3, any});
  UT_CHECK(corners.starts_with("The mesh wasn't checked for faces that cross: its outlines are too long, the longest with 4 "
                               "corners at face ") &&
           corners.ends_with(". ubertopo.complex.validate checks it."));
  UT_CHECK(said({4, 4, 0}).starts_with(kAt)); /* faces with few corners don't count towards the squares */

  /* a square with a square hole has 8 triangles */
  Arrays b;
  b.face({{{0, 0, 0}, {16, 0, 0}, {16, 16, 0}, {0, 16, 0}}, {{4, 4, 0}, {4, 8, 0}, {8, 8, 0}, {8, 4, 0}}});
  const Bag holed = d.run(b);
  if (holed.ok()) {
    std::vector<std::string> below, at;
    dcc::warn_of_crossing<C>(d.made(*holed), {}, below, {7, 8, any});
    dcc::warn_of_crossing<C>(d.made(*holed), {}, at, {8, 8, any});
    UT_CHECK(below.size() == 1 && count_of(below[0], "it has 8 triangles") == 1 && at.empty());
  }
}

/* make's own limits: 100,000 triangles, 1,000 corners in a face, and a sum of 4,000,000 of the squares of the corners */
void test_limits_of_make()
{
  const std::string not_checked = "The mesh wasn't checked for faces that cross: ";
  const auto unchecked = [&](const Arrays &a) {
    Maker d;
    const Bag out = d.run(a);
    UT_CHECK(out.ok());
    bool any = false;
    for (const std::string &s : out.ok() ? warnings(*out) : Texts()) {
      any = any || s.starts_with(not_checked);
    }
    return any;
  };
  Arrays a;
  for (int i = 0; i < 1612; i++) { /* 62 triangles each */
    a.round(64, 4 * i);
  }
  for (int i = 0; i < 56; i++) {
    a.round(3, 10000 + 4 * i);
  }
  const bool at = unchecked(a);
  UT_CHECK(!at);
  a.round(3, 20000);
  const bool above = unchecked(a);
  UT_CHECK(above);

  Arrays larger, squares;
  larger.round(1001, 0);
  const bool larger_is = unchecked(larger);
  UT_CHECK(larger_is);
  for (int i = 0; i < 4; i++) {
    squares.round(1000, 4 * i);
  }
  const bool squares_at = unchecked(squares);
  UT_CHECK(!squares_at);
  squares.round(65, 100);
  const bool squares_above = unchecked(squares);
  UT_CHECK(squares_above);
}

/* slanted sheets close above each other: every box meets every other, and nothing crosses */
void test_part()
{
  Maker d;
  Arrays a;
  for (int i = 0; i < 900; i++) {
    a.face({{{0, 0, i / 64.0}, {16, 0, 16 + i / 64.0}, {16, 16, 16 + i / 64.0}, {0, 16, i / 64.0}}});
  }
  const Bag out = d.run(a);
  if (out.ok()) {
    check_warnings(*out, {kPart});
  }
}

} // namespace

int main()
{
  topo::register_column_types();
  test_sheets();
  test_flat();
  test_solids();
  test_many();
  test_nothing_crosses();
  test_with_the_option();
  test_faults();
  test_limits();
  test_limits_of_make();
  test_part();
  return ut_test_end();
}
