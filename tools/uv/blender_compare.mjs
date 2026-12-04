#!/usr/bin/env node
// Regenerates Blender's stored unwraps for uvlab (plan 2026-12-02-uv-generation
// §8.1, W7): exports the cases with ut_uvlab, unwraps them in headless Blender
// with tools/uv/blender_compare.py, and writes the results where uvlab reads
// them. The formats are in source/ubertopo/tests/uvlab/blender.h.
//
//   node tools/uv/blender_compare.mjs [--generated] [--blend] [--build DIR]
//        [--blender PATH] [--blend-dir DIR] [--cases LIST]
//
// --generated  every generated case of the default sweep, into the repository's
//              source/ubertopo/tests/data/uv/blender/ (points above
//              ut_uvlab's --blender-max-corners default are listed as skipped)
// --blend      the converted .blend meshes (--blend-dir, else
//              UBERTOPO_BLEND_DIR), into <blend dir>/blender/. The corpus is
//              private (OI-UV-1): that directory must not be inside a git work
//              tree, and the export of the meshes is deleted afterwards.
// With neither, both run (--blend only if a blend directory is known).
// --cases      passed to ut_uvlab (generated cases only), e.g. S1,P
//
// Each output directory's manifest.json and *.bin are replaced.

import { execFileSync } from 'node:child_process';
import { existsSync, mkdirSync, readdirSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');

function arg(name, fallback) {
  const i = process.argv.indexOf(name);
  return i >= 0 && i + 1 < process.argv.length ? process.argv[i + 1] : fallback;
}
const flag = (name) => process.argv.includes(name);

const build = resolve(arg('--build', join(root, 'build', 'clang-cl-rel')));
const blender = arg('--blender', process.env.BLENDER || 'C:/Program Files/Blender Foundation/Blender 5.3/blender.exe');
const blendDir = arg('--blend-dir', process.env.UBERTOPO_BLEND_DIR || '');
const cases = arg('--cases', '');
let doGenerated = flag('--generated');
let doBlend = flag('--blend');
if (!doGenerated && !doBlend) {
  doGenerated = true;
  doBlend = blendDir !== '';
  if (!doBlend) console.log('blender_compare: no blend directory (UBERTOPO_BLEND_DIR): only the generated cases');
}
if (doBlend && !blendDir) {
  console.error('blender_compare: --blend needs --blend-dir or UBERTOPO_BLEND_DIR');
  process.exit(2);
}

const exe = ['ut_uvlab.exe', 'ut_uvlab']
  .map((n) => join(build, 'source', 'ubertopo', 'tests', n))
  .find((p) => existsSync(p));
if (!exe) {
  console.error(`blender_compare: no ut_uvlab under ${build} (build the ut_uvlab target)`);
  process.exit(2);
}
if (!existsSync(blender)) {
  console.error(`blender_compare: no Blender at ${blender} (--blender or BLENDER)`);
  process.exit(2);
}

function insideGit(dir) {
  try {
    execFileSync('git', ['-C', dir, 'rev-parse', '--is-inside-work-tree'], { stdio: 'pipe' });
    return true;
  } catch {
    return false;
  }
}

// Empties @dir of what an earlier run wrote (manifest.json, export.json, *.bin).
function clean(dir) {
  mkdirSync(dir, { recursive: true });
  for (const f of readdirSync(dir)) {
    if (f === 'manifest.json' || f === 'export.json' || f.endsWith('.bin')) rmSync(join(dir, f));
  }
}

function run(name, uvlabArgs, out, { privateData }) {
  const exp = join(tmpdir(), 'ubertopo-blender-export', name);
  clean(exp);
  clean(out);
  console.log(`blender_compare: exporting ${name} cases to ${exp}`);
  execFileSync(exe, [`--export-blender=${exp}`, ...uvlabArgs], { stdio: 'inherit' });
  try {
    console.log(`blender_compare: unwrapping in ${blender}`);
    execFileSync(
      blender,
      ['--background', '--factory-startup', '--python', join(root, 'tools', 'uv', 'blender_compare.py'), '--',
        '--in', exp, '--out', out],
      { stdio: 'inherit' },
    );
  } finally {
    if (privateData) rmSync(exp, { recursive: true, force: true });
  }
}

if (doGenerated) {
  const out = join(root, 'source', 'ubertopo', 'tests', 'data', 'uv', 'blender');
  run('generated', cases ? [`--cases=${cases}`] : [], out, { privateData: false });
}
if (doBlend) {
  const out = join(resolve(blendDir), 'blender');
  mkdirSync(out, { recursive: true });
  if (insideGit(out)) {
    console.error(`blender_compare: refusing: ${out} is inside a git work tree, and the corpus is private`);
    process.exit(2);
  }
  run('blend', ['--cases=blend', `--blend-dir=${resolve(blendDir)}`, '--blender-max-corners=0'], out, {
    privateData: true,
  });
}
