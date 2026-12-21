// A bounded, hand-written mutation run over source/ubertopo/uv (W19, plan
// docs/plans/2026-12-08-uv-w19.md §4). litestl is not mutated.
//
//   node tools/uv/mutate.mjs [--build build/clang-cl-rel] [--only M01,M02] [--list (and check)]
//                            [--out FILE] [--skip-baseline] [--timeout S]
//
// For each mutant: the edit is journaled (the file's original bytes), applied
// (its text must occur exactly once), the build directory is rebuilt, and the
// short UV tests run:
//   ctest -LE long -R "uv|tess_overlay|dcc_serialize" -E compile_ -j2
// The mutant is "killed" if a test fails, "survived" if all pass, "invalid" if
// the build fails. The file is then restored and checked with git diff.
// A baseline run on clean code comes first (every test must pass), and the
// tree is rebuilt clean at the end. If a journal is left over from an
// interrupted run, it is restored before anything else.
// Run it with nothing else using the build directory.

import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const uvDir = path.join(root, 'source/ubertopo/uv');

// [id, file under uv/, original text, replacement, what it breaks]
const kMutants = [
  ['M01', 'param/accept.cc', 'else if (r.flipped) {', 'else if (false && r.flipped) {', 'acceptance ignores flips'],
  ['M02', 'param/accept.cc', 'if (o * orientation > 0) {', 'if (o * orientation >= 0) {', 'zero-area UV triangles are not counted as flipped'],
  ['M03', 'param/accept.cc', 'else if (truncated || m.self_cross || m.self_touch) {', 'else if (truncated || m.self_cross) {', 'acceptance allows boundary touches'],
  ['M04', 'param/accept.cc', '(m.stat[int(Metric::Angle)].p95 > opt.angle_p95 || m.stat[int(Metric::Area)].p95 > opt.area_p95)', '(m.stat[int(Metric::Area)].p95 > opt.area_p95)', 'the bound ignores angle distortion'],
  ['M05', 'param/accept.cc', 'else if (!r.converged) {', 'else if (false) {', 'acceptance ignores non-convergence'],
  ['M06', 'param/classes.cc', '? TriClass::Cap : TriClass::Needle', '? TriClass::Needle : TriClass::Cap', 'caps and needles swapped'],
  ['M07', 'param/classes.cc', 'if (!(a2 > 0.0) || a2 <= th.near_degenerate * (s.l1 * s.l1)) {', 'if (!(a2 > 0.0)) {', 'no near-degenerate class above zero area'],
  ['M08', 'seam_pipeline.cc', 'std::min(lg, max_rounds)', 'std::min(lg - 1, max_rounds)', 'one feedback round fewer'],
  ['M09', 'seam_pipeline.cc', 'fbm[int(c)] = uint8_t(round < r.limit &&', 'fbm[int(c)] = uint8_t(round <= r.limit &&', 'one feedback round more'],
  ['M10', 'param/chain.cc', 'if (s == 0 && (a.accept == AcceptCode::OverBound || a.accept == AcceptCode::Overlaps)) {', 'if (s == 0 && (a.accept == AcceptCode::OverBound)) {', 'step-1 overlaps are not sent to feedback'],
  ['M11', 'param/chain.cc', 'bad |= !finite_uv(p);', 'bad |= false;', 'the last resort never zeroes a non-finite face'],
  ['M12', 'param/chain.cc', 'if (!pending[int(c)] || skip23[int(c)] || !last || last->step == ChainStep::Requested ||', 'if (!pending[int(c)] || skip23[int(c)] || !last ||', 'feedback before step 4 also takes step-1-only rejections'],
  ['M13', 'chart/feedback.cc', 'score[int(s)] > score[int(w)]', 'score[int(s)] < score[int(w)]', 'the split starts at the best face, not the worst'],
  ['M14', 'chart/feedback.cc', 'if (an > bound.angle_p95 || ar > bound.area_p95) {', 'if (false) {', 'the worst area is only the worst face'],
  ['M15', 'chart/cut.cc', 'const uint32_t a = graph::farthest(dist, rank);', 'const uint32_t a = r;', 'the closed-chart cut starts at the root, not a far vertex'],
  ['M16', 'chart/auto.cc', 'cos_max_ = std::cos(ang);', 'cos_max_ = std::cos(ang * 0.5);', 'automatic charts join within half the angle'],
  ['M17', 'chart/merge.cc', 'if (cm.stat[int(Metric::Angle)].p95 > opt.angle_p95 || cm.stat[int(Metric::Area)].p95 > opt.area_p95) {', 'if (false) {', "merging ignores its own bound"],
  ['M18', 'chart/merge.cc', 'if (A.coplanar && B.coplanar && !coplanar) {', 'if (false) {', 'two planar charts may merge across a fold'],
  ['M19', 'pack/pack.cc', 'cx.pad = int32_t(std::ceil(padding));', 'cx.pad = int32_t(std::ceil(padding)) - 1;', 'one texel less padding'],
  ['M20', 'pack/raster.cc', 'const int32_t ihi = int32_t(std::ceil(xr + e)) - 1;', 'const int32_t ihi = int32_t(std::ceil(xr + e)) - 2;', 'coverage loses the last pixel of a run'],
  ['M21', 'api.cc', 'rep.chart_offset = any ? mx + 1 : 0;', 'rep.chart_offset = any ? mx : 0;', 'chart ids collide with ids outside the scope'],
  ['M22', 'api.cc', 'if (clear && all_in) {', 'if (all_in) {', 'Seams mode clears the layout seams too'],
  ['M23', 'api.cc', 'if (added[int(e)] || boundary) {', 'if (added[int(e)]) {', 'a partial unwrap leaves its scope boundary unseamed'],
  ['M24', 'param/linear.cc', 'if (a.vals[p] != 0.0) {', 'if (false) {', 'the scalar mode ignores u-v couplings'],
  ['M25', 'param/nonlinear.cc', 'so.convergence.grad_rel = defaults::kGradRel;', 'so.convergence.grad_rel = 1e-3;', 'the gradient test is far looser'],
  ['M26', 'param/abf.cc', 'retry < opt_.regularize_retries; retry++)', 'retry < 0; retry++)', "ABF++ never regularizes"],
  ['M27', 'param/tutte_sd.cc', 'if (opt.lscm_start) {', 'if (false) {', "Tutte+SD always starts from Tutte"],
  ['M28', 'metrics/overlap.cc', 'if (so != to && pred::orient2d(v, a, b) == 0 && same_side(v, a, b)) {', 'if (false) {', 'a vertex touching a segment is not a touch'],
  ['M29', 'metrics/metrics.cc', 'const double frac[3] = {0.5, 0.95, 0.99};', 'const double frac[3] = {0.5, 0.9, 0.99};', 'p95 is p90'],
  ['M30', 'param/guard.cc', 'if (std::binary_search(keys.data(), keys.data() + keys.size(), sorted(tv))) {', 'if (true) {', "the guard skips the judge set's own triangles"],
  ['M31', 'chart/merge.cc', 'if (A.flat && B.flat) {', 'if (false) {', 'flat charts merge into a stretched one'],
  ['M32', 'chart/merge.cc', 'L.flat = flat;', '', 'a merged chart keeps its old answer to whether it lies flat'],
  ['M33', 'chart/merge.cc', 'if (mr.work + R + uint64_t(fs.size()) > mr.budget) {', 'if (false) {', "the starting charts' solve can pass the merge budget"],
  ['M34', 'param/defaults.h', 'inline constexpr double kChartFlat = 0.02;', 'inline constexpr double kChartFlat = 0.2;', 'a chart stretched by 15% counts as flat'],
  ['M35', 'chart/merge.cc', 'bool any = false;', 'bool any = q.chart[int(c)].stat[kAngle].p95 <= 0.02 && q.chart[int(c)].stat[kArea].p95 <= 0.02; if (any) { return true; }', "a chart's p95 decides whether it lies flat, not its worst triangle"],
];

