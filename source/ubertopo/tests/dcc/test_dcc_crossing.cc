/* The commands for sheets that cross on purpose (plan 2026-12-28-crossing-sheets, stage 3): setCrossing, the option
 * `crossing` of make and addFace, what a refused crossing says, and what validate tells about crossings. Every message is
 * compared as a whole. */

#include "crossing_world.h"

#include "command_checks.h"
#include "nothing_to_do.h"

#include "ubertopo/dcc/complex_crossing.h"
#include "ubertopo/dcc/complex_make.h"
#include "ubertopo/dcc/complex_ops.h"
#include "ubertopo/dcc/complex_validate.h"

#include "coredcc/api/resolve.h"
#include "coredcc/command/set_property.h"
#include "coredcc/lib/io/load.h"

#include <algorithm>
#include <array>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

using Bag = cd::Result<cd::PropertyBag>;
using KeyPairs = std::vector<std::pair<std::string, std::string>>;

const std::string kSet = "ubertopo.complex.setCrossing: ";
const std::string kOwnObject = ". A sheet can cross a solid if it is an object of its own";
const std::string kSheets =
    "Two faces cross or touch where they share no edge or vertex. If these sheets are meant to cross, such as leaves or "
    "cloth, ";
const std::string kElse = ". Else leave a gap or make them share edges.";
const std::string kBoth =
    kSheets + "allow it for both with ubertopo.complex.setCrossing (for a new face: the option crossing)" + kElse;
const std::string kNowSolidText =
    "The faces now enclose a solid, so they may no longer cross. An earlier move may have caused this.";

/* a coordinate of CrossingSheets as the complex has it */
double at(int64_t x)
{
  return test::pt<C>({x, 0, 0})[0];
}

std::string allow_too(const std::string &face)
{
  return kSheets + "allow it for " + face + " too with ubertopo.complex.setCrossing. The other one has it" + kElse;
}
std::string with_solid()
{
  return std::string(validate_code_text(ValidateCode::FaceIntersection)) +
         ". Crossing can't be allowed for a face that bounds a solid" + kOwnObject + ".";
}

void check_text(const std::string &got, const std::string &want)
{
  UT_CHECK(got == want);
  if (got != want) {
    fprintf(stderr, "  got:  %s\n  want: %s\n", got.c_str(), want.c_str());
  }
}
/* the faces of a pair can come in either order */
void check_either(const std::string &got, const std::string &want, const std::string &other)
{
  UT_CHECK(got == want || got == other);
  if (got != want && got != other) {
    fprintf(stderr, "  got:  %s\n  want: %s\n  or:   %s\n", got.c_str(), want.c_str(), other.c_str());
  }
}

/** Faces of a CrossingSheets by their numbers, before its complex moves into a block. */
struct Named {
  std::vector<PersistentId> ids;
  explicit Named(const test::CrossingSheets<C> &s)
  {
    for (int n = 0; n < s.faces; n++) {
      ids.push_back(s.k.face_id(s[n]));
    }
  }
  std::string key(int n) const
  {
    return dcc::id_key(ids[size_t(n)]);
  }
};

struct Sheets : World {
  Named f;
  explicit Sheets(test::CrossingSheets<C> &s) : World(Complex<C>(s.k)), f(s) {}

  Bag cross(const std::vector<int> &faces, bool allowed = true)
  {
    std::vector<PersistentId> ids;
    for (const int n : faces) {
      ids.push_back(f.ids[size_t(n)]);
    }
    cd::PropertyBag in = inputs(dcc::kComplexSetCrossingCommand, ids);
    UT_CHECK(in.set("allowed", cd::PropValue::ofBool(allowed)).ok());
    return run(dcc::kComplexSetCrossingCommand, std::move(in));
  }
  cd::PropertyBag checked()
  {
    Bag out = run(dcc::kComplexValidateCommand, inputs(dcc::kComplexValidateCommand));
    UT_CHECK(out.ok());
    return out.ok() ? std::move(*out) : cd::PropertyBag();
  }
  bool marked(int n)
  {
    bool on = false;
    k().faces.for_each_live([&](uint32_t row) {
      if (k().face_id(FaceRef(row)) == f.ids[size_t(n)]) {
        on = (k().face_flags(FaceRef(row)) & face_flags::MayCross) != 0;
      }
    });
    return on;
  }
  PersistentId hash()
  {
    return test::complex_hash(k());
  }
  /* The command that just ran is one step. Undo gives @p before back, and redo the same complex again. */
  void check_step(const PersistentId &before, int steps)
  {
    const PersistentId after = content_hash(k());
    UT_CHECK(!(after == before) && r.history.size() == steps + 1);
    const bool undone = r.undo().ok();
    UT_CHECK(undone && content_hash(k()) == before);
    const bool redone = r.redo().ok();
    UT_CHECK(redone && content_hash(k()) == after);
    r.check({r.a, r.b, h});
  }
  /* @p out was refused with @p code, and nothing is left behind. */
  void check_refused(const Bag &out, cd::StatusCode code, const PersistentId &before, int steps, bool dirty = false)
  {
    UT_CHECK(!out.ok() && out.status().code() == code);
    UT_CHECK(hash() == before && r.history.size() == steps && k().regions_dirty == dirty);
    r.check({r.a, r.b, h});
  }
};

KeyPairs pairs_in(const cd::PropertyBag &out, const char *name)
{
  KeyPairs v;
  const cd::PropValue &list = *out.get(name);
  for (size_t i = 0; i < list.listSize(); i++) {
    const cd::PropValue p = list.listItem(i);
    v.push_back({p.field("key")->asString().c_str(), p.field("face")->asString().c_str()});
    if (v.back().second < v.back().first) {
      std::swap(v.back().first, v.back().second);
    }
  }
  std::sort(v.begin(), v.end());
  return v;
}
std::pair<std::string, std::string> ordered(const std::string &a, const std::string &b)
{
  return a < b ? std::pair(a, b) : std::pair(b, a);
}
int64_t count_in(const cd::PropertyBag &out, const char *name)
{
  return out.get(name)->asInt();
}
std::string text_in(const cd::PropertyBag &out, const char *name)
{
  return out.get(name)->asString().c_str();
}

