#pragma once

/* The evaluator's cache: results of ops, values as they are after leaving or entering a group, and values that
 * ops keep for their next calls (OpCall::keep()), all kept between runs
 * (docs/plans/2026-12-23-evaluator-core/runner.md, "The cache").
 *
 * - It counts bytes by estimate. An object (such as a body) counts once, however many entries hold it. So does
 *   each part that a type lists (TypeFns::parts), such as a column that several tables share. A Datum with its
 *   book and the entry around it count for each entry. Pages that two different bodies share count twice, so the
 *   cache can hold less than its limit.
 * - A run never loses anything while it goes on. When it ends, also with an error, the entries that weren't
 *   looked up for the longest time are thrown out until the rest fits.
 * - A key is made from the content of what went into a result, so a lost entry costs one call of its own op,
 *   or one rename, and what comes after it is found again. A lost value of an op is made again by its next call. */

#include "ubertopo/proc/value/datum.h"

namespace ubertopo::proc {

/** The parts of the object that @p v holds, instead of what @p out had. */
void list_parts(const OpTable &table, const Datum &v, Vector<Part> &out);

/** Belongs to one thread, and to one OpTable or to several with the same types at the same indices, such as those that a
 * program makes when it replaces ops (OpDef::build). A copy shares the values. */
class Cache {
public:
  static constexpr int64_t kDefaultLimit = int64_t(512) << 20;

  /** In bytes. A lower limit has its effect at the end of the next run. With 0 nothing is kept between runs. */
  void set_limit(int64_t bytes)
  {
    limit_ = bytes;
  }
  int64_t limit() const
  {
    return limit_;
  }
  /** What the entries take now. During a run it can be more than the limit. */
  int64_t bytes() const
  {
    return bytes_;
  }
  /** Entries. */
  size_t size() const
  {
    return entries_.size();
  }
  /** Forgets everything but the limit. */
  void clear();

  /** The keys of all entries, the longest unused first. */
  Vector<Hash128> keys() const;
  /** Throws out one entry. False if there is none with that key. */
  bool remove(const OpTable &table, const Hash128 &key);

  /* ---- for the evaluator ---- */

  /** The values of an entry, which counts as used now. Null if there is none. Valid until the cache changes. */
  const Vector<Datum, 1> *find(const Hash128 &key);
  /** @p key must not be there yet. */
  void insert(const OpTable &table, const Hash128 &key, const Vector<Datum, 1> &values);
  /** The estimate for an object of a value of type @p type, without its parts. Quick if an entry holds it. */
  int64_t object_bytes(const OpTable &table, TypeId type, const Object &object) const;
  /** The same for a part. */
  int64_t part_bytes(const Part &part) const;

  struct Thrown {
    int64_t entries = 0;
    int64_t bytes = 0;
  };
  /** At the end of a run: throws out what is over the limit. */
  Thrown trim(const OpTable &table);

private:
  /* All entries are in a list by their last use. A clock isn't needed: the order of the lookups is that of
   * the runs, and in a run that of its lookups. */
  struct Entry {
    Hash128 key;
    Vector<Datum, 1> values;
    /* without the objects */
    int64_t bytes = 0;
    int older = -1;
    int newer = -1;
  };
  /* An object of a value, or a part of one. It has a holder for each value that holds it, in either way. */
  struct Held {
    int64_t bytes = 0;
    int holders = 0;
  };
  void link(int i);
  void unlink(int i);
  void remove_at(const OpTable &table, int i);
  /* One value more, or one less, holds the object. */
  template <typename Bytes> void hold(const Object *object, const Bytes &bytes);
  void let_go(const Object *object);
  void shrink();

  int64_t limit_ = kDefaultLimit;
  int64_t bytes_ = 0;
  Vector<Entry> entries_;
  litestl::util::Map<Hash128, int> index_;
  litestl::util::Map<const Object *, Held> objects_;
  int oldest_ = -1;
  int newest_ = -1;
  /* The most entries since the tables were made. */
  size_t peak_ = 0;
};

} // namespace ubertopo::proc