function arg(name, dflt) {
  const i = process.argv.indexOf(name);
  return i >= 0 ? process.argv[i + 1] : dflt;
}
const flag = (name) => process.argv.includes(name);

const build = path.resolve(root, arg('--build', 'build/clang-cl-rel'));
const only = arg('--only', '') ? new Set(arg('--only', '').split(',')) : null;
const out = arg('--out', path.join(build, 'mutate-results.txt'));
const journal = path.join(build, 'mutate-journal.json');
const timeout = arg('--timeout', '900');
const env = path.join(root, 'source/litestl/configureEnv.mjs');

function log(s) {
  console.log(s);
  fs.appendFileSync(out, s + '\n');
}

function restoreJournal() {
  if (!fs.existsSync(journal)) {
    return;
  }
  const j = JSON.parse(fs.readFileSync(journal, 'utf8'));
  fs.writeFileSync(j.file, Buffer.from(j.bytes, 'base64'));
  fs.unlinkSync(journal);
  const d = spawnSync('git', ['diff', '--quiet', '--', j.file], { cwd: root });
  if (d.status !== 0) {
    throw new Error(`restore of ${j.file} left a diff`);
  }
}

function sh(args, label) {
  const r = spawnSync('node', [env, ...args], { cwd: root, encoding: 'utf8', maxBuffer: 1 << 28 });
  return { ok: r.status === 0, text: (r.stdout || '') + (r.stderr || ''), label };
}

