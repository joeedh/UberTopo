#pragma once

/** \file
 * Elements of a complex as a command's input (forgedcc's script geometry plan
 * §3.2). A command that takes elements takes exactly one of:
 * - `keys`: a List of String, keys as id_key spells them, for a few elements,
 *   readable in a log;
 * - `ids`: Bytes, 16 an element: the id's high word big-endian, then its low
 *   word, so the bytes in order are the key's 32 hex digits.
 *
 * Only vertices, edges and faces can be named: they are the groups
 * Editor::find_id serves. read_elements gives their rows in input order, or:
 * - InvalidArgument: neither input or both, a malformed key, a byte count that
 *   isn't a multiple of 16, or one element twice (naming its key);
 * - NotFound: an id no live element holds (naming its key);
 * - FailedPrecondition: an id two live elements hold, which only an invalid
 *   complex has.
 *
 * Both inputs are NotRemembered: a script's run fills an input it doesn't give
 * from the last run's, and one run's elements must never be the next one's.
 */

#include "ubertopo/dcc/complex_block.h"

#include "coredcc/command/command.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace ubertopo::dcc {

namespace elements_detail {

inline uint64_t get_u64_be(const uint8_t *d)
{
  uint64_t v = 0;
  for (int i = 0; i < 8; i++) {
    v = (v << 8) | d[i];
  }
  return v;
}

inline const char *group_word(topo::Grp g)
{
  switch (g) {
    case topo::Grp::Verts:
      return "vertex";
    case topo::Grp::Edges:
      return "edge";
    case topo::Grp::Faces:
      return "face";
    default:
      return "element";
  }
}

inline coredcc::Status refused(const char *who, coredcc::StatusCode code, const std::string &what)
{
  return coredcc::Status::error(code, (std::string(who) + ": " + what).c_str());
}

/** The ids the inputs name, in order. */
inline coredcc::Status read_ids(const char *who, const coredcc::PropertyBag &in, std::vector<ident::PersistentId> &out)
{
  using coredcc::StatusCode;
  const coredcc::PropValue *keys = in.get("keys"), *ids = in.get("ids");
  const bool has_keys = keys && !keys->isUndefined(), has_ids = ids && !ids->isUndefined();
  if (has_keys == has_ids) {
    return refused(who, StatusCode::InvalidArgument, has_keys ? "give keys or ids, not both" : "no keys or ids given");
  }
  if (has_keys) {
    coredcc::Status bad;
    out.reserve(keys->listSize());
    keys->listEach([&](size_t i, const coredcc::PropValue &item) {
      ident::PersistentId id;
      if (!parse_id_key(item.asString().c_str(), &id)) {
        bad = refused(who, StatusCode::InvalidArgument,
                      "keys[" + std::to_string(i) + "] isn't a key: a key is 32 lowercase hex digits");
        return false;
      }
      out.push_back(id);
      return true;
    });
    return bad;
  }
  const std::span<const uint8_t> b = ids->asBytes();
  if (b.size() % 16 != 0) {
    return refused(who, StatusCode::InvalidArgument,
                   "ids has " + std::to_string(b.size()) + " bytes, not a multiple of 16");
  }
  out.reserve(b.size() / 16);
  for (size_t i = 0; i < b.size(); i += 16) {
    ident::PersistentId id;
    id.hi = get_u64_be(b.data() + i);
    id.lo = get_u64_be(b.data() + i + 8);
    out.push_back(id);
  }
  return coredcc::Status();
}

} // namespace elements_detail

/** Adds the Optional inputs `keys` and `ids`. @p what says which elements they name, for their descriptions: "The edges to
 * cut". */
inline void add_element_inputs(coredcc::CommandDef &def, const char *what = nullptr)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  const auto about = [&](const char *how) { return what ? std::string(what) + how : std::string(); };
  def.input(PropertyDef::listProp("keys", PropertyDef::stringProp("item"))
                .access(PropAccess::Optional)
                .access(PropAccess::NotRemembered)
                .description(about(", by their keys. Give either keys or ids")))
      .input(PropertyDef::bytesProp("ids")
                 .access(PropAccess::Optional)
                 .access(PropAccess::NotRemembered)
                 .description(about(" as bytes, 16 for each: the digits of its key. Give either keys or ids")));
}

/** Adds the Optional input `expectVersion`. */
inline void add_version_input(coredcc::CommandDef &def)
{
  using coredcc::PropAccess;
  def.input(coredcc::PropertyDef::intProp("expectVersion")
                .access(PropAccess::Optional)
                .access(PropAccess::NotRemembered)
                .description("Refused unless the complex is at this version"));
}

/** FailedPrecondition when `expectVersion` is given and isn't @p version: a
 * script that read a view can be sure that nothing changed since. */
inline coredcc::Status check_version(const char *who, const coredcc::PropertyBag &in, uint64_t version)
{
  const coredcc::PropValue *ev = in.get("expectVersion");
  if (ev && !ev->isUndefined() && uint64_t(ev->asInt()) != version) {
    return elements_detail::refused(who, coredcc::StatusCode::FailedPrecondition,
                                    "the complex moved on: version " + std::to_string(version) + ", expected " +
                                        std::to_string(ev->asInt()));
  }
  return coredcc::Status();
}

/** The rows of the elements of group @p g that `keys` or `ids` name, in input
 * order; @p who starts each refusal. */
template <geom::CoordType C>
coredcc::Result<std::vector<uint32_t>>
read_elements(const char *who, const coredcc::PropertyBag &in, const ComplexBlock<C> &b, topo::Grp g)
{
  using coredcc::StatusCode;
  using elements_detail::refused;
  std::vector<ident::PersistentId> want;
  CDCC_TRY(elements_detail::read_ids(who, in, want));
  const char *word = elements_detail::group_word(g);
  std::vector<uint32_t> rows;
  rows.reserve(want.size());
  for (const ident::PersistentId &id : want) {
    const topo::IdLookup l = b.editor().find_id(g, id);
    if (l.count == 0) {
      return refused(who, StatusCode::NotFound, std::string("no ") + word + " has the key " + id_key(id));
    }
    if (l.count > 1) {
      return refused(who, StatusCode::FailedPrecondition,
                     "ambiguous persistent ID " + id_key(id) + ": " + std::to_string(l.count) +
                         " live elements hold it");
    }
    rows.push_back(l.row);
  }
  std::vector<std::pair<uint32_t, uint32_t>> order; /* (row, input index) */
  order.reserve(rows.size());
  for (size_t i = 0; i < rows.size(); i++) {
    order.emplace_back(rows[i], uint32_t(i));
  }
  std::sort(order.begin(), order.end());
  for (size_t i = 1; i < order.size(); i++) {
    if (order[i].first == order[i - 1].first) {
      return refused(who, StatusCode::InvalidArgument,
                     std::string("the ") + word + " " + id_key(want[order[i].second]) + " is given twice");
    }
  }
  return rows;
}

} // namespace ubertopo::dcc
