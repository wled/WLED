#include "wled.h"
#include <new>

namespace wled {

// Index of the usermod effect at this position in the list: follows the core effects, but is never EFFECT_INDEX_NONE
static int usermodIndex(int position) {
  const int index = MODE_COUNT + position;
  return index < EFFECT_INDEX_NONE ? index : index + 1;
}

// An effect added by a usermod. The link is kept here, so that core effects don't pay for it.
struct RuntimeEffect : Effect {
  RuntimeEffect* next = nullptr;
  RuntimeEffect(const char* data, effect_function fcn) : Effect(data, fcn) {}
};

// The list only grows and never moves an effect, so pointers and indices stay valid
static RuntimeEffect* firstRuntimeEffect = nullptr;

// Core effects are identified by their address (compared as integers, because effect may not point into the table)
static bool isCoreEffect(const Effect* effect) {
  return reinterpret_cast<uintptr_t>(effect) - reinterpret_cast<uintptr_t>(Effects::coreTable.fx) < sizeof(Effects::coreTable.fx);
}

// Exact lookup: core table first, then usermod effects
const Effect* Effects::at(int index) {
  if (index < 0) return nullptr;
  if (index < MODE_COUNT) return coreTable.fx[index].data ? &coreTable.fx[index] : nullptr;
  if (index == EFFECT_INDEX_NONE) return nullptr;
  int position = index - MODE_COUNT - (index > EFFECT_INDEX_NONE ? 1 : 0);
  const RuntimeEffect* effect = firstRuntimeEffect;
  while (effect && position-- > 0) effect = effect->next;
  return effect;
}

// Lookup for input: a core effect that isn't compiled in selects the next one
const Effect* Effects::fromIndex(int index) {
  if (index >= 0) while (index < MODE_COUNT && !at(index)) index++;
  return at(index);
}

// Whether text is the key or the name of the effect with this metadata: one of the parts that end at '|', '@' or the end of the string.
// Reads aligned 32-bit words, the only fast way to read flash on ESP8266: the search goes through all effects.
// May read up to 3 bytes beyond the string, within its last word.
static bool matchesKeyOrName(const char* data, const char* text) {
  const uintptr_t address = reinterpret_cast<uintptr_t>(data);
  const volatile uint32_t* word = reinterpret_cast<const volatile uint32_t*>(address & ~uintptr_t(3)); // volatile: keeps the compiler from reading single bytes
  unsigned bytesLeft = 4 - (address & 3);
  uint32_t bytes = *word >> (8 * (address & 3)); // the next character is in the lowest byte
  const char* expected = text; // nullptr if this part is different
  for (;;) {
    const char c = bytes & 0xFF;
    if (c == '|' || c == '@' || c == '\0') {
      if (expected && *expected == '\0') return true;
      if (c != '|') return false;
      expected = text; // the name follows
    } else if (expected) {
      expected = (c == *expected) ? expected + 1 : nullptr;
    }
    if (--bytesLeft) bytes >>= 8;
    else { bytes = *++word; bytesLeft = 4; }
  }
}

// The first effect whose key or name matches. Names are accepted so that an effect can get a new key: presets with the old one
// still work if it is kept as the name. This is a single pass on purpose, a key has no priority over the name of an earlier
// effect: keys and names are expected to be unique, so there is no rule to resolve duplicates.
// Usermod effects first: saved state has keys only for these, and going through the core effects is slow
const Effect* Effects::find(const char* text) {
  if (text[0] == '\0') return nullptr;
  for (const RuntimeEffect* effect = firstRuntimeEffect; effect; effect = effect->next) if (matchesKeyOrName(effect->data, text)) return effect;
  for (const Effect& effect : coreTable.fx) if (effect.data && matchesKeyOrName(effect.data, text)) return &effect;
  return nullptr;
}

// The index follows from where the effect is stored
int Effects::indexOf(const Effect* effect) {
  if (isCoreEffect(effect)) return effect - coreTable.fx;
  int position = 0;
  for (const RuntimeEffect* other = firstRuntimeEffect; other; other = other->next, position++) if (other == effect) return usermodIndex(position);
  return EFFECT_INDEX_NONE;
}

// Without usermod effects this is the end of the core table, even if its last slot is empty
int Effects::getHighestIndex() {
  int count = 0;
  for (const RuntimeEffect* effect = firstRuntimeEffect; effect; effect = effect->next) count++;
  return count ? usermodIndex(count - 1) : MODE_COUNT - 1;
}

// The core table, skipping empty slots, then the effects added by usermods
const Effect* Effects::next(const Effect* effect) {
  if (!isCoreEffect(effect)) return static_cast<const RuntimeEffect*>(effect)->next;
  while (++effect != std::end(coreTable.fx)) if (effect->data) return effect;
  return firstRuntimeEffect;
}

// Number of effects before this one, or of all effects
static int countEffects(const Effect* end = nullptr) {
  int count = 0;
  for (const Effect* effect : Effects::all()) {
    if (effect == end) break;
    count++;
  }
  return count;
}

// Picks by position, so that gaps don't bias the result
const Effect* Effects::random() {
  return (EffectRef() + hw_random16(countEffects())).get();
}

// Appends to the usermod effects; allocates only the small Effect, not its metadata
const Effect* Effects::addEffect(const char* data, effect_function fcn) {
  if (!data || !fcn) return nullptr;
  RuntimeEffect* effect = new (std::nothrow) RuntimeEffect(data, fcn);  // stays registered, so it is never freed
  if (!effect) {
    DEBUG_PRINTF_P("WARNING: out of memory, could not add effect: %s\n", data);
    return nullptr;
  }
  RuntimeEffect** end = &firstRuntimeEffect;
  while (*end) end = &(*end)->next;
  *end = effect;
  return effect;
}

/*
 * Metadata: "Key|Name@sliders;colors;palette;flags;defaults", in flash; "|Name" is optional.
 * Plain byte reads are safe there: ESP8266 builds handle them with NON32XFER_HANDLER. The _P functions are used where one
 * reads its flash argument faster.
 */

// First position of a separator between start and end, or end
static const char* findBefore(const char* start, const char* end, char separator) {
  const void* found = memchr(start, separator, end - start); // must not read past end: that would be slow in flash
  return found ? static_cast<const char*>(found) : end;
}

// End of the part with the key and the name
static const char* nameEnd(const char* data) {
  const char* end = strchr(data, '@');
  return end ? end : data + strlen_P(data);
}

std::string_view Effect::key() const {
  return std::string_view(data, findBefore(data, nameEnd(data), '|') - data);
}

std::string_view Effect::name() const {
  const char* end = nameEnd(data);
  const char* separator = findBefore(data, end, '|');
  const char* start = separator == end ? data : separator + 1;
  return std::string_view(start, end - start);
}

const char* Effect::metadata() const {
  const char* start = strchr(data, '@');
  return start ? start + 1 : "";
}

// The labels are a comma-separated list in the first section; "!" stands for the standard label
std::string_view Effect::sliderLabel(unsigned slider) const {
  const char* label = metadata();
  const char* end = strchr(label, ';');
  if (!end) {  // without that section, all effects use the speed and intensity sliders
    if (slider >= 2) return "";
  } else {
    for (unsigned i = 0; i < slider; i++) {
      label = findBefore(label, end, ',');
      if (label == end) return "";
      label++; // skip ','
    }
    end = findBefore(label, end, ',');
    const std::string_view text(label, end - label);
    if (text != "!") return text;
  }
  switch (slider) {
    case 0:  return "FX Speed";
    case 1:  return "FX Intensity";
    case 2:  return "FX Custom 1";
    case 3:  return "FX Custom 2";
    case 4:  return "FX Custom 3";
    default: return "FX Custom";
  }
}

int Effect::defaultValue(const char* key) const {
  return EffectDefaults(this).value(key);
}

EffectDefaults::EffectDefaults(EffectRef effect) {
  strncpy_P(_metadata, effect->data, sizeof(_metadata) - 1);
  _metadata[sizeof(_metadata) - 1] = '\0';
  const char* separator = strrchr(_metadata, ';');
  _section = separator ? separator + 1 : nullptr;
}

// The defaults are "key=value,..." in the last section, e.g. "sx=16,ix=240"
int EffectDefaults::value(const char* key) const {
  char name[8]; // keys have 2 or 3 characters
  strncpy_P(name, key, sizeof(name) - 1); // so that the loop only reads RAM; string literals are in flash on ESP8266
  name[sizeof(name) - 1] = '\0';
  for (const char* item = _section; item; ) {
    const char* expected = name;
    while (*expected && *item == *expected) { item++; expected++; }
    if (*expected == '\0' && *item == '=') return atoi(item + 1);
    while (*item && *item != ',') item++;
    item = *item ? item + 1 : nullptr;
  }
  return -1;
}

// Steps are reduced to less than one round forward, so this needs no way back
EffectRef& EffectRef::step(int steps) {
  const int count = countEffects();
  steps %= count;
  if (steps < 0) steps += count;
  while (steps-- > 0) ++*this;
  return *this;
}

// Distance in existing effects
int operator-(EffectRef a, EffectRef b) {
  return countEffects(a.get()) - countEffects(b.get());
}

// What must not compile, because it would silently go wrong with indices above 255
static_assert(!std::is_convertible<uint8_t, EffectRef>::value, "a byte must go through Effects::fromIndex()");
static_assert(!std::is_convertible<EffectRef, int>::value && !std::is_convertible<EffectRef, uint8_t>::value, "an effect must not turn into a number");
static_assert(!std::is_convertible<EffectRef, bool>::value && !std::is_convertible<EffectRef, const Effect*>::value, "an effect must not turn into a condition");

// Effects::next() relies on every effect being in the list
static_assert(!std::is_constructible<Effect, const char*, effect_function>::value && !std::is_copy_constructible<Effect>::value, "only the effect list creates effects");

} // namespace wled


