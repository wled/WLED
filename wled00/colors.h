#pragma once
#ifndef WLED_COLORS_H
#define WLED_COLORS_H
#include <vector>
#include "src/dependencies/fastled_slim/fastled_slim.h"
/*
 * Color structs and color utility functions
 */
/*
  Note on color types and conversions:
  - WLED uses 32bit colors (RGBW), if possible, use CRGBW instead of CRGB for better performance (no conversion in setPixelColor)
  - use CRGB if RAM usage is of concern (i.e. for larger color arrays)
  - direct conversion (assignment or construction) from CHSV/CHSV32 to CRGB/CRGBW use the "rainbow" method (nicer colors, see fastled documentation)
  - converting CRGB(W) to HSV32 color is quite accurate but still not 100% (but much more accurate than fastled's "hsv2rgb_approximate" function)
  - when converting CRGB(W) to HSV32 and back, "hsv2rgb_spectrum" preserves the colors better than the _rainbow version
  - to manipulate an RGB color in HSV space, use the adjust_color function or the CRGBW.adjust_hue method

  Some functions in this file are derived from FastLED (https://github.com/FastLED/FastLED) licensed under the MIT license.
  See /src/dependencies/fastled_slim/LICENSE.txt for details.
*/

// 32bit color mangling macros
#define RGBW32(r,g,b,w) (uint32_t((byte(w) << 24) | (byte(r) << 16) | (byte(g) << 8) | (byte(b))))
#define R(c) (byte((c) >> 16))
#define G(c) (byte((c) >> 8))
#define B(c) (byte(c))
#define W(c) (byte((c) >> 24))

struct CctPixel {
  union {
    uint16_t wwcw; // Packed as 0xCWWW: cool white in the high byte, warm white in the low byte
    struct {
      uint8_t ww;
      uint8_t cw;
    };
  };
};

struct CRGBW; // forward declations
struct CHSV32;

// WLED gamma correction lookup tables with runtime-adjustable gamma
class WLEDGamma {
  public:
    [[gnu::hot]] static uint32_t inverseGamma32(uint32_t color);    // apply inverse Gamma to RGBW32 color
    static void calcGammaTable(float gamma);                        // re-calculates & fills gamma tables
    static inline uint8_t rawGamma8(uint8_t val) { return gammaT[val]; }            // get value from Gamma table
    static inline uint8_t rawInverseGamma8(uint8_t val) { return gammaT_inv[val]; } // get value from inverse Gamma table
    static inline uint32_t Correct32(uint32_t color) {                              // apply Gamma to RGBW32 color
      return RGBW32(gammaT[R(color)], gammaT[G(color)], gammaT[B(color)], gammaT[W(color)]);
    }
  private:
    static uint8_t gammaT[];
    static uint8_t gammaT_inv[];
};
#define gamma32(c) WLEDGamma::Correct32(c)
#define gamma8(c)  WLEDGamma::rawGamma8(c)
#define gamma32inv(c) WLEDGamma::inverseGamma32(c)
#define gamma8inv(c)  WLEDGamma::rawInverseGamma8(c)
[[gnu::hot, gnu::pure]] uint32_t color_blend(uint32_t c1, uint32_t c2 , uint8_t blend);
inline uint32_t color_blend16(uint32_t c1, uint32_t c2, uint16_t b) { return color_blend(c1, c2, b >> 8); };
[[gnu::hot, gnu::pure]] uint32_t color_add(uint32_t, uint32_t, bool preserveCR = false);
[[gnu::hot, gnu::pure]] uint32_t color_fade(uint32_t c1, uint8_t amount, bool video = false);
void adjust_color(CRGBW& rgb, int32_t hueShift, int32_t satChange,int32_t valueChange);

[[gnu::hot, gnu::pure]] uint32_t ColorFromPalette(const CRGBPalette16 &pal, unsigned index, uint8_t brightness = (uint8_t)255U, TBlendType blendType = LINEARBLEND);
CRGBPalette16 generateHarmonicRandomPalette(const CRGBPalette16 &basepalette);
CRGBPalette16 generateRandomPalette();
// Palette registered by a usermod at fixed IDs (255, 254, 253... 201).
// Display name is "name: palName" (if palName non-null) or falls back to "name index" (e.g. "AudioReactive 1"), see util.cpp
struct UsermodPalette {
  CRGBPalette16 palette;
  const char   *name;      // PROGMEM base name string (must not be nullptr), this name is used in removeUsermodPalettes()
  uint8_t       palIndex;  // index of the palette for a usermod
  const char   *palName;   // optional PROGMEM display name; if set, shown as "name: palName" (e.g. "AudioReactive: Audio Responsive Hue"), otherwise falls back to "name index"
};

