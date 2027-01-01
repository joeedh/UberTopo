#pragma once

/** \file
 * The texts of errors, and suggestions for names that aren't known. */

#include <cstdint>
#include <initializer_list>
#include <string_view>

#include "litestl/util/string.h"
#include "ubertopo/implicit/lang/read.h"

namespace ubertopo::implicit::lang {

struct Position {
  int32_t line = 0, column = 0;
};

/** A part of an error's text. It only refers to its characters. */
class Piece {
public:
  Piece(std::string_view text) : kind_(Kind::text), text_(text) {}
  Piece(const char *text) : Piece(std::string_view(text)) {}
  Piece(int whole) : kind_(Kind::whole), whole_(whole) {}
  Piece(int64_t whole) : kind_(Kind::whole), whole_(whole) {}
  Piece(double number) : kind_(Kind::number), number_(number) {}
  /** Something from the program: between ` and `, and cut off if it is long. */
  static Piece quoted(std::string_view text)
  {
    Piece piece(text);
    piece.kind_ = Kind::quoted;
    return piece;
  }
  void append_to(util::string &out) const;

private:
  enum class Kind : uint8_t { text, quoted, whole, number };
  Kind kind_;
  union {
    std::string_view text_;
    int64_t whole_;
    double number_;
  };
};

/** Sets the fault, unless there is one already. Always false. */
bool set_fault(ReadFault &fault, Position at, std::initializer_list<Piece> pieces);

/** Finds the name that was probably meant: the closest one, if at most a third of its letters differ. */
class Suggestion {
public:
  explicit Suggestion(std::string_view unknown) : unknown_(unknown) {}
  /** Of several that are equally close, the first one counts. */
  void consider(std::string_view name);
  /** Empty if none is close. */
  std::string_view best() const
  {
    return best_;
  }

private:
  std::string_view unknown_, best_;
  int best_distance_ = 1 << 20;
};

} // namespace ubertopo::implicit::lang
