/* Texts of procedural graphs that give the same results as before: buildings, power lines, barriers, ground with a road,
 * plants, a fenced site, three lines of masts with wires, a road with a crash barrier, a lake with a river, and a road
 * with a bridge and a culvert (docs/design/procedural-ir-text.md, "Old texts"). The texts are in data/proc/kept/. No
 * program writes that folder.
 *
 * Texts aren't migrated (PD-054). If an op of one gets a new version, the text is written again from the document of the
 * same name in data/proc/kept/documents/. If it can't be read for another reason, the code is wrong, and not the file.
 * Results may change (PD-052), but not by accident: if
 * the change is meant, put the new values into kKept and say why in the commit. A new text gets a new file and row.
 *
 *   test_proc_kept_texts             all tests
 *   test_proc_kept_texts --describe  prints the row of kKept for each file, for a new one */

#include "support/proc_tables_text.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

struct Kept {
  const char *name;
  /* Of the bytes of the two files. */
  const char *graph, *values;
  /* Of describe(), or of describe_tables(). */
  const char *result;
  /* The number of faces of each class, or what tables_text() says. */
  const char *classes;
  /* The run gives tables of placed parts, and not one placed building. */
  bool tables = false;
};
constexpr Kept kKept[] = {
    {"building-1", "7e58e54863569b9b706ebc9e403db09c", "e631306b56ed877c9faf4f330b78d4e7",
     "bb5f09e625f732ffaeefb110ee4e0052", "1 door 3 floor 6 parapet 156 reveal 1 roof 10 tall_window 18 wall 28 window"},
    {"house-1", "092ed84342e953d396ea8463d9575dcb", "eeba465cb9e66fd2b377988038a819fe",
     "f9ec0da5c3c2e735140033d3668a2589", "3 floor 2 gable 80 reveal 2 roof 8 wall 20 window"},
    {"power-line-1", "499b6a09f4658821792e58f78541368b", "15ad991f193686b90aaa64adedbb5027",
     "6bf090749c0d12acc509562f2aff5c89",
     "9 9(1) 9(1) 27(1) 24(20) 8(8)", true},
    {"barriers-1", "81a2c9f50a7f6a611e2fca88b9c8572b", "b05a0bd74815dd84e3f9bcc0a6913533",
     "e01f4b3178bc31c0e96728174ef9ca2e",
     "1(1) 39(1) 1(1) 4(1) 1(1)", true},
    {"joined-pole-1", "5f40f7cc089bf22d7d4872f62b62b03b", "fbe5b2a14fc8cdcb2fd0ecd5335a1424",
     "951ca2e09284f4e784d09dd5c5bbae69",
     "9 9(1) 24(20) 8(8)", true},
    {"terrain-road-1", "a484f8042e1308ef91e608738f528cf4", "6adf3de7733f3d10ca604ff756da0e1b",
     "171c4319f659f0433f19187884314088",
     "1(1) 38", true},
    {"stand-1", "8e374ae88e73109fcc359298790dc280", "b3df3006637c2ce0a480801e18c76570",
     "2f926146dccd636f2ff0a8d50ca7f72b",
     "1(1) 100(9) 1 3 26", true},
    {"hedge-1", "431c1c43e46b068cdd545b332cfeac97", "a0991bddd47de6030da67182ecfe3ffd",
     "bb7142a38b36feffb9cc7c6672dc84f2",
     "45(1) 5(1)", true},
    {"small-site-1", "a3b2563aea49ef8b94a81d97b9c5853f", "e2fc9ff58296b599537f852849137405",
     "9f40240bac7e5ebcb7eaa0d1debcf908",
     "1(1) [buildings 3(3) fence 1(1) fence posts 95(1) gate posts 2(1) gate leaves 2(1) "
     "drive 1(1)] [poles 13(1) arms 13(1)] 414(9) 18(9) "
     "[masts 4(1) pan units 4(1) cameras 4(1)]", true},
    {"small-site-parts-1", "82377aefc5a22108b47e46ab97fd42cb", "f07c2b5f4eaa1a3ed589769e413ce63d",
     "bef350d222e23bdb9263e77b20443d1a",
     "1(1) 4(4) 16 [bolts 2(1) flags 2(1) leaves 2(1) posts 2(1)] "
     "[bolts 6(1) flags 6(1) leaves 6(1) posts 6(1)] "
     "[bolts 12(1) flags 12(1) leaves 12(1) posts 12(1)]", true},
    {"mast-line-1", "2c6d51c0dedd9f3e9c5f7e4d2facfc01", "76462f7baa876a7ffbabe274c5bbbb35",
     "9b1e2544001b753c4947dd64b27016f4",
     "8 [poles 6(1) arms 6(1) insulators 12(1) wires 8(8) wires to the other kind 2(2)] "
     "[poles 2(1) arms 4(1) insulators 12(1) wires 6(3) wires to the other kind 2(2)] 2 4 12 12", true},
    {"mast-line-merged-1", "783cd1c795e091a21dfb0195383c6686", "1e219acc6567a0ea8f86ff4ed0957034",
     "474cf6dbc3f840230758195bba82a4b3",
     "8 [poles 6(1) arms 6(1) insulators 12(1)] [poles 2(1) arms 4(1) insulators 12(1)] [wires 18(15)] 6 24 11(3)", true},
    {"mast-line-one-1", "6e4da208775bb7d506c10e7e0e175e6a", "2570a9cb5a601eb03a0b9877f4e88254",
     "66f0dcb14651bd0b45aefae5e4b5dc33",
     "8 [poles 6(1) arms 6(1) insulators 12(1) tower poles 2(1) tower arms 4(1) tower insulators 12(1) "
     "wires 18(15)] 6", true},
    {"curved-street-1", "b091ed3ed400d3ccc29d1224c594bb45", "4f689c4df8ea01670c81ccad12cde663",
     "f2af79048449238f6debdcefeb1bdf18",
     "1(1) [tower 1(1) mast 1(1)] 1(1) [poles 25(1) heads 25(1)] 157(1) 0", true},
    {"curved-parts-1", "48e6df5a1b78a48a309a091eaaafec04", "5d81f12088bbf8adc78c482636498368",
     "20a7863fef819442a5f6cb355ee28e54",
     "[tower 1(1) balconies 10(1) lamps 12(1)] [terrace 1(1) lamps 6(1) downpipes 7(1) bollards 35(1)] [wall 1(1) posts 60(1) lamp 1(1)]", true},
    {"road-barrier-1", "985f383e06940d2de4ca56c59cca322e", "2675783d72d0d3ce6d0a88d738d483d0",
     "9c908cc3fa6b559b7df230b9d294040b", "1(1) 1(1) 81(1) 81", true},
    {"outline-house-1", "a2bd235d9b793202f8a5edff530649c1", "480c3109a49582922701952377477365",
     "b64110af2b82a0e8c5c10a0d7f94fa85", "1(1)", true},
    {"lake-and-river-1", "f37298c8eb8229c57934bba1156bcd0e", "83318afd3b1b27982fa172f20cf7fa0e",
     "f45923d3457838d8eaac4e9708861d66", "1(1) 1(1) 50(2) 1", true},
    {"bridge-and-culvert-1", "f2e7149d933e4f69697dd26da2f383b0", "3330277412a2edbce24db5144805b4de",
     "50388a27dcec3bce411953cf6a2f8876",
     "1(1) 1(1) 1(1) [deck 1(1) piers 1(1) left bar 1(1) left posts 9(1) right bar 1(1) right posts 9(1)] 2", true},
};

/* What is compared of a result, written by the tests alone, so that no format of a value is part of it. */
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
  explicit Now(const std::string &name, bool tables)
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
    result = text_hash(tables ? Tables(b.r).text() : describe(b.r));
    classes = tables ? tables_text(b.r) : classes_text(faces_of(b.r));
  }
};

void test_kept()
{
  for (const Kept &want : kKept) {
    const Now now(want.name, want.tables);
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
      const Now now(kept.name, kept.tables);
      printf("    {\"%s\", \"%s\", \"%s\",\n     \"%s\",\n     \"%s\"%s},\n", kept.name, now.graph.c_str(),
             now.values.c_str(), now.result.c_str(), now.classes.c_str(), kept.tables ? ", true" : "");
    }
    return ut_test_end();
  }
  test_kept();
  return ut_test_end();
}
