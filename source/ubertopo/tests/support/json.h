#pragma once

/* A small JSON reader and writer for tests and tools (W6: uvlab's output,
 * blendex's mesh export and the .blend manifest). No third-party library
 * (DEC-002); litestl has no JSON code.
 *
 * Reading (Doc::parse): strict RFC 8259 JSON, one value with whitespace
 * around it. Strings are decoded to UTF-8 (\uXXXX escapes and surrogate pairs
 * included; a lone surrogate is an error). Numbers are parsed with
 * std::from_chars, so they don't depend on the locale. Nesting is limited to
 * 256 levels. The document is a flat array of nodes: a container's children
 * are a linked list in document order (first, next), so a walk over them is
 * linear; at(i) walks the list. Object keys keep their order and duplicates;
 * get(key) returns the first.
 *
 * Writing (Writer): pretty-printed with two-space indents, or compact.
 * Numbers use std::to_chars' shortest round-trip form, the same bytes on
 * every platform. Non-finite numbers are written as the strings "NaN",
 * "Infinity" and "-Infinity", as blendex writes them; number_or() reads those
 * back. Strings are escaped minimally: '"', '\\' and control bytes; other
 * bytes pass through (UTF-8 is assumed). */

#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string_view>

#include "litestl/util/vector.h"

namespace ubertopo::test::json {

namespace util = litestl::util;

inline constexpr uint32_t kNone = 0xFFFFFFFFu;

enum class Kind : uint8_t { Null, Bool, Number, String, Array, Object };

struct Node {
  Kind kind = Kind::Null;
  bool b = false;
  double num = 0.0;
  uint32_t str = kNone, str_len = 0; /* String: into Doc::chars */
  uint32_t key = kNone, key_len = 0; /* member of an object: its key */
  uint32_t first = kNone, last = kNone, next = kNone;
  uint32_t count = 0; /* children */
};

struct ParseError {
  size_t offset = 0;
  const char *what = nullptr;
};

class Doc;

/** A node of a Doc, by index. A Ref to kNone is a missing value: kind Null,
 * every getter empty. */
struct Ref {
  const Doc *doc = nullptr;
  uint32_t i = kNone;

  bool valid() const
  {
    return doc && i != kNone;
  }
  Kind kind() const;
  bool is_null() const
  {
    return kind() == Kind::Null;
  }
  bool is_number() const
  {
    return kind() == Kind::Number;
  }
  bool is_string() const
  {
    return kind() == Kind::String;
  }
  bool is_array() const
  {
    return kind() == Kind::Array;
  }
  bool is_object() const
  {
    return kind() == Kind::Object;
  }
  bool boolean(bool fallback = false) const;
  /** A number; the strings "NaN", "Infinity" and "-Infinity" as such; else @p fallback. */
  double number_or(double fallback) const;
  std::string_view str() const;   /* "" unless a string */
  std::string_view key() const;   /* "" unless an object member */
  uint32_t size() const;          /* children of an array or object */
  Ref first() const;
  Ref next() const;
  Ref at(uint32_t k) const;       /* the k-th child, by a walk */
  Ref get(std::string_view k) const; /* the first member named k */
};

class Doc {
public:
  bool parse(std::string_view text, ParseError *err = nullptr);
  Ref root() const
  {
    return {this, nodes_.size() ? 0u : kNone};
  }
  const Node &node(uint32_t i) const
  {
    return nodes_[int(i)];
  }
  std::string_view chars(uint32_t off, uint32_t len) const
  {
    return off == kNone ? std::string_view() : std::string_view(chars_.data() + off, len);
  }

private:
  util::Vector<Node> nodes_;
  util::Vector<char> chars_;
  std::string_view s_;
  size_t p_ = 0;
  ParseError err_;

