/* What stands where on the fenced site (docs/plans/2026-12-28-small-site/proof.md, F1 and F9 to F12): several sites are
 * made from data/proc/small_site.*, and the triangles that a host draws are compared. */

#include "support/site_checks.h"
#include "support/site_plans.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

bool print(const char *check, const Faults &faults)
{
  for (size_t i = 0; i < faults.size() && i < 8; i++) {
    printf("  %s: %s\n", check, faults[i].c_str());
  }
  if (faults.size() > 8) {
    printf("  %s: %d more\n", check, int(faults.size()) - 8);
  }
  return faults.empty();
}

void test_site(SiteBench &b, const NamedPlan &n)
{
  b.use_plan(n.plan);
  b.run_ok();
  SiteScene s(b);
  printf("%s: %d parts, %d trees, %d shrubs\n", n.name.c_str(), int(s.parts.size()), int(s.trees.size()),
         int(s.shrubs.size()));
  UT_CHECK(print("F1", same_ids(s)));
  UT_CHECK(print("joints", reports(b)));
  UT_CHECK(print("F9", uneven_places(b, n.plan)));
  UT_CHECK(print("F10", overlaps(s)));
  PlantRoom room;
  UT_CHECK(print("F10b", plants_too_close(s, &room)));
  std::map<std::string, Depths> depths;
  UT_CHECK(print("F11", badly_founded(s, &depths)));
  Gaps g;
  /* CLAUDENOTE */
  if (n.name == "as in the file") {
    for (double y = -6; y > -41; y -= 1) {
      printf("%5.1f", y);
      for (double x = 9.6; x < 14.5; x += 0.8) {
        printf(" %7.3f/%.3f", s.ground.at(x, y).z, s.ground.at(x, y).z - s.ground.at(12, y).z);
      }
      const DrawnGround dr(*s.table("drive")[0]);
      printf("  drive %.3f\n", dr.at(12.1, y).z);
    }
  }
  UT_CHECK(print("gaps", bad_gaps(s, n.plan, &g)));
  std::vector<double> gaps;
  UT_CHECK(print("F12", gate_gaps(s, n.plan.gate_angle == 0, &gaps)));
  printf("  least room beside crowns %.3f m, trunks %.3f m; at the gate", room.crown, room.trunk);
  for (const double gap : gaps) {
    printf(" %.3f", gap);
  }
  printf(" m\n  drive %.3f to %.3f m above the ground, fence %.3f to %.3f, gate from %.3f\n  depths:", g.drive_least,
         g.drive_most, g.fence_least, g.fence_most, g.gate_least);
  for (const auto &[table, d] : depths) {
    printf(" %s %.3f to %.3f;", table.c_str(), d.least, d.most);
  }
  printf("\n");
  int buildings = 0;
  for (const SitePlan::Place &p : n.plan.places) {
    buildings += p.storeys > 0;
  }
  UT_CHECK(int(s.table("buildings").size()) == buildings && s.table("arms").size() == n.plan.lamps.size() &&
           s.table("cameras").size() == n.plan.masts.size());
}

void test_sites()
{
  SiteBench b;
  for (const NamedPlan &n : all_plans()) {
    test_site(b, n);
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 4 && !strcmp(argv[1], "--triangles")) {
    /* Site number argv[2] as a file for pictures: 21 floats for each triangle, three times a place, the normal of the
     * triangle and the number of the material. It prints the names of the materials. */
    const std::vector<NamedPlan> plans = all_plans();
    SiteBench b;
    b.use_plan(plans.at(size_t(atoi(argv[2]))).plan);
    b.run_ok();
    const SiteScene s(b);
    std::vector<std::string> names;
    std::vector<float> out;
    const auto add = [&](const Piece &p) {
      for (const Triangle &t : p.triangles) {
        const std::string &m = p.materials[size_t(t.material)];
        size_t at = size_t(std::find(names.begin(), names.end(), m) - names.begin());
        if (at == names.size()) {
          names.push_back(m);
        }
        Vec n = cross(minus(t.v[1], t.v[0]), minus(t.v[2], t.v[0]));
        const double l = std::sqrt(dot(n, n));
        for (const Vec &v : t.v) {
          for (const double x : {v[0], v[1], v[2], n[0] / l, n[1] / l, n[2] / l, double(at)}) {
            out.push_back(float(x));
          }
        }
      }
    };
    add(s.ground.piece());
    for (const std::vector<Piece> *all : {&s.parts, &s.trees, &s.shrubs}) {
      for (const Piece &p : *all) {
        add(p);
      }
    }
    FILE *f = fopen(argv[3], "wb");
    UT_CHECK(f && fwrite(out.data(), sizeof(float), out.size(), f) == out.size());
    fclose(f);
    for (const std::string &name : names) {
      printf("%s%s", name.c_str(), &name == &names.back() ? "\n" : ",");
    }
    return ut_test_end();
  }
  test_sites();
  return ut_test_end();
}