function buildTree() {
  return sh(['ninja', '-C', build, '-j4'], 'build');
}

function runTests() {
  const r = sh(['ctest', '--test-dir', build, '-LE', 'long', '-R', 'uv|tess_overlay|dcc_serialize', '-E', 'compile_',
    '-j2', '--timeout', timeout], 'ctest');
  const failed = [...r.text.matchAll(/^\s+\d+ - (\S+) \(([^)]+)\)/gm)].map((m) => `${m[1]} (${m[2]})`);
  const summary = (r.text.match(/\d+% tests passed.*$/m) || ['?'])[0];
  return { ok: r.ok, failed, summary };
}

if (flag('--list')) {
  let bad = 0;
  for (const [id, file, from, , what] of kMutants) {
    const n = fs.readFileSync(path.join(uvDir, file), 'utf8').split(from).length - 1;
    bad += n !== 1;
    console.log(`${id} ${file}: ${what}${n === 1 ? '' : ` (the text occurs ${n} times)`}`);
  }
  process.exit(bad ? 1 : 0);
}

restoreJournal();
if (spawnSync('git', ['diff', '--quiet', '--', uvDir], { cwd: root }).status !== 0) {
  console.error('source/ubertopo/uv has uncommitted changes; refusing to mutate it');
  process.exit(2);
}
fs.writeFileSync(out, `mutation run ${new Date().toISOString()}\n`);

if (!flag('--skip-baseline')) {
  const b = buildTree();
  const t = b.ok ? runTests() : null;
  if (!b.ok || !t.ok) {
    log(`baseline FAILED: ${b.ok ? t.failed.join(', ') : 'build'}`);
    process.exit(1);
  }
  log(`baseline: ${t.summary}`);
}

const tally = { killed: 0, survived: 0, invalid: 0 };
for (const [id, rel, from, to, what] of kMutants) {
  if (only && !only.has(id)) {
    continue;
  }
  const file = path.join(uvDir, rel);
  const bytes = fs.readFileSync(file);
  const text = bytes.toString('utf8');
  const n = text.split(from).length - 1;
  if (n !== 1) {
    log(`${id} SKIPPED: the text occurs ${n} times in ${rel}`);
    continue;
  }
  fs.writeFileSync(journal, JSON.stringify({ file, bytes: bytes.toString('base64') }));
  fs.writeFileSync(file, text.replace(from, to));
  const t0 = Date.now();
  let verdict, detail = '';
  try {
    const b = buildTree();
    if (!b.ok) {
      verdict = 'invalid';
      detail = (b.text.match(/error.*$/m) || [''])[0];
    }
    else {
      const t = runTests();
      verdict = t.ok ? 'survived' : 'killed';
      detail = t.ok ? t.summary : t.failed.join(', ');
    }
  }
  finally {
    restoreJournal();
  }
  tally[verdict]++;
  log(`${id} ${verdict.toUpperCase()} [${rel}: ${what}] ${Math.round((Date.now() - t0) / 1000)} s: ${detail}`);
}
log(`killed ${tally.killed}, survived ${tally.survived}, invalid ${tally.invalid}`);

// leave the tree clean: rebuild and check the baseline again
const b = buildTree();
const t = b.ok ? runTests() : null;
log(`after the run: build ${b.ok ? 'ok' : 'FAILED'}, ${t ? t.summary : ''}`);
