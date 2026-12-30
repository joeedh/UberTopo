/* The command `ubertopo.generated.overlaps` (dcc/proc/generated_overlaps.h;
 * docs/plans/2026-12-29-parts-in-each-other.md, stage 3). test_shape_part_overlaps.cc tests the comparison itself.
 *
 * Objects that are moved, scaled, mirrored, hidden, parented, or that share a block; blocks that aren't up to date; the
 * inputs and what is refused; the notes; the limit of work; the fenced site with and without a mistake; that nothing
 * changes; and that the catalog describes everything. */

#include "proc_maker_document.h"
#include "proc_site_document.h"

#include "../support/proc_gate.h"

#include "ubertopo/dcc/proc/generated_overlaps.h"

#include "coredcc/api/change_bus.h"
#include "coredcc/scene/builtins.h"

#include <array>
#include <string>
#include <vector>

namespace {

using test::DefMaker;
using Texts = std::vector<std::string>;
using Args = std::vector<std::pair<const char *, cd::PropValue>>;

const char *const kNotRun = ": NotRun: its graph hasn't been run yet";
const char *const kStale = ": Stale: the document has changed since its graph was run";

cd::PropValue field(const cd::PropValue &v, const char *name)
{
  const auto f = v.field(name);
  UT_CHECK(f.has_value());
  return f ? *f : cd::PropValue();
}
std::string text(const cd::PropValue &v, const char *name)
{
  return str(field(v, name).asString());
}
std::string whole(const cd::PropValue &v, const char *name)
{
  return std::to_string(field(v, name).asInt());
}

/** `Posts.901 1/2 [grass] inside 1`. */
std::string side_text(const cd::PropValue &group, const std::string &side)
{
  const auto named = [&](const char *name) { return name + side; };
  std::string out = text(group, named("name").c_str()) + "." + text(group, named("table").c_str()) + " " +
                    whole(group, named("parts").c_str()) + "/" + whole(group, named("allParts").c_str());
  const cd::PropValue materials = field(group, named("materials").c_str());
  std::string list;
  for (size_t i = 0; i < materials.listSize(); i++) {
    list += (i ? ", " : "") + str(materials.listItem(i).asString());
  }
  out += list.empty() ? "" : " [" + list + "]";
  const auto inside = group.field(named("inside"));
  return out + (inside ? " inside " + std::to_string(inside->asInt()) : "");
}

struct Answer {
  cd::Status status;
  std::vector<cd::PropValue> list;
  /** A line for each entry. */
  Texts not_compared, groups, undecided, skipped, notes;

