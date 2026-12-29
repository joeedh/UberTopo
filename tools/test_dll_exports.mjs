// Writes the .def file of a test DLL (source/ubertopo/tests/test_dll.cmake) from its object files.
//
//   node tools/test_dll_exports.mjs <file with one object path per line> <out.def>
//
// CMake's WINDOWS_EXPORT_ALL_SYMBOLS exports every function, also inline functions and template instances. With
// MSVC those are 95% of the symbols, and a DLL with coredcc in it goes over the 65,535 that a DLL can hold. This
// leaves them out: a test that uses one compiles its own copy. They are the symbols whose section is a COMDAT that
// the linker may take from any object (IMAGE_COMDAT_SELECT_ANY).
//
// An explicit instantiation (`template class Builder<double>;` in a .cc file) is such a COMDAT too, and tests need those.
// Only one object defines it. So a template instance that one object defines is exported, if it is of our own namespaces
// and not a member of a container; there are too many of the others. A symbol that these rules miss is an unresolved
// symbol in the test that needs it: add it to the rules.
import fs from 'node:fs'

const [listPath, outPath] = process.argv.slice(2)
if (!listPath || !outPath) {
  console.error('usage: node test_dll_exports.mjs <object list> <out.def>')
  process.exit(2)
}

const EXTERNAL = 2
const STATIC = 3
const FUNCTION = 0x20
const SELECT_ANY = 2
const SCN_COMDAT = 0x1000
const SCN_WRITE = 0x80000000
const LIMIT = 60000

/** Calls visit(name, isFunction, isInline, isWritable) for each external symbol that the object defines. */
function readObject(path, visit) {
  const d = fs.readFileSync(path)
  const big = d.readUInt16LE(0) === 0 && d.readUInt16LE(2) === 0xffff
  // ANON_OBJECT_HEADER_BIGOBJ, or IMAGE_FILE_HEADER
  const sectionCount = big ? d.readUInt32LE(44) : d.readUInt16LE(2)
  const symbolsAt = d.readUInt32LE(big ? 48 : 8)
  const symbolCount = d.readUInt32LE(big ? 52 : 12)
  const sectionsAt = big ? 56 : 20 + d.readUInt16LE(16)
  const size = big ? 20 : 18
  const stringsAt = symbolsAt + symbolCount * size
  const flags = (section) => d.readUInt32LE(sectionsAt + 40 * (section - 1) + 36)

  const selection = new Map() // section -> how the linker chooses among COMDATs
  const found = []
  for (let i = 0; i < symbolCount; ) {
    const at = symbolsAt + i * size
    const value = d.readUInt32LE(at + 8)
    // 0 is undefined; -1 and -2 are absolute and debug symbols. Others are unsigned.
    const short = big ? 0 : d.readUInt16LE(at + 12)
    const section = big ? d.readInt32LE(at + 12) : short >= 0xfffe ? -1 : short
    const rest = at + (big ? 16 : 14)
    const type = d.readUInt16LE(rest)
    const storage = d[rest + 2]
    const extra = d[rest + 3]
    if (section > 0 && storage === STATIC && extra > 0 && value === 0 && !selection.has(section)) {
      selection.set(section, d[at + size + 14])
    } else if (section > 0 && storage === EXTERNAL) {
      const long = d.readUInt32LE(at) === 0
      const start = long ? stringsAt + d.readUInt32LE(at + 4) : at
      const zero = d.indexOf(0, start)
      const end = long ? zero : Math.min(zero < 0 ? at + 8 : zero, at + 8)
      found.push([d.toString('latin1', start, end), section, type])
    }
    i += 1 + extra
  }
  for (const [name, section, type] of found) {
    const f = flags(section)
    const isInline = (f & SCN_COMDAT) !== 0 && selection.get(section) === SELECT_ANY
    visit(name, type === FUNCTION, isInline, (f & SCN_WRITE) >>> 0 !== 0)
  }
}

const CONTAINER = /\?\$(Vector|Map|Set|OrderedMap|OrderedSet|BoolVector|String|StrLiteral|Array|ConstantArray|Struct|OwningPtr|function_ref|unique_ptr|[Ss]pan|vector|initializer_list)@/

/** True if an inline symbol may be an explicit instantiation (above). The names are mangled. */
function maybeExplicit(name) {
  if (name.includes('<lambda')) return false
  const root = /@(std|ubertopo|coredcc|litestl|forgedcc)@@/.exec(name)?.[1]
  if (!root || root === 'std') return false
  const scope = name.split('@@')[0]
  return (scope.includes('?$') || name.includes('??$')) && !CONTAINER.test(scope)
}

const lines = new Set()
const inline = new Map() // line -> how many objects define it
const objects = fs.readFileSync(listPath, 'utf8').split(/\r?\n/).filter(Boolean)
for (const object of objects) {
  readObject(object, (name, isFunction, isInline, isWritable) => {
    // Read-only data can't be imported without dllimport, and MSVC's deleting destructors aren't exported (as CMake).
    if ((!isFunction && !isWritable) || /^\?\?_[GE]/.test(name)) return
    const line = isFunction ? name : name + ' DATA'
    if (!isInline) lines.add(line)
    else if (maybeExplicit(name)) inline.set(line, (inline.get(line) ?? 0) + 1)
  })
}
for (const [line, count] of inline) {
  if (count === 1) lines.add(line)
}
if (lines.size > LIMIT) {
  console.error('test_dll_exports: ' + lines.size + ' exports; a DLL holds 65,535')
  process.exit(1)
}
fs.writeFileSync(outPath, 'EXPORTS\n' + [...lines].sort().map((l) => '    ' + l + '\n').join(''))
