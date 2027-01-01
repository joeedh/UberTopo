# Numerics foundations: rationale and test design

Status: the litestl implementation is merged (litestl `master`, DEC-011). The API reference is
litestl `documentation/numerics.md`. This page keeps what that reference does not: why the
pieces are shaped as they are, what was rejected, and how they were tested. The source of the
decisions is DEC-002, DEC-003 and DEC-009 in [decisions.md](decisions.md).

## Scope

- In litestl: `Int128`/`Int256`, adaptive and exact predicates, `Hash128` with tuple encoding,
  Philox4x32-10 streams, deterministic chunked reduction.
- Not here: `CoordTraits`, the `Lattice` type and derived predicates (core-data-model 02, P2);
  the attribute system (P1); plane-based Boolean predicates (P5); N-API exposure.
- Deterministic exclusive scan and a standard-library-independent sort were deferred out of P0. They
  now exist in litestl (`util/task.h`, `util/sort.h`).

## Wide integers

- No division. Overflow checks are not offered on the operators: intermediates wrap by design, and
  only the final bound matters.
- The `_umul128` fast path was dropped. clang on windows-msvc defines `__SIZEOF_INT128__`, and cl.exe
  is not a supported toolchain. The portable 32-bit-halves path is always compiled, and
  `LITESTL_NO_INT128` forces it everywhere, as a PUBLIC define, so no ODR mismatch is possible.
- The struct layout never depends on which multiply path is compiled.

## Predicates: input domain

- The exact-domain bound comes from the degree k of each predicate's determinant and the
  mantissa width: every exact product component must stay at or above 2^-1022, so that results
  survive FTZ/DAZ set by other translation units. The bound m solves k(m + 52) <= 1022:

  | Predicate | Degree k | Bound m |
  |---|---|---|
  | orient2d | 2 | 459 |
  | orient3d | 3 | 288 |
  | incircle | 4 | 203 |
  | insphere | 5 | 152 |

- One documented bound follows: [2^-150, 2^200], or exactly 0. The `insphere` predicate is the one that sets this bound.
- The `float` overloads have no restriction. Float granularity is at least 2^-149, so even degree 5
  stays above 2^-745.
- Debug builds abort outside the domain. Release range checks stay on by default
  (`LITESTL_PRED_CHECK_RANGE`), because an out-of-range integer input wraps silently and gives a
  wrong sign.

## Predicates: stack and floating-point discipline

- A direct port of `insphereexact` needs about 180 KB of stack. The exact stage therefore uses heap
  scratch (`litestl::alloc`); it is rare, so the cost does not matter. Stages A to C stay on the stack.
- Compile flags are chosen by the frontend variant, not by the MSVC driver name. GNU-driver
  clang and gcc get `-ffp-contract=off -fno-fast-math -fno-associative-math
  -fno-unsafe-math-optimizations -fno-reciprocal-math`. clang-cl gets `/fp:precise`.
- Rejected: a canary built from a Dekker `two_product` residual. It cannot detect contraction.
- Kept: `fp_selftest()` runs two probes inside the predicate translation units. (1) With a =
  1 + 2^-30 and c = -(1 + 2^-29), a*b + c must be exactly 0; a fused multiply-add fails this. (2) A
  `two_sum(2^53, 1)` tail check catches reassociation. The probes only mean something in the
  `-march=x86-64-v3` configuration, which has FMA.
- Predicates build as their own libraries (`predicates`, and `predicates_stats` for tests only), so the
  strict flags apply to exactly those translation units.

## Predicates: where the double code came from

- The `double` predicates are a mechanical port of Shewchuk's public-domain `predicates.c`, made by a
  generator script (`math/predicates/generator/`). The plan had called for a free re-implementation.
  The port was chosen as lower risk. The generator also fixed two defects in the original: an
  out-of-bounds read in `fast_expansion_sum_zeroelim`, and a scratch-release rewrite that matched
  only one return form (see [debugging.md](debugging.md)).
- The generator asserts that it rewrote exactly one return per predicate.

## Predicates: integer budgets

- Inputs are limited to |x| <= 2^Bits, with Bits = 26 for UberTopo lattices.
- Accumulator widths follow Hadamard's bound on 27-bit differences: orient2d fits int64 (2^55, and
  this is the CDT hot path); orient3d needs 85 bits, incircle 113 bits, insphere 142 bits.

## Hashing

- SipHash-2-4 with 128-bit output was chosen because it is simple, keyed, has a streaming form, and
  the reference repository ships 128-bit vectors. The vector data is CC0.
- Accepted limitation: the key is public, so there is no adversarial collision resistance. That is
  acceptable for generated and persistent IDs.