/* A flat sheet, and a second one that goes through it, or stands beside it. */
void two_sheets(test::CrossingSheets<C> &s, bool crossed, bool first = false, bool second = false)
{
  const int x = crossed ? 0 : 40;
  s.face(0, {{{0, 0, 0}, {16, 0, 0}, {16, 16, 0}, {0, 16, 0}}}, first);
  s.face(1, {{{x + 4, 8, -8}, {x + 12, 8, -8}, {x + 12, 8, 8}, {x + 4, 8, 8}}}, second);
}

/* ---- setCrossing ---- */

void test_set()
{
  test::CrossingSheets<C> s;
  two_sheets(s, true);
  UT_CHECK(s.build());
  Sheets w(s);
  const auto pair = ordered(w.f.key(0), w.f.key(1));

  /* what a script reads before */
  const cd::PropertyBag bad = w.checked();
  UT_CHECK(!bad.get("valid")->asBool() && count_in(bad, "issueCount") == 1 && count_in(bad, "crossingFaces") == 0);
  UT_CHECK(pairs_in(bad, "crossings").empty());
  check_text(bad.get("issues")->listItem(0).field("message")->asString().c_str(), kBoth);

  const PersistentId before = content_hash(w.k());
  const int steps = w.r.history.size();
  const Bag out = w.cross({});
  UT_CHECK(out.ok() && count_in(*out, "changed") == 2 && w.marked(0) && w.marked(1));
  UT_CHECK(out.ok() && uint64_t(count_in(*out, "version")) == w.k().version());
  w.check_step(before, steps);

  const cd::PropertyBag good = w.checked();
  UT_CHECK(good.get("valid")->asBool() && count_in(good, "issueCount") == 0);
  UT_CHECK(count_in(good, "crossingFaces") == 2 && count_in(good, "crossingUnused") == 0);
  UT_CHECK((pairs_in(good, "crossings") == KeyPairs{pair}) && !good.get("crossingsMore")->asBool());
  UT_CHECK(pairs_in(good, "crossingsJoined").empty() && text_in(good, "crossingsJoinedNote").empty());

  /* again: nothing to do */
  const PersistentId after = w.hash();
  for (const std::vector<int> &faces : {std::vector<int>{}, {1}}) {
    const Bag again = w.cross(faces);
    UT_CHECK(again.ok() && count_in(*again, "changed") == 0 && w.hash() == after && w.r.history.size() == steps + 1);
  }
}

void test_one_has_it()
{
  for (const int with : {0, 1}) {
    test::CrossingSheets<C> s;
    two_sheets(s, true, with == 0, with == 1);
    UT_CHECK(s.build());
    Sheets w(s);
    const cd::PropertyBag out = w.checked();
    UT_CHECK(!out.get("valid")->asBool() && count_in(out, "crossingFaces") == 1);
    check_text(out.get("issues")->listItem(0).field("message")->asString().c_str(),
               allow_too("face " + w.f.key(1 - with)));
    /* doing what it says is enough */
    const Bag set = w.cross({1 - with});
    UT_CHECK(set.ok() && count_in(*set, "changed") == 1 && w.checked().get("valid")->asBool());
  }
}

void test_take_away()
{
  test::CrossingSheets<C> s;
  two_sheets(s, true, true, true);
  s.face(2, {{{100, 0, 0}, {116, 0, 0}, {116, 16, 0}, {100, 16, 0}}});
  UT_CHECK(s.build());
  Sheets w(s);
  const auto text = [&](int a, int b) {
    return kSet + "Invalid (FaceIntersection) at faces " + w.f.key(a) + " and " + w.f.key(b) +
           " (These faces cross or touch, so the permission to cross can't be taken away. Move them apart first)";
  };
  const PersistentId before = w.hash();
  const int steps = w.r.history.size();
  for (const std::vector<int> &faces : {std::vector<int>{}, {0}, {1}, {0, 2}}) {
    const Bag out = w.cross(faces, false);
    w.check_refused(out, cd::StatusCode::FailedPrecondition, before, steps);
    check_either(out.status().message(), text(0, 1), text(1, 0));
  }
  /* the third crosses nothing */
  const PersistentId content = content_hash(w.k());
  const Bag one = w.cross({2}, false);
  UT_CHECK(one.ok() && count_in(*one, "changed") == 1 && !w.marked(2) && w.marked(0));
  w.check_step(content, steps);

  /* a move leaves the regions out of date. While the two still cross, the refusal comes before anything is committed, so
   * what was undone can still be redone. */
  move_vertices(w.r, w.h, [](auto p) { return p[0] >= at(100) ? decltype(p)(p[0] + at(1), p[1], p[2]) : p; });
  move_vertices(w.r, w.h, [](auto p) { return p[0] >= at(100) ? decltype(p)(p[0] + at(1), p[1], p[2]) : p; });
  const bool undone = w.r.undo().ok();
  UT_CHECK(undone && w.k().regions_dirty && w.r.history.canRedo());
  const PersistentId moved = w.hash();
  const int size = w.r.history.size();
  const uint32_t ahead = w.r.journal(w.h).redo_count();
  const Bag still = w.cross({}, false);
  w.check_refused(still, cd::StatusCode::FailedPrecondition, moved, size, true);
  check_either(still.status().message(), text(0, 1), text(1, 0));
  UT_CHECK(ahead > 0 && w.r.journal(w.h).redo_count() == ahead && w.r.history.canRedo());
  const bool redone = w.r.redo().ok();
  UT_CHECK(redone && w.r.history.lastNotice().empty() && !(w.hash() == moved));

  /* apart, it goes: the regions and the marks in one step */
  move_vertices(w.r, w.h, [](auto p) { return p[2] != 0 ? decltype(p)(p[0], p[1] + at(200), p[2]) : p; });
  const PersistentId apart = content_hash(w.k());
  const int size2 = w.r.history.size();
  const Bag out = w.cross({}, false);
  UT_CHECK(out.ok() && count_in(*out, "changed") == 2 && !w.k().regions_dirty && !w.marked(0) && !w.marked(1));
  w.check_step(apart, size2);
  UT_CHECK(count_in(w.checked(), "crossingFaces") == 0);
}

