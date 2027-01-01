#include "ubertopo/ops/chamfer/corner_log.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <memory>
#include <mutex>

#include "litestl/util/alloc.h"
#include "litestl/util/set.h"

namespace ubertopo::ops {

using ident::PersistentId;

namespace {

constexpr std::string_view kStart = "ubertopo chamfer corner refused:";
constexpr uint32_t kMostInLine = 10000;

struct Log {
  std::mutex lock;
  std::shared_ptr<const CornerLogFn> fn;
  litestl::util::Set<PersistentId> seen;
};

/* Never destroyed: a worker thread can still log while the process ends. */
Log &log()
{
  static Log *l = new Log();
  return *l;
}

void put(std::string &out, double v)
{
  char buf[64];
  const std::to_chars_result r = std::to_chars(buf, buf + sizeof buf, v);
  out += ' ';
  out.append(buf, r.ptr);
}

void put(std::string &out, PersistentId id)
{
  static const char digits[] = "0123456789abcdef";
  out += ' ';
  for (const uint64_t half : {id.hi, id.lo}) {
    for (int shift = 60; shift >= 0; shift -= 4) {
      out += digits[(half >> shift) & 15];
    }
  }
}

/** Takes one word after the other from a line. */
struct Words {
  std::string_view rest;

  std::string_view next()
  {
    const size_t from = rest.find_first_not_of(' ');
    if (from == std::string_view::npos) {
      rest = {};
      return {};
    }
    const size_t to = std::min(rest.find(' ', from), rest.size());
    const std::string_view word = rest.substr(from, to - from);
    rest.remove_prefix(to);
    return word;
  }
  bool is(std::string_view word)
  {
    return next() == word;
  }
  template <typename T> bool number(T &out)
  {
    const std::string_view word = next();
    const char *end = word.data() + word.size();
    const std::from_chars_result r = std::from_chars(word.data(), end, out);
    return !word.empty() && r.ec == std::errc() && r.ptr == end;
  }
  bool numbers(double *out, int n)
  {
    for (int i = 0; i < n; i++) {
      if (!number(out[i]) || !std::isfinite(out[i])) {
        return false;
      }
    }
    return true;
  }
  bool id(PersistentId &out)
  {
    const std::string_view word = next();
    if (word.size() != 32) {
      return false;
    }
    const auto half = [&](size_t from, uint64_t &v) {
      const char *begin = word.data() + from, *end = begin + 16;
      const std::from_chars_result r = std::from_chars(begin, end, v, 16);
      return r.ec == std::errc() && r.ptr == end;
    };
    return half(0, out.hi) && half(16, out.lo);
  }
};

const char *material_name(CornerMaterial m)
{
  return m == CornerMaterial::Behind ? "behind" : m == CornerMaterial::InFront ? "in-front" : "none";
}

std::string reason_of(CornerPatchStyle style, CornerMisfit why)
{
  return std::string(style == CornerPatchStyle::Flat ? "flat:" : "square:") + corner_misfit_name(why);
}

std::string write_line(const ChamferCorner &corner, std::string_view reason);
/** Gives @p reason to the caller, who knows which there are. */
bool read_line(std::string_view line, ChamferCorner &corner, std::string_view &reason);
void log_line(const ChamferCorner &corner, std::string_view reason);

} // namespace

const char *corner_code_name(CornerCode code)
{
  switch (code) {
  case CornerCode::Ok:
    return "ok";
  case CornerCode::BadInput:
    return "bad-input";
  case CornerCode::NothingSelected:
    return "nothing-selected";
  case CornerCode::FlatEdge:
    return "flat-edge";
  case CornerCode::FoldedFaces:
    return "folded-faces";
  case CornerCode::EdgesInLine:
    return "edges-in-line";
  case CornerCode::FaceTwice:
    return "face-twice";
  case CornerCode::FacesCross:
    return "faces-cross";
  case CornerCode::NoWay:
    return "no-way";
  case CornerCode::TooManyPlanes:
    return "too-many-planes";
  }
  return "unknown";
}

void set_corner_log(CornerLogFn fn)
{
  std::shared_ptr<const CornerLogFn> next = fn ? std::make_shared<const CornerLogFn>(std::move(fn)) : nullptr;
  Log &l = log();
  {
    const std::lock_guard<std::mutex> hold(l.lock);
    l.fn.swap(next);
  }
  /* the old one is destroyed here, outside the lock */
}

std::string write_corner(const ChamferCorner &corner, CornerCode code)
{
  return write_line(corner, corner_code_name(code));
}

std::string write_corner(const ChamferCorner &corner, CornerPatchStyle style, CornerMisfit why)
{
  return write_line(corner, reason_of(style, why));
}

bool read_corner(std::string_view line, ChamferCorner &corner, CornerCode &code)
{
  std::string_view reason;
  if (!read_line(line, corner, reason)) {
    return false;
  }
  for (uint8_t i = 0; i <= uint8_t(CornerCode::TooManyPlanes); i++) {
    if (reason == corner_code_name(CornerCode(i))) {
      code = CornerCode(i);
      return true;
    }
  }
  return false;
}

bool read_corner(std::string_view line, ChamferCorner &corner, CornerPatchStyle &style, CornerMisfit &why)
{
  std::string_view reason;
  if (!read_line(line, corner, reason)) {
    return false;
  }
  for (const CornerPatchStyle s : {CornerPatchStyle::Flat, CornerPatchStyle::Square}) {
    for (uint8_t i = 1; i <= uint8_t(CornerMisfit::NoFan); i++) {
      if (reason == reason_of(s, CornerMisfit(i))) {
        style = s;
        why = CornerMisfit(i);
        return true;
      }
    }
  }
  return false;
}

void log_corner(const ChamferCorner &corner, CornerCode code)
{
  log_line(corner, corner_code_name(code));
}

void log_corner(const ChamferCorner &corner, CornerPatchStyle style, CornerMisfit why)
{
  log_line(corner, reason_of(style, why));
}

namespace {

std::string write_line(const ChamferCorner &c, std::string_view reason)
{
  std::string out(kStart);
  out += ' ';
  out += reason;
  out += " vertex";
  put(out, c.vertex);
  out += " material ";
  out += material_name(c.material);
  out += " step";
  put(out, c.step);
  out += " grid";
  put(out, c.grid);
  out += " flat";
  put(out, c.flat);
  out += " faces " + std::to_string(c.faces.size());
  for (const ChamferCorner::Face &f : c.faces) {
    out += " |";
    put(out, f.id);
    for (const double x : f.normal) {
      put(out, x);
    }
  }
  out += " edges " + std::to_string(c.edges.size());
  for (const ChamferCorner::Edge &e : c.edges) {
    out += " |";
    put(out, e.id);
    for (const double x : e.direction) {
      put(out, x);
    }
    if (e.selected) {
      out += " selected";
      put(out, e.distance[0]);
      put(out, e.distance[1]);
    }
    else {
      out += " kept";
    }
  }
  if (c.square) {
    out += " square";
  }
  if (c.open >= 0) {
    out += " open " + std::to_string(c.open);
  }
  return out;
}

bool read_line(std::string_view line, ChamferCorner &c, std::string_view &reason)
{
  c = ChamferCorner();
  while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) {
    line.remove_suffix(1);
  }
  /* a host may have put a time or the like in front */
  const size_t start = line.find(kStart);
  if (start == std::string_view::npos) {
    return false;
  }
  Words w{line.substr(start + kStart.size())};
  reason = w.next();
  if (!w.is("vertex") || !w.id(c.vertex) || !w.is("material")) {
    return false;
  }
  const std::string_view material = w.next();
  bool known = false;
  for (const CornerMaterial m : {CornerMaterial::Behind, CornerMaterial::InFront, CornerMaterial::None}) {
    if (material == material_name(m)) {
      c.material = m;
      known = true;
    }
  }
  uint32_t n = 0;
  if (!known || !w.is("step") || !w.numbers(&c.step, 1) || !w.is("grid") || !w.numbers(&c.grid, 1) || !w.is("flat") ||
      !w.numbers(&c.flat, 1) || !w.is("faces") || !w.number(n) || n > kMostInLine)
  {
    return false;
  }
  for (uint32_t i = 0; i < n; i++) {
    ChamferCorner::Face f;
    if (!w.is("|") || !w.id(f.id) || !w.numbers(f.normal, 3)) {
      return false;
    }
    c.faces.append(f);
  }
  if (!w.is("edges") || !w.number(n) || n > kMostInLine) {
    return false;
  }
  for (uint32_t i = 0; i < n; i++) {
    ChamferCorner::Edge e;
    if (!w.is("|") || !w.id(e.id) || !w.numbers(e.direction, 3)) {
      return false;
    }
    const std::string_view what = w.next();
    e.selected = what == "selected";
    if (e.selected ? !w.numbers(e.distance, 2) : what != "kept") {
      return false;
    }
    c.edges.append(e);
  }
  /* what later versions have added */
  std::string_view word = w.next();
  if (word == "square") {
    c.square = true;
    word = w.next();
  }
  if (word == "open") {
    if (!w.number(c.open) || c.open < 0 || c.open >= int(c.faces.size())) {
      return false;
    }
    word = w.next();
  }
  return word.empty();
}

void log_line(const ChamferCorner &corner, std::string_view reason)
{
  std::string line;
  if (corner.vertex == ident::kNoId) {
    line = write_line(corner, reason);
  }
  const PersistentId key =
      ident::derive(ident::tag::OpDerived, std::string_view("chamfer log"), corner.vertex, reason, std::string_view(line));
  std::shared_ptr<const CornerLogFn> fn;
  {
    Log &l = log();
    const std::lock_guard<std::mutex> hold(l.lock);
    const litestl::alloc::PermanentGuard kept; /* the set lives as long as the process */
    if (!l.seen.add(key)) {
      return;
    }
    fn = l.fn;
  }
  if (line.empty()) {
    line = write_line(corner, reason);
  }
  if (fn) {
    (*fn)(line);
    return;
  }
  line += '\n';
  std::fwrite(line.data(), 1, line.size(), stderr);
}

} // namespace

void forget_logged_corners()
{
  Log &l = log();
  const std::lock_guard<std::mutex> hold(l.lock);
  l.seen.clear();
}

} // namespace ubertopo::ops
