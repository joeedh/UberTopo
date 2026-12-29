/* The part of the evaluator that finds the keys for RunOptions::copy_row_keys.
 *
 * It keeps what each op with OpDef::copy_rows_input got and gave, also if the cache had the result. When the run has
 * its outputs, it completes the ids of the copied parts through the groups around the op, and keeps those that an output
 * has. The ids of the rows alone aren't enough: two ops can get the same rows with other keys. */

#include "ubertopo/proc/nodes/place/assembly.h"
#include "ubertopo/proc/run/runner.h"
#include "ubertopo/proc/value/sort_ids.h"

#include <algorithm>

namespace ubertopo::proc {

namespace {

struct CopiedPart {
  PersistentId id;
  /* The place of its row's key in a list. */
  int key = 0;
  bool in_output = false;
};

/* A text that something else holds, as a key of a map. */
struct TextKey {
  std::string_view text;
  uint64_t computeHash() const
  {
    return std::hash<std::string_view>()(text);
  }
  bool operator==(const TextKey &) const = default;
};

} // namespace

const string *CopyRowKeys::find(PersistentId id) const
{
  const Part *end = parts.data() + parts.size();
  const Part *at = std::ranges::lower_bound(parts.data(), end, id, std::less<>(), &Part::id);
  return at != end && at->id == id ? &texts[at->text] : nullptr;
}

/* The first part from @p at on whose id isn't below @p id. It is mostly close, so the first steps are small. */
static CopiedPart *find_from(CopiedPart *at, CopiedPart *end, PersistentId id)
{
  for (ptrdiff_t step = 1; step < end - at; step *= 2) {
    if (!(at[step].id < id)) {
      end = at + step + 1;
      break;
    }
    at += step;
  }
  return std::ranges::lower_bound(at, end, id, std::less<>(), &CopiedPart::id);
}

/* The tables of a value: a collection itself, or those of an assembly. */
static void list_tables(const OpTable &table, const Datum &v, Vector<const Collection *> &out)
{
  out.clear();
  if (!v.object()) {
    return;
  }
  const std::string_view type = view(table.type(v.type())->name);
  if (type == kCollType) {
    out.append(static_cast<const Collection *>(v.object()));
  }
  else if (type == kAssemblyType) {
    const AssemblyTables &all = static_cast<const AssemblyTables &>(*v.object());
    for (int i = 0; i < all.size(); i++) {
      out.append(&all.items(i));
    }
  }
}

void Runner::note_copies(int frame, const OpDef &op, const OpCall &call, const Vector<Datum, 1> &made)
{
  const Datum &rows = call.inputs_[op.copy_rows_input];
  if (rows.type() != types_.coll || !rows.object()) {
    return;
  }
  for (const Datum &copies : made) {
    copyings_.append(Copying{frame, rows, copies});
  }
}

void Runner::find_copy_row_keys()
{
  Vector<CopiedPart> parts;
  Vector<std::string_view> keys; /* of the rows of all copyings; the values in copyings_ hold the texts */
  Vector<const Collection *> tables;
  Vector<int64_t> groups;
  for (const Copying &c : copyings_) {
    const Collection &rows = static_cast<const Collection &>(*c.rows.object());
    const Cells *texts = rows.find("key");
    if (!texts || texts->type() != CellType::String) {
      continue;
    }
    const int first = int(keys.size());
    litestl::util::Map<PersistentId, int> places;
    places.reserve(size_t(rows.size()));
    for (int row = 0; row < rows.size(); row++) {
      places.insert((*rows.ids())[row], first + row);
      keys.append(texts->text(row));
    }
    /* the group nodes around the op, from the inside out: the first one completes ids of the frame's depth */
    groups.clear();
    for (int f = c.frame; frames_[f].parent >= 0; f = frames_[f].parent) {
      groups.append(plan(frames_[f].parent).def->nodes[frames_[f].node].id);
    }
    const IdBook &book = c.copies.book();
    list_tables(table_, c.copies, tables);
    for (const Collection *items : tables) {
      const Cells *copy_of = items->find(kCopyOfColumn);
      if (!copy_of || copy_of->type() != CellType::Ref) {
        continue;
      }
      const IdArray &refs = *copy_of->refs();
      const int *key = nullptr;
      for (int i = 0; i < items->size(); i++) {
        if (i == 0 || !(refs[i] == refs[i - 1])) { /* the parts of a copy follow each other */
          key = places.lookup_ptr(refs[i]);
        }
        if (!key || keys[*key].empty()) {
          continue;
        }
        PersistentId id = (*items->ids())[i];
        for (int g = book.depth - book.level(id); g < int(groups.size()); g++) {
          id = complete_id(groups[g], id);
        }
        parts.append(CopiedPart{id, *key});
      }
    }
  }
  sort_by_id(parts, &CopiedPart::id);

  size_t count = 0;
  CopiedPart *const end = parts.data() + parts.size();
  for (const Datum &v : result_.outputs) {
    list_tables(table_, v, tables);
    for (const Collection *items : tables) {
      CopiedPart *at = parts.data();
      for (const PersistentId &id : items->ids()->sorted()) {
        at = find_from(at, end, id);
        if (at == end) {
          break;
        }
        if (at->id == id) {
          count += !at->in_output;
          at->in_output = true;
        }
      }
    }
  }

  CopyRowKeys &out = result_.copy_row_keys;
  out.parts.reserve_exact(count);
  litestl::util::Map<TextKey, int> known;
  known.reserve(std::min(count, keys.size()));
  Vector<std::string_view> texts;
  Vector<int> places; /* by key: its place in texts, or -1 */
  places.reserve_exact(keys.size());
  for (size_t i = 0; i < keys.size(); i++) {
    places.append(-1);
  }
  for (const CopiedPart &part : parts) {
    if (!part.in_output) {
      continue;
    }
    int &place = places[part.key];
    if (place < 0) {
      const TextKey text{keys[part.key]};
      const int *old = known.lookup_ptr(text);
      place = old ? *old : int(texts.size());
      if (!old) {
        known.insert(text, place);
        texts.append(text.text);
      }
    }
    out.parts.append(CopyRowKeys::Part{part.id, place});
  }
  out.texts.reserve_exact(texts.size());
  for (const std::string_view text : texts) {
    out.texts.append(make_string(text));
  }
}

} // namespace ubertopo::proc