  cd::PropValue pair(size_t group, size_t i) const
  {
    UT_CHECK(group < list.size());
    return group < list.size() ? field(list[group], "pairs").listItem(i) : cd::PropValue();
  }
};

Answer ask(World &w, const Args &args = {})
{
  Answer out;
  const cd::CommandDef *def = w.rt.ext<cd::CommandRegistry>().find(dcc::kGeneratedOverlapsCommand);
  UT_CHECK(def != nullptr);
  cd::PropertyBag in = def->newInputs();
  for (const auto &[name, value] : args) {
    UT_CHECK(ok(in.set(name, value)));
  }
  const cd::Result<cd::PropertyBag> bag = w.executor.run(w.ctx, *def, std::move(in));
  out.status = bag.status();
  if (!bag.ok()) {
    return out;
  }
  const auto each = [&](const char *name, auto &&fn) {
    const cd::PropValue *all = bag->get(name);
    UT_CHECK(all != nullptr);
    for (size_t i = 0; all && i < all->listSize(); i++) {
      fn(all->listItem(i));
    }
  };
  each("notCompared",
       [&](const cd::PropValue &v) { out.not_compared.push_back(text(v, "name") + ": " + text(v, "reason")); });
  each("groups", [&](const cd::PropValue &v) {
    out.list.push_back(v);
    out.groups.push_back(side_text(v, "A") + " | " + side_text(v, "B") + ": " + whole(v, "pairCount"));
  });
  for (const auto &[name, to] : {std::pair("undecided", &out.undecided), std::pair("skipped", &out.skipped)}) {
    each(name, [&, to = to](const cd::PropValue &v) {
      to->push_back(text(v, "tableA") + " | " + text(v, "tableB") + ": " + whole(v, "pairCount"));
    });
  }
  each("notes", [&](const cd::PropValue &v) { out.notes.push_back(str(v.asString())); });
  return out;
}
/** The message of a call that is refused, without the name of the command. */
std::string refusal(World &w, const Args &args, cd::StatusCode code)
{
  const Answer a = ask(w, args);
  UT_CHECK(!a.status.ok() && a.status.code() == code);
  const std::string message = a.status.ok() ? "" : a.status.message(), name = dcc::kGeneratedOverlapsCommand;
  UT_CHECK(message.rfind(name + ": ", 0) == 0);
  return message.size() > name.size() + 2 ? message.substr(name.size() + 2) : message;
}

cd::PropValue texts(const Texts &all)
{
  litestl::util::Vector<cd::PropValue> out;
  for (const std::string &s : all) {
    out.append(cd::PropValue::ofString(s));
  }
  return cd::PropValue::ofList(std::move(out));
}
cd::PropValue pointers(World &w, const std::vector<cd::BlockHandle> &all)
{
  litestl::util::Vector<cd::PropValue> out;
  for (const cd::BlockHandle h : all) {
    out.append(w.any(h));
  }
  return cd::PropValue::ofList(std::move(out));
}

cd::Object &object(World &w, cd::BlockHandle h)
{
  w.rt.ext<cd::ChangeBus>().notify(cd::OwnerKey::ofBlock(w.lib.get(h)->id()));
  return *static_cast<cd::Object *>(w.lib.get(h)->clientData());
}
void place(World &w, cd::BlockHandle h, const std::array<double, 3> &at, const std::array<double, 3> &scale = {1, 1, 1})
{
  for (int c = 0; c < 3; c++) {
    object(w, h).channels.set(cd::trs::kLocation + c, at[size_t(c)]);
    object(w, h).channels.set(cd::trs::kScale + c, scale[size_t(c)]);
  }
}
/** @p h shows the block that @p s shows. */
void show_block(World &w, cd::BlockHandle h, const World::Shown &s)
{
  UT_CHECK(ok(w.lib.writeRef(object(w, h).data.cell(), w.lib.get(s.block)->id())));
}

/** "Posts" shows two boxes of 1 m, with the key "a" from x = 0 and with "b" from x = 5. "Box" shows one from x = 0. */
struct BoxDoc : MakerDoc {
  Shown posts, box;

