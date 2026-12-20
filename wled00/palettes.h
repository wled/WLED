#pragma once
#ifndef WLED_PALETTES_H
#define WLED_PALETTES_H
#include <stdint.h>
#include <cstring>
#include <vector>
#include "const.h"
#include "src/dependencies/fastled_slim/fastled_slim.h"

// Built-in palettes, used in colors.h
extern const uint8_t PartyColors_gc22_gp[];
extern const uint8_t* const gGradientPalettes[];

/* WLEDpalette16 is stored as 16 color keys with positions and RGB (4 bytes per key)
 There are four "types" of palettes:
 - compact storage in RAM or Flash, only the used keys are stored
 - 16-key palette (WLEDpalette16) for fast processing / transitions (64 bytes)
 - 4-key  palette (WLEDpalette4), use to save RAM if 4 keys is enough (16 bytes)
 - full palette with 16 keys and two look-up tables for fast blending in colorFromPalette() (132 bytes)
custom palettes are stored in the compact format in an array, see CustomPaletteStore
usermodPalettes is a vector of 16-key palettes for maximum flexibilit
segment transition palettes are stored as 16bit palettes so they only have to be "equalized" once per transition
_currentPalette is the shared, full-sized palette with lookup tables, upated in beginDraw() per frame & per segment
the two random palettes are 16-key as well, could be 4-key but kept at 16 (simpler code at the expense of 96bytes of RAM)
*/

// 16-byte palette storage: 4 fixed color keys packed as 0xPP_RR_GG_BB at positions 0, 85, 170, 255.
// Used for random palettes where only 4 stops are needed, saving 48 bytes per instance vs WLEDpalette16.
struct WLEDpalette4 {
  uint32_t clrKeys[4]; // 16 B: 0xPP_RR_GG_BB (positions 0, 85, 170, 255)

  // Default constructor: solid black at positions 0, 85, 170, 255
  WLEDpalette4();
  // Create palette from four RGB colors
  WLEDpalette4(uint32_t c1, uint32_t c2, uint32_t c3, uint32_t c4);
  // Equality operator
  bool operator==(const WLEDpalette4& rhs) const { return memcmp(clrKeys, rhs.clrKeys, sizeof(clrKeys)) == 0; }
  // Inequality operator
  bool operator!=(const WLEDpalette4& rhs) const { return !(*this == rhs); }
};

// 64-byte palette storage: up to 16 color keys packed as 0xPP_RR_GG_BB (terminated by pos == 255).
// Used for stored palettes (usermod, transition) without carrying runtime lookup tables.
struct WLEDpalette16 {
  static constexpr uint8_t MAX_CLR_KEYS = 16;

  uint32_t clrKeys[MAX_CLR_KEYS]; // 64 B: 0xPP_RR_GG_BB (position 0..255 in bits 31..24)

  // Default constructor: solid black (pos 0 and pos 255)
  WLEDpalette16();
  // Create palette from a single RGB color
  explicit WLEDpalette16(uint32_t c1);
  // Create palette from two RGB colors
  WLEDpalette16(uint32_t c1, uint32_t c2);
  // Create palette from three RGB colors
  WLEDpalette16(uint32_t c1, uint32_t c2, uint32_t c3);
  // Create palette from four RGB colors
  WLEDpalette16(uint32_t c1, uint32_t c2, uint32_t c3, uint32_t c4);
  // Expand a 4-key palette into a 16-key palette
  explicit WLEDpalette16(const WLEDpalette4& src);
  // Equality operator
  bool operator==(const WLEDpalette16& rhs) const { return memcmp(clrKeys, rhs.clrKeys, sizeof(clrKeys)) == 0; }
  // Inequality operator
  bool operator!=(const WLEDpalette16& rhs) const { return !(*this == rhs); }
  // Return the number of active color keys up to and including pos == 255
  uint8_t countClrKeys() const;
  // Load stops from a PROGMEM gradient byte array ([pos, r, g, b], ...)
  void loadFromProgmemGradient(const uint8_t* gp);
  // Load stops from a RAM gradient byte array (resamples to 16 uniform stops if >16)
  // maxStops optionally bounds scanning for untrusted buffers (0 = scan up to 32 stops until pos == 255)
  void loadFromDynamicGradient(const uint8_t* gp, uint8_t maxStops = 0);
  // Legacy FastLED compatibility alias: load stops from a RAM gradient byte array
  inline WLEDpalette16& loadDynamicGradientPalette(const uint8_t* gp) { loadFromDynamicGradient(gp); return *this; }
  // Load 16 evenly spaced RGB colors from RAM
  void loadFrom16Colors(const uint32_t* colors);
  // Load 16 evenly spaced RGB colors from PROGMEM
  void loadFromProgmem16Colors(const uint32_t* colors);
};