void test_solids()
{
  test::CrossingSheets<C> s;
  s.box(0, {0, 0, 0}, {16, 16, 16}, false);
  s.face(1, {{{40, 0, 0}, {56, 0, 0}, {56, 16, 0}, {40, 16, 0}}}, false);
  UT_CHECK(s.build());
  Sheets w(s);
  const PersistentId before = w.hash(), content = content_hash(w.k());
  const int steps = w.r.history.size();
  const Bag one = w.cross({6, 3});
  w.check_refused(one, cd::StatusCode::FailedPrecondition, before, steps);
  check_text(one.status().message(),
             kSet + "face " + w.f.key(3) + " bounds a solid, so crossing can't be allowed for it" + kOwnObject);
  const Bag three = w.cross({2, 6, 0, 5});
  w.check_refused(three, cd::StatusCode::FailedPrecondition, before, steps);
  check_text(three.status().message(), kSet + "face " + w.f.key(2) +
                                           " (and 2 more) bounds a solid, so crossing can't be allowed for it" +
                                           kOwnObject);
  /* without keys: the sheet alone */
  const Bag all = w.cross({});
  UT_CHECK(all.ok() && count_in(*all, "changed") == 1 && w.marked(6) && !w.marked(0));
  w.check_step(content, steps);

  /* the same while the regions are out of date */
  move_vertices(w.r, w.h, [](auto p) { return p[0] >= at(40) ? decltype(p)(p[0] + at(1), p[1], p[2]) : p; });
  const PersistentId moved = w.hash();
  const int size = w.r.history.size();
  const Bag dirty = w.cross({3});
  w.check_refused(dirty, cd::StatusCode::FailedPrecondition, moved, size, true);
  check_text(dirty.status().message(),
             kSet + "face " + w.f.key(3) + " bounds a solid, so crossing can't be allowed for it" + kOwnObject);

  test::CrossingSheets<C> b;
  b.box(0, {0, 0, 0}, {16, 16, 16}, false);
  UT_CHECK(b.build());
  Sheets box(b);
  const PersistentId whole = box.hash();
  const int none = box.r.history.size();
  const Bag no_sheet = box.cross({});
  box.check_refused(no_sheet, cd::StatusCode::FailedPrecondition, whole, none);
  check_text(no_sheet.status().message(),
             kSet + "every face bounds a solid, so crossing can't be allowed for any" + kOwnObject);
  /* and with nothing to take away */
  const Bag take = box.cross({}, false);
  UT_CHECK(take.ok() && count_in(*take, "changed") == 0 && box.hash() == whole && box.r.history.size() == none);
}

/* Marks on a box that was closed after they were set do nothing. They are counted, and can be taken away. */
void test_unused()
{
  test::CrossingSheets<C> s;
  s.box(0, {0, 0, 0}, {16, 16, 16}, true, 5);
  s.face(1, {{{40, 0, 0}, {56, 0, 0}, {56, 16, 0}, {40, 16, 0}}});
  UT_CHECK(s.build());
  std::vector<PersistentId> rim;
  for (const I3 &p : {I3{16, 0, 0}, I3{16, 16, 0}, I3{16, 16, 16}, I3{16, 0, 16}}) {
    rim.push_back(s.k.vert_id(s.corner(0, p)));
  }
  Sheets w(s);
  cd::PropertyBag out = w.checked();
  UT_CHECK(count_in(out, "crossingFaces") == 6 && count_in(out, "crossingUnused") == 0);
  cd::PropertyBag in = w.inputs(dcc::kComplexAddFaceCommand, rim);
  UT_CHECK(in.set("crossing", cd::PropValue::ofBool(true)).ok());
  const bool closed = w.run(dcc::kComplexAddFaceCommand, std::move(in)).ok();
  UT_CHECK(closed);
  out = w.checked();
  UT_CHECK(out.get("valid")->asBool() && count_in(out, "crossingFaces") == 7 && count_in(out, "crossingUnused") == 6);
  const Bag take = w.cross({0}, false);
  UT_CHECK(take.ok() && count_in(*take, "changed") == 1);
  out = w.checked();
  UT_CHECK(count_in(out, "crossingFaces") == 6 && count_in(out, "crossingUnused") == 5);
}

