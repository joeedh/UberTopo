/* The promise of PD-017: later versions still read these texts of procedural graphs, and get the same buildings
 * (docs/design/procedural-ir-text.md, "Old texts"). The texts are in data/proc/kept/. No program writes that folder.
 *
 * If this test fails, the reader or an op is wrong, and not the files. A change that needs another text gets another
 * file and another row in kKept, and the rows that are there stay.
 *
 *   test_proc_kept_texts             all tests
 *   test_proc_kept_texts --describe  prints the row of kKept for each file, for a new one */

#include "support/proc_building_proof.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

struct Kept {
  const char *name;
  /* Of the bytes of the two files. */
  const char *graph, *values;
  /* Of describe(). */
  const char *result;
  const char *classes;
};
constexpr Kept kKept[] = {
    {"building-1", "7e58e54863569b9b706ebc9e403db09c", "e631306b56ed877c9faf4f330b78d4e7",
     "bb5f09e625f732ffaeefb110ee4e0052",
     "1 door 3 floor 6 parapet 156 reveal 1 roof 10 tall_window 18 wall 28 window"},
    {"house-1", "092ed84342e953d396ea8463d9575dcb", "eeba465cb9e66fd2b377988038a819fe",
     "f9ec0da5c3c2e735140033d3668a2589",
     "3 floor 2 gable 80 reveal 2 roof 8 wall 20 window"},};

std::string text_hash(const std::string &text)
{
  return hash_text(ident::derive(ident::tag::TestOnly, std::string_view(text)));
}

/* Everything that the promise is about, written by this test alone, so that no format of a value is part of it. */
std::string describe(const RunResult &r)
{
  string out;
  const auto point = [&](const Point3 &p) {
    for (const int64_t v : p) {
      append(out, " ");
      append_int(out, v);
    }
  };
  const auto id = [&](const char *what, const PersistentId &v) {
    append(out, what);
    append_hash(out, v);
  };
  const Placements items = placed_building(r);
  id("placed ", items.id(0));
  const FrameMatrix m = items.matrix(0);
  constexpr double kOwn[4][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  for (const auto &own : kOwn) {
    double world[3];
    m.point(own, world);
    for (const double v : world) {
      append(out, " ");
      append_float(out, v);
    }
  }
  for (const auto &[face_id, face] : faces_of(r)) {
    id("\nface ", face_id);
    id(" draw ", face.draw_key);
    id(" front ", face.space[0]);
    id(" back ", face.space[1]);
    append(out, " ");
    append_quoted(out, face.name);
    append(out, " ");
    append_quoted(out, face.material);
    append(out, " ");
    append_float(out, face.thickness);
    for (const std::vector<Point3> &loop : face.loops) {
      append(out, " |");
      for (const Point3 &p : loop) {
        point(p);
      }
    }
  }
  append(out, "\n");
  return out.c_str();
}

/* What the files of @p name give now. */
struct Now {
  std::string graph, values, result, classes;
  explicit Now(const std::string &name)
  {
    const std::string graph_text = read_file("kept/" + name + ".graph.txt");
    const std::string values_text = read_file("kept/" + name + ".values.txt");
    graph = text_hash(graph_text);
    values = text_hash(values_text);
    Bench b;
    b.table = &product_table();
    b.options.tier = RunTier::Strict;
    b.use(graph_text);
    Error error;
    if (!read_values(values_text, b.program, *b.table, b.layout, hash_graph_text(graph_text), Limits(), b.values,
                     error))
    {
      fprintf(stderr, "%s: %s\n", name.c_str(), error.describe().c_str());
      UT_CHECK(false);
      return;
    }
    b.run_ok();
    result = text_hash(describe(b.r));
    classes = classes_text(faces_of(b.r));
  }
};

void test_kept()
{
  for (const Kept &want : kKept) {
    const Now now(want.name);
    if (now.graph != want.graph || now.values != want.values) {
      fprintf(stderr,
              "the files data/proc/kept/%s.* were changed. Later versions have to read them as they are: put them "
              "back, and add another file for what is new\n",
              want.name);
      UT_CHECK(false);
      continue;
    }
    UT_CHECK(is_text(now.classes, want.classes));
    UT_CHECK(is_text(now.result, want.result));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--describe")) {
    for (const Kept &kept : kKept) {
      const Now now(kept.name);
      printf("    {\"%s\", \"%s\", \"%s\",\n     \"%s\",\n     \"%s\"},\n", kept.name, now.graph.c_str(),
             now.values.c_str(), now.result.c_str(), now.classes.c_str());
    }
    return ut_test_end();
  }
  test_kept();
  return ut_test_end();
}
