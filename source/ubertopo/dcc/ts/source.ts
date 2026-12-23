/**
 * Where a topology view's columns come from (forgedcc plan 2026-12-22-script-geometry §3.4): the
 * seam between the iterators and the storage. `DatapathSource` reads `ubertopo.Topology`'s members
 * through `cdcc.get`, as copies. A later zero-copy source would implement the same interface.
 */
import * as cdcc from 'coredcc-script'
import type {Context} from 'coredcc-script'

/** The complex the view was made of no longer exists, or a name now names another block. */
export class ViewGone extends Error {
  name = 'ViewGone'
}
/** The complex has changed since the view was made: make a new view. */
export class StaleView extends Error {
  name = 'StaleView'
}
/** A column is over one Bytes value's cap. */
export class ViewTooLarge extends Error {
  name = 'ViewTooLarge'
}

/** The domains whose rows a view holds. */
export type RowDomain = 'vert' | 'edge' | 'coedge' | 'loop' | 'face'

/** Each column of `ubertopo.Topology` (UberTopo `dcc/complex_views.h`): its rows and bytes a row. */
export const COLUMNS = {
  vertLive: ['vert', 1],
  vertEdge: ['vert', 4],
  vertPositions: ['vert', 24],
  vertIds: ['vert', 16],
  edgeLive: ['edge', 1],
  edgeVerts: ['edge', 8],
  edgeDisk: ['edge', 16],
  edgeCoedge: ['edge', 4],
  edgeIds: ['edge', 16],
  coedgeLive: ['coedge', 1],
  coedgeEdge: ['coedge', 4],
  coedgeVert: ['coedge', 4],
  coedgeLoop: ['coedge', 4],
  coedgeNext: ['coedge', 4],
  coedgePrev: ['coedge', 4],
  coedgeRadialNext: ['coedge', 4],
  coedgeRadialPrev: ['coedge', 4],
  coedgeFlags: ['coedge', 1],
  loopLive: ['loop', 1],
  loopCoedge: ['loop', 4],
  loopFace: ['loop', 4],
  loopNext: ['loop', 4],
  loopSize: ['loop', 4],
  loopIds: ['loop', 16],
  faceLive: ['face', 1],
  faceLoop: ['face', 4],
  faceOuterLoop: ['face', 4],
  faceRegion: ['face', 8],
  faceShell: ['face', 8],
  faceShellNext: ['face', 8],
  faceFlags: ['face', 1],
  faceIds: ['face', 16],
} as const satisfies Record<string, readonly [RowDomain, number]>

export type ColumnName = keyof typeof COLUMNS

/** The largest Bytes value coredcc holds (`props/value.h`, kBytesMaxSize). */
export const BYTES_CAP = 64 * 1024 * 1024

export interface TopologySource {
  /** The complex's version now: one call. Throws ViewGone if the complex no longer exists. */
  currentVersion(): number
  /** Rows of a domain now, dead rows included. */
  rows(domain: RowDomain): number
  /** One column now, as bytes. Throws ViewTooLarge over the cap, ViewGone if the complex is gone.
   * The caller checks the version first: the view does. */
  column(name: ColumnName): Uint8Array
}

/**
 * A source over the datapath: the complex `complexes["<name>"]` of the document's root.
 * - It keeps the block's Ref as it was when made, and each read first checks that the name still
 *   names that block: a deleted, renamed or replaced complex gives ViewGone, not another's data.
 * - `cap` is the size past which a column throws ViewTooLarge before it is read; tests lower it.
 */
export class DatapathSource implements TopologySource {
  readonly ctx: Context
  readonly name: string
  readonly cap: number
  readonly #path: string
  readonly #ref: string

  constructor(ctx: Context, name: string, opts: {cap?: number} = {}) {
    this.ctx = ctx
    this.name = name
    this.cap = opts.cap ?? BYTES_CAP
    this.#path = `complexes[${JSON.stringify(name)}]`
    const ref = this.#refNow()
    if (ref === undefined) throw new ViewGone(`no complex "${name}"`)
    this.#ref = ref
  }

  #refNow(): string | undefined {
    let v: unknown
    try {
      v = cdcc.get(this.ctx, this.#path)
    } catch {
      return undefined
    }
    return v instanceof cdcc.Ref ? v.text : undefined
  }
  #check() {
    if (this.#refNow() !== this.#ref) throw new ViewGone(`the complex "${this.name}" is gone`)
  }
  #get(member: string): cdcc.Value {
    return cdcc.get(this.ctx, `${this.#path}.topology.${member}`)
  }

  currentVersion(): number {
    this.#check()
    return Number(this.#get('version'))
  }
  rows(domain: RowDomain): number {
    this.#check()
    return Number(this.#get(`${domain}Rows`))
  }
  column(name: ColumnName): Uint8Array {
    const [domain, bytes] = COLUMNS[name]
    const size = this.rows(domain) * bytes
    if (size > this.cap) {
      throw new ViewTooLarge(`the column ${name} of "${this.name}" is ${size} bytes, over the cap of ${this.cap}`)
    }
    const v = this.#get(name)
    if (!(v instanceof Uint8Array)) {
      throw new ViewTooLarge(`the column ${name} of "${this.name}" can't be read (${size} bytes)`)
    }
    return v
  }
}