void test_inputs()
{
  test::CrossingSheets<C> s;
  two_sheets(s, false);
  UT_CHECK(s.build());
  Sheets w(s);
  UT_CHECK(described(w.r.rt, dcc::kComplexSetCrossingCommand, true));
  const PersistentId before = w.hash();
  const int steps = w.r.history.size();
  const auto refused = [&](cd::PropertyBag in, cd::StatusCode code, const std::string &says) {
    const Bag out = w.run(dcc::kComplexSetCrossingCommand, std::move(in));
    w.check_refused(out, code, before, steps);
    const bool named = !out.ok() && std::string(out.status().message()).find(says) != std::string::npos;
    UT_CHECK(named);
    if (!named) {
      fprintf(stderr, "  expected \"%s\" in: %s\n", says.c_str(), out.ok() ? "(ran)" : out.status().message());
    }
  };
  const char *const id = dcc::kComplexSetCrossingCommand;
  cd::PropertyBag empty = w.inputs(id);
  UT_CHECK(empty.set("keys", keys_of({})).ok());
  refused(std::move(empty), cd::StatusCode::InvalidArgument,
          kSet + "no faces given: leave out keys and ids for every face that bounds no solid");
  std::vector<uint8_t> bytes(16);
  dcc::views_detail::put_id(bytes.data(), w.f.ids[1]);
  const auto ids = [&] { return cd::PropValue::ofBytes(std::span<const uint8_t>(bytes.data(), bytes.size())); };
  cd::PropertyBag both = w.inputs(id, {w.f.ids[0]});
  UT_CHECK(both.set("ids", ids()).ok());
  refused(std::move(both), cd::StatusCode::InvalidArgument, "keys");
  const PersistentId unknown = test::pid(424242);
  refused(w.inputs(id, {w.f.ids[0], unknown}), cd::StatusCode::NotFound, dcc::id_key(unknown));
  refused(w.inputs(id, {w.f.ids[0], w.f.ids[0]}), cd::StatusCode::InvalidArgument, dcc::id_key(w.f.ids[0]));
  cd::PropertyBag old = w.inputs(id);
  UT_CHECK(old.set("expectVersion", cd::PropValue::ofInt(int64_t(w.k().version()) + 1)).ok());
  refused(std::move(old), cd::StatusCode::FailedPrecondition, "version");
  cd::PropertyBag by_id = w.inputs(id);
  UT_CHECK(by_id.set("ids", ids()).ok());
  const Bag ran = w.run(id, std::move(by_id));
  UT_CHECK(ran.ok() && count_in(*ran, "changed") == 1 && w.marked(1) && !w.marked(0));

  World none{Complex<C>()};
  const Bag nothing = none.run(id, none.inputs(id));
  UT_CHECK(!nothing.ok() && nothing.status().code() == cd::StatusCode::FailedPrecondition);
  check_text(nothing.status().message(), kSet + "the complex has no faces");
}

void test_nothing_to_do()
{
  Rig r;
  const auto take = [&] {
    const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexSetCrossingCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, r.a)).ok() && in.set("allowed", cd::PropValue::ofBool(false)).ok());
    const Bag out = r.ex.run(r.ctx, *def, std::move(in));
    UT_CHECK(out.ok() && count_in(*out, "changed") == 0);
  };
  check_nothing_to_do(r, [&] { UT_CHECK(r.run(r.add, r.a, 5).ok()); }, take);
}

/* ---- addFace ---- */

/* The new face joins the edges of two small ones and goes through the wide one between them. */
void test_add_face()
{
  for (const bool wide : {false, true}) {
    for (const bool option : {false, true}) {
      test::CrossingSheets<C> s;
      s.face(0, {{{0, -16, -16}, {0, 32, -16}, {0, 32, 16}, {0, -16, 16}}}, wide);
      s.face(1, {{{-8, 0, 0}, {-8, 8, 0}, {-16, 8, 4}, {-16, 0, 4}}}, false);
      s.face(1, {{{8, 0, 0}, {16, 0, 4}, {16, 8, 4}, {8, 8, 0}}}, false);
      UT_CHECK(s.build());
      std::vector<PersistentId> rim;
      for (const I3 &p : {I3{-8, 0, 0}, I3{8, 0, 0}, I3{8, 8, 0}, I3{-8, 8, 0}}) {
        rim.push_back(s.k.vert_id(s.corner(1, p)));
      }
      Sheets w(s);
      const PersistentId before = w.hash(), content = content_hash(w.k());
      const int steps = w.r.history.size();
      cd::PropertyBag in = w.inputs(dcc::kComplexAddFaceCommand, rim);
      UT_CHECK(in.set("crossing", cd::PropValue::ofBool(option)).ok());
      const Bag out = w.run(dcc::kComplexAddFaceCommand, std::move(in));
      UT_CHECK(out.ok() == (wide && option));
      if (out.ok()) {
        w.check_step(content, steps);
        const cd::PropertyBag v = w.checked();
        UT_CHECK(v.get("valid")->asBool() && count_in(v, "crossingFaces") == 2 && pairs_in(v, "crossings").size() == 1);
        continue;
      }
      w.check_refused(out, cd::StatusCode::FailedPrecondition, before, steps);
      const std::string where = "ubertopo.complex.addFace: Invalid (FaceIntersection) at face " + w.f.key(0) +
                                " and a new face, which is gone again (";
      const std::string advice =
          wide   ? kSheets +
                     "allow it for the new face too, with the option crossing of ubertopo.complex.addFace. A face that "
                     "another command makes takes it from the face it is made from" + kElse :
          option ? allow_too("face " + w.f.key(0)) :
                   kBoth;
      check_text(out.status().message(), where + advice + ")");
    }
  }
}

/* A new lid that crosses a leaf would have been allowed, had it not closed the box. The lid is gone when the message is
 * made, though it was there when the regions were refused. */