  bool fail(const char *what)
  {
    if (!err_.what) {
      err_.offset = p_;
      err_.what = what;
    }
    return false;
  }
  void ws()
  {
    while (p_ < s_.size() && (s_[p_] == ' ' || s_[p_] == '\t' || s_[p_] == '\n' || s_[p_] == '\r')) {
      p_++;
    }
  }
  bool lit(const char *w)
  {
    const size_t n = strlen(w);
    if (s_.substr(p_, n) != std::string_view(w, n)) {
      return fail("bad literal");
    }
    p_ += n;
    return true;
  }
  void put_utf8(uint32_t cp)
  {
    if (cp < 0x80) {
      chars_.append(char(cp));
    }
    else if (cp < 0x800) {
      chars_.append(char(0xC0 | (cp >> 6)));
      chars_.append(char(0x80 | (cp & 0x3F)));
    }
    else if (cp < 0x10000) {
      chars_.append(char(0xE0 | (cp >> 12)));
      chars_.append(char(0x80 | ((cp >> 6) & 0x3F)));
      chars_.append(char(0x80 | (cp & 0x3F)));
    }
    else {
      chars_.append(char(0xF0 | (cp >> 18)));
      chars_.append(char(0x80 | ((cp >> 12) & 0x3F)));
      chars_.append(char(0x80 | ((cp >> 6) & 0x3F)));
      chars_.append(char(0x80 | (cp & 0x3F)));
    }
  }
  bool hex4(uint32_t &v)
  {
    if (p_ + 4 > s_.size()) {
      return fail("short \\u escape");
    }
    v = 0;
    for (int k = 0; k < 4; k++) {
      const char c = s_[p_++];
      v <<= 4;
      if (c >= '0' && c <= '9') {
        v |= uint32_t(c - '0');
      }
      else if (c >= 'a' && c <= 'f') {
        v |= uint32_t(c - 'a' + 10);
      }
      else if (c >= 'A' && c <= 'F') {
        v |= uint32_t(c - 'A' + 10);
      }
      else {
        return fail("bad \\u escape");
      }
    }
    return true;
  }
  /* a string at p_ (the opening quote) into chars_ */
  bool string(uint32_t &off, uint32_t &len)
  {
    p_++;
    off = uint32_t(chars_.size());
    while (true) {
      if (p_ >= s_.size()) {
        return fail("unterminated string");
      }
      const unsigned char c = (unsigned char)s_[p_];
      if (c == '"') {
        p_++;
        break;
      }
      if (c < 0x20) {
        return fail("control character in string");
      }
      if (c != '\\') {
        chars_.append(char(c));
        p_++;
        continue;
      }
      p_++;
      if (p_ >= s_.size()) {
        return fail("unterminated escape");
      }
      const char e = s_[p_++];
      switch (e) {
        case '"': chars_.append('"'); break;
        case '\\': chars_.append('\\'); break;
        case '/': chars_.append('/'); break;
        case 'b': chars_.append('\b'); break;
        case 'f': chars_.append('\f'); break;
        case 'n': chars_.append('\n'); break;
        case 'r': chars_.append('\r'); break;
        case 't': chars_.append('\t'); break;
        case 'u': {
          uint32_t cp;
          if (!hex4(cp)) {
            return false;
          }
          if (cp >= 0xDC00 && cp < 0xE000) {
            return fail("lone low surrogate");
          }
          if (cp >= 0xD800 && cp < 0xDC00) {
            uint32_t lo;
            if (s_.substr(p_, 2) != "\\u") {
              return fail("lone high surrogate");
            }
            p_ += 2;
            if (!hex4(lo)) {
              return false;
            }
            if (lo < 0xDC00 || lo >= 0xE000) {
              return fail("bad low surrogate");
            }
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          }
          put_utf8(cp);
          break;
        }
        default: return fail("bad escape");
      }
    }
    len = uint32_t(chars_.size()) - off;
    return true;
  }
  bool number(double &v)
  {
    const size_t b = p_;
    if (p_ < s_.size() && s_[p_] == '-') {
      p_++;
    }
    if (p_ >= s_.size() || !(s_[p_] >= '0' && s_[p_] <= '9')) {
      return fail("bad number");
    }
    if (s_[p_] == '0') {
      p_++;
    }
    else {
      while (p_ < s_.size() && s_[p_] >= '0' && s_[p_] <= '9') {
        p_++;
      }
    }
    if (p_ < s_.size() && s_[p_] == '.') {
      p_++;
      if (p_ >= s_.size() || !(s_[p_] >= '0' && s_[p_] <= '9')) {
        return fail("bad fraction");
      }
      while (p_ < s_.size() && s_[p_] >= '0' && s_[p_] <= '9') {
        p_++;
      }
    }
    if (p_ < s_.size() && (s_[p_] == 'e' || s_[p_] == 'E')) {
      p_++;
      if (p_ < s_.size() && (s_[p_] == '+' || s_[p_] == '-')) {
        p_++;
      }
      if (p_ >= s_.size() || !(s_[p_] >= '0' && s_[p_] <= '9')) {
        return fail("bad exponent");
      }
      while (p_ < s_.size() && s_[p_] >= '0' && s_[p_] <= '9') {
        p_++;
      }
    }
    const auto r = std::from_chars(s_.data() + b, s_.data() + p_, v);
    if (r.ec == std::errc::result_out_of_range) {
      /* from_chars leaves v alone here. strtod gives +-HUGE_VAL or +-0; it
       * depends on the locale only through the decimal point, and these
       * programs never leave the C locale. */
      char buf[128];
      if (p_ - b >= sizeof(buf)) {
        return fail("number too long");
      }
      memcpy(buf, s_.data() + b, p_ - b);
      buf[p_ - b] = 0;
      v = strtod(buf, nullptr);
      return true;
    }
    if (r.ec != std::errc() || r.ptr != s_.data() + p_) {
      return fail("bad number");
    }
    return true;
  }
  uint32_t add(Kind k)
  {
    Node n;
    n.kind = k;
    nodes_.append(n);
    return uint32_t(nodes_.size()) - 1;
  }
  void link(uint32_t parent, uint32_t child)
  {
    Node &p = nodes_[int(parent)];
    if (p.last == kNone) {
      p.first = child;
    }
    else {
      nodes_[int(p.last)].next = child;
    }
    p.last = child;
    p.count++;
  }
  bool value(uint32_t &out, int depth)
  {
    if (depth > 256) {
      return fail("nested too deeply");
    }
    ws();
    if (p_ >= s_.size()) {
      return fail("unexpected end");
    }
    const char c = s_[p_];
    if (c == '{' || c == '[') {
      const bool obj = c == '{';
      const uint32_t me = add(obj ? Kind::Object : Kind::Array);
      p_++;
      ws();
      if (p_ < s_.size() && s_[p_] == (obj ? '}' : ']')) {
        p_++;
        out = me;
        return true;
      }
      while (true) {
        uint32_t ko = kNone, kl = 0;
        if (obj) {
          ws();
          if (p_ >= s_.size() || s_[p_] != '"') {
            return fail("expected a key");
          }
          if (!string(ko, kl)) {
            return false;
          }
          ws();
          if (p_ >= s_.size() || s_[p_] != ':') {
            return fail("expected ':'");
          }
          p_++;
        }
        uint32_t child;
        if (!value(child, depth + 1)) {
          return false;
        }
        nodes_[int(child)].key = ko;
        nodes_[int(child)].key_len = kl;
        link(me, child);
        ws();
        if (p_ < s_.size() && s_[p_] == ',') {
          p_++;
          continue;
        }
        if (p_ < s_.size() && s_[p_] == (obj ? '}' : ']')) {
          p_++;
          break;
        }
        return fail(obj ? "expected ',' or '}'" : "expected ',' or ']'");
      }
      out = me;
      return true;
    }
    if (c == '"') {
      const uint32_t me = add(Kind::String);
      uint32_t o, l;
      if (!string(o, l)) {
        return false;
      }
      nodes_[int(me)].str = o;
      nodes_[int(me)].str_len = l;
      out = me;
      return true;
    }
    if (c == 't' || c == 'f') {
      const uint32_t me = add(Kind::Bool);
      nodes_[int(me)].b = c == 't';
      out = me;
      return lit(c == 't' ? "true" : "false");
    }
    if (c == 'n') {
      out = add(Kind::Null);
      return lit("null");
    }
    double v = 0.0;
    if (!number(v)) {
      return false;
    }
    out = add(Kind::Number);
    nodes_[int(out)].num = v;
    return true;
  }
};

inline bool Doc::parse(std::string_view text, ParseError *err)
{
  nodes_.clear();
  chars_.clear();
  s_ = text;
  p_ = 0;
  err_ = ParseError();
  uint32_t root = kNone;
  bool ok = value(root, 0);
  if (ok) {
    ws();
    if (p_ != s_.size()) {
      ok = fail("trailing characters");
    }
  }
  if (!ok) {
    nodes_.clear();
    chars_.clear();
    if (err) {
      *err = err_;
    }
  }
  s_ = {};
  return ok;
}

inline Kind Ref::kind() const
{
  return valid() ? doc->node(i).kind : Kind::Null;
}
inline bool Ref::boolean(bool fallback) const
{
  return kind() == Kind::Bool ? doc->node(i).b : fallback;
}
inline double Ref::number_or(double fallback) const
{
  if (kind() == Kind::Number) {
    return doc->node(i).num;
  }
  if (kind() == Kind::String) {
    const std::string_view s = str();
    if (s == "NaN") {
      return std::numeric_limits<double>::quiet_NaN();
    }
    if (s == "Infinity") {
      return std::numeric_limits<double>::infinity();
    }
    if (s == "-Infinity") {
      return -std::numeric_limits<double>::infinity();
    }
  }
  return fallback;
}
inline std::string_view Ref::str() const
{
  return kind() == Kind::String ? doc->chars(doc->node(i).str, doc->node(i).str_len) : std::string_view();
}
inline std::string_view Ref::key() const
{
  return valid() ? doc->chars(doc->node(i).key, doc->node(i).key_len) : std::string_view();
}
inline uint32_t Ref::size() const
{
  return (kind() == Kind::Array || kind() == Kind::Object) ? doc->node(i).count : 0;
}
inline Ref Ref::first() const
{
  return {doc, (kind() == Kind::Array || kind() == Kind::Object) ? doc->node(i).first : kNone};
}
inline Ref Ref::next() const
{
  return {doc, valid() ? doc->node(i).next : kNone};
}
inline Ref Ref::at(uint32_t k) const
{
  Ref r = first();
  for (uint32_t n = 0; n < k && r.valid(); n++) {
    r = r.next();
  }
  return r;
}
inline Ref Ref::get(std::string_view k) const
{
  if (kind() != Kind::Object) {
    return {doc, kNone};
  }
  for (Ref r = first(); r.valid(); r = r.next()) {
    if (r.key() == k) {
      return r;
    }
  }
  return {doc, kNone};
}

/* ---- writing ---- */

/** Appends @p s to @p out with JSON's escapes, without quotes. */
inline void escape(util::Vector<char> &out, std::string_view s)
{
  static const char kHex[] = "0123456789abcdef";
  for (const char ch : s) {
    const unsigned char c = (unsigned char)ch;
    if (c == '"' || c == '\\') {
      out.append('\\');
      out.append(char(c));
    }
    else if (c < 0x20) {
      out.append('\\');
      switch (c) {
        case '\n': out.append('n'); break;
        case '\r': out.append('r'); break;
        case '\t': out.append('t'); break;
        default:
          out.append('u');
          out.append('0');
          out.append('0');
          out.append(kHex[c >> 4]);
          out.append(kHex[c & 15]);
      }
    }
    else {
      out.append(char(c));
    }
  }
}

/** Appends the shortest round-trip text of @p v (std::to_chars). */
inline void format_number(util::Vector<char> &out, double v)
{
  char buf[64];
  const auto r = std::to_chars(buf, buf + sizeof(buf), v);
  for (const char *p = buf; p < r.ptr; p++) {
    out.append(*p);
  }
}

class Writer {
public:
  explicit Writer(util::Vector<char> &out, bool pretty = true) : out_(out), pretty_(pretty) {}

