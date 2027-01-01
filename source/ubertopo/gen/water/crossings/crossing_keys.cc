#include "ubertopo/gen/water/crossings/crossing_keys.h"

#include <algorithm>

namespace ubertopo::water {

using proc::append;
using proc::append_int;
using proc::view;

static bool is_taken(const Vector<string> &names, const string &name)
{
  return std::any_of(names.begin(), names.end(), [&](const string &other) { return view(other) == view(name); });
}

/* `B` for 1, `Z` for 25, `AA` for 26. */
static string letters(int number)
{
  string out;
  for (int rest = number + 1; rest > 0; rest = (rest - 1) / 26) {
    const char letter[2] = {char('A' + (rest - 1) % 26), 0};
    out = string(letter) + out;
  }
  return out;
}

/* A name for each source, and no name twice. Keys come first, so that they stay as they are. */
static Vector<string> source_names(const Water &water)
{
  const Vector<WaterSource> &sources = water.sources();
  Vector<string> out;
  out.resize(sources.size());
  for (const bool with_key : {true, false}) {
    for (int i = 0; i < int(sources.size()); i++) {
      if ((sources[i].key.size() > 0) != with_key) {
        continue;
      }
      const string base = with_key ? sources[i].key : string(sources[i].kind == WaterKind::River ? "river" : "lake");
      string name = base;
      for (int number = 1; is_taken(out, name); number++) {
        name = base + " " + letters(number);
      }
      out[i] = name;
    }
  }
  return out;
}

Vector<string> crossing_keys(const Water &water, const Vector<OverWater> &stretches)
{
  const Vector<string> names = source_names(water);
  Vector<string> out;
  for (const OverWater &it : stretches) {
    const string &name = names[it.source - 1];
    string key = name;
    /* a lake can have a key such as `river 2` */
    for (int number = it.earlier + 1; number > 1 || is_taken(out, key); number++) {
      key = name + " ";
      append_int(key, number);
      if (!is_taken(out, key) && !is_taken(names, key)) {
        break;
      }
    }
    out.append(std::move(key));
  }
  return out;
}

} // namespace ubertopo::water
