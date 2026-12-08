/* The expectation table (expect.h): the group tables in catalogue order,
 * lookup, the well-formedness check and the names. */

#include "expect.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "registry.h"

namespace ubertopo::test::uvcases::expect {

namespace {

struct Table {
  util::Vector<Expect, 1> all;
  Table()
  {
    for (auto group : {expects_gn, expects_t, expects_f, expects_sd, expects_pc, expects_kz}) {
      for (const Expect &e : group()) {
        all.append(e);
      }
    }
  }
};

const Table &table()
{
  static const Table t;
  return t;
}

/* "2^-14" for a power of two below 1, else "%g". */
void number(util::string &s, double v)
{
  char buf[48];
  int e = 0;
  const double m = std::frexp(v, &e);
  if (v > 0.0 && v < 1.0 && m == 0.5) {
    snprintf(buf, sizeof(buf), "2^%d", e - 1);
  }
  else {
    snprintf(buf, sizeof(buf), "%g", v);
  }
  s += buf;
}

} // namespace

std::span<const Expect> all_expects()
{
  const Table &t = table();
  return {t.all.data(), t.all.size()};
}

void find(std::string_view id, uint32_t point, util::Vector<const Expect *> &out)
{
  out.clear();
  for (const Expect &e : all_expects()) {
    if (id == std::string_view(e.id) && point < 16 && (e.points & (1u << point)) != 0) {
      out.append(&e);
    }
  }
}

util::string check(const Expect &e)
{
  util::string err;
  const CaseDef *d = e.id ? find_case(e.id) : nullptr;
  if (!d) {
    err += "unknown case";
    return err;
  }
  const uint32_t n = uint32_t(d->sweep.size());
  if (e.points == 0 || (e.points != kAllPoints && n < 16 && (e.points >> n) != 0)) {
    err += "points outside the sweep; ";
  }
  if (e.families == 0 || (e.families & ~kAllFamilies) != 0) {
    err += "no family; ";
  }
  if ((e.coords & d->coords) == 0 || (e.coords & ~kAllCoords) != 0) {
    err += "no coordinate type the case builds in; ";
  }
  if (!e.why || !e.why[0]) {
    err += "no reason; ";
  }
  const Claim &c = e.claim;
  switch (c.kind) {
    case Kind::Exact:
      if (!(c.v > 0.0 && c.v <= 1.0)) {
        err += "Exact needs a tolerance in (0, 1]; ";
      }
      break;
    case Kind::Bounded:
      if (!std::isfinite(c.v) || c.v < 0.0) {
        err += "Bounded needs a finite limit >= 0; ";
      }
      if (c.q == Quantity::Metric && int(c.metric) >= uv::kMetricCount) {
        err += "unknown metric; ";
      }
      if (c.q == Quantity::Metric && c.metric == uv::Metric::Mips && c.v < 2.0) {
        err += "MIPS is at least 2; ";
      }
      if (c.q == Quantity::Metric && (c.metric == uv::Metric::StretchL2 || c.metric == uv::Metric::StretchLinf) &&
          c.v < 1.0)
      {
        err += "stretch is at least 1; ";
      }
      if (c.q == Quantity::ProbeDiff) {
        const char *dash = c.ref ? std::strchr(c.ref, '-') : nullptr;
        const CaseDef *rd = dash ? find_case(std::string_view(c.ref, size_t(dash - c.ref))) : nullptr;
        if (!rd || dash[1] != 'p' || uint32_t(std::atoi(dash + 2)) >= uint32_t(rd->sweep.size())) {
          err += "ProbeDiff needs a reference run \"<case>-p<point>\"; ";
        }
      }
      if ((c.q == Quantity::Waste) && c.v > 1.0) {
        err += "waste is a fraction; ";
      }
      break;
    case Kind::Refuse:
      if (c.code == Code::None) {
        err += "Refuse needs a code; ";
      }
      if (c.poly < kCaseNamed) {
        err += "bad polygon; ";
      }
      break;
    case Kind::Cut:
      if (!(c.v >= 1.0 && c.v == std::floor(c.v))) {
        err += "Cut needs a piece count >= 1; ";
      }
      break;
    case Kind::Fallback:
      if (!(c.v >= 1.0 && c.v <= 5.0 && c.v == std::floor(c.v))) {
        err += "Fallback needs a step in 1..5; ";
      }
      break;
    case Kind::Survive:
    case Kind::Tbd:
      break;
  }
  if (e.ev == Evidence::Blender && d->blender != Blender::Applies) {
    err += "Blender evidence on a case Blender doesn't apply to; ";
  }
  return err;
}

const char *kind_name(Kind k)
{
  switch (k) {
    case Kind::Exact: return "Exact";
    case Kind::Bounded: return "Bounded";
    case Kind::Refuse: return "Refuse";
    case Kind::Cut: return "Cut";
    case Kind::Fallback: return "Fallback";
    case Kind::Survive: return "Survive";
    case Kind::Tbd: return "TBD";
  }
  return "?";
}

const char *evidence_name(Evidence e)
{
  switch (e) {
    case Evidence::Theory: return "Theory";
    case Evidence::Blender: return "Blender";
    case Evidence::Baseline: return "Baseline";
    case Evidence::Judgement: return "Judgement";
  }
  return "?";
}

const char *quantity_name(Quantity q)
{
  switch (q) {
    case Quantity::Metric: return "metric";
    case Quantity::StretchGlobal: return "global L2 stretch";
    case Quantity::Flipped: return "flipped triangles";
    case Quantity::NotInjective: return "charts not injective";
    case Quantity::SelfOverlaps: return "self-overlapping pairs";
    case Quantity::Mirrored: return "mirrored charts";
    case Quantity::Charts: return "charts";
    case Quantity::PinResidual: return "pin residual";
    case Quantity::NonDelaunay: return "non-Delaunay edges after flips";
    case Quantity::Cloned: return "faces cloned (flipped)";
    case Quantity::ProbeDiff: return "probe difference";
    case Quantity::Pages: return "pages";
    case Quantity::PaddingViolations: return "padding violations";
    case Quantity::Waste: return "waste";
    case Quantity::TexelCv: return "texel density CV";
    case Quantity::TexelQuant: return "UV rounding (texels)";
    case Quantity::MixedPages: return "pages mixing groups";
    case Quantity::PinnedRescaled: return "pinned charts rescaled";
    case Quantity::UntouchedChanged: return "untouched rows changed";
    case Quantity::RerunDiff: return "rows differing between re-unwraps";
  }
  return "?";
}

const char *stat_name(Stat s)
{
  switch (s) {
    case Stat::Max: return "max";
    case Stat::P99: return "p99";
    case Stat::P95: return "p95";
    case Stat::P50: return "p50";
    case Stat::Mean: return "mean";
  }
  return "?";
}

const char *code_name(Code c)
{
  switch (c) {
    case Code::None: return "None";
    case Code::NoTess: return "NoTess";
    case Code::Virtual: return "Virtual";
    case Code::Aperture: return "Aperture";
    case Code::AllNearDegenerate: return "AllNearDegenerate";
    case Code::ForcedSeam: return "ForcedSeam";
    case Code::NotDisk: return "NotDisk";
    case Code::PinConflict: return "PinConflict";
    case Code::PinIgnored: return "PinIgnored";
    case Code::PinsCoincide: return "PinsCoincide";
    case Code::PinsUnmet: return "PinsUnmet";
    case Code::ZeroAreaChart: return "ZeroAreaChart";
  }
  return "?";
}

util::string family_names(uint16_t families)
{
  static const char *const kNames[] = {"Tutte", "LSCM", "ABF++", "ARAP", "Tutte+SD", "unwrap", "auto-chart", "pack"};
  util::string s;
  for (int i = 0; i < 8; i++) {
    if (families & (1u << i)) {
      if (s.size()) {
        s += ", ";
      }
      s += kNames[i];
    }
  }
  return s;
}

util::string claim_text(const Claim &c)
{
  util::string s;
  switch (c.kind) {
    case Kind::Exact:
      s += "Exact ";
      number(s, c.v);
      break;
    case Kind::Bounded:
      if (c.q == Quantity::Metric) {
        s += uv::metric_name(c.metric);
        s += " ";
        s += stat_name(c.stat);
      }
      else if (c.q == Quantity::ProbeDiff) {
        s += "probe vs ";
        s += c.ref ? c.ref : "?";
      }
      else {
        s += quantity_name(c.q);
      }
      s += " <= ";
      number(s, c.v);
      break;
    case Kind::Refuse:
      s += "Refuse ";
      s += code_name(c.code);
      if (c.poly >= 0) {
        char buf[32];
        snprintf(buf, sizeof(buf), " (polygon %d)", c.poly);
        s += buf;
      }
      break;
    case Kind::Cut:
      s += "Cut <= ";
      number(s, c.v);
      s += " pieces";
      break;
    case Kind::Fallback:
      s += "Fallback <= step ";
      number(s, c.v);
      break;
    case Kind::Survive: s += "Survive"; break;
    case Kind::Tbd: s += "TBD (owner)"; break;
  }
  return s;
}

util::string describe(const Expect &e)
{
  util::string s = family_names(e.families);
  s += ": ";
  s += claim_text(e.claim);
  s += " [";
  s += evidence_name(e.ev);
  s += "] ";
  s += e.why ? e.why : "";
  return s;
}

} // namespace ubertopo::test::uvcases::expect