void test_closing_lid()
{
  test::CrossingSheets<C> s;
  s.box(0, {0, 0, 0}, {16, 16, 16}, true, 5);
  s.face(1, {{{8, 4, 4}, {24, 4, 4}, {24, 12, 4}, {8, 12, 4}}});
  UT_CHECK(s.build() && s.valid());
  std::vector<PersistentId> rim;
  for (const I3 &p : {I3{16, 0, 0}, I3{16, 16, 0}, I3{16, 16, 16}, I3{16, 0, 16}}) {
    rim.push_back(s.k.vert_id(s.corner(0, p)));
  }
  Sheets w(s);
  const PersistentId before = w.hash();
  const int steps = w.r.history.size();
  cd::PropertyBag in = w.inputs(dcc::kComplexAddFaceCommand, rim);
  UT_CHECK(in.set("crossing", cd::PropValue::ofBool(true)).ok());
  const Bag out = w.run(dcc::kComplexAddFaceCommand, std::move(in));
  w.check_refused(out, cd::StatusCode::FailedPrecondition, before, steps);
  check_text(out.status().message(), "ubertopo.complex.addFace: Invalid (FaceIntersection) at face " + w.f.key(5) +
                                         " and a new face, which is gone again (" + kNowSolidText + ")");
}

/* ---- make ---- */

struct Arrays {
  std::vector<double> positions;
  std::vector<uint32_t> loops, sizes;

  void face(const std::vector<I3> &corners)
  {
    for (const I3 &p : corners) {
      loops.push_back(uint32_t(positions.size() / 3));
      positions.insert(positions.end(), {double(p[0]), double(p[1]), double(p[2])});
    }
    sizes.push_back(uint32_t(corners.size()));
  }
  /* a closed box from (0, 0, 0), its corners shared */
  void box(double x, double y, double z)
  {
    const uint32_t first = uint32_t(positions.size() / 3);
    for (int i = 0; i < 8; i++) {
      positions.insert(positions.end(), {(i & 1) * x, ((i >> 1) & 1) * y, ((i >> 2) & 1) * z});
    }
    for (const auto &f : {std::array<uint32_t, 4>{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}}) {
      for (const uint32_t v : f) {
        loops.push_back(first + v);
      }
      sizes.push_back(4);
    }
  }
};

struct Maker {
  Rig r;
  cd::BlockHandle scene;
  const cd::CommandDef *make = nullptr;

  Maker()
  {
    UT_CHECK(cd::registerSceneCommands(r.rt).ok());
    cd::Result<cd::BlockHandle> s = cd::newScene(r.lib, "Scene");
    UT_CHECK(s.ok());
    scene = *s;
    r.ctx.setScene(scene);
    make = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexMakeCommand);
  }
  Bag run(const Arrays &a, bool crossing)
  {
    const auto bytes = [](const auto &v) {
      return cd::PropValue::ofBytes(
          std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(v.data()), v.size() * sizeof(v[0])));
    };
    cd::PropertyBag in = make->newInputs();
    UT_CHECK(in.set("positions", bytes(a.positions)).ok() && in.set("loops", bytes(a.loops)).ok() &&
             in.set("loopSizes", bytes(a.sizes)).ok() && in.set("name", cd::PropValue::ofString("Made")).ok());
    if (crossing) {
      UT_CHECK(in.set("crossing", cd::PropValue::ofBool(true)).ok());
    }
    return r.ex.run(r.ctx, *make, std::move(in));
  }
  size_t live()
  {
    size_t n = 0;
    r.lib.forEach([&](cd::BlockHandle, const cd::Datablock &b) { n += b.state() == cd::BlockState::Live; });
    return n;
  }
  const Complex<C> &made(const cd::PropertyBag &out)
  {
    return r.data(r.lib.find(out.get("complex")->asPointer().owner.block)).complex();
  }
  Bag check(const cd::PropertyBag &out)
  {
    const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexValidateCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", *out.get("complex")).ok());
    return r.ex.run(r.ctx, *def, std::move(in));
  }
};

const std::vector<I3> kLeafA = {{40, 0, 0}, {56, 0, 0}, {56, 16, 0}, {40, 16, 0}};
const std::vector<I3> kLeafB = {{44, 8, -8}, {52, 8, -8}, {52, 8, 8}, {44, 8, 8}};

void test_make()
{
  /* a trunk with two leaves that cross beside it: the leaves alone get the mark */
  Arrays tree;
  tree.box(16, 16, 64);
  tree.face(kLeafA);
  tree.face(kLeafB);
  Maker d;
  const size_t blocks = d.live();
  const int steps = d.r.history.size();
  const Bag out = d.run(tree, true);
  UT_CHECK(out.ok());
  if (!out.ok()) {
    fprintf(stderr, "  %s\n", out.status().message());
    return;
  }
  const Bag v = d.check(*out);
  UT_CHECK(v.ok() && v->get("valid")->asBool() && count_in(*v, "crossingFaces") == 2);
  UT_CHECK(v.ok() && count_in(*v, "crossingUnused") == 0 && pairs_in(*v, "crossings").size() == 1);
  const PersistentId hash = content_hash(d.made(*out));
  UT_CHECK(d.r.history.size() == steps + 1);
  const bool undone = d.r.undo().ok();
  UT_CHECK(undone && d.live() == blocks);
  const bool redone = d.r.redo().ok();
  UT_CHECK(redone && content_hash(d.made(*out)) == hash);

  /* saved and read again */
  const cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(d.r.lib);
  UT_CHECK(file.ok());
  Rig e;
  UT_CHECK(cd::registerSceneCommands(e.rt).ok());
  cd::Library lib{&e.rt};
  const bool loaded =
      file.ok() && cd::detail::loadLibrary(lib, std::span<const uint8_t>(file->data(), file->size()), {}).ok();
  UT_CHECK(loaded);
  int found = 0;
  lib.forEach([&](cd::BlockHandle b, const cd::Datablock &blk) {
    if (blk.type() == dcc::complex_type<C>() && std::string(blk.name().c_str()) == "Made") {
      const Complex<C> &k = dcc::complex_block<C>(lib, b)->complex();
      const int64_t marks = dcc::validate_detail::count_marked(k);
      const bool ok = validate(k, ValidateLevel::Global).ok();
      UT_CHECK(content_hash(k) == hash && marks == 2 && ok);
      found++;
    }
  });
  UT_CHECK(found == 1);

  /* without the option it is made without marks, and a crossing is only a warning */
  const Bag plain = d.run(tree, false);
  UT_CHECK(plain.ok() && dcc::validate_detail::count_marked(d.made(*plain)) == 0);
  const Bag v2 = d.check(*plain);
  UT_CHECK(v2.ok() && !v2->get("valid")->asBool() && count_in(*v2, "crossingFaces") == 0);
}

