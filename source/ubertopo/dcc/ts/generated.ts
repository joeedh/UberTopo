/** Settings of generated objects: the blocks `ubertopo.Generated`, which show what a procedural graph makes. */
import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'

/**
 * Chooses what the generated block named `block` shows when its graph fails. It is off for a new block, which then shows
 * nothing and only has its error.
 *
 * Switched on, the block shows what the failed node had made until then, which can make the cause of the error easier to
 * find. Triangles that belong to the fault have the material `fault`, and the last text in the block's member `warnings`
 * says what is shown.
 *
 * - It is a partial result and nothing to build on: the member `state` stays `Failed`, `error` stays the same, and no
 *   other node gets it.
 * - Not every node can show something. The member `partialAvailable` says whether there is something for the present
 *   error, also while this is off.
 * - It is saved with the document, and one undo step. The block shows the change after the next update of the generated
 *   blocks.
 */
export function setPartialResults(ctx: Context, block: string, on: boolean) {
  cdcc.set(ctx, `generated[${JSON.stringify(block)}].partialResults`, on)
}
