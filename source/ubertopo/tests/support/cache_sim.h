#pragma once

/* A model of one core's data caches and TLBs, for benches (plan
 * 2026-11-24-bvh W9). Hardware counters need administrator rights on
 * Windows, so bench_bvh_mem feeds the addresses a query reads through this
 * instead. What it counts is a model, not a measurement:
 *  - set-associative caches with LRU replacement, every level filled on a
 *    miss (inclusive), no prefetchers, one core;
 *  - fully associative first-level TLB and a set-associative second level,
 *    4 KB pages, LRU.
 * The default sizes are those of an Intel Core Ultra 9 386H performance core
 * (48 KB 12-way L1D, 3 MB 12-way L2, 18 MB shared L3; 96-entry DTLB, 2048-
 * entry 16-way STLB). */

#include <cstdint>
#include <vector>

namespace ubertopo::test {

/** One set-associative LRU level over keys (line or page numbers). */
class LruLevel {
public:
  LruLevel(uint64_t entries, uint32_t ways) : sets_(entries / ways), ways_(ways), tag_(entries, ~0ull), age_(entries, 0) {}

  /** True on a hit; on a miss, the key replaces the set's oldest. */
  bool access(uint64_t key)
  {
    const uint64_t set = key % sets_;
    uint64_t *tag = &tag_[set * ways_];
    uint64_t *age = &age_[set * ways_];
    ++clock_;
    uint32_t oldest = 0;
    for (uint32_t w = 0; w < ways_; w++) {
      if (tag[w] == key) {
        age[w] = clock_;
        return true;
      }
      if (age[w] < age[oldest]) {
        oldest = w;
      }
    }
    tag[oldest] = key;
    age[oldest] = clock_;
    return false;
  }

private:
  uint64_t sets_;
  uint32_t ways_;
  std::vector<uint64_t> tag_, age_;
  uint64_t clock_ = 0;
};

struct MemCounts {
  uint64_t lines = 0;              /* line reads */
  uint64_t l1 = 0, l2 = 0, l3 = 0; /* misses at each level */
  uint64_t tlb = 0, stlb = 0;      /* misses */

  MemCounts &operator+=(const MemCounts &o)
  {
    lines += o.lines;
    l1 += o.l1;
    l2 += o.l2;
    l3 += o.l3;
    tlb += o.tlb;
    stlb += o.stlb;
    return *this;
  }
};

class CacheSim {
public:
  CacheSim()
      : l1_(48 * 1024 / 64, 12), l2_(3 * 1024 * 1024 / 64, 12), l3_(18 * 1024 * 1024 / 64, 12), tlb_(96, 96),
        stlb_(2048, 16)
  {
  }

  /** A read of @p bytes at @p p: every line it touches. */
  void read(const void *p, size_t bytes)
  {
    const uint64_t a = uint64_t(reinterpret_cast<uintptr_t>(p));
    for (uint64_t line = a >> 6; line <= (a + bytes - 1) >> 6; line++) {
      line_read(line);
    }
  }
  const MemCounts &counts() const
  {
    return n_;
  }
  /** Zeroes the counts and keeps the caches' contents: for counting a warm
   * pass after a first one. */
  void reset_counts()
  {
    n_ = MemCounts();
  }

private:
  void line_read(uint64_t line)
  {
    n_.lines++;
    const uint64_t page = line >> 6;
    if (!tlb_.access(page)) {
      n_.tlb++;
      n_.stlb += !stlb_.access(page);
    }
    if (l1_.access(line)) {
      return;
    }
    n_.l1++;
    if (l2_.access(line)) {
      return;
    }
    n_.l2++;
    n_.l3 += !l3_.access(line);
  }

  LruLevel l1_, l2_, l3_, tlb_, stlb_;
  MemCounts n_;
};

} // namespace ubertopo::test
