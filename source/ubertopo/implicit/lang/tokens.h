#pragma once

/** \file
 * A program's text as tokens, with Python's rules for indentation. */

#include <cstdint>
#include <string_view>

#include "litestl/util/vector.h"
#include "ubertopo/implicit/lang/memory.h"
#include "ubertopo/implicit/lang/message.h"

namespace ubertopo::implicit::lang {

enum class Symbol : uint8_t {
  none,
  plus, minus, star, slash, slash_slash, percent, at, star_star, ampersand, bar, tilde, caret, shift_left, shift_right,
  less, greater, less_equal, greater_equal, equal, not_equal,
  left_parenthesis, right_parenthesis, left_bracket, right_bracket, left_brace, right_brace,
  comma, colon, semicolon, dot, dots, arrow, walrus,
  assign, change, /* `+=` and the like; Token::changes says which */
};

struct Token {
  enum class Kind : uint8_t { end, newline, indent, dedent, name, keyword, whole, decimal, text, symbol };
  Kind kind = Kind::end;
  Symbol symbol = Symbol::none;
  Symbol changes = Symbol::none;
  Position at;
  std::string_view text; /* as it is written, but of a text, what is in it */
  double number = 0;

  bool is(Symbol s) const
  {
    return kind == Kind::symbol && symbol == s;
  }
  bool is(std::string_view keyword) const
  {
    return kind == Kind::keyword && text == keyword;
  }
};

inline constexpr double kMostWhole = 1e15;

/** Appends the tokens; the last one is `end`. False if there is a fault. */
bool tokenize(std::string_view text, Memory &memory, util::Vector<Token> &tokens, ReadFault &fault);

} // namespace ubertopo::implicit::lang