/*
 * Deprecated functions for usermods; they copy into a buffer. maxLen excludes the terminator only in extractModeName().
 */

// copies length characters at most, and terminates the string; returns its length
static uint8_t copyString(std::string_view src, char *dest, size_t length)
{
  length = std::min(src.size(), length);
  memcpy_P(dest, src.data(), length);
  dest[length] = '\0';
  return length;
}

uint8_t extractModeName(wled::EffectRef mode, wled::EffectNamesTag, char *dest, uint8_t maxLen)
{
  return copyString(mode->name(), dest, maxLen);
}

// also gives the default value of the slider in var, or of the palette for slider 255, if there is one
uint8_t extractModeSlider(wled::EffectRef mode, uint8_t slider, char *dest, uint8_t maxLen, uint8_t *var)
{
  if (slider == 255) {
    const char* colors = strchr(mode->metadata(), ';');
    if (!colors) return copyString("", dest, 0);
    const char* palette = strchr(colors + 1, ';');
    if (var && palette) {
      const char *value = palette + 1, *end = wled::findBefore(value, value + strlen_P(value), ';');
      if (!isdigit(*value)) value = wled::findBefore(value, end, '=') + 1;
      if (value < end) *var = atoi(value);
    }
    return copyString("pal", dest, maxLen - 1);
  }
  static const char* const keys[] PROGMEM = {"sx", "ix", "c1", "c2", "c3", "o1", "o2", "o3"};
  if (var && slider < 8) {
    int value = mode->defaultValue(keys[slider]);
    if (value >= 0) *var = value;
  }
  return copyString(mode->sliderLabel(slider), dest, maxLen - 1);
}

int16_t extractModeDefaults(wled::EffectRef mode, const char *segVar)
{
  return mode->defaultValue(segVar);
}
