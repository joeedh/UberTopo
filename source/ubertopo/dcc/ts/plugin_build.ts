/**
 * What a C++ plugin that uses UberTopo needs from the kit `ubertopo` when coredcc compiles it
 * (docs/plugins.md). The process that calls coredcc's buildPlugin registers it once:
 *
 *     import {addPluginBuildHandler, buildPlugin} from '.../coredcc/bind/ts/plugin_build/index.ts'
 *     import {addUbertopoBuildHandler} from '.../ubertopo/dcc/ts/plugin_build.ts'
 *     addUbertopoBuildHandler(addPluginBuildHandler)
 *
 * An entry point of its own: index.ts is for scripts, which run where coredcc is loaded, and a
 * plugin may be compiled in a process that never loads it. This file imports nothing, so plain
 * Node runs it, and it is the host that knows where its coredcc is.
 */

/** The part of coredcc's PluginBuildHandler that UberTopo uses. */
export interface UbertopoBuildHandler {
  /** Headers for the precompiled header. */
  headers: string[]
}

/**
 * The host's flags have the include folders already, and its image the libraries. complex_ops.h
 * brings what an operator needs: EditCommand and EditSession, the inputs that name elements,
 * Editor, and the operators in ops/. Any other header of UberTopo's can be included in the plugin
 * itself, which makes only that plugin slower to compile.
 */
export const ubertopoBuildHandler: UbertopoBuildHandler = {
  headers: ['ubertopo/dcc/complex_ops.h'],
}

/** Registers the handler through coredcc's `addPluginBuildHandler`. Returns the function that
 * takes it back. */
export function addUbertopoBuildHandler(
  addPluginBuildHandler: (kit: string, handler: UbertopoBuildHandler) => () => void
): () => void {
  return addPluginBuildHandler('ubertopo', ubertopoBuildHandler)
}
