/**
 * Compiles the example in docs/plugins.md with UberTopo's build handler, and runs it on a box
 * (image.cc). CMakeLists.txt here runs it with plain Node, which leaves the types out. coredcc
 * tests the builder and the loader themselves.
 */
import assert from 'node:assert/strict'
import {spawnSync} from 'node:child_process'
import {mkdirSync, readFileSync, writeFileSync} from 'node:fs'
import {join} from 'node:path'
import {test} from 'node:test'
import {pathToFileURL} from 'node:url'

import {addUbertopoBuildHandler} from '../../../dcc/ts/plugin_build.ts'

const {PLUGIN_BUILD = '', PLUGIN_DESCRIPTION = '', PLUGIN_HOST = '', PLUGIN_OUT = ''} = process.env
const {addPluginBuildHandler, buildPlugin, readBuildDescription} = await import(pathToFileURL(PLUGIN_BUILD).href)

test("the guide's example compiles, edits a box, and is undone", async () => {
  const guide = readFileSync(new URL('../../../../../docs/plugins.md', import.meta.url), 'utf8')
  const example = /```cpp\r?\n([^]*?)```/.exec(guide)?.[1]
  assert.ok(example)
  mkdirSync(PLUGIN_OUT, {recursive: true})
  const path = join(PLUGIN_OUT, 'mytools.cc')
  writeFileSync(path, example)

  addUbertopoBuildHandler(addPluginBuildHandler)
  const description = await readBuildDescription(PLUGIN_DESCRIPTION)
  const build = await buildPlugin(description, {path, folder: join(PLUGIN_OUT, 'kept'), id: 'mytools', kits: ['ubertopo']})
  assert.ok(build.ok, JSON.stringify(build.diagnostics, null, 1))
  assert.deepEqual(build.diagnostics, [])
  const run = spawnSync(PLUGIN_HOST, [build.dll], {encoding: 'utf8', timeout: 60000})
  assert.equal(run.status, 0, run.stdout + run.stderr)
})