- Permitted future change: P1 may add a faster content hash behind the same `Hasher128` interface,
  if measurements require it (DEC-009).
- The 1-byte type tag and mandatory domain tag make structural collisions impossible. For example,
  `u32(1), u32(2)` and `u64(2<<32|1)` encode differently.

## Random streams

- Philox4x32-10 was chosen over Squares (core-data-model 04 lists both). Philox is well studied and
  simple, and litestl pins the generator against the Random123 known-answer vectors.
- Counter layout is `{elem_lo32, elem_hi32, draw, block}`. Range rejection advances `block`, never
  `draw`, so it cannot reuse the bits of `draw + 1`.
- The key is `stream_key.lo ^ mixHash(stream_key.hi)`. The first version salted `ctr[3]` instead.
  That was replaced so `ctr[3]` stays a full block index while all 128 key bits still matter.
- Element folding: a 128-bit persistent ID folds to 64 bits. With about 2^30 elements in one stream
  there is a few-percent chance that some pair collides. Those two elements then share correlated
  draws. This is accepted.
- Rejected test: "stateless" as a test. A pure function is trivially stateless, so the test is
  replaced by pinned goldens for each draw method, including a rejection-heavy span of 2^31 + 1.

## Deterministic reduction

- `parallel_for` uses `min(worker_count, tasks)` bands, so band boundaries depend on the machine. Any
  per-band floating-point sum therefore varies with core count.
- Fix: chunk boundaries come from a caller constant, never from hardware. Chunk results are stored
  by index and left-folded on the calling thread.
- Nested calls from a pool worker run serially. That avoids waiting on work the pool cannot
  supply, and the result is unchanged because chunking does not depend on band count.
- `ScopedBandCount` is a thread-local test hook, not a global cap. A global cap would race between
  concurrent callers (Sculptcore). It is clamped to 12, because `task.h` has a fixed array of
  `LITESTL_WORKERS_COUNT` band tasks. Tests then reproduce large-machine band layouts on a 4-core CI
  machine.

## Test design

- Oracle: an independent arbitrary-precision signed integer (sign-magnitude, uint32 limbs). The
  predicates are checked against the Leibniz expansion of the homogeneous matrix on raw coordinates
  (3x3, 4x4, 5x5 lifted forms). That is a different formulation from the difference form the
  implementation uses.
- Coverage requirement: at least 10^4 hits per adaptive stage of every predicate, counted under
  `LITESTL_PRED_STATS`. Random inputs alone almost never reach stages B to D.
- Generator families that do reach stages B to D:
  - span family: power-of-two multiples of base vectors. Collinear points lift to a plane, so these
    give exact zeros with inexact differences, for all four predicates;
  - near-filter family: exact lattice configurations with 1 to 4096 ulp perturbations (reaches B);
  - rational parametrisations for co-circular and co-spherical sets, e.g. (1-t^2)/(1+t^2) and
    2t/(1+t^2), and inverse stereographic projection for spheres;
  - translation far from the origin by exactly representable offsets;
  - balanced signs: each of +1, -1 and 0 at least 20 % of the degenerate suite.
- Metamorphic checks: swapping two points flips the sign; even permutations preserve it.
- Kettner et al.'s "classroom examples" grid (orient2d near (0.5, 0.5) on a 256x256 ulp grid).
- Generators never perturb a zero coordinate. Doing so produces subnormals, which are outside the
  domain.
- Measured at `LITESTL_TEST_SCALE=1`: about 400k cases per predicate, each evaluated three times
  (direct, swapped, rotated), against about 2x10^6 planned. Stage D hit 130k to 240k times per
  predicate. Release runs in about 45 s. Debug with UBSan (gcc) takes about 10 min.
- The pinned digest of `test_determinism_digest` (`faa8caf7a78cea9f195969b9ce97109a` at the merge)
  must match in every configuration: clang Release, gcc Release, clang x86-64-v3 and clang
  `LITESTL_NO_INT128`. Pinned goldens (ID derivation, RNG, digest) are the determinism contract.
  Changing one needs a new DEC entry and a test update in the same commit, because it changes all
  procedural output.

## Pressure-test outcome (2026-11-17)

- A fresh-context review found 21 issues, 9 of them major. None forced a redesign. The changes that
  survived into the design are listed above: per-predicate domain, `fp_selftest` probes, per-stage
  coverage, thread-local band hook with negative control, global `LITESTL_NO_INT128`, type-tagged
  encoders, `f64_bits` versus `f64_canonical`, the RNG layout and key salt fix, and the pinned digest.