void loadCustomPalettes();
size_t removeUsermodPalettes(const char *name); // remove all entries from usermodPalettes whose name pointer matches 'name'
extern std::vector<CRGBPalette16> customPalettes;
extern std::vector<UsermodPalette> usermodPalettes;
inline size_t getPaletteCount() { return FIXED_PALETTE_COUNT + usermodPalettes.size() + customPalettes.size(); }

void hsv2rgb_spectrum(const CHSV32& hsv, CRGBW& rgb);
void hsv2rgb_spectrum(const CHSV& hsv, CRGB& rgb);
void rgb2hsv(const CRGBW& rgb, CHSV32& hsv);
CHSV rgb2hsv(const CRGB c);
void colorHStoRGB(uint16_t hue, byte sat, byte* rgb);
void colorKtoRGB(uint16_t kelvin, byte* rgb);
void colorCTtoRGB(uint16_t mired, byte* rgb); //white spectrum to rgb
void colorXYtoRGB(float x, float y, byte* rgb); // only defined if huesync disabled TODO
void colorRGBtoXY(const byte* rgb, float* xy); // only defined if huesync disabled TODO
void colorFromDecOrHexString(byte* rgb, const char* in);
bool colorFromHexString(byte* rgb, const char* in);
uint32_t colorBalanceFromKelvin(uint16_t kelvin, uint32_t rgb);
uint16_t approximateKelvinFromRGB(uint32_t rgb);
void setRandomColor(byte* rgb);

// fast scaling function for colors, performs color*scale/256 for all four channels, speed over accuracy
// note: inlining uses less code than actual function calls
static inline uint32_t fast_color_scale(const uint32_t c, const uint8_t scale) {
  uint32_t rb = (((c     & 0x00FF00FF) * scale) >> 8) &  0x00FF00FF;
  uint32_t wg = (((c>>8) & 0x00FF00FF) * scale)       & ~0x00FF00FF;
  return rb | wg;
}

// palettes
extern const TProgmemRGBPalette16 PartyColors_gc22 PROGMEM;
extern const TProgmemRGBPalette16* const fastledPalettes[];
extern const uint8_t* const gGradientPalettes[];


struct CHSV32 { // 32bit HSV color with 16bit hue for more accurate conversions
  union {
    struct {
        uint16_t h;  // hue
        uint8_t s;   // saturation
        uint8_t v;   // value
    };
    uint32_t hsv32;    // 32bit access
  };
  inline CHSV32() __attribute__((always_inline)) = default; // default constructor

  // allow construction from hue (ih), saturation (is), and value (iv)
  inline CHSV32(uint16_t ih, uint8_t is, uint8_t iv) __attribute__((always_inline)) // constructor from 16bit h, s, v
        : h(ih), s(is), v(iv) {}

  inline CHSV32(uint8_t ih, uint8_t is, uint8_t iv) __attribute__((always_inline)) // constructor from 8bit h, s, v
        : h((uint16_t)ih << 8), s(is), v(iv) {}

  inline CHSV32(const CHSV& chsv) __attribute__((always_inline))  // constructor from CHSV
    : h((uint16_t)chsv.h << 8), s(chsv.s), v(chsv.v) {}

  inline operator CHSV() const { return CHSV((uint8_t)(h >> 8), s, v); } // typecast to CHSV

  // construction from a 32bit rgb color (white channel is ignored)
  inline CHSV32(const CRGBW& rgb) __attribute__((always_inline));

  inline CHSV32& operator= (const CRGBW& rgb) __attribute__((always_inline)); // assignment from 32bit rgb color (white channel is ignored)
};

// CRGBW can be used to manipulate 32bit colors faster. However: if it is passed to functions, it adds overhead compared to a uint32_t color
// use with caution and pay attention to flash size. Usually converting a uint32_t to CRGBW to extract r, g, b, w values is slower than using bitshifts
// it can be useful to avoid back and forth conversions between uint32_t and fastled CRGB
struct CRGBW {
  union {
    uint32_t color32; // Access as a 32-bit value (0xWWRRGGBB)
    struct {
      uint8_t b;
      uint8_t g;
      uint8_t r;
      uint8_t w;
    };
    uint8_t raw[4];   // Access as an array in the order B, G, R, W (matches 32 bit colors)
  };

  // Default constructor
  inline CRGBW() __attribute__((always_inline)) = default;

