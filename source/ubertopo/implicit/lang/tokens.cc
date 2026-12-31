#include "ubertopo/implicit/lang/tokens.h"

#include <algorithm>
#include <charconv>
#include <iterator>
#include <limits>

namespace ubertopo::implicit::lang {

namespace {

constexpr int kMostIndents = 100;

constexpr std::string_view kKeywords[] = {
    "False", "None",   "True",   "and",  "as",   "assert", "async",  "await",    "break",  "class", "continue", "def",
    "del",   "elif",   "else",   "except", "finally", "for", "from", "global",  "if",     "import", "in",      "is",
    "lambda", "nonlocal", "not", "or",   "pass", "raise",  "return", "try",      "while",  "with",  "yield"};

struct Spelling {
  std::string_view text;
  Symbol symbol;
  Symbol changes = Symbol::none;
};
/* Longer ones come first. */
constexpr Spelling kSymbols[] = {
    {"**=", Symbol::change, Symbol::star_star},
    {"//=", Symbol::change, Symbol::slash_slash},
    {"<<=", Symbol::change, Symbol::shift_left},
    {">>=", Symbol::change, Symbol::shift_right},
    {"...", Symbol::dots},
    {"+=", Symbol::change, Symbol::plus},
    {"-=", Symbol::change, Symbol::minus},
    {"*=", Symbol::change, Symbol::star},
    {"/=", Symbol::change, Symbol::slash},
    {"%=", Symbol::change, Symbol::percent},
    {"@=", Symbol::change, Symbol::at},
    {"&=", Symbol::change, Symbol::ampersand},
    {"|=", Symbol::change, Symbol::bar},
    {"^=", Symbol::change, Symbol::caret},
    {"**", Symbol::star_star},
    {"//", Symbol::slash_slash},
    {"<<", Symbol::shift_left},
    {">>", Symbol::shift_right},
    {"<=", Symbol::less_equal},
    {">=", Symbol::greater_equal},
    {"==", Symbol::equal},
    {"!=", Symbol::not_equal},
    {"->", Symbol::arrow},
    {":=", Symbol::walrus},
    {"+", Symbol::plus},
    {"-", Symbol::minus},
    {"*", Symbol::star},
    {"/", Symbol::slash},
    {"%", Symbol::percent},
    {"@", Symbol::at},
    {"&", Symbol::ampersand},
    {"|", Symbol::bar},
    {"~", Symbol::tilde},
    {"^", Symbol::caret},
    {"<", Symbol::less},
    {">", Symbol::greater},
    {"(", Symbol::left_parenthesis},
    {")", Symbol::right_parenthesis},
    {"[", Symbol::left_bracket},
    {"]", Symbol::right_bracket},
    {"{", Symbol::left_brace},
    {"}", Symbol::right_brace},
    {",", Symbol::comma},
    {":", Symbol::colon},
    {";", Symbol::semicolon},
    {".", Symbol::dot},
    {"=", Symbol::assign},
};

bool is_digit(char c)
{
  return c >= '0' && c <= '9';
}
bool begins_name(char c)
{
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool in_name(char c)
{
  return begins_name(c) || is_digit(c);
}
bool is_line_end(char c)
{
  return c == '\n' || c == '\r';
}

class Tokenizer {
public:
  Tokenizer(std::string_view text, Memory &memory, util::Vector<Token> &tokens, ReadFault &fault)
      : text_(text), memory_(memory), tokens_(tokens), fault_(fault)
  {
  }

  bool run()
  {
    if (text_.starts_with("\xef\xbb\xbf")) {
      text_.remove_prefix(3);
    }
    while (i_ < text_.size()) {
      if (at_line_start_ && brackets_ == 0) {
        if (!indentation()) {
          return false;
        }
        continue; /* the line may have been empty */
      }
      if (!token()) {
        return false;
      }
    }
    if (!at_line_start_) {
      add(Token::Kind::newline, 0);
    }
    for (; indent_count_ > 0; indent_count_--) {
      add(Token::Kind::dedent, 0);
    }
    add(Token::Kind::end, 0);
    return true;
  }

private:
  char look(size_t ahead = 0) const
  {
    return i_ + ahead < text_.size() ? text_[i_ + ahead] : '\0';
  }
  /** Goes on by @p count characters of the same line. */
  void skip(size_t count)
  {
    for (; count > 0; count--, i_++) {
      if ((uint8_t(text_[i_]) & 0xc0) != 0x80) { /* not in the middle of a UTF-8 character */
        at_.column++;
      }
    }
  }
  void skip_line_end()
  {
    i_ += look() == '\r' && look(1) == '\n' ? 2 : 1;
    at_.line++;
    at_.column = 1;
  }
  bool fail(std::initializer_list<Piece> pieces)
  {
    return set_fault(fault_, at_, pieces);
  }
  Token &add(Token::Kind kind, size_t length)
  {
    Token token;
    token.kind = kind;
    token.at = at_;
    token.text = text_.substr(i_, length);
    tokens_.append(token);
    skip(length);
    return tokens_.last();
  }

  bool indentation()
  {
    /* A tab goes to the next multiple of 8. `narrow` counts it as one. If the two order the lines differently, the
     * meaning would depend on the width of a tab. */
    Indent now;
    while (look() == ' ' || look() == '\t' || look() == '\f') {
      now.wide = look() == '\t' ? (now.wide / 8 + 1) * 8 : look() == ' ' ? now.wide + 1 : 0;
      now.narrow = look() == '\f' ? 0 : now.narrow + 1;
      skip(1);
    }
    if (i_ == text_.size()) {
      return true;
    }
    if (look() == '#') {
      comment();
    }
    if (i_ == text_.size()) {
      return true;
    }
    if (is_line_end(look())) {
      skip_line_end();
      return true;
    }
    at_line_start_ = false;
    const auto unclear = [&](const Indent &other) {
      return (now.wide < other.wide) != (now.narrow < other.narrow) ||
             (now.wide == other.wide) != (now.narrow == other.narrow);
    };
    if (unclear(indents_[indent_count_])) {
      return fail({"this line mixes tabs and spaces in its indentation. Use only spaces."});
    }
    if (now.wide > indents_[indent_count_].wide) {
      if (indent_count_ == kMostIndents) {
        return fail({"blocks are nested too deep: at most ", kMostIndents, " levels"});
      }
      indents_[++indent_count_] = now;
      add(Token::Kind::indent, 0);
      return true;
    }
    while (now.wide < indents_[indent_count_].wide) {
      indent_count_--;
      add(Token::Kind::dedent, 0);
    }
    if (unclear(indents_[indent_count_])) {
      return fail({"this line mixes tabs and spaces in its indentation. Use only spaces."});
    }
    if (now.wide != indents_[indent_count_].wide) {
      return fail({"the indentation of this line matches none of the lines above"});
    }
    return true;
  }

  void comment()
  {
    while (i_ < text_.size() && !is_line_end(text_[i_])) {
      skip(1);
    }
  }

  bool token()
  {
    const char c = look();
    if (c == ' ' || c == '\t' || c == '\f') {
      skip(1);
      return true;
    }
    if (c == '#') {
      comment();
      return true;
    }
    if (is_line_end(c)) {
      if (brackets_ == 0) {
        add(Token::Kind::newline, 0);
        at_line_start_ = true;
      }
      skip_line_end();
      return true;
    }
    if (c == '\\') {
      if (!is_line_end(look(1))) {
        return fail({"after `\\`, the line has to end"});
      }
      skip(1);
      skip_line_end();
      return i_ < text_.size() || fail({"after `\\`, another line has to follow"});
    }
    if (is_digit(c) || (c == '.' && is_digit(look(1)))) {
      return number();
    }
    if (c == '"' || c == '\'') {
      return quoted(false);
    }
    if (begins_name(c)) {
      return word();
    }
    if (uint8_t(c) >= 0x80) {
      return foreign_character();
    }
    for (const Spelling &spelling : kSymbols) {
      if (text_.substr(i_).starts_with(spelling.text)) {
        Token &token = add(Token::Kind::symbol, spelling.text.size());
        token.symbol = spelling.symbol;
        token.changes = spelling.changes;
        const std::string_view brackets = "([{)]}";
        const size_t place = brackets.find(c);
        if (place != std::string_view::npos) {
          brackets_ += place < 3 ? 1 : brackets_ > 0 ? -1 : 0;
        }
        return true;
      }
    }
    if (c == '`') {
      return fail({"a backtick can't be used here. The text has to be only the program, without ``` around it."});
    }
    if (c > ' ' && c < 0x7f) {
      return fail({"the character ", Piece::quoted(text_.substr(i_, 1)), " can't be used here",
                   c == '!' ? ". Write `not`, or `~` for a condition on p." : ""});
    }
    return fail({"there is a control character with the number ", int(c), " here"});
  }

  bool foreign_character()
  {
    size_t length = 1;
    while ((uint8_t(look(length)) & 0xc0) == 0x80) {
      length++;
    }
    const uint8_t first = uint8_t(look());
    const size_t expected = first >= 0xf0 && first < 0xf8   ? 4
                            : first >= 0xe0 && first < 0xf0 ? 3
                            : first >= 0xc2 && first < 0xe0 ? 2
                                                            : 0;
    if (length != expected) {
      return fail({"there is a broken character here. Outside comments and texts, only ASCII can be used."});
    }
    return fail({"the character ", Piece::quoted(text_.substr(i_, length)),
                 " can't be used here. Outside comments and texts, only ASCII can be used."});
  }

  bool word()
  {
    size_t length = 1;
    while (in_name(look(length))) {
      length++;
    }
    const std::string_view name = text_.substr(i_, length);
    if ((look(length) == '"' || look(length) == '\'') && length <= 2) {
      bool raw = false, known = true;
      for (const char c : name) {
        const char lower = char(c | 0x20);
        if (lower == 'f' || lower == 't') {
          return fail({"f-strings aren't available. To number parts, write the number as the fourth argument, as in "
                       "`part(d, 'limb', 'steel', i)`."});
        }
        raw |= lower == 'r';
        known &= lower == 'r' || lower == 'u';
      }
      if (known) {
        skip(length);
        return quoted(raw);
      }
    }
    const bool keyword = std::find(std::begin(kKeywords), std::end(kKeywords), name) != std::end(kKeywords);
    add(keyword ? Token::Kind::keyword : Token::Kind::name, length);
    return true;
  }

  bool number()
  {
    if (look() == '0' && (look(1) | 0x20) >= 'a' && (look(1) | 0x20) <= 'z' && (look(1) | 0x20) != 'e') {
      return fail({"only decimal numbers can be used"});
    }
    bool whole = true, tidy = true;
    size_t length = 0;
    const auto digits = [&] {
      const size_t first = length;
      while (is_digit(look(length)) || look(length) == '_') {
        tidy &= look(length) != '_' || (length > first && look(length - 1) != '_' && is_digit(look(length + 1)));
        length++;
      }
    };
    digits();
    if (look(length) == '.') {
      whole = false;
      length++;
      digits();
    }
    if ((look(length) | 0x20) == 'e') {
      const size_t sign = look(length + 1) == '+' || look(length + 1) == '-' ? 1 : 0;
      if (is_digit(look(length + 1 + sign))) {
        whole = false;
        length += 1 + sign;
        digits();
      }
    }
    const std::string_view written = text_.substr(i_, length);
    if (!tidy || in_name(look(length))) {
      while (in_name(look(length))) {
        length++;
      }
      return fail({Piece::quoted(text_.substr(i_, length)), " is neither a number nor a name",
                   tidy ? ". To multiply, write `*`." : ""});
    }
    if (whole && written.size() > 1 && written[0] == '0' && written.find_first_not_of("0_") != std::string_view::npos) {
      return fail({"a whole number can't begin with 0"});
    }
    char *clean = memory_.array<char>(length);
    size_t used = 0;
    for (const char c : written) {
      if (c != '_') {
        clean[used++] = c;
      }
    }
    double value = 0;
    const std::from_chars_result end = std::from_chars(clean, clean + used, value);
    /* Some libraries give 0 for a number that is too close to it, others an error. */
    const bool lost = value == 0 && written.substr(0, written.find_first_of("eE")).find_first_of("123456789") !=
                                        std::string_view::npos;
    if (end.ec != std::errc() || end.ptr != clean + used || lost || !(value <= std::numeric_limits<double>::max())) {
      return fail({"this number is too large or too close to 0"});
    }
    int64_t exact = 0;
    const std::from_chars_result end_of_whole = std::from_chars(clean, clean + used, exact);
    whole = whole && end_of_whole.ec == std::errc() && end_of_whole.ptr == clean + used;
    Token &token = add(whole ? Token::Kind::whole : Token::Kind::decimal, length);
    token.number = value;
    token.whole = exact;
    return true;
  }

  /** Escapes that aren't known stay as they are, as in Python. */
  static char unescaped(char c)
  {
    switch (c) {
      case 'n':
        return '\n';
      case 't':
        return '\t';
      case 'r':
        return '\r';
      case '\\':
      case '\'':
      case '"':
        return c;
      default:
        return '\0';
    }
  }

  bool quoted(bool raw)
  {
    const Position begin = at_;
    const char quote = look();
    const bool three = look(1) == quote && look(2) == quote;
    skip(three ? 3 : 1);
    const size_t first = i_;
    bool escapes = false;
    while (true) {
      const char c = look();
      if (i_ == text_.size() || (!three && is_line_end(c))) {
        return set_fault(fault_, begin, {"this text has no closing quote"});
      }
      if (c == quote && (!three || (look(1) == quote && look(2) == quote))) {
        break;
      }
      if (c == '\\' && i_ + 1 < text_.size()) {
        escapes = true;
        skip(1);
      }
      if (is_line_end(look())) {
        skip_line_end();
      }
      else {
        skip(1);
      }
    }
    std::string_view inside = text_.substr(first, i_ - first);
    skip(three ? 3 : 1);
    if (escapes && !raw) {
      char *clean = memory_.array<char>(inside.size());
      size_t used = 0;
      for (size_t i = 0; i < inside.size(); i++) {
        if (inside[i] == '\\' && i + 1 < inside.size()) {
          if (is_line_end(inside[i + 1])) {
            i += inside.substr(i + 1).starts_with("\r\n") ? 2 : 1;
            continue;
          }
          if (const char c = unescaped(inside[i + 1])) {
            clean[used++] = c;
            i++;
            continue;
          }
        }
        clean[used++] = inside[i];
      }
      inside = std::string_view(clean, used);
    }
    Token token;
    token.kind = Token::Kind::text;
    token.at = begin;
    token.text = inside;
    tokens_.append(token);
    return true;
  }

  struct Indent {
    int wide = 0, narrow = 0;
  };

  std::string_view text_;
  Memory &memory_;
  util::Vector<Token> &tokens_;
  ReadFault &fault_;
  size_t i_ = 0;
  Position at_ = {1, 1};
  int brackets_ = 0;
  bool at_line_start_ = true;
  Indent indents_[kMostIndents + 1];
  int indent_count_ = 0;
};

} // namespace

bool tokenize(std::string_view text, Memory &memory, util::Vector<Token> &tokens, ReadFault &fault)
{
  return Tokenizer(text, memory, tokens, fault).run();
}

} // namespace ubertopo::implicit::lang
