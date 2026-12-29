/* The mark face_flags::MayCross under the commands (plan 2026-12-28-crossing-sheets, stage 2). No command sets it yet, so
 * the meshes come with it. A command that closes a solid whose marked faces cross is refused with the reason and the
 * keys of both faces, and leaves nothing behind; other commands work on sheets that cross. */

#include "dcc_rig.h"

#include "command_checks.h"

#include "../support/crossing_sheets.h"

#include "ubertopo/dcc/complex_make.h"
#include "ubertopo/dcc/complex_ops.h"
#include "ubertopo/dcc/complex_validate.h"

#include <string>
#include <vector>

namespace {

using ident::PersistentId;
using test::I3;

cd::PropValue keys_of(const std::vector<PersistentId> &ids)
{
  litestl::util::Vector<cd::PropValue> items;
  for (const PersistentId &id : ids) {
    items.append(cd::PropValue::ofString(dcc::id_key(id)));
  }
  return cd::PropValue::ofList(std::move(items));
}

struct World {
  Rig r;
  cd::BlockHandle h;

  explicit World(Complex<C> k)
  {
    cd::Result<cd::BlockHandle> b = dcc::create_complex_block<C>(r.lib, "K", std::move(k));
    UT_CHECK(b.ok());
    h = *b;
    r.lib.setFlag(h, cd::BlockFlags::Root, true);
  }
  const Complex<C> &k()
  {
    return r.data(h).complex();
  }
  cd::PropertyBag inputs(const char *id, const std::vector<PersistentId> &keys = {})
  {
    cd::PropertyBag in = r.rt.ext<cd::CommandRegistry>().find(id)->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok());
    if (!keys.empty()) {
      UT_CHECK(in.set("keys", keys_of(keys)).ok());
    }
    return in;
  }
  cd::Result<cd::PropertyBag> run(const char *id, cd::PropertyBag in)
  {
    return r.ex.run(r.ctx, *r.rt.ext<cd::CommandRegistry>().find(id), std::move(in));
  }
};

void test_closing()
{
  for (const bool crossed : {false, true}) {
    test::CrossingSheets<C> s;
    s.box(0, {0, 0, 0}, {16, 16, 16}, true, 5);
    s.face(1, {{{crossed ? -8 : 4, 4, 4}, {8, 4, 4}, {8, 12, 4}, {crossed ? -8 : 4, 12, 4}}});
    UT_CHECK(s.build());
    std::vector<PersistentId> rim;
    for (const I3 &p : {I3{16, 0, 0}, I3{16, 16, 0}, I3{16, 16, 16}, I3{16, 0, 16}}) {
      rim.push_back(s.k.vert_id(s.corner(0, p)));
    }
    const PersistentId wall = s.k.face_id(s[4]), sheet = s.k.face_id(s[5]);
    World w(std::move(s.k));
    const PersistentId before = content_hash(w.k()), whole = test::complex_hash(w.k());
    const int steps = w.r.history.size();

    const cd::Result<cd::PropertyBag> out = w.run(dcc::kComplexAddFaceCommand, w.inputs(dcc::kComplexAddFaceCommand, rim));
    UT_CHECK(out.ok() == !crossed);
    if (crossed) {
      const std::string got = out.status().message(), a = dcc::id_key(wall), b = dcc::id_key(sheet);
      const auto text = [](const std::string &x, const std::string &y) {
        return "ubertopo.complex.addFace: Invalid (FaceIntersection) at faces " + x + " and " + y +
               " (The faces now enclose a solid, so they may no longer cross. An earlier move may have caused this.)";
      };
      UT_CHECK(got == text(a, b) || got == text(b, a));
      if (test::failures()) {
        fprintf(stderr, "  -> %s\n", got.c_str());
      }
      UT_CHECK(out.status().code() == cd::StatusCode::FailedPrecondition);
      UT_CHECK(content_hash(w.k()) == before && test::complex_hash(w.k()) == whole && w.r.history.size() == steps);
      UT_CHECK(!w.k().regions_dirty && w.k().faces.live_count() == 6);
    }
    else {
      UT_CHECK(w.k().regions.live_count() == 2 && w.r.history.size() == steps + 1);
      UT_CHECK(w.r.undo().ok() && content_hash(w.k()) == before);
    }
  }
}

/** A sheet flat on the wall stops the regions from being built once the box is closed. That refusal has the text it
 * always had, without keys. */
void test_flat_on_wall()
{
  test::CrossingSheets<C> s;
  s.box(0, {0, 0, 0}, {16, 16, 16}, true, 5);
  s.face(1, {{{0, 4, 4}, {0, 12, 4}, {0, 12, 12}, {0, 4, 12}}});
  UT_CHECK(s.build() && s.valid());
  std::vector<PersistentId> rim;
  for (const I3 &p : {I3{16, 0, 0}, I3{16, 16, 0}, I3{16, 16, 16}, I3{16, 0, 16}}) {
    rim.push_back(s.k.vert_id(s.corner(0, p)));
  }
  World w(std::move(s.k));
  const PersistentId before = content_hash(w.k());
  const cd::Status st = w.run(dcc::kComplexAddFaceCommand, w.inputs(dcc::kComplexAddFaceCommand, rim)).status();
  UT_CHECK(std::string(st.message()) == "ubertopo.complex.addFace: RegionsFailed");
  UT_CHECK(content_hash(w.k()) == before && w.k().faces.live_count() == 6);
}

/** Extrude through another sheet, with undo and redo; and what the validate command says. */
void test_through()
{
  for (const bool marked : {true, false}) {
    test::CrossingSheets<C> s;
    s.face(0, {{{0, 0, 0}, {8, 0, 0}, {8, 8, 0}, {0, 8, 0}}});
    s.face(1, {{{-8, 2, 4}, {4, 2, 4}, {4, 6, 4}, {-8, 6, 4}}}, marked);
    UT_CHECK(s.build());
    const PersistentId floor = s.k.face_id(s[0]);
    World w(std::move(s.k));
    const PersistentId before = content_hash(w.k());
    cd::PropertyBag in = w.inputs(dcc::kComplexExtrudeCommand, {floor});
    UT_CHECK(in.set("offset", cd::PropValue::ofVec3(0, 0, test::pt<C>({0, 0, 8})[2])).ok());
    const cd::Status st = w.run(dcc::kComplexExtrudeCommand, std::move(in)).status();
    UT_CHECK(st.ok() == marked);
    if (!marked) {
      /* the text of an ordinary refusal is as it was */
      UT_CHECK(std::string(st.message()).find("Invalid (FaceIntersection) at face ") != std::string::npos);
      UT_CHECK(std::string(st.message()).find("enclose") == std::string::npos && content_hash(w.k()) == before);
      continue;
    }
    const PersistentId after = content_hash(w.k());
    UT_CHECK(validate(w.k(), ValidateLevel::Global).ok() && !w.k().regions_dirty);
    UT_CHECK(validate(w.k(), ValidateLevel::Global, CrossingRule::Never).total == 1);
    const cd::Result<cd::PropertyBag> checked = w.run(dcc::kComplexValidateCommand, w.inputs(dcc::kComplexValidateCommand));
    UT_CHECK(checked.ok() && checked->get("valid")->asBool());
    UT_CHECK(w.r.undo().ok() && content_hash(w.k()) == before);
    UT_CHECK(w.r.redo().ok() && content_hash(w.k()) == after);
  }
}

} // namespace

int main()
{
  topo::register_column_types();
  test_closing();
  test_flat_on_wall();
  test_through();
  return ut_test_end();
}
