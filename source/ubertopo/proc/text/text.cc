#include "ubertopo/proc/text/text.h"

#include <charconv>
#include <cmath>

namespace ubertopo::proc {

string make_string(std::string_view s)
{
  string out;
  append(out, s);
  return out;
}

void append(string &out, std::string_view s)
{
  for (char c : s) {
    out += c;
  }
}

void append_int(string &out, int64_t v)
{
  char buf[24];
  const std::to_chars_result r = std::to_chars(buf, buf + sizeof(buf), v);
  append(out, std::string_view(buf, size_t(r.ptr - buf)));
}

void append_float(string &out, double v)
{
  char buf[64];
  const std::to_chars_result r = std::to_chars(buf, buf + sizeof(buf), v);
  append(out, std::string_view(buf, size_t(r.ptr - buf)));
}

void append_quoted(string &out, std::string_view s)
{
  static const char digits[] = "0123456789abcdef";
  out += '"';
  for (char c : s) {
    const uint8_t u = uint8_t(c);
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    }
    else if (c == '\n') {
      append(out, "\\n");
    }
    else if (c == '\t') {
      append(out, "\\t");
    }
    else if (u < 0x20 || u == 0x7f) {
      append(out, "\\x");
      out += digits[u >> 4];
      out += digits[u & 15];
    }
    else {
      out += c;
    }
  }
  out += '"';
}

void append_hash(string &out, Hash128 h)
{
  append(out, view(h.hex()));
}

void append_excerpt(string &out, std::string_view s)
{
  constexpr size_t kMax = 60;
  append_quoted(out, s.substr(0, kMax));
  if (s.size() > kMax) {
    append(out, "...");
  }
}

static bool is_digit(char c)
{
  return c >= '0' && c <= '9';
}

bool is_identifier(std::string_view s)
{
  if (s.empty() || is_digit(s[0])) {
    return false;
  }
  for (char c : s) {
    if (!is_digit(c) && !(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && c != '_') {
      return false;
    }
  }
  return true;
}

bool is_dotted_name(std::string_view s)
{
  while (true) {
    const size_t dot = s.find('.');
    if (!is_identifier(s.substr(0, dot))) {
      return false;
    }
    if (dot == std::string_view::npos) {
      return true;
    }
    s.remove_prefix(dot + 1);
  }
}

bool parse_int(std::string_view s, int64_t &out)
{
  const char *end = s.data() + s.size();
  const std::from_chars_result r = std::from_chars(s.data(), end, out);
  return !s.empty() && r.ec == std::errc() && r.ptr == end;
}

NumberResult parse_float(std::string_view s, double &out)
{
  std::string_view word = !s.empty() && s[0] == '-' ? s.substr(1) : s;
  if (word.empty()) {
    return NumberResult::Malformed;
  }
  if (!is_digit(word[0])) {
    const char c = char(word[0] | 0x20);
    const bool named = word.size() >= 3 && (c == 'n' || c == 'i');
    return named ? NumberResult::NotFinite : NumberResult::Malformed;
  }
  const char *end = s.data() + s.size();
  const std::from_chars_result r = std::from_chars(s.data(), end, out);
  if (r.ptr != end) {
    return NumberResult::Malformed;
  }
  if (r.ec != std::errc() || !std::isfinite(out)) {
    return NumberResult::NotFinite;
  }
  return NumberResult::Ok;
}

static int hex_digit(char c)
{
  if (is_digit(c)) {
    return c - '0';
  }
  return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

bool parse_quoted(std::string_view s, string &out)
{
  if (s.size() < 2 || s.front() != '"' || s.back() != '"') {
    return false;
  }
  s = s.substr(1, s.size() - 2);
  out = string();
  for (size_t i = 0; i < s.size(); i++) {
    const char c = s[i];
    if (uint8_t(c) < 0x20 || c == 0x7f || c == '"') {
      return false;
    }
    if (c != '\\') {
      out += c;
      continue;
    }
    if (++i == s.size()) {
      return false;
    }
    switch (s[i]) {
    case '"':
    case '\\':
      out += s[i];
      break;
    case 'n':
      out += '\n';
      break;
    case 't':
      out += '\t';
      break;
    case 'x': {
      const int hi = i + 2 < s.size() ? hex_digit(s[i + 1]) : -1;
      const int lo = i + 2 < s.size() ? hex_digit(s[i + 2]) : -1;
      if (hi < 0 || lo < 0) {
        return false;
      }
      out += char(hi * 16 + lo);
      i += 2;
      break;
    }
    default:
      return false;
    }
  }
  return true;
}

bool parse_hash(std::string_view s, Hash128 &out)
{
  if (s.size() != 32) {
    return false;
  }
  out = Hash128();
  for (int i = 0; i < 32; i++) {
    const int d = hex_digit(s[size_t(i)]);
    if (d < 0) {
      return false;
    }
    uint64_t &word = i < 16 ? out.hi : out.lo;
    word = (word << 4) | uint64_t(d);
  }
  return true;
}

} // namespace ubertopo::proc
