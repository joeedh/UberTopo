/**
 * UberTopo's TS for scripts in a coredcc host (forgedcc plan 2026-12-22-script-geometry §3.4): keys,
 * topology views over copied columns, their iterators, and picks as keys. It imports
 * `coredcc-script` only, which the importer's bundler resolves.
 *
 * UberTopo's CI doesn't type-check or run this module: forgedcc's `tests/node/run.mjs` does (the
 * plan's D17). A TS check here comes when UberTopo has other TS.
 */
export {idsOf, isKey, isZeroAt, keyAt, keysOf} from './keys.ts'
export {setPartialResults} from './generated.ts'
export {keyOfPick, DOMAIN_EDGE, DOMAIN_FACE, DOMAIN_POINT, type PickedElement} from './pick.ts'
export {
  BYTES_CAP,
  COLUMNS,
  DatapathSource,
  StaleView,
  ViewGone,
  ViewTooLarge,
  type ColumnName,
  type RowDomain,
  type TopologySource,
} from './source.ts'
export {CoedgeView, EdgeView, FaceView, LoopView, Topology, VertView} from './topology.ts'
