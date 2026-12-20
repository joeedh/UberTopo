// Symbol scan for the shared test library (plan 2026-12-16-tests-on-a-shared-library,
// "It works" means). A static that a header defines inline gets one copy in
// every module that compiles it. This finds those copies: a data symbol that is
// defined in a test's own objects and also in the shared library's objects.
//
//   node tools/scan_shared_symbols.mjs <manifest.json> <llvm-nm> [allowlist]
//
// The manifest is written by CMake at generate time, one per config, beside the tests
// (ut_shared_manifest_<config>.json):
//   { "dll": [object paths], "tests": { "<test>": [object paths] } }
// The allowlist is tools/shared_symbols_allow.txt: one regular expression per
// line, matched against the mangled name; '#' starts a comment. Exit status is
// non-zero if any symbol is not allowed.

import fs from 'fs'
import Path from 'path'
import child_process from 'child_process'
import {fileURLToPath} from 'url'

const HERE = Path.dirname(fileURLToPath(import.meta.url))
const [manifestPath, nm, allowPath = Path.join(HERE, 'shared_symbols_allow.txt')] = process.argv.slice(2)
if (!manifestPath || !nm) {
  console.error('usage: node scan_shared_symbols.mjs <manifest.json> <llvm-nm> [allowlist]')
  process.exit(2)
}

const manifest = JSON.parse(fs.readFileSync(manifestPath, 'utf8'))
const allow = fs
  .readFileSync(allowPath, 'utf8')
  .split(/\r?\n/)
  .map((l) => l.replace(/#.*/, '').trim())
  .filter((l) => l)
  .map((l) => new RegExp(l))

// llvm-nm's type letters for data: initialised or uninitialised, read-only,
// common, weak object. Functions (T, t, W) and undefined (U) are not data.
const DATA = new Set(['D', 'd', 'B', 'b', 'R', 'r', 'C', 'c', 'V', 'v', 'G', 'g', 'S', 's'])

// The defined data symbols of a set of objects, in chunks (command-line length).
function definedData(objects) {
  const out = new Map() // symbol -> llvm-nm type letter
  const CHUNK = 200
  for (let i = 0; i < objects.length; i += CHUNK) {
    const r = child_process.spawnSync(nm, ['--defined-only', '--extern-only', ...objects.slice(i, i + CHUNK)], {
      encoding: 'utf8',
      maxBuffer: 1 << 30,
    })
    if (r.status !== 0) {
      console.error(`llvm-nm failed: ${r.stderr}`)
      process.exit(2)
    }
    for (const line of r.stdout.split(/\r?\n/)) {
      const m = /^[0-9a-fA-F]+ (\w) (.+)$/.exec(line)
      if (m && DATA.has(m[1])) {
        out.set(m[2], m[1])
      }
    }
  }
  return out
}

const dllData = definedData(manifest.dll)
console.log(`shared library: ${manifest.dll.length} objects, ${dllData.size} data symbols`)

const bad = new Map() // symbol -> tests that define their own copy
let allowed = 0
// A test left out of the build (EXCLUDE_FROM_ALL: push CI's UT_BUILD_FULL_TIER=OFF, see
// docs/building.md "Test tiers") has no objects to scan. It is skipped, not failed; a test
// that should have been built fails its own build first.
const skipped = []
for (const [test, objects] of Object.entries(manifest.tests)) {
  if (!objects.every((o) => fs.existsSync(o))) {
    skipped.push(test)
    continue
  }
  for (const [sym] of definedData(objects)) {
    if (!dllData.has(sym)) {
      continue
    }
    if (allow.some((re) => re.test(sym))) {
      allowed++
      continue
    }
    if (!bad.has(sym)) {
      bad.set(sym, [])
    }
    bad.get(sym).push(test)
  }
}

console.log(
  `${Object.keys(manifest.tests).length - skipped.length} tests, ${allowed} allowlisted duplicates` +
    (skipped.length ? `; ${skipped.length} not built, skipped (${skipped.join(', ')})` : '')
)
if (bad.size === 0) {
  console.log('symbol scan: clean')
  process.exit(0)
}
console.log(`symbol scan: ${bad.size} data symbols defined in both a test and the shared library:`)
for (const [sym, tests] of [...bad].sort()) {
  console.log(`  ${dllData.get(sym)} ${sym}  (${tests.length} tests: ${tests.slice(0, 3).join(', ')}${tests.length > 3 ? ', ...' : ''})`)
}
process.exit(1)