  /* With @p inline_items, the container's items stay on one line. */
  void begin_object(bool inline_items = false)
  {
    open('{', inline_items);
  }
  void end_object()
  {
    close('}');
  }
  void begin_array(bool inline_items = false)
  {
    open('[', inline_items);
  }
  void end_array()
  {
    close(']');
  }
  void key(std::string_view k)
  {
    item();
    out_.append('"');
    escape(out_, k);
    out_.append('"');
    out_.append(':');
    if (pretty_) {
      out_.append(' ');
    }
    after_key_ = true;
  }
  void null()
  {
    item();
    put("null");
  }
  void boolean(bool b)
  {
    item();
    put(b ? "true" : "false");
  }
  void number(double v)
  {
    item();
    if (std::isnan(v)) {
      put("\"NaN\"");
    }
    else if (std::isinf(v)) {
      put(v > 0 ? "\"Infinity\"" : "\"-Infinity\"");
    }
    else {
      format_number(out_, v);
    }
  }
  void integer(int64_t v)
  {
    item();
    char buf[32];
    const auto r = std::to_chars(buf, buf + sizeof(buf), v);
    for (const char *p = buf; p < r.ptr; p++) {
      out_.append(*p);
    }
  }
  void string(std::string_view s)
  {
    item();
    out_.append('"');
    escape(out_, s);
    out_.append('"');
  }
  /* shorthands for an object member */
  void field(std::string_view k, double v)
  {
    key(k);
    number(v);
  }
  void field_int(std::string_view k, int64_t v)
  {
    key(k);
    integer(v);
  }
  void field_bool(std::string_view k, bool v)
  {
    key(k);
    boolean(v);
  }
  void field_str(std::string_view k, std::string_view v)
  {
    key(k);
    string(v);
  }
  /** A string, or null if @p v is null. */
  void field_cstr(std::string_view k, const char *v)
  {
    key(k);
    if (v) {
      string(v);
    }
    else {
      null();
    }
  }
  /** Ends the document with a newline. */
  void finish()
  {
    out_.append('\n');
  }

private:
  struct Level {
    bool empty = true;
    bool inline_items = false;
  };
  util::Vector<char> &out_;
  bool pretty_;
  bool after_key_ = false;
  util::Vector<Level, 32> stack_;