  // Constructor from a 32-bit color (0xWWRRGGBB)
  constexpr CRGBW(uint32_t color) __attribute__((always_inline)) : color32(color) {}

  // Constructor with r, g, b, w values
  constexpr CRGBW(uint8_t red, uint8_t green, uint8_t blue, uint8_t white = 0) __attribute__((always_inline)) : b(blue), g(green), r(red), w(white) {}

  // Constructor from CRGB
  constexpr CRGBW(CRGB rgb) __attribute__((always_inline)) : b(rgb.b), g(rgb.g), r(rgb.r), w(0) {}

  // Constructor from CHSV32
  inline CRGBW(CHSV32 hsv) __attribute__((always_inline)) { hsv2rgb_rainbow(hsv.h, hsv.s, hsv.v, raw, true); }

  // Constructor from CHSV
  inline CRGBW(CHSV hsv) __attribute__((always_inline)) { hsv2rgb_rainbow(hsv.h<<8, hsv.s, hsv.v, raw, true); }

  // Access as an array
  inline const uint8_t& operator[](uint8_t x) const __attribute__((always_inline)) { return raw[x]; }

  // Assignment from 32-bit color
  inline CRGBW& operator=(uint32_t color) __attribute__((always_inline)) { color32 = color; return *this; }

  // Assignment from CHSV32
  inline CRGBW& operator=(CHSV32 hsv) __attribute__((always_inline)) { hsv2rgb_rainbow(hsv.h, hsv.s, hsv.v, raw, true); return *this; }

  // Assignment from CHSV
  inline CRGBW& operator=(CHSV hsv) __attribute__((always_inline)) { hsv2rgb_rainbow(hsv.h<<8, hsv.s, hsv.v, raw, true); return *this; }

  // Assignment from r, g, b, w
  inline CRGBW& operator=(const CRGB& rgb) __attribute__((always_inline)) { b = rgb.b; g = rgb.g; r = rgb.r; w = 0; return *this; }

  // Conversion operator to uint32_t
  inline operator uint32_t() const __attribute__((always_inline)) {
    return color32;
  }

  // adjust hue: input range is 256 for full color cycle, input can be negative
  inline void adjust_hue(int hueshift) __attribute__((always_inline)) {
    CHSV32 hsv = *this;
    hsv.h += hueshift << 8;
    hsv2rgb_spectrum(hsv, *this);
  }

  // get the average of the R, G, B and W values
  uint8_t getAverageLight() const {
    return (r + g + b + w) >> 2;
  }

  // get the average of the R, G, B values
  uint8_t getRGBaverage() const {
    return ((r + g + b) * 21846) >> 16; // x*21846>>16 is equal to "divide by 3"
  }
};

inline CHSV32::CHSV32(const CRGBW& rgb) {
  rgb2hsv(rgb, *this);
}

inline CHSV32& CHSV32::operator= (const CRGBW& rgb) { // assignment from 32bit rgb color (white channel is ignored)
  rgb2hsv(rgb, *this);
  return *this;
}

// explicit hsv2rgb conversions for compatibility
inline CRGBW hsv2rgb(const CHSV32& hsv) { return CRGBW(hsv); }
inline void  hsv2rgb(const CHSV32& hsv, CRGBW& rgb) { rgb = CRGBW(hsv); }
inline void  hsv2rgb(const CHSV32& hsv, uint32_t& rgb) { rgb = CRGBW(hsv).color32; }

// ---------------- LED color calibration (RGB / RGBW / RGBCCT) ----------------
// Input: 8-bit gamma-encoded color. Output: calibrated 8-bit RGBW/CCT or PWM duty cycles.

// user-tunable defaults and limits (good default values found for WS281x)
#define LED_K_COOL    6000
#define LED_K_WARM    3000
#define LED_TRIM_R    100
#define LED_TRIM_G    100
#define LED_TRIM_B    100
#define LED_TRIM_CW   90
#define LED_TRIM_WW   90
#define LED_CORR_R    30
#define LED_CORR_G    60
#define LED_CORR_B    10
#define LED_VIVIDNESS 60
#define LED_K_MIN     2200
#define LED_K_MAX     8000

// User settings of the color calibration (global or per bus); trims are in %.
struct ColorCalConfig {
  uint16_t kCool;
  uint16_t kWarm;
  uint8_t  corrR, corrG, corrB; // 0 = native LED gamut, 100 = sRGB
  uint8_t  trimR, trimG, trimB;
  uint8_t  trimCool, trimWarm;
  uint8_t  vividness;           // 0 = true sRGB (no boost), 100 = full peak restore
};

