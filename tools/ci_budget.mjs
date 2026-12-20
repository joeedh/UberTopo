// The CI test budget report (docs/building.md "Test tiers"): reads the JUnit file ctest writes
// (the test presets' outputJUnitFile) and prints ctest's wall time and the slowest tests.
//
//   node tools/ci_budget.mjs <ctest-junit.xml> [--budget <seconds>] [--title <text>]
//
// Over the budget it prints a GitHub ::warning:: annotation. It never fails: runners are
// noisy, so a hard limit would make CI flaky. Under GitHub Actions the report also goes to
// the job summary ($GITHUB_STEP_SUMMARY). The exit status is non-zero only when the file
// can't be read.

import fs from 'fs'

const args = process.argv.slice(2)
let file = null
let budget = 240
let title = ''
for (let i = 0; i < args.length; i++) {
  if (args[i] === '--budget') {
    budget = Number(args[++i])
  } else if (args[i] === '--title') {
    title = args[++i]
  } else {
    file = args[i]
  }
}
if (!file) {
  console.error('usage: node tools/ci_budget.mjs <ctest-junit.xml> [--budget <seconds>] [--title <text>]')
  process.exit(2)
}

let xml
try {
  xml = fs.readFileSync(file, 'utf8')
} catch (e) {
  console.error(`ci_budget: can't read ${file}: ${e.message}`)
  process.exit(1)
}

const unescape = (s) =>
  s.replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&quot;/g, '"').replace(/&apos;/g, "'").replace(/&amp;/g, '&')

// ctest's suite time is its "Total Test time (real)", truncated to whole seconds.
const suite = /<testsuite\b[^>]*?\btime="([0-9.]+)"/.exec(xml)
const total = suite ? Number(suite[1]) : NaN
const tests = []
for (const m of xml.matchAll(/<testcase\b[^>]*>/g)) {
  const name = /\bname="([^"]*)"/.exec(m[0])
  const time = /\btime="([0-9.eE+-]+)"/.exec(m[0])
  const status = /\bstatus="([^"]*)"/.exec(m[0])
  if (name && time) {
    tests.push({name: unescape(name[1]), time: Number(time[1]), status: status ? status[1] : ''})
  }
}
tests.sort((a, b) => b.time - a.time)
const sum = tests.reduce((s, t) => s + t.time, 0)
const top = tests.slice(0, 10)

const head = `${title ? title + ': ' : ''}ctest wall time ${total} s (budget ${budget} s); ${tests.length} tests, ${sum.toFixed(0)} s summed`
console.log(head)
for (const t of top) {
  console.log(`  ${t.time.toFixed(1).padStart(7)} s  ${t.name}${t.status && t.status !== 'run' ? ` (${t.status})` : ''}`)
}
if (total > budget) {
  console.log(
    `::warning title=CI test budget::${title ? title + ': ' : ''}ctest took ${total} s, over the ${budget} s budget. ` +
      `Label the slowest tests long or san_slow (docs/building.md, "Test tiers").`
  )
}

if (process.env.GITHUB_STEP_SUMMARY) {
  const rows = top.map((t) => `| \`${t.name}\` | ${t.time.toFixed(1)} |`).join('\n')
  fs.appendFileSync(
    process.env.GITHUB_STEP_SUMMARY,
    `### ${head}\n\n${total > budget ? '**Over budget.**\n\n' : ''}| Slowest tests | s |\n|---|---|\n${rows}\n\n`
  )
}