void test_make_refused()
{
  const std::string who = "ubertopo.complex.make: ";
  Maker d;
  const auto refused = [&](const Arrays &a, const std::string &want, const std::string &other) {
    const size_t blocks = d.live();
    const int steps = d.r.history.size();
    const Bag out = d.run(a, true);
    UT_CHECK(!out.ok() && out.status().code() == cd::StatusCode::InvalidArgument);
    UT_CHECK(d.live() == blocks && d.r.history.size() == steps);
    check_either(out.status().message(), who + want, who + other);
  };
  Arrays box;
  box.box(16, 16, 64);
  const std::string none = "crossing: every face bounds a solid, so crossing can't be allowed for any" + kOwnObject;
  refused(box, none, none);

  /* a card stuck in the trunk's side x = 16, which is its face 5; the leaf before it is face 6 and the card 7 */
  Arrays stuck = box;
  stuck.face(kLeafA);
  stuck.face({{8, 4, 20}, {24, 4, 20}, {24, 12, 20}, {8, 12, 20}});
  const auto text = [&](int a, int b) {
    return "Invalid (FaceIntersection) at faces " + std::to_string(a) + " and " + std::to_string(b) +
           ", counted from 0 in the order given (" + with_solid() + ")";
  };
  refused(stuck, text(5, 7), text(7, 5));
  const Bag plain = d.run(stuck, false);
  UT_CHECK(plain.ok());
}

/* ---- validate ---- */

/* @p nx leaves that cross @p ny others each. */
void grid(test::CrossingSheets<C> &s, int nx, int ny, bool marked)
{
  for (int i = 0; i < nx; i++) {
    s.face(1 + i, {{{16 * i + 8, 0, 0}, {16 * i + 8, 16 * ny, 0}, {16 * i + 8, 16 * ny, 16}, {16 * i + 8, 0, 16}}}, marked);
  }
  for (int i = 0; i < ny; i++) {
    s.face(1000 + i, {{{0, 16 * i + 8, 4}, {16 * nx, 16 * i + 8, 4}, {16 * nx, 16 * i + 8, 12}, {0, 16 * i + 8, 12}}},
           marked);
  }
}

void test_limit()
{
  for (const int ny : {16, 17}) {
    test::CrossingSheets<C> s;
    grid(s, 16, ny, true);
    UT_CHECK(s.build());
    Sheets w(s);
    const cd::PropertyBag out = w.checked();
    KeyPairs got = pairs_in(out, "crossings");
    UT_CHECK(out.get("valid")->asBool() && got.size() == 256 && out.get("crossingsMore")->asBool() == (ny == 17));
    UT_CHECK(count_in(out, "crossingFaces") == 16 + ny);
    got.erase(std::unique(got.begin(), got.end()), got.end());
    UT_CHECK(got.size() == 256); /* each pair once */
  }
}

/* Most of a marked mesh moves at once, by setPositions: through itself it may, into a solid it may not. */
void test_move_most()
{
  test::CrossingSheets<C> s;
  grid(s, 8, 32, true);
  s.box(5000, {400, 0, 0}, {416, 512, 16});
  UT_CHECK(s.build());
  Sheets w(s);
  const auto shift = [&](int64_t x) {
    std::vector<uint8_t> ids;
    std::vector<double> ps;
    const Complex<C> &k = w.k();
    k.verts.for_each_live([&](uint32_t v) {
      bool sheet = false;
      k.for_each_edge_at(VertRef(v), [&](EdgeRef e) {
        k.for_each_radial(e, [&](CoedgeRef c) { sheet = sheet || topo::may_cross<C>(k, k.face_of(c)); });
      });
      if (sheet) {
        const auto p = k.pos(VertRef(v)) + test::pt<C>({x, 0, 0});
        ids.resize(ids.size() + 16);
        dcc::views_detail::put_id(ids.data() + ids.size() - 16, k.vert_id(VertRef(v)));
        ps.insert(ps.end(), {p[0], p[1], p[2]});
      }
    });
    cd::PropertyBag in = w.inputs(dcc::kComplexSetPositionsCommand);
    UT_CHECK(in.set("ids", cd::PropValue::ofBytes(std::span<const uint8_t>(ids.data(), ids.size()))).ok());
    UT_CHECK(in.set("positions", cd::PropValue::ofBytes(std::span<const uint8_t>(
                                     reinterpret_cast<const uint8_t *>(ps.data()), ps.size() * sizeof(double))))
                 .ok());
    return w.run(dcc::kComplexSetPositionsCommand, std::move(in));
  };
  const PersistentId start = content_hash(w.k());
  int steps = w.r.history.size();
  const Bag moved = shift(200);
  UT_CHECK(moved.ok());
  w.check_step(start, steps);

  const PersistentId before = w.hash();
  const bool dirty = w.k().regions_dirty;
  steps = w.r.history.size();
  const Bag into = shift(100);
  w.check_refused(into, cd::StatusCode::FailedPrecondition, before, steps, dirty);
  UT_CHECK(!into.ok() && std::string(into.status().message()).find("Invalid (FaceIntersection) at faces ") != std::string::npos);
}

