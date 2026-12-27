#include "ubertopo/proc/text/line_reader.h"

namespace ubertopo::proc::detail {

bool LineReader::fail(ErrorCode code, string message)
{
  error_ = Error();
  error_.code = code;
  error_.def = def;
  error_.def_label = def_label;
  error_.node = node;
  error_.line = line;
  error_.message = std::move(message);
  return false;
}

bool LineReader::malformed(std::string_view expected)
{
  string message = "expected ";
  append(message, expected);
  return fail(ErrorCode::Malformed, std::move(message));
}

void LineReader::leave_definition()
{
  def = -1;
  def_label = string();
  node = 0;
}

bool LineReader::check_size(const Limits &limits)
{
  return text_.size() <= limits.max_text || fail(ErrorCode::TooLarge, "the text is too long");
}

bool LineReader::is(int want, std::string_view word, size_t count) const
{
  return indent == want && tokens.size() == count && tokens[0] == word;
}

bool LineReader::next()
{
  tokens.clear();
  line++;
  const size_t end = text_.find('\n', pos_);
  if (end == std::string_view::npos) {
    return fail(ErrorCode::Truncated, "the text ends before its `end` line");
  }
  const std::string_view s = text_.substr(pos_, end - pos_);
  pos_ = end + 1;

  size_t i = 0;
  while (i < s.size() && s[i] == ' ') {
    i++;
  }
  indent = int(i);
  if (i == s.size()) {
    return malformed("something other than an empty line");
  }
  while (true) {
    const size_t start = i;
    if (i < s.size() && s[i] == '"') {
      i++;
      while (i < s.size() && s[i] != '"') {
        i += s[i] == '\\' ? 2 : 1;
      }
      if (i >= s.size()) {
        return malformed("the string's closing quote");
      }
      i++;
    }
    else {
      while (i < s.size() && s[i] != ' ') {
        const uint8_t c = uint8_t(s[i]);
        if (c == '\r') {
          return malformed("a line end without a carriage return");
        }
        if (c <= 0x20 || c >= 0x7f || c == '"') {
          return malformed("printable ASCII outside of strings");
        }
        i++;
      }
    }
    if (i == start) {
      return malformed("one space between two words, and none at the end");
    }
    tokens.append(s.substr(start, i - start));
    if (i == s.size()) {
      return true;
    }
    if (s[i] != ' ') {
      return malformed("a space after the string");
    }
    i++;
  }
}

bool LineReader::finish()
{
  leave_definition();
  if (!is(0, "end", 1)) {
    return malformed("`end`");
  }
  if (pos_ != text_.size()) {
    line++;
    return malformed("nothing after the `end` line");
  }
  return true;
}

bool read_literal(LineReader &r, const OpTable &table, TypeId type, size_t first, Value &out)
{
  return read_literal(r, table, type, first, r.tokens.size() - first, out);
}

bool read_literal(LineReader &r, const OpTable &table, TypeId type, size_t first, size_t count, Value &out)
{
  const TypeDef &t = *table.type(type);
  out = Value();
  out.type = type;
  const std::string_view token = count > 0 ? r.tokens[first] : std::string_view();
  auto wrong = [&]() {
    string message = "expected a literal of type ";
    append(message, view(t.name));
    if (count > 0) {
      append(message, ", found ");
      append_excerpt(message, token);
    }
    return r.fail(ErrorCode::WrongType, std::move(message));
  };
  switch (t.kind) {
  case TypeKind::Bool:
    out.b = token == "true";
    return (count == 1 && (out.b || token == "false")) || wrong();
  case TypeKind::Int:
    return (count == 1 && parse_int(token, out.i)) || wrong();
  case TypeKind::String:
    return (count == 1 && parse_quoted(token, out.s)) || wrong();
  case TypeKind::Enum:
    for (size_t i = 0; i < t.items.size() && count == 1; i++) {
      if (view(t.items[i]) == token) {
        out.i = int64_t(i);
        return true;
      }
    }
    return wrong();
  case TypeKind::Float:
  case TypeKind::Vec2:
  case TypeKind::Vec3:
  case TypeKind::Vec4:
    break;
  case TypeKind::Opaque:
  case TypeKind::Ref:
  case TypeKind::Snapshot:
  case TypeKind::List:
  case TypeKind::Grid:
  case TypeKind::Pair: /* no literals */
    return wrong();
  }
  const size_t numbers = size_t(components(t.kind));
  if (count != numbers) {
    return wrong();
  }
  for (size_t c = 0; c < numbers; c++) {
    const NumberResult n = parse_float(r.tokens[first + c], out.f[c]);
    if (n == NumberResult::NotFinite) {
      return r.fail(ErrorCode::NotFinite, "NaN, infinity and numbers out of a double's range aren't allowed");
    }
    if (n != NumberResult::Ok) {
      return wrong();
    }
  }
  return true;
}

bool check_canonical(LineReader &r, std::string_view text, std::string_view written)
{
  if (text == written) {
    return true;
  }
  r.leave_definition();
  r.line = 1;
  size_t start = 0;
  auto start_line = [&]() {
    /* in a graph text: where this line belongs */
    const std::string_view s = text.substr(start, text.substr(start).find('\n'));
    if (s.starts_with("def ")) {
      r.def++;
      r.def_label = make_string(s.substr(4, s.find(' ', 4) - 4));
      r.node = 0;
    }
    for (const std::string_view word : {"  node ", "  result "}) {
      const size_t n = word.size();
      if (s.starts_with(word) && !parse_int(s.substr(n, s.find(' ', n) - n), r.node)) {
        r.node = 0;
      }
    }
  };
  start_line();
  for (size_t i = 0; i < text.size() && i < written.size() && text[i] == written[i]; i++) {
    if (text[i] == '\n') {
      start = i + 1;
      r.line++;
      start_line();
    }
  }
  const std::string_view rest = written.substr(start);
  string message = "not in the one form the format allows; this line would be ";
  append_excerpt(message, rest.substr(0, rest.find('\n')));
  return r.fail(ErrorCode::NotCanonical, std::move(message));
}

} // namespace ubertopo::proc::detail
