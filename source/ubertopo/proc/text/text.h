#pragma once

/* The characters of the IR text (proc/text/format.h has the grammar): names, numbers, quoted
 * strings and hashes, written and parsed. Nothing here depends on a locale. */

#include <cstdint>
#include <string_view>

#include "ubertopo/ident/id.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

namespace ubertopo::proc {

using ident::PersistentId;
using litestl::hash::Hash128;
using litestl::util::string;
using litestl::util::Vector;

inline std::string_view view(const string &s)
{
  return std::string_view(s.c_str(), s.size());
}
string make_string(std::string_view s);

void append(string &out, std::string_view s);
void append_int(string &out, int64_t v);
/** The shortest decimal form that reads back to the same bits. @p v is finite. */
void append_float(string &out, double v);
/** In double quotes. A quote, a backslash and control characters are escaped; other bytes,
 * UTF-8 included, are written as they are. */
void append_quoted(string &out, std::string_view s);
/** 32 hex digits, the high word first. */
void append_hash(string &out, Hash128 h);
/** Quoted, and cut after 60 bytes: for text of unknown origin in an error message. */
void append_excerpt(string &out, std::string_view s);

/** `[A-Za-z_][A-Za-z0-9_]*` */
bool is_identifier(std::string_view s);
/** Identifiers joined by dots. */
bool is_dotted_name(std::string_view s);

bool parse_int(std::string_view s, int64_t &out);
enum class NumberResult : uint8_t { Ok, Malformed, NotFinite };
/** NotFinite: NaN, infinity, or a number no double can hold. */
NumberResult parse_float(std::string_view s, double &out);
/** @p s with its quotes. */
bool parse_quoted(std::string_view s, string &out);
bool parse_hash(std::string_view s, Hash128 &out);

} // namespace ubertopo::proc
