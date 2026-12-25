/**
 * A pick into a complex, as a key (forgedcc plan 2026-12-22-script-geometry §3.4, "pick.ts").
 *
 * A complex's Spatial names a picked element by its row (UberTopo `dcc/complex_spatial.h`): a
 * vertex for domain Point (0), an edge for Edge (1), a face for Face (2). A row means something only
 * at the version the pick saw, so the key is read through a view that is current: a pick, then an
 * edit, then the key would name another element.
 */
import {StaleView} from './source.ts'
import type {Topology} from './topology.ts'

/* coredcc `scene/element_domain.h` */
/** The `domain` of a pick that names a vertex. */
export const DOMAIN_POINT = 0
/** The `domain` of a pick that names an edge. */
export const DOMAIN_EDGE = 1
/** The `domain` of a pick that names a face. */
export const DOMAIN_FACE = 2

/** What `keyOfPick` reads of a pick: `cdcc.pick`'s result has both. */
export interface PickedElement {
  domain: number
  element: number
}

/**
 * The key of the vertex, edge or face that `pick` names, read through `view`. The caller says that
 * the picked object's data is the view's complex; undefined for another domain, for the object's
 * bounds (element -1), or for a row the view doesn't hold live. Throws StaleView if the view isn't
 * current.
 */
export function keyOfPick(view: Topology, pick: PickedElement): string | undefined {
  const domain =
    pick.domain === DOMAIN_POINT ? 'vert' : pick.domain === DOMAIN_EDGE ? 'edge' : pick.domain === DOMAIN_FACE ? 'face' : undefined
  if (domain === undefined || !Number.isInteger(pick.element) || pick.element < 0) return undefined
  if (!view.isCurrent()) {
    throw new StaleView(`keyOfPick: the view is of version ${view.version}, and the complex has moved on`)
  }
  if (pick.element >= view.rows[domain] || !view.live(domain, pick.element)) return undefined
  return domain === 'vert'
    ? view.vert(pick.element).key()
    : domain === 'edge'
      ? view.edge(pick.element).key()
      : view.face(pick.element).key()
}