// Return default calibration settings.
static inline ColorCalConfig colorCalDefaults() {
  ColorCalConfig cfg = {
    LED_K_COOL, LED_K_WARM,
    LED_CORR_R, LED_CORR_G, LED_CORR_B,
    LED_TRIM_R, LED_TRIM_G, LED_TRIM_B,
    LED_TRIM_CW, LED_TRIM_WW,
    LED_VIVIDNESS
  };
  return cfg;
}

// Descriptor of one ColorCalConfig member, used to load, store and print all settings in a loop.
struct ColorCalField {
  char     key[3];   // 2-char JSON/form key + NUL
  uint8_t  offset;   // byte offset in ColorCalConfig
  uint16_t defVal;
  uint16_t minVal;
  uint16_t maxVal;
  // true if the member is stored as uint16_t (Kelvin values)
  bool isU16() const { return maxVal > 255; }
};
extern const ColorCalField colorCalFields[11]; // in flash on ESP8266: use colorCalReadField() to access members, only .key can be used directly (as a string)

// Copy a field descriptor from flash to RAM.
static inline ColorCalField colorCalReadField(const ColorCalField &field) {
  ColorCalField f;
  memcpy_P(&f, &field, sizeof(f));
  return f;
}

// Read the config member described by f.
static inline uint16_t colorCalGetField(const ColorCalConfig &cfg, const ColorCalField &f) {
  const uint8_t *p = reinterpret_cast<const uint8_t*>(&cfg) + f.offset;
  if (f.isU16()) { uint16_t v; memcpy(&v, p, sizeof(v)); return v; }
  return *p;
}

// Write the config member described by f, limited to its valid range.
static inline void colorCalSetField(ColorCalConfig &cfg, const ColorCalField &f, int val) {
  int clamped = val < (int)f.minVal ? (int)f.minVal : (val > (int)f.maxVal ? (int)f.maxVal : val);
  uint8_t *p = reinterpret_cast<uint8_t*>(&cfg) + f.offset;
  if (f.isU16()) { uint16_t v = (uint16_t)clamped; memcpy(p, &v, sizeof(v)); }
  else *p = (uint8_t)clamped;
}

// Check whether all fields match firmware defaults.
bool colorCalIsDefault(const ColorCalConfig &cfg);
// Enforce relational constraints (kCool > kWarm for dual-white buses); returns false if adjusted.
bool colorCalValidate(ColorCalConfig &cfg, uint8_t whiteCh);

// Output channels handled by the calibration.
enum class ColorCalMode : uint8_t { RGB = 0, RGBW = 1, RGBCCT = 2 };

// Runtime calibration state, allocated once globally or per bus with per-bus calibration active.
struct ColorCalState {
  const ColorCalConfig* config = nullptr;        // active config (bus or global)
  uint32_t kelvinScale = 0;                      // Q16: 255 / (kCool - kWarm), 0 if range invalid
  int16_t  matrix[9];                            // RGB -> drive matrix, Q14
  uint16_t coolWhiteDrive[3];                    // cool white drive contribution (Q14)
  uint16_t warmWhiteDrive[3];                    // warm white drive contribution (Q14)
  uint16_t vividnessQ12 = 0;                     // vividness blend factor in [0..4096]
  uint16_t channelGain[5];                       // per-channel gain (R, G, B, CW, WW) in [0..32768] (Q15)
  uint8_t  lastBri = 255;
  bool     gainsValid = false;
};

// Build runtime calibration state from config. Allocates the shared 16-bit decode table when use16bit is true (PWM buses).
bool colorCalInit(ColorCalState &state, const ColorCalConfig &config, bool use16bit = false);
// Return true if the shared 16-bit linear decode LUT has been allocated.
bool colorCalHasLut16();
// Invalidate shared runtime CCT/tint caches referencing a destroyed or reinitialized state.
void colorCalInvalidateCache(const ColorCalState *state);
// Apply calibration for 8-bit digital buses; returns calibrated RGBW32 and fills outCW/outWW for RGBCCT.
uint32_t colorCalApply8(ColorCalState &state, uint32_t color, uint8_t bri, int16_t cctValue, int8_t cctBlend, ColorCalMode mode, uint8_t &outCW, uint8_t &outWW);
// Apply calibration for PWM buses; writes calibrated duty cycles into duty[] (R, G, B, [W | WW, CW]).
void colorCalApplyPwm(ColorCalState &state, uint32_t color, int16_t cctValue, int8_t cctBlend, float pwmBri, ColorCalMode mode, unsigned *duty);

#endif