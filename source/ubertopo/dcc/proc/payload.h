#pragma once

/** \file
 * C++ types for the socket types of an op table. coredcc makes a payload socket type only from a C++
 * type of its own (`PayloadTraits<T>`), and the types of an op table, lists among them, are made when
 * the program runs. ProcPayload is such a C++ type for each name. A host lists the names:
 *
 *   CDCC_TRY(dcc::add_proc_payloads<"corner", "coll", "column">(rt));
 *   CDCC_TRY(dcc::register_proc_graphs(rt, table, snapshots));
 *
 * No value of these types is ever made: a procedural graph has no kernels, and only the names of its
 * sockets are read. register_proc_graphs() refuses an op whose type isn't there, and names the type.
 * This goes away when coredcc can register a socket type by its name alone.
 */

#include "ubertopo/dcc/proc/kind.h"

#include "coredcc/graph/socket_type.h"

#include <cstddef>
#include <utility>

namespace ubertopo::dcc {

/** The payload type of the op table's type whose name is @p C. The characters are parameters of their own
 * because the type's identity is its name as the compiler writes it (litestl's typeKeyOf). */
template <char... C> struct ProcPayload {
};

/** A type's name as a template argument. */
template <size_t N> struct ProcTypeName {
  char text[N] = {};
  consteval ProcTypeName(const char (&name)[N])
  {
    for (size_t i = 0; i < N; i++) {
      text[i] = name[i];
    }
  }
};

namespace detail {
template <ProcTypeName Name, size_t... I> ProcPayload<Name.text[I]...> payload_of(std::index_sequence<I...>);
}
/** `ProcPayloadOf<"corner">` */
template <ProcTypeName Name>
using ProcPayloadOf = decltype(detail::payload_of<Name>(std::make_index_sequence<sizeof(Name.text) - 1>()));

} // namespace ubertopo::dcc

template <char... C> struct coredcc::PayloadTraits<ubertopo::dcc::ProcPayload<C...>> {
  static constexpr char text[] = {'p', 'r', 'o', 'c', '.', C..., 0};
  static constexpr const char *name = text;
};

namespace ubertopo::dcc {

/** Registers the socket types `proc.NAME`. Names that are registered already are fine. */
template <ProcTypeName... Names> coredcc::Status add_proc_payloads(coredcc::Runtime &rt)
{
  coredcc::Status s;
  auto add = [&]<ProcTypeName Name>() {
    if (s.ok()) {
      s = rt.ext<coredcc::SocketTypeRegistry>().addPayloadType<ProcPayloadOf<Name>>().status();
    }
  };
  (add.template operator()<Names>(), ...);
  return s;
}

} // namespace ubertopo::dcc