/* The box whose wall a band goes through (plan, "Limits"): it looks closed, and encloses nothing. */
void test_joined()
{
  test::CrossingSheets<C> s;
  s.face(0, {{{0, 0, 0}, {0, 0, 16}, {0, 4, 16}, {0, 12, 16}, {0, 16, 16}, {0, 16, 0}}});
  s.face(0, {{{16, 0, 0}, {16, 16, 0}, {16, 16, 16}, {16, 12, 16}, {16, 4, 16}, {16, 0, 16}}});
  s.face(0, {{{0, 0, 0}, {16, 0, 0}, {16, 0, 16}, {0, 0, 16}}});
  s.face(0, {{{0, 16, 0}, {0, 16, 16}, {16, 16, 16}, {16, 16, 0}}});
  s.face(0, {{{0, 0, 0}, {0, 16, 0}, {16, 16, 0}, {16, 0, 0}}});
  s.face(0, {{{0, 4, 16}, {0, 12, 16}, {32, 12, 12}, {32, 4, 12}}});
  s.face(0, {{{32, 4, 12}, {32, 12, 12}, {16, 12, 16}, {16, 4, 16}}});
  s.face(0, {{{0, 0, 16}, {16, 0, 16}, {16, 4, 16}, {16, 12, 16}, {16, 16, 16}, {0, 16, 16}, {0, 12, 16}, {0, 4, 16}}});
  s.face(1, {{{4, -4, 4}, {8, -4, 4}, {8, 4, 4}, {4, 4, 4}}}); /* 8: a leaf through the wall y = 0 */
  UT_CHECK(s.build());
  Sheets w(s);
  const cd::PropertyBag out = w.checked();
  UT_CHECK(out.get("valid")->asBool() && count_in(out, "openEdgeCount") == 8); /* the leaf's, the band's */
  KeyPairs all{ordered(w.f.key(1), w.f.key(5)), ordered(w.f.key(2), w.f.key(8))};
  std::sort(all.begin(), all.end());
  UT_CHECK(pairs_in(out, "crossings") == all);
  UT_CHECK((pairs_in(out, "crossingsJoined") == KeyPairs{ordered(w.f.key(1), w.f.key(5))}));
  check_text(text_in(out, "crossingsJoinedNote"),
             "Faces cross that edges join to each other, directly or through other faces. That is fine for a curled leaf or "
             "a fold of cloth. But if this mesh is meant to enclose something, it may look closed and still enclose "
             "nothing: a sheet that is joined to a wall and also passes through it connects the inside with the outside.");
}

/* Faces that meet in a corner only aren't joined by it. */
void test_corner_joins_nothing()
{
  test::CrossingSheets<C> s;
  s.face(0, {{{0, 0, 0}, {16, 0, 0}, {16, 16, 0}, {0, 16, 0}}});
  /* shares the corner (0, 0, 0) with it */
  s.face(0, {{{0, 0, 0}, {0, 0, 8}, {0, -8, 8}, {0, -8, 0}}});
  s.face(1, {{{4, 8, -8}, {12, 8, -8}, {12, 8, 8}, {4, 8, 8}}});
  UT_CHECK(s.build());
  const std::vector<uint32_t> part = joined_faces(s.k);
  UT_CHECK(part[s[0].i] != part[s[1].i] && part[s[0].i] != part[s[2].i] && part[s[1].i] != part[s[2].i]);
}

void test_validate_plain()
{
  Rig r;
  UT_CHECK(described(r.rt, dcc::kComplexValidateCommand, true));
  test::CrossingSheets<C> s;
  s.box(0, {0, 0, 0}, {16, 16, 16}, false);
  s.face(1, {{{8, 4, 4}, {24, 4, 4}, {24, 12, 4}, {8, 12, 4}}}, false);
  UT_CHECK(s.build());
  Sheets w(s);
  const cd::PropertyBag out = w.checked();
  UT_CHECK(!out.get("valid")->asBool() && count_in(out, "issueCount") == 1);
  check_text(out.get("issues")->listItem(0).field("message")->asString().c_str(), with_solid());
  UT_CHECK(count_in(out, "crossingFaces") == 0 && count_in(out, "crossingUnused") == 0);
  UT_CHECK(pairs_in(out, "crossings").empty() && pairs_in(out, "crossingsJoined").empty());
  UT_CHECK(!out.get("crossingsMore")->asBool() && text_in(out, "crossingsJoinedNote").empty());

  /* a fault elsewhere: the crossings aren't listed, the marks are still counted */
  test::CrossingSheets<C> t;
  two_sheets(t, true, true, true);
  t.face(2, {{{100, 0, 0}, {116, 0, 0}, {116, 16, 0}, {100, 16, 0}}}, false);
  t.face(3, {{{104, 8, -8}, {112, 8, -8}, {112, 8, 8}, {104, 8, 8}}}, false);
  UT_CHECK(t.build());
  Sheets x(t);
  const cd::PropertyBag bad = x.checked();
  UT_CHECK(!bad.get("valid")->asBool() && count_in(bad, "crossingFaces") == 2 && pairs_in(bad, "crossings").empty());
}

/* ---- a drag ---- */

/* An interactive command in C++ that moves one corner through the editor. */
struct MoveCorner : dcc::EditCommand<C, MoveCorner> {
  static constexpr const char *kLabel = "ut.moveCorner";
  static constexpr bool kInteractive = true;

  cd::Result<cd::BlockHandle> target(cd::Context &ctx) const
  {
    return block_input(ctx);
  }
  cd::Status move_to(cd::Context &ctx, VertRef v, const I3 &p)
  {
    return update(ctx, [&](Editor<C> &ed) {
      const geom::Point<C> to = test::pt<C>(p);
      return ed.set_positions(std::span<const VertRef>(&v, 1), std::span<const geom::Point<C>>(&to, 1));
    });
  }
  static cd::lbt::Struct<MoveCorner> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<MoveCorner>("ut::MoveCorner", sizeof(MoveCorner));
    UBERTOPO_BIND_INTERACTIVE_EDIT_COMMAND(st);
    return st;
  }
};