  void put(const char *s)
  {
    for (; *s; s++) {
      out_.append(*s);
    }
  }
  void newline()
  {
    if (!pretty_) {
      return;
    }
    out_.append('\n');
    for (int k = 0; k < stack_.size(); k++) {
      out_.append(' ');
      out_.append(' ');
    }
  }
  /* before a value or key: the separator and the line break */
  void item()
  {
    if (after_key_) {
      after_key_ = false;
      return;
    }
    if (stack_.size() == 0) {
      return;
    }
    Level &l = stack_.last();
    if (!l.empty) {
      out_.append(',');
      if (l.inline_items && pretty_) {
        out_.append(' ');
      }
    }
    if (!l.inline_items) {
      newline();
    }
    l.empty = false;
  }
  void open(char c, bool inline_items = false)
  {
    item();
    out_.append(c);
    Level l;
    l.inline_items = inline_items || (stack_.size() && stack_.last().inline_items);
    stack_.append(l);
  }
  void close(char c)
  {
    const Level l = stack_.last();
    stack_.pop_back();
    if (!l.empty && !l.inline_items) {
      newline();
    }
    out_.append(c);
  }
};

/* ---- files ---- */

/** Reads the whole file at @p path into @p out. */
inline bool read_file(const char *path, util::Vector<char> &out)
{
  out.clear();
  FILE *f = nullptr;
#ifdef _MSC_VER
  if (fopen_s(&f, path, "rb") != 0) {
    f = nullptr;
  }
#else
  f = fopen(path, "rb");
#endif
  if (!f) {
    return false;
  }
  char buf[65536];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
    const size_t at = out.size();
    out.resize(at + n);
    memcpy(out.data() + at, buf, n);
  }
  const bool ok = !ferror(f);
  fclose(f);
  return ok;
}

/** Writes @p n bytes to @p path, replacing it. */
inline bool write_file(const char *path, const void *data, size_t n)
{
  FILE *f = nullptr;
#ifdef _MSC_VER
  if (fopen_s(&f, path, "wb") != 0) {
    f = nullptr;
  }
#else
  f = fopen(path, "wb");
#endif
  if (!f) {
    return false;
  }
  const bool ok = n == 0 || fwrite(data, 1, n, f) == n;
  return fclose(f) == 0 && ok;
}

} // namespace ubertopo::test::json
