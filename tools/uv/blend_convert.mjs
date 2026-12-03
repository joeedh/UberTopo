#!/usr/bin/env node
// Converts meshes of the owner's private .blend corpus for uvlab and the
// blend-reader test (plan 2026-12-02-uv-generation OI-UV-1, W6).
//
//   node tools/uv/blend_convert.mjs --out DIR [--list FILE] [--corpus DIR] [--blendex PATH]
//
// The list (default DIR/corpus.txt) has one mesh per line: an id, the .blend
// file relative to the corpus, and the mesh name, separated by tabs ('#'
// starts a comment). For each, the script runs
//   blendex export mesh FILE MESH --buffer DIR/<id>.bin --compact > DIR/<id>.json
// and then writes DIR/manifest.json: each mesh's file, name, blendex's counts,
// its layouts with their pin and non-finite UV counts, and its seams. The
// blend-reader test checks tests/support/blend_mesh.h against these counts,
// which this script computes from the same export independently.
//
// The corpus is private and UberTopo is public: DIR must not be inside a git
// work tree, and nothing it holds may be committed anywhere.

import { execFileSync } from 'node:child_process';
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

function arg(name, fallback) {
  const i = process.argv.indexOf(name);
  return i >= 0 && i + 1 < process.argv.length ? process.argv[i + 1] : fallback;
}

const out = arg('--out');
if (!out) {
  console.error('usage: node tools/uv/blend_convert.mjs --out DIR [--list FILE] [--corpus DIR] [--blendex PATH]');
  process.exit(2);
}
const outDir = resolve(out);
const list = arg('--list', join(outDir, 'corpus.txt'));
const corpus = arg('--corpus', 'C:/blender/characters');
const blendex = arg('--blendex', 'C:/dev/blender-extractor/build/windows/src/blendex.exe');

mkdirSync(outDir, { recursive: true });
let inGit = true;
try {
  execFileSync('git', ['-C', outDir, 'rev-parse', '--is-inside-work-tree'], { stdio: 'pipe' });
} catch {
  inGit = false;
}
if (inGit) {
  console.error(`refusing: ${outDir} is inside a git work tree, and converted meshes must never be committed`);
  process.exit(2);
}

const entries = readFileSync(list, 'utf8')
  .split(/\r?\n/)
  .map((l) => l.replace(/#.*/, '').trim())
  .filter((l) => l.length)
  .map((l) => {
    const [id, file, mesh] = l.split('\t');
    if (!id || !file || !mesh || !/^[A-Za-z0-9_.-]+$/.test(id)) {
      throw new Error(`bad list line: ${l}`);
    }
    return { id, file, mesh };
  });

// A typed bulk envelope over the buffer stream, as a typed array.
function view(bin, env, Type, comps) {
  if (!env || !env.buffer) throw new Error('expected buffer mode');
  const n = env.n * comps;
  return new Type(bin.buffer, bin.byteOffset + env.buffer.offset, n);
}

const manifest = {
  format: 'ubertopo-uv-blend-1',
  note: 'Converted from private .blend files. Local only: never commit (plan OI-UV-1).',
  meshes: [],
};

for (const e of entries) {
  const src = join(corpus, e.file);
  const jsonPath = join(outDir, `${e.id}.json`);
  const binPath = join(outDir, `${e.id}.bin`);
  if (!existsSync(src)) throw new Error(`no such file: ${src}`);
  const text = execFileSync(blendex, ['export', 'mesh', src, e.mesh, '--buffer', binPath, '--compact'], {
    maxBuffer: 1 << 30,
  });
  writeFileSync(jsonPath, text);
  const doc = JSON.parse(text.toString('utf8'));
  const bin = new Uint8Array(readFileSync(binPath)); /* a copy at offset 0, so typed views align */
  if (doc.buffer.bytes !== bin.length) throw new Error(`${e.id}: buffer length mismatch`);
  const m = doc.meshes.find((x) => x.name === e.mesh);
  if (!m) throw new Error(`${e.id}: no mesh ${e.mesh}`);
  const attr = (name) => m.attributes.find((a) => a.name === name);

  const cornerEdges = view(bin, m.topology.corner_edges, Int32Array, 1);
  const used = new Uint8Array(m.counts.edges);
  for (const c of cornerEdges) used[c] = 1;
  let seams = 0;
  let seamsLoose = 0;
  const seam = attr('uv_seam');
  if (seam) {
    const s = view(bin, seam.data, Uint8Array, 1);
    for (let i = 0; i < s.length; i++) {
      if (s[i]) {
        seams++;
        if (!used[i]) seamsLoose++;
      }
    }
  }
  const layouts = m.uv_maps.names.map((name) => {
    const a = attr(name);
    const uv = view(bin, a.data, Float32Array, 2);
    let nonfinite = 0;
    for (let c = 0; c < uv.length; c += 2) {
      if (!Number.isFinite(uv[c]) || !Number.isFinite(uv[c + 1])) nonfinite++;
    }
    let pins = 0;
    const pn = attr(`.pn.${name}`);
    if (pn) for (const p of view(bin, pn.data, Uint8Array, 1)) pins += p ? 1 : 0;
    return { name, pins, nonfinite };
  });
  manifest.meshes.push({
    id: e.id,
    file: e.file,
    mesh: e.mesh,
    json: `${e.id}.json`,
    buffer: `${e.id}.bin`,
    blender: doc.blender,
    points: m.counts.points,
    edges: m.counts.edges,
    faces: m.counts.faces,
    corners: m.counts.corners,
    materials: m.materials.length,
    seams,
    seams_loose: seamsLoose,
    layouts,
    warnings: m.warnings.map((w) => w.code),
  });
  console.log(
    `${e.id}: ${e.file} / ${e.mesh}: ${m.counts.faces} faces, ${m.counts.corners} corners, ` +
      `${layouts.length} layouts (${layouts.map((l) => `${l.name}: ${l.pins} pins`).join(', ')}), ` +
      `${seams} seams (${seamsLoose} loose)`,
  );
}
writeFileSync(join(outDir, 'manifest.json'), JSON.stringify(manifest, null, 2) + '\n');
console.log(`wrote ${join(outDir, 'manifest.json')} (${manifest.meshes.length} meshes)`);
