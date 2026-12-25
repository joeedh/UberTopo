/* The proof graphs of docs/plans/2026-12-24-simple-building/proof.md in documents: a building, and a house with a
 * pitched roof. test_proc_building_proof runs the same graphs from tests/data/proc/building.* and house.*, without coredcc.
 *
 *   test_dcc_proc_building              all tests
 *   test_dcc_proc_building --write DIR  writes both graphs' texts, their values and their expected hashes */

#include "proc_building_proof.h"
#include "proc_proof_doc.h"

#include <cstring>

namespace {

void test_p1_building()
{
  ProofDoc d(building_recipe());
  check_p1(d, "building");
  const std::string first = test::proof_hashes(d.r);
  /* as someone uses the group */
  UT_CHECK(d.set(test::kStoreys, cd::PropValue::ofInt(4)) && d.run());
  UT_CHECK(d.set(test::kDoorCorner, cd::PropValue::ofString("d")) && d.run());
  UT_CHECK(d.set(test::kDetail, cd::PropValue::ofInt(0)) && d.run());
  UT_CHECK(is_text(test::classes_text(test::faces_of(d.r)), "4 floor 6 parapet 1 roof 24 wall"));
  UT_CHECK(d.undo() && d.undo() && d.undo() && d.run());
  UT_CHECK(d.r.stats.op_runs == 0 && test::proof_hashes(d.r) == first);
}

void test_p1_house()
{
  ProofDoc d(house_recipe());
  check_p1(d, "house");
  const std::string first = test::proof_hashes(d.r);
  for (const char *kind : {"hip", "shed"}) {
    UT_CHECK(d.set(test::kRoofKind, cd::PropValue::ofString(kind)) && d.run() && test::proof_hashes(d.r) != first);
  }
  UT_CHECK(d.undo() && d.undo() && d.run() && test::proof_hashes(d.r) == first);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--write")) {
    ProofDoc building(building_recipe()), house(house_recipe());
    write_proof(argv[2], "building", building);
    write_proof(argv[2], "house", house);
    return ut_test_end();
  }
  test_p1_building();
  test_p1_house();
  return ut_test_end();
}
