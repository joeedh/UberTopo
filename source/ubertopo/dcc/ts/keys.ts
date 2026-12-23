/**
 * Element keys and IDs (forgedcc plan 2026-12-22-script-geometry §3.2).
 *
 * - A key is an element's persistent ID as exactly 32 lowercase hex digits, the high word first
 *   (UberTopo `dcc/complex_block.h`, `id_key`).
 * - On the wire an ID is 16 bytes: the high word big-endian, then the low word big-endian, so the
 *   bytes in order are the key's digits. A list of IDs is a `Uint8Array` of 16 bytes an element.
 */

const HEX = Array.from({length: 256}, (_, i) => i.toString(16).padStart(2, '0'))
const KEY = /^[0-9a-f]{32}$/

/** Whether `s` is spelled as a key: 32 lowercase hex digits. */
export function isKey(s: string): boolean {
  return KEY.test(s)
}

/** The key of the ID at index `i` of `ids`. */
export function keyAt(ids: Uint8Array, i: number): string {
  const o = 16 * i
  if (!Number.isInteger(i) || i < 0 || o + 16 > ids.length) {
    throw new RangeError(`keyAt: no ID ${i} in ${ids.length} bytes`)
  }
  let s = ''
  for (let j = 0; j < 16; j++) s += HEX[ids[o + j]]
  return s
}

/** Every key of `ids`, in order. */
export function keysOf(ids: Uint8Array): string[] {
  if (ids.length % 16 !== 0) throw new RangeError(`keysOf: ${ids.length} bytes isn't a whole number of IDs`)
  const out: string[] = []
  for (let i = 0; i < ids.length / 16; i++) out.push(keyAt(ids, i))
  return out
}

/** The IDs of `keys`, 16 bytes each. Throws a TypeError naming the first key that isn't one. */
export function idsOf(keys: readonly string[]): Uint8Array {
  const out = new Uint8Array(16 * keys.length)
  keys.forEach((k, i) => {
    if (typeof k !== 'string' || !isKey(k)) throw new TypeError(`idsOf: key ${i} (${String(k)}) isn't 32 lowercase hex digits`)
    for (let j = 0; j < 16; j++) out[16 * i + j] = parseInt(k.slice(2 * j, 2 * j + 2), 16)
  })
  return out
}

/** Whether ID `i` of `ids` is the zero ID: no element holds it. */
export function isZeroAt(ids: Uint8Array, i: number): boolean {
  for (let j = 0; j < 16; j++) if (ids[16 * i + j] !== 0) return false
  return true
}