// Active 132-byte palette lookup cache with O(1) nibble-bucketed key lookup and DRAM reciprocals.
// Instantiated for the active segment palette (built once per frame in Segment::beginDraw()) or temporary lookups.
struct WLEDpalette : WLEDpalette16 {
  // clrKeys are inherited from WLEDpalette16
  uint16_t invWidth[MAX_CLR_KEYS]; // 32 B: Q0.16 reciprocal round(65535 / width) in DRAM for fast blending
  uint8_t  buckets[32];            // 32 B: 64 x 4-bit color-key indices (bucket = index >> 2)
  uint8_t  numClrKeys;

  // Default constructor: solid black with built lookup tables
  WLEDpalette();
  // Create active palette from a WLEDpalette16 and build lookup tables
  WLEDpalette(const WLEDpalette16& src);
  // Copy color keys from a WLEDpalette16 and rebuild lookup tables
  WLEDpalette& operator=(const WLEDpalette16& src);
  // Build interval reciprocal and nibble-bucket lookup tables from clrKeys[]
  void buildTables();
  // Copy stops from a WLEDpalette16 and rebuild lookup tables
  void loadFromClrKeys(const WLEDpalette16& src);
  // Load stops from a PROGMEM gradient byte array and rebuild lookup tables
  void loadFromProgmemGradient(const uint8_t* gp);
  // Load stops from a RAM gradient byte array and rebuild lookup tables
  void loadFromDynamicGradient(const uint8_t* gp, uint8_t maxStops = 0);
  // Legacy FastLED compatibility alias: load stops from a RAM gradient byte array and rebuild lookup tables
  inline WLEDpalette& loadDynamicGradientPalette(const uint8_t* gp) { loadFromDynamicGradient(gp); return *this; }
};

// Equalize color-key counts of two palettes by bisecting the widest intervals in the shorter one
void equalizePaletteKeys(WLEDpalette16 &a, WLEDpalette16 &b);
// Morph stop positions and RGB colors from `from` to `to` using 16-bit progress (0..65535)
void morphPalette(WLEDpalette16 &out, const WLEDpalette16 &from, const WLEDpalette16 &to, uint16_t prog16);
// Compatibility shim for legacy callers / external usermods
void nblendPaletteTowardPalette(WLEDpalette16 &current, const WLEDpalette16 &target, uint8_t maxChanges);
// AI: end

[[gnu::hot, gnu::pure]] uint32_t ColorFromPalette(const WLEDpalette &pal, unsigned index, uint8_t brightness = (uint8_t)255U, TBlendType blendType = LINEARBLEND);
WLEDpalette4 generateHarmonicRandomPalette(const WLEDpalette4 &basepalette);
WLEDpalette4 generateRandomPalette();

// Palette registered by a usermod at fixed IDs (255, 254, 253... 201).
// Display name is "name: palName" (if palName non-null) or falls back to "name index" (e.g. "AudioReactive 1"), see util.cpp
struct UsermodPalette {
  WLEDpalette16 palette;
  const char      *name;      // PROGMEM base name string (must not be nullptr), this name is used in removeUsermodPalettes()
  uint8_t          palIndex;  // index of the palette for a usermod
  const char      *palName;   // optional PROGMEM display name; if set, shown as "name: palName" (e.g. "AudioReactive: Audio Responsive Hue"), otherwise falls back to "name index"
};

// AI: below section was generated by an AI
// Single packed heap buffer for user custom palettes (/paletteN.json).
// Layout: [uint16_t offsets[count] | uint8_t stopData[...]] with 4 bytes/stop ([pos, r, g, b], terminated by pos == 255).
struct CustomPaletteStore {
  uint8_t *buf   = nullptr;
  uint8_t  count = 0;

  // Number of loaded custom palettes (including gray placeholders)
  inline size_t size() const { return count; }
  // Return pointer to packed [pos, r, g, b] stop bytes for palette idx, or nullptr if out of bounds
  inline const uint8_t *operator[](size_t idx) const {
    if (!buf || idx >= count) return nullptr;
    uint16_t offset;
    memcpy(&offset, buf + idx * sizeof(uint16_t), sizeof(uint16_t)); // avoid unaligned 16-bit read
    return buf + count * sizeof(uint16_t) + offset;               // stop data starts right after offset table
  }
  // Free the packed buffer and reset palette count to zero
  void clear();
};
// AI: end

void loadCustomPalettes();
size_t removeUsermodPalettes(const char *name); // remove all entries from usermodPalettes whose name pointer matches 'name'
extern CustomPaletteStore customPalettes;
extern std::vector<UsermodPalette> usermodPalettes;
inline size_t getPaletteCount() { return FIXED_PALETTE_COUNT + usermodPalettes.size() + customPalettes.size(); }

#endif // WLED_PALETTES_H
