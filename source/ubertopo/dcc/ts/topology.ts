/**
 * A complex's topology at one version, walked in TS (forgedcc plan 2026-12-22-script-geometry §3.4).
 *
 * - `Topology.open(source)` reads the version and the row counts. Columns load on first use: each
 *   load first checks that the complex is still at the view's version, and throws StaleView if not.
 *   Columns already loaded stay usable, as the view is a copy.
 * - Handles (`FaceView`, `LoopView`, `VertView`, `EdgeView`, `CoedgeView`) hold the view and a row.
 *   Rows mean nothing outside the view: name elements by key (`key()`) to keep them past an edit.
 * - The walks are UberTopo's (`topo/complex.h`): a face's loops (the outer loop first), a loop's
 *   coedges in order, an edge's coedges in radial order, a vertex's edges in disk order.
 */
import {keyAt} from './keys.ts'
import {COLUMNS, StaleView, type ColumnName, type RowDomain, type TopologySource} from './source.ts'

const NONE = 0xffffffff
const SENSE = 1

type U32 = Uint32Array

/** A column as numbers: one a row, or `width` a row. */
function u32(bytes: Uint8Array): U32 {
  if (bytes.byteOffset % 4 === 0) return new Uint32Array(bytes.buffer, bytes.byteOffset, bytes.length / 4)
  return new Uint32Array(bytes.slice().buffer)
}

/**
 * The vertices, edges and faces of a complex as they were when it was opened: a copy, which later edits don't change. Walk it
 * with `faces()`, `edges()` and `verts()`, and get another one after an edit. Keep an element past an edit by its `key()`, never by its row.
 */
export class Topology {
  readonly source: TopologySource
  readonly version: number
  readonly rows: Readonly<Record<RowDomain, number>>
  readonly #bytes = new Map<ColumnName, Uint8Array>()
  readonly #words = new Map<ColumnName, U32>()
  #positions?: Float64Array

  private constructor(source: TopologySource, version: number, rows: Record<RowDomain, number>) {
    this.source = source
    this.version = version
    this.rows = Object.freeze(rows)
  }

  /** A view of the complex as it is now. */
  static open(source: TopologySource): Topology {
    const version = source.currentVersion()
    const rows = {} as Record<RowDomain, number>
    for (const d of ['vert', 'edge', 'coedge', 'loop', 'face'] as const) rows[d] = source.rows(d)
    return new Topology(source, version, rows)
  }

  /** Whether the complex is still at this view's version: one call. */
  isCurrent(): boolean {
    return this.source.currentVersion() === this.version
  }

  /** A column's bytes, loaded once. */
  bytes(name: ColumnName): Uint8Array {
    let b = this.#bytes.get(name)
    if (b === undefined) {
      const now = this.source.currentVersion()
      if (now !== this.version) {
        throw new StaleView(`the complex moved on: version ${now}, the view is of ${this.version} (loading ${name})`)
      }
      b = this.source.column(name)
      const want = this.rows[COLUMNS[name][0]] * COLUMNS[name][1]
      if (b.length !== want) throw new Error(`the column ${name} has ${b.length} bytes, not ${want}`)
      this.#bytes.set(name, b)
    }
    return b
  }
  /** A link or count column as `uint32`s. */
  words(name: ColumnName): U32 {
    let w = this.#words.get(name)
    if (w === undefined) {
      w = u32(this.bytes(name))
      this.#words.set(name, w)
    }
    return w
  }
  /** Every vertex's position, 3 a row, relative to the complex's origin. */
  positions(): Float64Array {
    if (this.#positions === undefined) {
      const b = this.bytes('vertPositions')
      this.#positions =
        b.byteOffset % 8 === 0 ? new Float64Array(b.buffer, b.byteOffset, b.length / 8) : new Float64Array(b.slice().buffer)
    }
    return this.#positions
  }
  /** Whether a row holds an element: rows of removed ones stay empty until they are used again. */
  live(domain: RowDomain, row: number): boolean {
    return this.bytes(`${domain}Live` as ColumnName)[row] === 1
  }

