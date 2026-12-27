#pragma once

/* Splits a text into lines and tokens, for the two readers (read_graph.cc, read_values.cc). */

#include "ubertopo/proc/text/format.h"

namespace ubertopo::proc::detail {

class LineReader {
public:
  LineReader(std::string_view text, Error &error) : text_(text), error_(error) {}

  /** The current line's tokens; quoted strings keep their quotes. */
  Vector<std::string_view, 16> tokens;
  int indent = 0;
  int line = 0;

  /** Goes to the next line. Fails at the end of the text: every text ends with an `end` line. */
  bool next();
  /** For the `end` line: whether it is all of the line, and the last one. */
  bool finish();
  bool check_size(const Limits &limits);
  /** Whether the current line has this indent, first token and number of tokens. */
  bool is(int indent, std::string_view word, size_t count) const;

  bool fail(ErrorCode code, string message);
  bool malformed(std::string_view expected);
  /** What follows isn't in a definition. */
  void leave_definition();

  /** Where an error is. */
  int def = -1;
  string def_label;
  int64_t node = 0;

private:
  std::string_view text_;
  size_t pos_ = 0;
  Error &error_;
};

/** Reads a literal of @p type from tokens @p first and on, which it has to use up. Fails for a type
 * without literals. */
bool read_literal(LineReader &r, const OpTable &table, TypeId type, size_t first, Value &out);
/** The same from exactly @p count tokens, which are there. */
bool read_literal(LineReader &r, const OpTable &table, TypeId type, size_t first, size_t count, Value &out);

/** Fails unless the text that was read is the one that would be written. */
bool check_canonical(LineReader &r, std::string_view text, std::string_view written);

} // namespace ubertopo::proc::detail
