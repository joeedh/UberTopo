#include "ubertopo/implicit/lang/message.h"

#include <algorithm>
#include <charconv>

namespace ubertopo::implicit::lang {

namespace {

constexpr size_t kMostQuoted = 60;
constexpr size_t kLongestName = 40; /* longer ones get no suggestion */

char small_letter(char c)
{
  return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
}

/** How many letters have to be changed, added, removed or swapped with their neighbor. A capital letter counts as the
 * small one. */
int edit_distance(std::string_view a, std::string_view b)
{
  int rows[3][kLongestName + 1];
  int *before = rows[0], *last = rows[1], *now = rows[2];
  for (size_t j = 0; j <= b.size(); j++) {
    last[j] = int(j);
  }
  for (size_t i = 1; i <= a.size(); i++) {
    now[0] = int(i);
    for (size_t j = 1; j <= b.size(); j++) {
      const int other = small_letter(a[i - 1]) == small_letter(b[j - 1]) ? 0 : 1;
      int least = std::min(std::min(last[j], now[j - 1]) + 1, last[j - 1] + other);
      if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
        least = std::min(least, before[j - 2] + 1);
      }
      now[j] = least;
    }
    int *free = before;
    before = last;
    last = now;
    now = free;
  }
  return last[b.size()];
}

} // namespace

void Piece::append_to(util::string &out) const
{
  switch (kind_) {
    case Kind::text:
      out.append(text_.data(), text_.size());
      break;
    case Kind::quoted:
      out += '`';
      out.append(text_.data(), std::min(text_.size(), kMostQuoted));
      if (text_.size() > kMostQuoted) {
        out.append("...", 3);
      }
      out += '`';
      break;
    case Kind::whole:
    case Kind::number: {
      char buffer[64];
      const std::to_chars_result end = kind_ == Kind::whole ? std::to_chars(buffer, buffer + sizeof(buffer), whole_)
                                                            : std::to_chars(buffer, buffer + sizeof(buffer), number_);
      out.append(buffer, size_t(end.ptr - buffer));
      break;
    }
  }
}

bool set_fault(ReadFault &fault, Position at, std::initializer_list<Piece> pieces)
{
  if (fault.text.size()) {
    return false;
  }
  fault.line = at.line;
  fault.column = at.column;
  for (const Piece &piece : pieces) {
    piece.append_to(fault.text);
  }
  return false;
}

void Suggestion::consider(std::string_view name)
{
  if (unknown_.size() > kLongestName || name.size() > kLongestName) {
    return;
  }
  const int distance = edit_distance(unknown_, name);
  if (distance < best_distance_ && 3 * distance <= int(std::max(unknown_.size(), name.size()))) {
    best_distance_ = distance;
    best_ = name;
  }
}

} // namespace ubertopo::implicit::lang