  *#liveRows(domain: RowDomain): Generator<number> {
    const live = this.bytes(`${domain}Live` as ColumnName)
    for (let r = 0; r < live.length; r++) if (live[r] === 1) yield r
  }
  /** Every face. */
  *faces(): Generator<FaceView> {
    for (const r of this.#liveRows('face')) yield new FaceView(this, r)
  }
  /** Every vertex, also those that no edge uses. */
  *verts(): Generator<VertView> {
    for (const r of this.#liveRows('vert')) yield new VertView(this, r)
  }
  /** Every edge. */
  *edges(): Generator<EdgeView> {
    for (const r of this.#liveRows('edge')) yield new EdgeView(this, r)
  }
  /** How many live elements a domain has. */
  count(domain: RowDomain): number {
    let n = 0
    for (const b of this.bytes(`${domain}Live` as ColumnName)) n += b === 1 ? 1 : 0
    return n
  }

  /* ---- for the handles ---- */
  /** @internal */
  vert(row: number): VertView {
    return new VertView(this, row)
  }
  /** @internal */
  edge(row: number): EdgeView {
    return new EdgeView(this, row)
  }
  /** @internal */
  coedge(row: number): CoedgeView {
    return new CoedgeView(this, row)
  }
  /** @internal */
  loop(row: number): LoopView {
    return new LoopView(this, row)
  }
  /** @internal */
  face(row: number): FaceView {
    return new FaceView(this, row)
  }
  /** @internal: the cycle guard of a domain, as complex.h's. */
  guard(domain: RowDomain): number {
    return this.rows[domain] + 1
  }
}

/** A walk that didn't close within the domain's rows: a corrupt view. */
function broken(what: string): never {
  throw new Error(`the view's ${what} cycle doesn't close`)
}

/**
 * One use of an edge by a loop of a face, running the way the loop does. An edge between two faces has two, which run opposite
 * ways if both faces look out of the same solid.
 */
export class CoedgeView {
  /** @internal */
  constructor(readonly view: Topology, readonly row: number) {}
  /** Whether it runs along its edge, from the edge's first vertex to its second. */
  get sense(): boolean {
    return (this.view.bytes('coedgeFlags')[this.row] & SENSE) !== 0
  }
  edge(): EdgeView {
    return this.view.edge(this.view.words('coedgeEdge')[this.row])
  }
  /** Its start vertex, the corner it leaves. */
  vert(): VertView {
    return this.view.vert(this.view.words('coedgeVert')[this.row])
  }
  /** Its end vertex, the next corner of its loop. */
  endVert(): VertView {
    const e = this.view.words('coedgeEdge')[this.row]
    return this.view.vert(this.view.words('edgeVerts')[2 * e + (this.sense ? 1 : 0)])
  }
  loop(): LoopView {
    return this.view.loop(this.view.words('coedgeLoop')[this.row])
  }
  face(): FaceView {
    return this.loop().face()
  }
  next(): CoedgeView {
    return this.view.coedge(this.view.words('coedgeNext')[this.row])
  }
  prev(): CoedgeView {
    return this.view.coedge(this.view.words('coedgePrev')[this.row])
  }
  radialNext(): CoedgeView {
    return this.view.coedge(this.view.words('coedgeRadialNext')[this.row])
  }
  radialPrev(): CoedgeView {
    return this.view.coedge(this.view.words('coedgeRadialPrev')[this.row])
  }
}

/** A closed outline of a face: its outer one, or that of a hole in it. */
export class LoopView {
  /** @internal */
  constructor(readonly view: Topology, readonly row: number) {}
  get size(): number {
    return this.view.words('loopSize')[this.row]
  }
  /** Whether it is its face's outer loop. */
  get isOuter(): boolean {
    return this.view.words('faceOuterLoop')[this.view.words('loopFace')[this.row]] === this.row
  }
  face(): FaceView {
    return this.view.face(this.view.words('loopFace')[this.row])
  }
  key(): string {
    return keyAt(this.view.bytes('loopIds'), this.row)
  }
  /** Its coedges in loop order. */
  *coedges(): Generator<CoedgeView> {
    const first = this.view.words('loopCoedge')[this.row]
    if (first === NONE) return
    const next = this.view.words('coedgeNext')
    let guard = this.view.guard('coedge')
    let c = first
    do {
      if (guard-- === 0 || c === NONE) broken('loop')
      yield this.view.coedge(c)
      c = next[c]
    } while (c !== first)
  }
  /** Its corners in loop order. */
  *verts(): Generator<VertView> {
    for (const c of this.coedges()) yield c.vert()
  }
  /** Its edges in loop order: edge i runs from corner i to the next. */
  *edges(): Generator<EdgeView> {
    for (const c of this.coedges()) yield c.edge()
  }
}

/** A face of the complex: `for (const v of face.verts()) v.position()` gives its corners in order, counter-clockwise seen from its front. */
export class FaceView {
  /** @internal */
  constructor(readonly view: Topology, readonly row: number) {}
  key(): string {
    return keyAt(this.view.bytes('faceIds'), this.row)
  }
  /** Its projection axis (0, 1, 2) when it isn't exactly planar, else -1 (UberTopo `face_flags`). A flat face that rounding left a little off has one too. */
  get projAxis(): number {
    return ((this.view.bytes('faceFlags')[this.row] & 0x30) >> 4) - 1
  }
  /** Its loops: the outer loop first, then its holes in stored order. */
  *loops(): Generator<LoopView> {
    const outer = this.view.words('faceOuterLoop')[this.row]
    if (outer !== NONE) yield this.view.loop(outer)
    const next = this.view.words('loopNext')
    let guard = this.view.guard('loop')
    for (let l = this.view.words('faceLoop')[this.row]; l !== NONE; l = next[l]) {
      if (guard-- === 0) broken('face')
      if (l !== outer) yield this.view.loop(l)
    }
  }
  *coedges(): Generator<CoedgeView> {
    for (const l of this.loops()) yield* l.coedges()
  }
  /** Every loop's corners in loop order, the outer loop first. */
  *verts(): Generator<VertView> {
    for (const c of this.coedges()) yield c.vert()
  }
  /** Parallel to `verts()`: edge i runs from corner i to the next corner of its loop. */
  *edges(): Generator<EdgeView> {
    for (const c of this.coedges()) yield c.edge()
  }
}

/** An edge between two vertices. The number of its `faces()` says how it is used: 1 where the mesh is open, 2 inside a surface, more where
 * walls meet, 0 for a wire. */
export class EdgeView {
  /** @internal */
  constructor(readonly view: Topology, readonly row: number) {}
  key(): string {
    return keyAt(this.view.bytes('edgeIds'), this.row)
  }
  /** Its own start and end. */
  verts(): [VertView, VertView] {
    const vs = this.view.words('edgeVerts')
    return [this.view.vert(vs[2 * this.row]), this.view.vert(vs[2 * this.row + 1])]
  }
  /** Its coedges in radial order. */
  *coedges(): Generator<CoedgeView> {
    const first = this.view.words('edgeCoedge')[this.row]
    if (first === NONE) return
    const next = this.view.words('coedgeRadialNext')
    let guard = this.view.guard('coedge')
    let c = first
    do {
      if (guard-- === 0 || c === NONE) broken('radial')
      yield this.view.coedge(c)
      c = next[c]
    } while (c !== first)
  }
  /** One face per coedge, in radial order: a face that uses the edge twice is there twice. */
  *faces(): Generator<FaceView> {
    for (const c of this.coedges()) yield c.face()
  }
}

/** A corner of the complex, with its `position()`, and the edges and faces that meet there. */
export class VertView {
  /** @internal */
  constructor(readonly view: Topology, readonly row: number) {}
  key(): string {
    return keyAt(this.view.bytes('vertIds'), this.row)
  }
  /** Relative to the complex's origin. */
  position(): [number, number, number] {
    const p = this.view.positions()
    return [p[3 * this.row], p[3 * this.row + 1], p[3 * this.row + 2]]
  }
  /** The edges at the vertex, in disk order. */
  *edges(): Generator<EdgeView> {
    const first = this.view.words('vertEdge')[this.row]
    if (first === NONE) return
    const vs = this.view.words('edgeVerts')
    const disk = this.view.words('edgeDisk')
    let guard = this.view.guard('edge')
    let e = first
    do {
      if (guard-- === 0 || e === NONE) broken('disk')
      const slot = vs[2 * e] === this.row ? 0 : vs[2 * e + 1] === this.row ? 1 : -1
      if (slot < 0) broken('disk')
      yield this.view.edge(e)
      const packed = disk[4 * e + 2 * slot + 1]
      if (packed === NONE) broken('disk')
      e = packed >>> 1
    } while (e !== first)
  }
  /** The faces at the vertex: each once, in the order its edges first reach them. */
  *faces(): Generator<FaceView> {
    const seen = new Set<number>()
    for (const e of this.edges()) {
      for (const f of e.faces()) {
        if (!seen.has(f.row)) {
          seen.add(f.row)
          yield f
        }
      }
    }
  }
}
