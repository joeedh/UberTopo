/* implicit/mesh and shape/implicit: random graphs give a body that passes the full check, or an error. At most one in
 * 100 is an error of the repair, and 2 more since a sample can have more of them by chance (plan
 * 2026-12-30-implicit-mesher).
 *
 *   test_implicit_random                 3000 graphs (5 minutes)
 *   test_implicit_random --sample N I    each Nth, beginning with graph I
 *   test_implicit_random --only N        graph N alone, with what became of it */

#include <cstdlib>
#include <cstring>

#include "litestl/tests/test_harness.h"
#include "support/implicit_body.h"
#include "support/implicit_random.h"

using namespace implicit_test;
using namespace ubertopo;
using Kind = implicit::MeshFault::Kind;

test_init;

namespace {

/** Counts what became of the graphs. */
struct Tally {
  int bodies = 0, faults[int(Kind::nothing_left) + 1] = {};
  int64_t faces = 0, repairs = 0, dropped = 0, with_small = 0, ended_early = 0;
};

bool is_of_repair(Kind kind)
{
  return kind == Kind::cant_be_repaired || kind == Kind::solid_in_solid || kind == Kind::hollow_in_hollow ||
         kind == Kind::hollow_in_nothing;
}

/** False if something is wrong with the result. */
bool run(int number, bool loud, Tally &tally)
{
  Random r(uint64_t(number) * 7919 + 1);
  const Formula formula = random_formula(r, 4 + int(r.below(30)));
  MeshOptions options = options_for(r.between(1, 2.5), r.between(0.06, 0.2));
  /* Between 7 and 1600 steps in a cell. Large cells are nearly without rounding, and small ones need the repair. */
  options.meters_per_unit = r.magnitude(-1.8, 0);
  options.threads = 1 + number % 4;
  MadeBody made;
  make_body(formula, options, made);
  if (loud || is_of_repair(made.fault.mesh.kind)) {
    const double *at = made.fault.mesh.at;
    printf("graph %d, %.3f units in a cell of %.1f steps: %s, %lld at %g %g %g\n", number, options.cell,
           options.cell * options.meters_per_unit * 8192, made.ok ? "ok" : made.message().c_str(),
           (long long)made.fault.mesh.count, at[0], at[1], at[2]);
  }
  tally.faults[int(made.fault.mesh.kind)]++;
  tally.with_small += made.report.small_places.count > 0;
  tally.ended_early += !made.report.small_places.searched_all;
  if (!made.ok) {
    return bool(made.fault.mesh);
  }
  tally.bodies++;
  tally.repairs += made.report.repairs;
  tally.dropped += made.report.dropped_pieces;
  const Contents c(made.body);
  tally.faces += int64_t(c.parts.faces.size());
  if (number % 7 == 0) {
    options.threads = options.threads % 4 + 1;
    MadeBody again;
    make_body(formula, options, again);
    if (!again.ok || !(content_hash(made.body) == content_hash(again.body))) {
      return false;
    }
  }
  bool good = c.bad_sides == 0 && c.open_faces > 0;
  for (const Space &space : c.spaces) {
    good = good && space.faces > 3 && (!space.solid || space.volume > 0);
  }
  return good;
}

} // namespace

int main(int argc, char **argv)
{
  int first = 0, every = 1, end = 3000;
  if (argc > 3 && !strcmp(argv[1], "--sample")) {
    every = atoi(argv[2]);
    first = atoi(argv[3]);
  }
  else if (argc > 2 && !strcmp(argv[1], "--only")) {
    first = atoi(argv[2]);
    end = first + 1;
  }
  const bool one = end == first + 1;
  const size_t baseline = litestl::alloc::getMemorySize();
  Tally tally;
  litestl::test::FailureLog log("random graphs");
  for (int i = first; i < end; i += every) {
    log.count_case();
    log.check(run(i, one, tally), [&] { fprintf(stderr, "graph %d", i); });
  }
  test_assert(log.finish());
  printf("%d bodies with %lld faces, %lld repairs, %lld dropped pieces, %lld with small places, %lld searches ended early\n",
         tally.bodies, (long long)tally.faces, (long long)tally.repairs, (long long)tally.dropped,
         (long long)tally.with_small, (long long)tally.ended_early);
  int repair = 0;
  for (int kind = 1; kind <= int(Kind::nothing_left); kind++) {
    const implicit::MeshFault fault{Kind(kind)};
    if (tally.faults[kind]) {
      printf("%d: %s\n", tally.faults[kind], fault.message());
    }
    repair += is_of_repair(Kind(kind)) ? tally.faults[kind] : 0;
  }
  /* 4 of 900 graphs (samples 5 0 and 10 1), of which 676 give a body. Sample 10 0 has 3 of them. */
  test_assert(repair * 100 <= tally.bodies + repair + 200 || one);
  test_assert(tally.bodies * 2 > (end - first) / every || one);
  test_assert(litestl::alloc::getMemorySize() == baseline);
  return test_end();
}