void test_drag_in_cpp()
{
  test::CrossingSheets<C> s;
  s.face(0, {{{0, 0, 0}, {16, 0, 0}, {16, 16, 0}, {0, 16, 0}}});
  s.face(1, {{{4, 2, 4}, {12, 2, 4}, {8, 6, 4}}}, false);
  UT_CHECK(s.build());
  const VertRef tip = s.corner(1, {8, 6, 4});
  Sheets w(s);
  const PersistentId before = w.hash();
  const cd::CommandDef *def = *cd::addNativeCommand<MoveCorner>(
      w.r.rt, cd::CommandDef(MoveCorner::kLabel).flags(cd::CommandFlags::Interactive).input(cd::PropertyDef::pointerProp("block", cd::StructId())));
  cd::PropertyBag in = def->newInputs();
  UT_CHECK(in.set("block", block_ptr(w.r.lib, w.h)).ok());
  const cd::Status began = w.r.ex.beginInteractive(w.r.ctx, *def, std::move(in));
  UT_CHECK(began.ok());
  const cd::Status st = w.r.ex.updateInteractive(w.r.ctx, [&](cd::Context &c, cd::Command &cmd) {
    return cmd.as<MoveCorner>()->move_to(c, tip, {8, 6, -4});
  });
  const auto text = [&](int a, int b) {
    return "ut.moveCorner: Invalid (FaceIntersection) at faces " + w.f.key(a) + " and " + w.f.key(b) + " (" +
           allow_too("face " + w.f.key(1)) + ")";
  };
  UT_CHECK(!st.ok());
  check_either(st.message(), text(0, 1), text(1, 0));
  const bool cancelled = w.r.ex.cancel(w.r.ctx).ok();
  UT_CHECK(cancelled && w.hash() == before);
}

void test_drag()
{
  test::CrossingSheets<C> s;
  two_sheets(s, true, true, true);
  /* a triangle, so that a corner can move freely, over the first sheet; it has no mark */
  s.face(2, {{{4, 2, 4}, {12, 2, 4}, {8, 6, 4}}}, false);
  UT_CHECK(s.build());
  const PersistentId tip = s.k.vert_id(s.corner(2, {8, 6, 4}));
  const auto start = s.k.pos(s.corner(2, {8, 6, 4}));
  Sheets w(s);
  static int unused = 0;
  cd::ApiRegistry &reg = w.r.rt.ext<cd::ApiRegistry>();
  cd::ApiStruct root("ut.CrossingRoot");
  cd::PointerAccessor here;
  here.get = [h = w.h](const cd::PointerRef &, cd::Context &c) { return dcc::complex_ref(*c.library(), h); };
  root.addPointer(cd::PropertyDef::pointerProp("k", cd::StructId::of(dcc::kComplexStruct)), std::move(here));
  UT_CHECK(reg.add(std::move(root)).ok());
  UT_CHECK(reg.addRuntimeOwner("ut.crossingRoot", cd::StructId::of("ut.CrossingRoot"), [] {
                return static_cast<void *>(&unused);
              }).ok());
  cd::Context ctx(&w.r.rt, &w.r.lib, reg.runtimeOwner("ut.crossingRoot"));
  ctx.setExecutor(&w.r.ex);
  const std::string path = "k.verts[\"" + dcc::id_key(tip) + "\"].co";
  const auto drag_to = [&](int z) {
    const double c[3] = {start[0], start[1], at(z)};
    return cd::writeInteractive(ctx, path, cd::PropValue::ofComponents(cd::valueTypeFor(cd::PropKind::Vec3), c));
  };
  const auto begin = [&] {
    const cd::CommandDef *def = w.r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexDragCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(w.r.lib, w.h)).ok());
    return w.r.ex.beginInteractive(ctx, *def, std::move(in));
  };

  /* without the mark the drag stops at the sheet, and says why */
  const int steps = w.r.history.size();
  const cd::Status began = begin();
  UT_CHECK(began.ok());
  const cd::Status near = drag_to(2);
  UT_CHECK(near.ok());
  const cd::Status through = drag_to(-4);
  UT_CHECK(!through.ok());
  const std::string got = through.message();
  UT_CHECK(got.find("Invalid (FaceIntersection) at faces ") != std::string::npos && got.find(w.f.key(2)) != std::string::npos);
  UT_CHECK(got.find(allow_too("face " + w.f.key(2))) != std::string::npos);
  /* no other command runs on the complex during a drag */
  const Bag during = w.cross({2});
  UT_CHECK(!during.ok() && !w.marked(2) && w.r.ex.interactiveOpen());
  const bool cancelled = w.r.ex.cancel(ctx).ok();
  UT_CHECK(cancelled && w.r.history.size() == steps);

  /* with it, the drag goes through */
  const Bag allowed = w.cross({2});
  UT_CHECK(allowed.ok());
  const PersistentId before = content_hash(w.k());
  const cd::Status again = begin();
  UT_CHECK(again.ok());
  const cd::Status down = drag_to(-4);
  UT_CHECK(down.ok());
  const bool done = w.r.ex.commit(ctx).ok();
  UT_CHECK(done);
  w.check_step(before, steps + 1);
}

} // namespace

int main()
{
  topo::register_column_types();
  test_set();
  test_one_has_it();
  test_take_away();
  test_solids();
  test_unused();
  test_inputs();
  test_nothing_to_do();
  test_add_face();
  test_closing_lid();
  test_make();
  test_make_refused();
  test_limit();
  test_move_most();
  test_joined();
  test_corner_joins_nothing();
  test_validate_plain();
  test_drag();
  test_drag_in_cpp();
  return ut_test_end();
}
