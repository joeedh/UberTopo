/* shape/: a path of straight runs keeps its hash, every saved byte and its stations, however a graph makes it
 * (docs/plans/2026-12-25-terrain-and-road.md, stage 4). The numbers below were printed by the program as it was before
 * a path could have bends and a profile, and no change to those may change them.
 *
 *   test_shape_path_kept           compares
 *   test_shape_path_kept --print   prints them */

#include "support/shape_saved.h"
#include "support/shape_sweeps.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::Path;

namespace {

const PathPoints kOpen = {{"a", 0, 0, 0}, {"b", 20, 0, 2}, {"c", 20, 10, 2}, {"d", 33.3, 17.1, -4.7}};
const PathPoints kLoop = {{"a", 0, 0}, {"b", 12, 0}, {"c", 12, 8, 4}, {"d", 0, 8}};

/* The hash of a value, that of its saved form, and that of its stations with both spreads. */
struct Kept {
  std::string name, value, bytes, stations;
};

std::string text_of(Hash128 h)
{
  string out;
  append_hash(out, h);
  return out.c_str();
}

/* What curve.stations gives for the curve `from`: three outputs. */
void add_all_stations(DefMaker &d, const std::string &from)
{
  d.out("coll", add_path_stations(d, from, {{}, 3.7}));
  d.out("coll", add_path_stations(d, from, {{}, 4, false, false, 1.5}));
  d.out("coll", add_path_stations(d, from, {{}, 2.9, true}));
}

/* The output 0 is the path, and 1 to 3 are its stations. */
Kept kept(const char *name, PathBench &b)
{
  b.run_ok();
  const SavedForm form(shape::kCurveType, path_table());
  const std::string bytes = form.bytes(b.path(0));
  Hasher128 saved(ident::tag::TestOnly), stations(ident::tag::TestOnly);
  saved.str(bytes);
  for (int i = 1; i < 4; i++) {
    stations.h128(b.r.outputs[i].hash());
  }
  string why;
  UT_CHECK(form.read(bytes, why));
  return {name, text_of(form.hash(b.path(0))), text_of(saved.finish()), text_of(stations.finish())};
}
Kept made_by(const char *name, const std::function<std::string(DefMaker &)> &curve)
{
  DefMaker d(path_table(), "d1");
  const std::string from = curve(d);
  d.out("curve", from);
  add_all_stations(d, from);
  PathBench b({&d});
  return kept(name, b);
}

/* A path from a group, which gives its points other ids, in a group that is itself in a group. */
Kept from_groups(const char *name)
{
  DefMaker d(path_table(), "d1"), middle(path_table(), "d2"), root(path_table(), "d3");
  d.out("curve", add_path(d, kOpen));
  middle.out("curve", middle.group("d1", 1)[0]);
  const std::string from = root.group("d2", 1)[0];
  root.out("curve", from);
  add_all_stations(root, from);
  PathBench b({&d, &middle, &root});
  return kept(name, b);
}

/* A path that the state of a graph holds, saved and loaded: the third run reads what the second one wrote. */
Kept from_state(const char *name)
{
  DefMaker d(path_table(), "d1");
  const std::string first = add_path(d, kOpen), second = add_path(d, kLoop, true);
  const std::string read = d.add("feedback.read.curve", {{"initial", first}});
  d.add("feedback.write.curve", {{"pair", other_output(read, "pair")}, {"value", second}});
  d.out("curve", read);
  add_all_stations(d, read);
  PathBench b({&d});
  b.run_ok();
  State state;
  Error error;
  UT_CHECK(read_state(view(write_state(*b.table, b.state)), *b.table, b.limits, state, error));
  b.state = state;
  b.cache.clear();
  return kept(name, b);
}

/* The shape of a wall along a path, in the place of its stations. */
Kept swept(const char *name, const PathPoints &path, bool loop)
{
  DefMaker d(sweep_table(), "d1");
  const SectionPoints wall = {{"a", -0.2, 0}, {"b", 0.2, 0}, {"c", 0.2, 2}, {"d", -0.2, 2}};
  d.out("shape", add_sweep(d, {wall, path, true, loop}, "brick"));
  PartBench b(std::vector<const DefMaker *>{&d});
  b.run_ok();
  const SavedForm form(shape::kShapeType, sweep_table());
  Hasher128 saved(ident::tag::TestOnly);
  saved.str(form.bytes(b.shape(0)));
  return {name, text_of(form.hash(b.shape(0))), text_of(saved.finish()), ""};
}

std::vector<Kept> all()
{
  std::vector<Kept> out;
  out.push_back(made_by("open", [](DefMaker &d) { return add_path(d, kOpen); }));
  out.push_back(made_by("closed", [](DefMaker &d) { return add_path(d, kLoop, true); }));
  out.push_back(
      made_by("two points", [](DefMaker &d) { return add_path(d, {{"first", -1e6, 0.125}, {"last", -0.0, 7}}); }));
  out.push_back(made_by("a point before", [](DefMaker &d) {
    const std::string first =
        d.add("waypoint.add", {{"key", text_value("first")}, {"x", number(-5)}, {"z", number(1)}});
    return d.add("curve.polyline", {{"before", first}, {"points", waypoint_list(kOpen)}});
  }));
  out.push_back(made_by("behind a switch", [](DefMaker &d) {
    const std::string no = add_path(d, kOpen), yes = add_path(d, kLoop, true);
    return d.add("switch.curve", {{"choice", flag_value(true)}, {"no", no}, {"yes", yes}});
  }));
  out.push_back(from_groups("from groups"));
  out.push_back(from_state("from a state"));
  out.push_back(swept("a wall", kOpen, false));
  out.push_back(swept("a wall around", kLoop, true));
  return out;
}

/* From before the change. */
const Kept kWanted[] = {
    {"open", "3ee6f68aa90caf4b50b332545f9e8baa", "b1c5a2e32742340d178e214e7e5e15ec",
     "c5472a12814894d6ad0750bd3ca5df39"},
    {"closed", "b5574622f32342d158c137dc19a5ac48", "91b9d7431b99b4d95d7d6a2029da6dff",
     "96625a833e931e944824c7c28fb392dd"},
    {"two points", "7d96ffe0ef3d25824ed5c96becc482e7", "7c66b3ca24e53c180e1de466c642153a",
     "f37fcf9f04d3009460619a5018fbdf1d"},
    {"a point before", "6879afcd758aeb4d77719a92966e8a22", "c90babdeb28ca17cde5eed1d99baa265",
     "b04b6dc6c93b8d6855622e5340e5cb71"},
    {"behind a switch", "51876ce4dff10b5f48c33503cac550bf", "ad3968149bad65d7f868c482db514be7",
     "4061206884e12f64bebdb31253648154"},
    {"from groups", "2e3f012262c4cd55582ab28669212ca9", "ed958da12b6ea3c9909b867642321339",
     "c5472a12814894d6ad0750bd3ca5df39"},
    {"from a state", "51876ce4dff10b5f48c33503cac550bf", "ad3968149bad65d7f868c482db514be7",
     "66d1ffd7c357dcb3cae699fdfb948457"},
    {"a wall", "75a40138d495898028cb56ce05586cd7", "e586b5beae54cf453633bbf7b8798072", ""},
    {"a wall around", "9f451224586f0a127abce42c7012cc30", "985e0a42d34cec653168a13fa759b198", ""},
};

} // namespace

int main(int argc, char **argv)
{
  const std::vector<Kept> got = all();
  if (argc == 2 && !strcmp(argv[1], "--print")) {
    for (const Kept &k : got) {
      printf("    {\"%s\", \"%s\", \"%s\",\n     \"%s\"},\n", k.name.c_str(), k.value.c_str(), k.bytes.c_str(),
             k.stations.c_str());
    }
    return ut_test_end();
  }
  UT_CHECK(got.size() == std::size(kWanted));
  for (size_t i = 0; i < got.size() && i < std::size(kWanted); i++) {
    UT_CHECK(is_text(got[i].name, kWanted[i].name.c_str()) && is_text(got[i].value, kWanted[i].value.c_str()));
    UT_CHECK(is_text(got[i].bytes, kWanted[i].bytes.c_str()) && is_text(got[i].stations, kWanted[i].stations.c_str()));
  }
  return ut_test_end();
}