  BoxDoc()
      : MakerDoc([](DefMaker &d) {
          d.out("coll", test::add_instances(d, keyed_rows(d, {"a", "b"}), test::add_box_part(d, {1, 1, 1}, 0, {})));
          d.out("body", test::add_box_body(d, {1, 1, 1}, 0));
        })
  {
    posts = show("Posts", root);
    box = show("Box", root);
    UT_CHECK(set_output(posts, "901") && set_output(box, "902"));
  }
};
const std::string kBoxInPosts = "Posts.901 1/2 | Box.902 1/1: 1";

double ball(const Answer &a)
{
  return a.list.empty() ? 0 : field(a.list[0], "ballDiameter").asFloat();
}

void test_places()
{
  BoxDoc w;
  update(w, w.gens);
  const auto moved = [&](const std::array<double, 3> &at, const std::array<double, 3> &scale = {1, 1, 1}) {
    place(w, w.box.object, at, scale);
    const Answer a = ask(w);
    UT_CHECK(a.not_compared.empty() && a.notes.empty() && a.undecided.empty() && a.skipped.empty());
    return a;
  };
  UT_CHECK(moved({2, 0, 0}).groups.empty());
  {
    const Answer a = moved({5.5, 0.25, 0});
    UT_CHECK((a.groups == Texts{kBoxInPosts}) && std::fabs(ball(a) - 0.5) < 0.01);
    const cd::PropValue pair = a.pair(0, 0), at = field(pair, "point");
    UT_CHECK(text(pair, "rowKeyA") == "b" && !pair.field("copyRowKeyA") && !pair.field("rowKeyB"));
    UT_CHECK(at.component(0) > 5.5 && at.component(0) < 6 && at.component(1) > 0.25 && at.component(1) < 1 &&
             at.component(2) > 0 && at.component(2) < 1);
    const cd::PropValue first = field(a.list[0], "objectA"), second = field(a.list[0], "objectB");
    UT_CHECK(w.handle(&first) == w.posts.object && w.handle(&second) == w.box.object);
  }
  /* larger, up to b and into it */
  UT_CHECK(moved({3.5, 0, 0}, {1.5, 1, 1}).groups.empty());
  UT_CHECK((moved({3.5, 0, 0}, {1.75, 1, 1}).groups == Texts{kBoxInPosts}));
  /* mirrored: it reaches from its place down to 1 m less */
  UT_CHECK(moved({5, 0, 0}, {-1, 1, 1}).groups.empty());
  UT_CHECK((moved({5.25, 0, 0}, {-1, 1, 1}).groups == Texts{kBoxInPosts}));
  UT_CHECK((moved({0.25, 0.25, 0.25}, {0.5, 0.5, 0.5}).groups == Texts{"Posts.901 1/2 | Box.902 1/1 inside 1: 1"}));

  /* the object with the placed parts is scaled and mirrored: b reaches from x = 1 to 3 and from y = 0 to 1, and then
   * from 0.25 to 2.25 and from 0.5 to 1.5 */
  place(w, w.posts.object, {-9, 1, 0}, {2, -1, 1});
  UT_CHECK(moved({0, 0, 0}).groups.empty());
  place(w, w.posts.object, {-9.75, 1.5, 0}, {2, -1, 1});
  const Answer turned = moved({0, 0, 0});
  UT_CHECK((turned.groups == Texts{kBoxInPosts}) && text(turned.pair(0, 0), "rowKeyA") == "b");

  /* hidden objects count */
  object(w, w.box.object).flags = cd::ObjectFlags::Hidden;
  UT_CHECK((ask(w).groups == Texts{kBoxInPosts}));

  place(w, w.box.object, {0, 0, 0}, {0, 1, 1});
  const Answer flat = ask(w);
  UT_CHECK(flat.groups.empty());
  UT_CHECK((flat.not_compared == Texts{"Box: Its matrix can't be inverted: a scale of 0, say"}));
}

void test_objects()
{
  BoxDoc w;
  place(w, w.box.object, {0.5, 0.25, 0});
  const World::Shown twin = w.add("Twin");
  show_block(w, twin.object, w.posts);
  update(w, w.gens);
  const std::string in_twin = "Box.902 1/1 | Twin.901 1/2: 1", twins = "Posts.901 1/2 | Twin.901 1/2: 1";
  {
    const Answer a = ask(w);
    UT_CHECK((a.groups == Texts{kBoxInPosts, in_twin}));
    UT_CHECK((a.notes == Texts{"\"Posts\" and \"Twin\" show 2 parts that are the same in the same place. They weren't "
                               "compared with themselves"}));
  }
  place(w, twin.object, {5, 0, 0});
  const auto of = [&](const std::vector<cd::BlockHandle> &objects) {
    return ask(w, {{"objects", pointers(w, objects)}}).groups;
  };
  UT_CHECK((ask(w).groups == Texts{kBoxInPosts, twins} && ask(w).notes.empty()));
  UT_CHECK((of({twin.object}) == Texts{twins}));
  UT_CHECK((of({w.box.object, w.box.object}) == Texts{kBoxInPosts}));

  /* the twin's b is at 10 m */
  UT_CHECK(ok(w.lib.writeRef(object(w, w.box.object).parent.cell(), w.lib.get(twin.object)->id())));
  place(w, w.box.object, {5.5, 0.25, 0});
  UT_CHECK((of({w.box.object}) == Texts{in_twin}));

  /* an object that isn't in the scene is compared only if it is given */
  const cd::Result<cd::BlockHandle> loose = cd::newObject(w.lib, "Loose", cd::kTrsTransform);
  UT_CHECK(ok(loose.status()));
  show_block(w, *loose, w.box);
  place(w, *loose, {0.5, 0.25, 0});
  UT_CHECK((of({*loose}) == Texts{"Posts.901 1/2 | Loose.902 1/1: 1"}));
  UT_CHECK((ask(w).groups == Texts{twins, in_twin}));
}

void test_states()
{
  MakerDoc empty;
  UT_CHECK((ask(empty).notes == Texts{"No object of the scene shows generated parts"}));

  BoxDoc w;
  place(w, w.box.object, {0.5, 0.25, 0});
  Answer a = ask(w);
  UT_CHECK((a.not_compared == Texts{std::string("Posts") + kNotRun, std::string("Box") + kNotRun}) && a.groups.empty());
  /* the tables aren't known yet, so the name can be right */
  a = ask(w, {{"leaveOut", texts({"901"})}});
  UT_CHECK((a.notes ==
            Texts{"leaveOut: no table that was compared is called \"901\". A block in notCompared may have one"}));
  update(w, w.gens);
  UT_CHECK((ask(w).groups == Texts{kBoxInPosts}));

  /* the posts show another output, which they don't have yet */
  UT_CHECK(w.set_output(w.posts, "902"));
  a = ask(w);
  UT_CHECK((a.not_compared == Texts{std::string("Posts") + kStale}) && a.groups.empty());
  update(w, w.gens);
  UT_CHECK((ask(w).groups == Texts{"Posts.902 1/1 | Box.902 1/1: 1"}));

  const World::Shown blank = w.add("Blank");
  UT_CHECK(ok(w.set_member(blank, "graph", cd::PropValue())));
  update(w, w.gens);
  UT_CHECK((ask(w).not_compared == Texts{"Blank: NoGraph: it has no graph"}));
}

void test_inputs()
{
  using cd::StatusCode;
  BoxDoc w;
  update(w, w.gens);
  place(w, w.box.object, {0.5, 0.25, 0});
  const auto objects = [&](cd::BlockHandle h) { return Args{{"objects", pointers(w, {h})}}; };
  const char *const other = "objects[0]: this isn't an object that shows generated parts";
  UT_CHECK(refusal(w, objects(w.box.block), StatusCode::TypeMismatch) == other);
  UT_CHECK(refusal(w, objects(w.scene), StatusCode::TypeMismatch) == other);
  litestl::util::Vector<cd::PropValue> none;
  none.append(cd::PropValue());
  UT_CHECK(refusal(w, {{"objects", cd::PropValue::ofList(std::move(none))}}, StatusCode::InvalidArgument) ==
           "objects[0]: no object given");
  UT_CHECK(refusal(w, {{"leaveOut", texts({"902", "roof"})}}, StatusCode::InvalidArgument) ==
           "leaveOut[1]: no table is called \"roof\". There are: 901, 902");
  UT_CHECK(refusal(w, {{"tolerance", number(-1)}}, StatusCode::InvalidArgument) ==
           "tolerance: it must be 0 or more, and finite");

  UT_CHECK(ask(w, {{"tolerance", number(0.6)}}).groups.empty());
  const Answer fine = ask(w, {{"tolerance", number(0)}});
  UT_CHECK(fine.groups.size() == 1 && fine.notes.size() == 1);
  UT_CHECK(!fine.notes.empty() && fine.notes[0].rfind("The tolerance was raised to ", 0) == 0);

  const Answer left = ask(w, {{"leaveOut", texts({"902", "902"})}});
  UT_CHECK(left.groups.empty());
  UT_CHECK((left.notes == Texts{"leaveOut hides every overlap with \"902\" of \"Box\" (1 part)"}));

  const auto pairs = [&](int64_t n) {
    const Answer a = ask(w, {{"pairsPerGroup", cd::PropValue::ofInt(n)}});
    return a.list.empty() ? size_t(99) : field(a.list[0], "pairs").listSize();
  };
  UT_CHECK(pairs(0) == 0 && pairs(1) == 1 && pairs(5) == 1);

  /* a deleted object */
  const cd::PropValue gone = pointers(w, {w.box.object});
  UT_CHECK(w.remove(w.box.object, true));
  UT_CHECK(refusal(w, {{"objects", gone}}, StatusCode::FailedPrecondition) == "objects[0]: no such object");
}

/* 12 boxes in one place are 66 pairs of tables. */
void test_long_answer()
{
  MakerDoc w([](DefMaker &d) {
    for (int i = 0; i < 12; i++) {
      d.out("body", test::add_box_body(d, {1 + 0.1 * i, 1, 1}, 0));
    }
  });
  w.show("Many", w.root);
  update(w, w.gens);
  const Answer a = ask(w);
  UT_CHECK(a.groups.size() == size_t(dcc::kGeneratedOverlapsListed));
  UT_CHECK((a.notes == Texts{"groups: 16 more aren't listed. Give objects or leaveOut to see fewer at once"}));
}

/* 3,600 boxes of 1 m that are 0.3 m apart, with one more box: too many pairs for one call. */
void test_limit()
{
  std::vector<std::string> keys;
  for (int i = 0; i < 3600; i++) {
    keys.push_back("k" + std::to_string(i));
  }
  MakerDoc w([&](DefMaker &d) {
    std::vector<test::Place> places;
    for (int i = 0; i < 3600; i++) {
      places.push_back({keys[size_t(i)].c_str(), 0.3 * (i % 60), 0.3 * (i / 60)});
    }
    const std::string rows = d.add("place.points", {{"points", test::place_list(places, test::product_table())}});
    d.out("coll", test::add_instances(d, rows, test::add_box_part(d, {1, 1, 1}, 0, {})));
    d.out("body", test::add_box_body(d, {1, 1, 1}, 0));
  });
  w.show("Crowd", w.root);
  update(w, w.gens);
  Answer a = ask(w);
  UT_CHECK(a.skipped.size() == 1 && a.skipped[0].rfind("901 | 901: ", 0) == 0);
  /* the tables take turns, so the single box was compared with all of its 16 neighbours */
  int with_box = 0;
  for (const cd::PropValue &group : a.list) {
    with_box += text(group, "tableB") == "902" ? int(field(group, "pairCount").asInt()) : 0;
  }
  UT_CHECK(with_box == 16);
  a = ask(w, {{"leaveOut", texts({"901"})}});
  UT_CHECK(a.skipped.empty() && a.groups.empty());
}

void test_site()
{
  SiteDoc w;
  w.show_all();
  dcc::Generators gens(w.lib);
  gens.set_list_bodies(true);
  update(w, gens);

  /* nothing changes */
  const std::vector<uint8_t> file = w.save();
  const cd::HistoryState before = w.history.state();
  const int steps = w.history.size(), cursor = w.history.cursor();
  Answer a = ask(w);
  const cd::HistoryState after = w.history.state();
  UT_CHECK(w.save() == file && w.history.size() == steps && w.history.cursor() == cursor);
  UT_CHECK(after.serial == before.serial && after.undoId == before.undoId && after.redoId == before.redoId);

  const Texts clean = {"trees.trees 6/419 [leaves] | trees.trees 6/419 [leaves]: 3",
                       "tile.tile 1/1 [grass] | site.fence posts 95/95 [steel]: 95",
                       "tile.tile 1/1 [grass] | site.gate posts 2/2 [steel]: 2",
                       "tile.tile 1/1 [grass] | lamps.poles 6/6 [steel]: 6",
                       "tile.tile 1/1 [grass] | trees.trees 419/419 [bark]: 419",
                       "tile.tile 1/1 [grass] | shrubs.shrubs 19/19 [bark]: 19",
                       "tile.tile 1/1 [grass] | masts.masts 4/4 [steel]: 4",
                       "site.fence 1/1 [fence] | site.fence posts 95/95 [steel]: 95",
                       "tile.tile 1/1 [grass] | site.drive 1/1 [asphalt]: 1",
                       "tile.tile 1/1 [asphalt, bank, grass, gravel] | site.drive end 1/1 [asphalt]: 1"};
  UT_CHECK(a.groups == clean);
  UT_CHECK(a.not_compared.empty() && a.undecided.empty() && a.skipped.empty() && a.notes.empty());

  /* the lamp l6 in the drive */
  UT_CHECK(w.set_row(kLamps, "points", 5, "x", 12) && w.set_row(kLamps, "points", 5, "y", -25));
  a = ask(w);
  UT_CHECK(a.not_compared.size() == 6 && a.groups.empty() && a.not_compared[0] == std::string("tile") + kStale);
  update(w, gens);
  a = ask(w);
  UT_CHECK(a.groups.size() == clean.size() + 1 && a.groups[0] == clean[0]);
  UT_CHECK(a.groups.size() > 1 && a.groups[1] == "site.drive 1/1 [asphalt] | lamps.poles 1/6 [steel]: 1");
  UT_CHECK(text(a.pair(1, 0), "copyRowKeyB") == "l6");

  /* a gate that can't open so far: the other blocks are compared */
  UT_CHECK(w.set_gate(120));
  update(w, gens);
  a = ask(w, {{"leaveOut", texts({"fence", "tile"})}});
  UT_CHECK(a.not_compared.size() == 1 && a.not_compared[0].rfind("site: Failed: d5/74", 0) == 0);
  UT_CHECK((a.groups == Texts{clean[0]}));
  UT_CHECK((a.notes ==
            Texts{"leaveOut hides every overlap with \"tile\" of \"tile\" (1 part)",
                  "leaveOut: no table that was compared is called \"fence\". A block in notCompared may have one"}));
}

/* Every input, output and field has a text, for whoever only sees the catalog. */
bool described(const cd::PropertyDef &p, bool item = false)
{
  bool good = item || p.description().size() > 0;
  if (!good) {
    fprintf(stderr, "  %s has no description\n", p.apiName().c_str());
  }
  if (const cd::ListMeta *list = p.listMeta()) {
    good = described(*list->item, true) && good;
  }
  if (const cd::StructMeta *fields = p.structMeta()) {
    for (int i = 0; i < fields->count(); i++) {
      good = described(fields->at(i)) && good;
    }
  }
  return good;
}
void test_catalog()
{
  MakerDoc w;
  const cd::CommandDef *def = w.rt.ext<cd::CommandRegistry>().find(dcc::kGeneratedOverlapsCommand);
  UT_CHECK(def && def->descriptionText().size() > 0);
  for (int i = 0; def && i < def->inputCount(); i++) {
    UT_CHECK(described(def->inputDef(i)) && def->inputDef(i).hasAccess(cd::PropAccess::NotRemembered));
  }
  std::string outputs;
  for (int i = 0; def && i < def->outputCount(); i++) {
    UT_CHECK(described(def->outputDef(i)));
    outputs += str(def->outputDef(i).apiName()) + " ";
  }
  UT_CHECK(outputs == "notCompared groups undecided skipped notes ");
}

} // namespace

int main()
{
  test_places();
  test_objects();
  test_states();
  test_inputs();
  test_long_answer();
  test_limit();
  test_site();
  test_catalog();
  return ut_test_end();
}
