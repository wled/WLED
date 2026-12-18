#include "wled.h"
#include "fcn_declare.h"
#include "colors.h"

/*
 * Color conversion & utility methods
 */

/*
 * FastLED Reference
 * -----------------
 * functions in this file derived from FastLED @ 3.6.0 (https://github.com/FastLED/FastLED) are marked with a comment containing "derived from FastLED"
 * those functions are therefore licensed under the MIT license See /src/dependencies/fastled_slim/LICENSE.txt for details.
 */

/*
 * color blend function
 * the calculation for each color is: result = (C1*(256-blend)+C2+C2*blend) / 256
 */
uint32_t WLED_O2_ATTR IRAM_ATTR color_blend(uint32_t color1, uint32_t color2, uint8_t blend) {
  // min / max blend checking is omitted: calls with 0 or 255 are rare, checking lowers overall performance
  const uint32_t TWO_CHANNEL_MASK = 0x00FF00FF;     // mask for R and B channels or W and G if negated (poorman's SIMD; https://github.com/wled/WLED/pull/4568#discussion_r1986587221)
  uint32_t rb1 =  color1       & TWO_CHANNEL_MASK;  // extract R & B channels from color1
  uint32_t wg1 = (color1 >> 8) & TWO_CHANNEL_MASK;  // extract W & G channels from color1 (shifted for multiplication later)
  uint32_t rb2 =  color2       & TWO_CHANNEL_MASK;  // extract R & B channels from color2
  uint32_t wg2 = (color2 >> 8) & TWO_CHANNEL_MASK;  // extract W & G channels from color2 (shifted for multiplication later)
  uint32_t rb3 = ((((rb1 << 8) | rb2) + (rb2 * blend) - (rb1 * blend)) >> 8) &  TWO_CHANNEL_MASK; // blend red and blue
  uint32_t wg3 = ((((wg1 << 8) | wg2) + (wg2 * blend) - (wg1 * blend)))      & ~TWO_CHANNEL_MASK; // negated mask for white and green
  return rb3 | wg3;
}

/*
 * color add function that preserves ratio
 * original idea: https://github.com/wled-dev/WLED/pull/2465 by https://github.com/Proto-molecule
 * speed optimisations by @dedehai
 */
uint32_t WLED_O2_ATTR color_add(uint32_t c1, uint32_t c2, bool preserveCR)
{
  if (c1 == BLACK) return c2;
  if (c2 == BLACK) return c1;
  const uint32_t TWO_CHANNEL_MASK = 0x00FF00FF; // mask for R and B channels or W and G if negated
  uint32_t rb = ( c1     & TWO_CHANNEL_MASK) + ( c2     & TWO_CHANNEL_MASK); // mask and add two colors at once
  uint32_t wg = ((c1>>8) & TWO_CHANNEL_MASK) + ((c2>>8) & TWO_CHANNEL_MASK);

  if (preserveCR) { // preserve color ratios
    uint32_t overflow = (rb | wg) & 0x01000100; // detect overflow by checking 9th bit
    if (overflow) {
      uint32_t r = rb >> 16; // extract single color values
      uint32_t b = rb & 0xFFFF;
      uint32_t w = wg >> 16;
      uint32_t g = wg & 0xFFFF;
      uint32_t maxval = (r > g) ? ((r > b) ? r : b) : ((g > b) ? g : b); // find max value. note: faster than using max() function or on par
      maxval = (w > maxval) ? w : maxval; // check white channel as well to avoid division by zero in pure white input
      const uint32_t scale = (uint32_t(255)<<8) / maxval; // division of two 8bit (shifted) values does not work -> use bit shifts and multiplaction instead
      rb = ((rb * scale) >> 8) &  TWO_CHANNEL_MASK;
      wg =  (wg * scale)       & ~TWO_CHANNEL_MASK;
    } else wg <<= 8; //shift white and green back to correct position
  } else {
    // branchless per-channel saturation to 255 (extract 9th bit, subtract 1 if it is set, mask with 0xFF, input is 0xFF+0xFF=0x1EF max)
    // example with overflow: input: 0x01EF01EF -> (0x0100100 - 0x00010001) = 0x00FF00FF -> input|0x00FF00FF = 0x00FF00FF (saturate)
    // example without overflow: input: 0x007F007F -> (0x00000000 - 0x00000000) = 0x00000000 -> input|0x00000000 = input  (no change)
    rb |= ((rb & 0x01000100) - ((rb >> 8) & 0x00010001)) & 0x00FF00FF;
    wg |= ((wg & 0x01000100) - ((wg >> 8) & 0x00010001)) & 0x00FF00FF;
    wg <<= 8; // restore WG position
  }
  return rb | wg;
}

/*
 * fades color toward black
 * if using "video" method the resulting color will not become black unless it is already black or distorts the hue
 */

uint32_t IRAM_ATTR color_fade(uint32_t c1, uint8_t amount, bool video) {
  if (c1 == BLACK) return 0;           // fast path early exit
  if (amount == 255) return c1;        // no change
  else if (amount == 0) return BLACK;  // full fade (rarely used)
  const uint32_t TWO_CHANNEL_MASK = 0x00FF00FF;
  uint32_t rb = c1 & TWO_CHANNEL_MASK; // extract R and B channels
  uint32_t wg = (c1 >> 8) & TWO_CHANNEL_MASK; // extract W and G channels (shifted for multiplication)

  // video scaling: colors do not dim to zero if they started non-zero unless they distort the hue
  if (video) {
    uint8_t r = byte(rb>>16), g = byte(wg), b = byte(rb), w = byte(wg>>16); // extract r, g, b, w channels from original color (wg is shifted)
    uint8_t maxc = (r > g) ? r : g;           // determine dominant channel for hue preservation
    maxc = (maxc > b) ? maxc : b;
    uint32_t thr = (uint32_t)((maxc>>1) + 1); // 50%, +1 to avoid wash-out of dark colors
    thr |= (thr<<16); // threshold for both color lanes
    // check threshold: set the MSB of each channel and if the subtraction is "negative" (channel < threshold) the MSB gets cleared
    uint32_t domRB = (((rb | 0x80008000) - thr) & 0x80008000) >> 15; // after shifting, the LSB of each 16bit lane is set if the channel is dominant
    uint32_t domWG = (((wg | 0x80008000) - thr) & 0x80008000) >> 7;  // wg use the upper bytes so dont shift all the way down
    // scale and add dominant channel bit for color-biasing and rounding
    uint32_t rb_scaled = (((rb * amount) >> 8) & TWO_CHANNEL_MASK) + domRB;
    uint32_t wg_scaled = ((wg * amount) & ~TWO_CHANNEL_MASK) + domWG;
    return (rb_scaled | wg_scaled);
  }
  uint32_t rb_scaled = ((rb * (amount + 1)) >> 8) & TWO_CHANNEL_MASK; // scale red and blue
  uint32_t wg_scaled = ((wg * (amount + 1)) & ~TWO_CHANNEL_MASK);     // scale white and green
  return (rb_scaled | wg_scaled);
}

/*
 * color adjustment in HSV color space (converts RGB to HSV and back), color conversions are not 100% accurate!
 * shifts hue, increase brightness, decreases saturation (if not black)
 * note: inputs are 32bit to speed up the function, useful input value ranges are -255 to +255
 * note2: if only one hue change is needed, use CRGBW.adjust_hue() instead (much faster)
 */
WLED_O3_ATTR void adjust_color(CRGBW& rgb, int32_t hueShift, int32_t satChange, int32_t valueChange) {
  if(rgb.color32 == 0 && valueChange <= 0) return; // black and no value change -> return black
  CHSV32 hsv;
  rgb2hsv(rgb, hsv); //convert to HSV
  hsv.h += (hueShift << 8); // shift hue (hue is 16 bits)
  hsv.s = (int)hsv.s + satChange < 0 ? 0 : ((int)hsv.s + satChange > 255 ? 255 : (int)hsv.s + satChange);
  hsv.v = (int)hsv.v + valueChange < 0 ? 0 : ((int)hsv.v + valueChange > 255 ? 255 : (int)hsv.v + valueChange);
  hsv2rgb_spectrum(hsv, rgb); // convert back to RGB
}

// AI: below section was generated by an AI
WLEDpalette4::WLEDpalette4() {
  points[0] = 0x00000000U;
  points[1] = 85U  << 24;
  points[2] = 170U << 24;
  points[3] = 0xFF000000U;
}

WLEDpalette4::WLEDpalette4(uint32_t c1, uint32_t c2, uint32_t c3, uint32_t c4) {
  points[0] = c1 & 0x00FFFFFFU;
  points[1] = (85U  << 24) | (c2 & 0x00FFFFFFU);
  points[2] = (170U << 24) | (c3 & 0x00FFFFFFU);
  points[3] = 0xFF000000U  | (c4 & 0x00FFFFFFU);
}

WLEDpalette16::WLEDpalette16() {
  memset(points, 0, sizeof(points));
  points[1] = 0xFF000000U; // solid black: pos 0 and pos 255 (guarantees >= 2 points)
}

WLEDpalette16::WLEDpalette16(uint32_t c1) {
  uint32_t rgb = c1 & 0x00FFFFFFU;
  memset(points, 0, sizeof(points));
  points[0] = rgb;
  points[1] = 0xFF000000U | rgb;
}

WLEDpalette16::WLEDpalette16(uint32_t c1, uint32_t c2) {
  memset(points, 0, sizeof(points));
  points[0] = c1 & 0x00FFFFFFU;
  points[1] = 0xFF000000U | (c2 & 0x00FFFFFFU);
}

WLEDpalette16::WLEDpalette16(uint32_t c1, uint32_t c2, uint32_t c3) {
  memset(points, 0, sizeof(points));
  points[0] = c1 & 0x00FFFFFFU;
  points[1] = (128U << 24) | (c2 & 0x00FFFFFFU);
  points[2] = 0xFF000000U  | (c3 & 0x00FFFFFFU);
}

WLEDpalette16::WLEDpalette16(uint32_t c1, uint32_t c2, uint32_t c3, uint32_t c4)
  : WLEDpalette16(WLEDpalette4(c1, c2, c3, c4)) {}

WLEDpalette16::WLEDpalette16(const WLEDpalette4& src) {
  memset(points, 0, sizeof(points));
  memcpy(points, src.points, sizeof(src.points));
}

uint8_t WLEDpalette16::countPoints() const {
  for (uint8_t i = 0; i < MAX_POINTS; i++) {
    if ((points[i] >> 24) == 255) return i + 1;
  }
  return MAX_POINTS;
}

void WLEDpalette16::loadFrom16Colors(const uint32_t* colors) {
  for (uint8_t i = 0; i < MAX_POINTS; i++) {
    uint8_t pos = i * 17;
    points[i] = ((uint32_t)pos << 24) | (colors[i] & 0x00FFFFFFU);
  }
}

void WLEDpalette16::loadFromProgmem16Colors(const uint32_t* colors) {
  for (uint8_t i = 0; i < MAX_POINTS; i++) {
    uint8_t pos = i * 17;
    points[i] = ((uint32_t)pos << 24) | (pgm_read_dword(colors + i) & 0x00FFFFFFU);
  }
}

void WLEDpalette16::loadFromProgmemGradient(const uint8_t* gp) {
  memset(points, 0, sizeof(points));
  for (uint8_t i = 0; i < MAX_POINTS; i++) {
    uint8_t pos = pgm_read_byte(gp++);
    uint8_t r   = pgm_read_byte(gp++);
    uint8_t g   = pgm_read_byte(gp++);
    uint8_t b   = pgm_read_byte(gp++);
    points[i] = ((uint32_t)pos << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    if (pos == 255) break;
  }
}

void WLEDpalette16::loadFromDynamicGradient(const uint8_t* gp) {
  memset(points, 0, sizeof(points));
  // Count points in external user gradient; resample linearly onto 16 uniform points if >16 points
  const uint8_t* scan = gp;
  uint8_t count = 0;
  while (count <= MAX_POINTS) {
    uint8_t pos = *scan;
    scan += 4;
    count++;
    if (pos == 255) break;
  }
  if (count > MAX_POINTS) {
    // Resample arbitrary >16-stop external gradient onto 16 uniform points (pos = i * 17)
    uint8_t s = 0;
    for (uint8_t i = 0; i < MAX_POINTS; i++) {
      uint8_t targetPos = i * 17;
      while (gp[s * 4] < 255 && gp[(s + 1) * 4] <= targetPos) s++;
      uint8_t p0 = gp[s * 4];
      uint32_t c0 = ((uint32_t)gp[s * 4 + 1] << 16) | ((uint32_t)gp[s * 4 + 2] << 8) | gp[s * 4 + 3];
      uint32_t rgb = c0;
      if (p0 < 255 && targetPos > p0) {
        uint8_t p1 = gp[(s + 1) * 4];
        if (p1 > p0) {
          uint32_t c1 = ((uint32_t)gp[(s + 1) * 4 + 1] << 16) | ((uint32_t)gp[(s + 1) * 4 + 2] << 8) | gp[(s + 1) * 4 + 3];
          uint8_t frac = (uint8_t)(((uint32_t)(targetPos - p0) * 255U) / (p1 - p0));
          rgb = color_blend(c0, c1, frac) & 0x00FFFFFFU;
        }
      }
      points[i] = ((uint32_t)targetPos << 24) | rgb;
    }
    return;
  }
  for (uint8_t i = 0; i < count; i++) {
    uint8_t pos = *gp++;
    uint8_t r   = *gp++;
    uint8_t g   = *gp++;
    uint8_t b   = *gp++;
    points[i] = ((uint32_t)pos << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
  }
}

WLEDpalette::WLEDpalette() : WLEDpalette16() {
  buildTables();
}

WLEDpalette::WLEDpalette(const WLEDpalette16& src) {
  loadFromPoints(src);
}

WLEDpalette& WLEDpalette::operator=(const WLEDpalette16& src) {
  loadFromPoints(src);
  return *this;
}

void WLEDpalette::buildTables() {
  numPoints = countPoints();
  // Precompute Q8.8 reciprocals for each interval
  for (uint8_t i = 0; i + 1 < numPoints; i++) {
    uint8_t p0 = points[i] >> 24;
    uint8_t p1 = points[i + 1] >> 24;
    invWidth[i] = (p1 > p0) ? calcInv(p1 - p0) : 0;
  }
  invWidth[numPoints - 1] = 0;

  // Build 64-entry nibble bucket table (each bucket covers 4 indices: [b*4 .. b*4+3])
  memset(buckets, 0, sizeof(buckets));
  uint8_t s = 0;
  for (uint8_t b = 0; b < 64; b++) {
    uint8_t idx = b << 2;
    while (s + 1 < numPoints && (points[s + 1] >> 24) <= idx) s++;
    if (b & 1) buckets[b >> 1] |= (s << 4);
    else       buckets[b >> 1] |= (s & 0x0F);
  }
}

void WLEDpalette::loadFromPoints(const WLEDpalette16& src) {
  memcpy(points, src.points, sizeof(points));
  buildTables();
}

void WLEDpalette::loadFromProgmemGradient(const uint8_t* gp) {
  WLEDpalette16::loadFromProgmemGradient(gp);
  buildTables();
}

void WLEDpalette::loadFromDynamicGradient(const uint8_t* gp) {
  WLEDpalette16::loadFromDynamicGradient(gp);
  buildTables();
}

uint32_t ColorFromPalette(const WLEDpalette& pal, unsigned index, uint8_t brightness, TBlendType blendType) {
  uint8_t idx = (uint8_t)index;
  uint8_t last = pal.numPoints - 1;
  uint32_t c0, c1 = 0;
  uint32_t t = 0;

  if (blendType == LINEARBLEND && idx >= 240) {
    // Wrap zone (240..255): smoothly blend from last point back to first point
    c0 = pal.points[last];
    c1 = pal.points[0];
    t  = (uint32_t)(idx - 240) << 4; // 0, 16, 32, ..., 240
  } else {
    if (blendType == LINEARBLEND) {
      // Stretch 0..239 across 0..254 so 240 lands cleanly on points[last] (and k*16 -> k*17 for 16-point palettes)
      idx = (uint8_t)(((uint32_t)idx * 273U) >> 8);
    }
    uint8_t s = (pal.buckets[idx >> 3] >> (idx & 4)) & 0x0F;
    while (s < last && (pal.points[s + 1] >> 24) <= idx) {
      s++;
    }
    c0 = pal.points[s];
    if (blendType != NOBLEND && s < last) {
      uint8_t delta = idx - (uint8_t)(c0 >> 24);
      if (delta != 0) {
        c1 = pal.points[s + 1];
        t  = ((uint32_t)delta * pal.invWidth[s]) >> 8;
      }
    }
  }

  uint32_t col;
  if (t == 0) {
    col = c0 & 0x00FFFFFFU;
  } else {
    constexpr uint32_t RB_MASK = 0x00FF00FFU;
    constexpr uint32_t G_MASK  = 0x0000FF00U;
    uint32_t rb0 = c0 & RB_MASK;
    uint32_t rb1 = c1 & RB_MASK;
    uint32_t g0  = c0 & G_MASK;
    uint32_t g1  = c1 & G_MASK;
    uint32_t invT = 256U - t;
    uint32_t rb = (rb0 * invT + rb1 * t) >> 8;
    uint32_t g  = (g0  * invT + g1  * t) >> 8;
    col = (rb & RB_MASK) | (g & G_MASK);
  }

  if (brightness < 255) {
    uint32_t scale = (uint32_t)brightness + 1U;
    constexpr uint32_t RB_MASK = 0x00FF00FFU;
    constexpr uint32_t G_MASK  = 0x0000FF00U;
    uint32_t rb = ((col & RB_MASK) * scale) >> 8;
    uint32_t g  = ((col & G_MASK)  * scale) >> 8;
    col = (rb & RB_MASK) | (g & G_MASK);
  }

  return col;
}

// Equalize point counts of `a` and `b` to max(len(a), len(b)) <= 16 by bisecting
// the widest intervals in the shorter palette with visually lossless points.
void equalizePalettePoints(WLEDpalette16 &a, WLEDpalette16 &b) {
  uint8_t na = a.countPoints();
  uint8_t nb = b.countPoints();
  if (na == nb) return;

  WLEDpalette16 &shorter = (na < nb) ? a : b;
  uint8_t ns = (na < nb) ? na : nb;
  uint8_t nl = (na < nb) ? nb : na;
  WLEDpalette src(shorter);

  while (ns < nl) {
    uint8_t bestIdx = 0, maxGap = 0;
    for (uint8_t i = 0; i + 1 < ns; i++) {
      uint8_t gap = (shorter.points[i + 1] >> 24) - (shorter.points[i] >> 24);
      if (gap > maxGap) { maxGap = gap; bestIdx = i; }
    }
    uint8_t pos = (shorter.points[bestIdx] >> 24) + (maxGap >> 1);
    uint32_t rgb = ColorFromPalette(src, pos, 255, LINEARBLEND_NOWRAP) & 0x00FFFFFFU;
    memmove(&shorter.points[bestIdx + 2], &shorter.points[bestIdx + 1], (ns - bestIdx - 1) * sizeof(uint32_t));
    shorter.points[bestIdx + 1] = ((uint32_t)pos << 24) | rgb;
    ns++;
  }
}

// Morph point positions and RGB colors from `from` to `to` using 16-bit progress (0..65535).
// Alias-safe in-place (`out` may alias `from` or `to`); assumes equal point counts.
void morphPalette(WLEDpalette16 &out, const WLEDpalette16 &from, const WLEDpalette16 &to, uint16_t prog16) {
  uint32_t prog = (uint32_t)prog16 + (prog16 >> 15); // 0..65536 (exact endpoints at 0 and 0xFFFF)
  uint32_t inv  = 65536U - prog;
  uint8_t count = from.countPoints();
  for (uint8_t i = 0; i < count; i++) {
    uint32_t s0 = from.points[i], s1 = to.points[i], res = 0;
    for (uint8_t sh = 0; sh < 32; sh += 8) {
      uint32_t c = (((s0 >> sh) & 0xFFU) * inv + ((s1 >> sh) & 0xFFU) * prog + 32768U) >> 16;
      res |= (c << sh);
    }
    out.points[i] = res;
  }
  if (count < WLEDpalette16::MAX_POINTS)
    memset(&out.points[count], 0, (WLEDpalette16::MAX_POINTS - count) * sizeof(uint32_t));
}

static void nblendPointsToward(uint32_t *cur, const uint32_t *tgt, uint8_t count, uint8_t maxChanges) {
  uint32_t changes = 0;
  for (uint8_t i = 0; i < count && changes < maxChanges; i++) {
    uint32_t s1 = cur[i], s2 = tgt[i];
    if (s1 == s2) continue;
    uint32_t res = 0;
    for (uint8_t sh = 0; sh < 32; sh += 8) {
      uint8_t c1 = (uint8_t)(s1 >> sh), c2 = (uint8_t)(s2 >> sh);
      if (changes < maxChanges && c1 != c2) {
        if (c1 < c2) { c1++; changes++; }
        else { c1--; changes++; if (c1 > c2) c1--; }
      }
      res |= ((uint32_t)c1 << sh);
    }
    cur[i] = res;
  }
}

void nblendPaletteTowardPalette(WLEDpalette4 &current, const WLEDpalette4 &target, uint8_t maxChanges) {
  nblendPointsToward(current.points, target.points, 4, maxChanges);
}

// Compatibility shim for legacy callers / external usermods
void nblendPaletteTowardPalette(WLEDpalette16 &current, const WLEDpalette16 &target, uint8_t maxChanges) {
  WLEDpalette16 tgtCopy = target;
  equalizePalettePoints(current, tgtCopy);
  nblendPointsToward(current.points, tgtCopy.points, current.countPoints(), maxChanges);
}
// AI: end

// Runtime state private to this file - previously WLED_GLOBAL, a leftover from
// when all state lived in one big extern block regardless of who used it.
static byte lastRandomIndex = 0; // used to save last random color so the new one is not the same

void setRandomColor(byte* rgb)
{
  lastRandomIndex = get_random_wheel_index(lastRandomIndex);
  colorHStoRGB(lastRandomIndex*256,255,rgb);
}

/*
 * generates a random palette based on harmonic color theory
 * takes a base palette as the input, it will choose one color of the base palette and keep it
 */
WLEDpalette4 generateHarmonicRandomPalette(const WLEDpalette4 &basepalette)
{
  CHSV palettecolors[4]; // array of colors for the new palette
  uint8_t keepcolorposition = hw_random8(4); // color position of current random palette to keep
  palettecolors[keepcolorposition] = rgb2hsv(CRGB(basepalette.points[keepcolorposition] & 0x00FFFFFFU)); // read one of the base colors of the current palette
  palettecolors[keepcolorposition].hue += hw_random8(10)-5; // +/- 5 randomness of base color
  // generate 4 saturation and brightness value numbers
  // only one saturation is allowed to be below 200 creating mostly vibrant colors
  // only one brightness value number is allowed below 200, creating mostly bright palettes

  for (int i = 0; i < 3; i++) { // generate three high values
    palettecolors[i].saturation = hw_random8(200,255);
    palettecolors[i].value = hw_random8(220,255);
  }
  // allow one to be lower
  palettecolors[3].saturation = hw_random8(20,255);
  palettecolors[3].value = hw_random8(80,255);

  // shuffle the arrays
  for (int i = 3; i > 0; i--) {
    std::swap(palettecolors[i].saturation, palettecolors[hw_random8(i + 1)].saturation);
    std::swap(palettecolors[i].value, palettecolors[hw_random8(i + 1)].value);
  }

  // now generate three new hues based off of the hue of the chosen current color
  uint8_t basehue = palettecolors[keepcolorposition].hue;
  uint8_t harmonics[3]; // hues that are harmonic but still a little random
  uint8_t type = hw_random8(5); // choose a harmony type

  switch (type) {
    case 0: // analogous
      harmonics[0] = basehue + hw_random8(30, 50);
      harmonics[1] = basehue + hw_random8(10, 30);
      harmonics[2] = basehue - hw_random8(10, 30);
      break;

    case 1: // triadic
      harmonics[0] = basehue + 113 + hw_random8(15);
      harmonics[1] = basehue + 233 + hw_random8(15);
      harmonics[2] = basehue -   7 + hw_random8(15);
      break;

    case 2: // split-complementary
      harmonics[0] = basehue + 145 + hw_random8(10);
      harmonics[1] = basehue + 205 + hw_random8(10);
      harmonics[2] = basehue -   5 + hw_random8(10);
      break;

    case 3: // square
      harmonics[0] = basehue +  85 + hw_random8(10);
      harmonics[1] = basehue + 175 + hw_random8(10);
      harmonics[2] = basehue + 265 + hw_random8(10);
     break;

    case 4: // tetradic
      harmonics[0] = basehue +  80 + hw_random8(20);
      harmonics[1] = basehue + 170 + hw_random8(20);
      harmonics[2] = basehue -  15 + hw_random8(30);
     break;
  }

  if (hw_random8() < 128) {
    // 50:50 chance of shuffling hues or keep the color order
    for (int i = 2; i > 0; i--) {
      std::swap(harmonics[i], harmonics[hw_random8(i + 1)]);
    }
  }

  // now set the hues
  int j = 0;
  for (int i = 0; i < 4; i++) {
    if (i==keepcolorposition) continue; // skip the base color
    palettecolors[i].hue = harmonics[j];
    j++;
  }

  bool makepastelpalette = false;
  if (hw_random8() < 25) { // ~10% chance of desaturated 'pastel' colors
    makepastelpalette = true;
  }

  // apply saturation
  CRGB RGBpalettecolors[4];
  for (int i = 0; i < 4; i++) {
    if (makepastelpalette && palettecolors[i].saturation > 180) {
      palettecolors[i].saturation -= 160; //desaturate all four colors
    }
    RGBpalettecolors[i] = (CRGB)palettecolors[i]; //convert to RGB
    RGBpalettecolors[i] = ((uint32_t)RGBpalettecolors[i]) & 0x00FFFFFFU; //strip alpha from CRGB
  }

  return WLEDpalette4((uint32_t)RGBpalettecolors[0],
                           (uint32_t)RGBpalettecolors[1],
                           (uint32_t)RGBpalettecolors[2],
                           (uint32_t)RGBpalettecolors[3]);
}

WLEDpalette4 generateRandomPalette()  // generate fully random palette
{
  return WLEDpalette4((uint32_t)CRGB(CHSV(hw_random8(), hw_random8(160, 255), hw_random8(128, 255))),
                           (uint32_t)CRGB(CHSV(hw_random8(), hw_random8(160, 255), hw_random8(128, 255))),
                           (uint32_t)CRGB(CHSV(hw_random8(), hw_random8(160, 255), hw_random8(128, 255))),
                           (uint32_t)CRGB(CHSV(hw_random8(), hw_random8(160, 255), hw_random8(128, 255))));
}

// AI: below section was generated by an AI
void CustomPaletteStore::clear() {
  p_free(buf);
  buf = nullptr;
  count = 0;
}
// AI: end

void loadCustomPalettes() {
  byte tcp[72]; //support gradient palettes with up to 18 entries
  customPalettes.clear(); // start fresh
  std::vector<uint16_t> offsets;
  std::vector<uint8_t>  packedData;
  StaticJsonDocument<1536> pDoc; // barely enough to fit 72 numbers -> TODO: current format uses 214 bytes max per palette, why is this buffer so large?
  unsigned emptyPaletteGap = 0; // count gaps in palette files to stop looking for more (each exists() call takes ~5ms)
  for (int index = 0; index < WLED_MAX_CUSTOM_PALETTES; index++) {
    char fileName[32];
    sprintf_P(fileName, PSTR("/palette%d.json"), index);
    if (WLED_FS.exists(fileName)) {
      // add gray placeholders to preserve palette IDs for subsequent slots (is omitted in UI but shown in cpal.htm)
      for (unsigned g = 0; g < emptyPaletteGap; g++) {
        offsets.push_back((uint16_t)packedData.size());
        static const uint8_t grayPlaceholder[8] PROGMEM = {0, 128, 128, 128, 255, 128, 128, 128};
        for (uint8_t b = 0; b < sizeof(grayPlaceholder); b++) packedData.push_back(pgm_read_byte(grayPlaceholder + b));
      }
      emptyPaletteGap = 0;  // reset gap counter if file exists
      DEBUGFX_PRINTF_P(PSTR("Reading palette from %s\n"), fileName);
      if (readObjectFromFile(fileName, nullptr, &pDoc)) {
        JsonArray pal = pDoc[F("palette")];
        if (!pal.isNull() && pal.size()>3) { // not an empty palette (at least 2 entries)
          memset(tcp, 255, sizeof(tcp));
          if (pal[0].is<int>() && pal[1].is<const char *>()) {
            // we have an array of index & hex strings
            size_t palSize = MIN(pal.size(), 36);
            palSize -= palSize % 2; // make sure size is multiple of 2
            for (size_t i=0, j=0; i<palSize && pal[i].as<int>()<256; i+=2) {
              uint8_t rgbw[] = {0,0,0,0};
              if (colorFromHexString(rgbw, pal[i+1].as<const char *>())) { // will catch non-string entires
                tcp[ j ] = (uint8_t) pal[ i ].as<int>(); // index
                for (size_t c=0; c<3; c++) tcp[j+1+c] = rgbw[c]; // only use RGB component
                DEBUGFX_PRINTF_P(PSTR("%2u -> %3d [%3d,%3d,%3d]\n"), i, int(tcp[j]), int(tcp[j+1]), int(tcp[j+2]), int(tcp[j+3]));
                j += 4;
              }
            }
          } else {
            size_t palSize = MIN(pal.size(), 72);
            palSize -= palSize % 4; // make sure size is multiple of 4
            for (size_t i=0; i<palSize && pal[i].as<int>()<256; i+=4) {
              tcp[ i ] = (uint8_t) pal[ i ].as<int>(); // index
              for (size_t c=0; c<3; c++) tcp[i+1+c] = (uint8_t) pal[i+1+c].as<int>();
              DEBUGFX_PRINTF_P(PSTR("%2u -> %3d [%3d,%3d,%3d]\n"), i, int(tcp[i]), int(tcp[i+1]), int(tcp[i+2]), int(tcp[i+3]));
            }
          }
          // AI: below section was generated by an AI
          // Pack exact points (4 bytes/stop); if >16 points, resample once at load time
          WLEDpalette16 norm;
          norm.loadFromDynamicGradient(tcp);
          offsets.push_back((uint16_t)packedData.size());
          for (uint8_t s = 0; s < WLEDpalette16::MAX_POINTS; s++) {
            uint32_t st = norm.points[s];
            uint8_t pos = (uint8_t)(st >> 24);
            packedData.push_back(pos);
            packedData.push_back((uint8_t)(st >> 16));
            packedData.push_back((uint8_t)(st >> 8));
            packedData.push_back((uint8_t)st);
            if (pos == 255) break;
          }
          // AI: end
        } else {
          DEBUGFX_PRINTLN(F("Wrong palette format."));
        }
      }
    } else {
      emptyPaletteGap++;
      if (emptyPaletteGap > WLED_MAX_CUSTOM_PALETTE_GAP) break; // stop looking for more palettes
    }
  }
  // AI: below section was generated by an AI
  if (!offsets.empty()) {
    size_t tableBytes = offsets.size() * sizeof(uint16_t);
    customPalettes.buf = static_cast<uint8_t*>(p_malloc(tableBytes + packedData.size()));
    if (customPalettes.buf) {
      memcpy(customPalettes.buf, offsets.data(), tableBytes);
      memcpy(customPalettes.buf + tableBytes, packedData.data(), packedData.size());
      customPalettes.count = (uint8_t)offsets.size();
    }
  }
  // AI: end
}

size_t removeUsermodPalettes(const char *name) {
  size_t before = usermodPalettes.size();
  for (int i = usermodPalettes.size() - 1; i >= 0; i--) {
    if (usermodPalettes[i].name == name)
      usermodPalettes.erase(usermodPalettes.begin() + i);
  }
  return before - usermodPalettes.size();
}

// convert HSV (16bit hue) to RGB (32bit with white = 0), optimized for speed
WLED_O2_ATTR void hsv2rgb_spectrum(const CHSV32& hsv, CRGBW& rgb) {
  unsigned p, q, t;
  unsigned region = ((unsigned)hsv.h * 6) >> 16; // h / (65536 / 6)
  unsigned remainder = (hsv.h - (region * 10923)) * 6; // 10923 = (65536 / 6)

  // check for zero saturation
  if (hsv.s == 0) {
    rgb.r = rgb.g = rgb.b = hsv.v;
    return;
  }

  p = (hsv.v * (255 - hsv.s)) >> 8;
  q = (hsv.v * (255 - ((hsv.s * remainder) >> 16))) >> 8;
  t = (hsv.v * (255 - ((hsv.s * (65535 - remainder)) >> 16))) >> 8;
  switch (region) {
    case 0:
      rgb.r = hsv.v;
      rgb.g = t;
      rgb.b = p;
      break;
    case 1:
      rgb.r = q;
      rgb.g = hsv.v;
      rgb.b = p;
      break;
    case 2:
      rgb.r = p;
      rgb.g = hsv.v;
      rgb.b = t;
      break;
    case 3:
      rgb.r = p;
      rgb.g = q;
      rgb.b = hsv.v;
      break;
    case 4:
      rgb.r = t;
      rgb.g = p;
      rgb.b = hsv.v;
      break;
    default:
      rgb.r = hsv.v;
      rgb.g = p;
      rgb.b = q;
      break;
  }
}

// CHSV to CRGB wrapper conversion: slower so this should not be used in time critical code, use rainbow version instead
void hsv2rgb_spectrum(const CHSV& hsv, CRGB& rgb) {
  CHSV32 hsv32(hsv);
  CRGBW rgb32;
  hsv2rgb_spectrum(hsv32, rgb32);
  rgb = CRGB(rgb32);
}

// convert RGB to HSV (16bit hue), not 100% color accurate. note: using "O3" makes it ~5% faster at minimal flash cost (~20 bytes)
WLED_O3_ATTR void rgb2hsv(const CRGBW& rgb, CHSV32& hsv) {
  int32_t r = rgb.r; // note: using 32bit variables tested faster than 8bit
  int32_t g = rgb.g;
  int32_t b = rgb.b;
  uint32_t minval, maxval;
  int32_t delta;
  // find min/max value. note: faster than using min/max functions (lets compiler optimize more when using "O3"), other variants (nested ifs, xor) tested slower
  maxval = (r > g) ? ((r > b) ? r : b) : ((g > b) ? g : b);
  if (maxval == 0) {
    hsv.hsv32 = 0;
    return; // black, avoids division by zero
  }
  minval = (r < g) ? ((r < b) ? r : b) : ((g < b) ? g : b);
  hsv.v = maxval;
  delta = maxval - minval;
  if (delta != 0) {
    hsv.s = (255 * delta) / maxval;
    // note: early return if s==0 is omitted here to increase speed as gray values are rarely used
    if (maxval == r)       hsv.h = (uint16_t)((10923 * (g - b)) / delta);
    else if (maxval == g)  hsv.h = (uint16_t)(21845 + (10923 * (b - r)) / delta);
    else                   hsv.h = (uint16_t)(43690 + (10923 * (r - g)) / delta);
  } else {
    hsv.s = 0;
    hsv.h = 0; // gray, hue is undefined but set to 0 for consistency
  }
}

CHSV rgb2hsv(const CRGB c) {  // CRGB to CHSV
  CHSV32 hsv;
  rgb2hsv(CRGBW(c), hsv);
  return CHSV(hsv);
}

void colorHStoRGB(uint16_t hue, byte sat, byte* rgb) { //hue, sat to rgb
  CRGBW crgb;
  hsv2rgb_spectrum(CHSV32(hue, sat, 255), crgb);
  rgb[0] = crgb.r;
  rgb[1] = crgb.g;
  rgb[2] = crgb.b;
}

//get RGB values from color temperature in K (https://tannerhelland.com/2012/09/18/convert-temperature-rgb-algorithm-code.html)
void colorKtoRGB(uint16_t kelvin, byte* rgb) //white spectrum to rgb, calc
{
  int r = 0, g = 0, b = 0;
  float temp = kelvin / 100.0f;
  if (temp <= 66.0f) {
    r = 255;
    g = roundf(99.4708025861f * logf(temp) - 161.1195681661f);
    if (temp <= 19.0f) {
      b = 0;
    } else {
      b = roundf(138.5177312231f * logf((temp - 10.0f)) - 305.0447927307f);
    }
  } else {
    r = roundf(329.698727446f * powf((temp - 60.0f), -0.1332047592f));
    g = roundf(288.1221695283f * powf((temp - 60.0f), -0.0755148492f));
    b = 255;
  }
  //g += 12; //mod by Aircoookie, a bit less accurate but visibly less pinkish
  rgb[0] = (uint8_t) constrain(r, 0, 255);
  rgb[1] = (uint8_t) constrain(g, 0, 255);
  rgb[2] = (uint8_t) constrain(b, 0, 255);
  rgb[3] = 0;
}

void colorCTtoRGB(uint16_t mired, byte* rgb) //white spectrum to rgb, bins
{
  //this is only an approximation using WS2812B with gamma correction enabled
  if (mired > 475) {
    rgb[0]=255;rgb[1]=199;rgb[2]=92;//500
  } else if (mired > 425) {
    rgb[0]=255;rgb[1]=213;rgb[2]=118;//450
  } else if (mired > 375) {
    rgb[0]=255;rgb[1]=216;rgb[2]=118;//400
  } else if (mired > 325) {
    rgb[0]=255;rgb[1]=234;rgb[2]=140;//350
  } else if (mired > 275) {
    rgb[0]=255;rgb[1]=243;rgb[2]=160;//300
  } else if (mired > 225) {
    rgb[0]=250;rgb[1]=255;rgb[2]=188;//250
  } else if (mired > 175) {
    rgb[0]=247;rgb[1]=255;rgb[2]=215;//200
  } else {
    rgb[0]=237;rgb[1]=255;rgb[2]=239;//150
  }
}

#ifndef WLED_DISABLE_HUESYNC
void colorXYtoRGB(float x, float y, byte* rgb) //coordinates to rgb (https://www.developers.meethue.com/documentation/color-conversions-rgb-xy)
{
  float z = 1.0f - x - y;
  float X = (1.0f / y) * x;
  float Z = (1.0f / y) * z;
  float r = (int)255*(X * 1.656492f - 0.354851f - Z * 0.255038f);
  float g = (int)255*(-X * 0.707196f + 1.655397f + Z * 0.036152f);
  float b = (int)255*(X * 0.051713f - 0.121364f + Z * 1.011530f);
  if (r > b && r > g && r > 1.0f) {
    // red is too big
    g = g / r;
    b = b / r;
    r = 1.0f;
  } else if (g > b && g > r && g > 1.0f) {
    // green is too big
    r = r / g;
    b = b / g;
    g = 1.0f;
  } else if (b > r && b > g && b > 1.0f) {
    // blue is too big
    r = r / b;
    g = g / b;
    b = 1.0f;
  }
  // Apply gamma correction
  r = r <= 0.0031308f ? 12.92f * r : (1.0f + 0.055f) * powf(r, (1.0f / 2.4f)) - 0.055f;
  g = g <= 0.0031308f ? 12.92f * g : (1.0f + 0.055f) * powf(g, (1.0f / 2.4f)) - 0.055f;
  b = b <= 0.0031308f ? 12.92f * b : (1.0f + 0.055f) * powf(b, (1.0f / 2.4f)) - 0.055f;

  if (r > b && r > g) {
    // red is biggest
    if (r > 1.0f) {
      g = g / r;
      b = b / r;
      r = 1.0f;
    }
  } else if (g > b && g > r) {
    // green is biggest
    if (g > 1.0f) {
      r = r / g;
      b = b / g;
      g = 1.0f;
    }
  } else if (b > r && b > g) {
    // blue is biggest
    if (b > 1.0f) {
      r = r / b;
      g = g / b;
      b = 1.0f;
    }
  }
  rgb[0] = byte(255.0f*r);
  rgb[1] = byte(255.0f*g);
  rgb[2] = byte(255.0f*b);
}

void colorRGBtoXY(const byte* rgb, float* xy) //rgb to coordinates (https://www.developers.meethue.com/documentation/color-conversions-rgb-xy)
{
  float X = rgb[0] * 0.664511f + rgb[1] * 0.154324f + rgb[2] * 0.162028f;
  float Y = rgb[0] * 0.283881f + rgb[1] * 0.668433f + rgb[2] * 0.047685f;
  float Z = rgb[0] * 0.000088f + rgb[1] * 0.072310f + rgb[2] * 0.986039f;
  xy[0] = X / (X + Y + Z);
  xy[1] = Y / (X + Y + Z);
}
#endif // WLED_DISABLE_HUESYNC

//RRGGBB / WWRRGGBB order for hex
void colorFromDecOrHexString(byte* rgb, const char* in)
{
  if (in[0] == 0) return;
  char first = in[0];
  uint32_t c = 0;

  if (first == '#' || first == 'h' || first == 'H') //is HEX encoded
  {
    c = strtoul(in +1, NULL, 16);
  } else
  {
    c = strtoul(in, NULL, 10);
  }

  rgb[0] = R(c);
  rgb[1] = G(c);
  rgb[2] = B(c);
  rgb[3] = W(c);
}

//contrary to the colorFromDecOrHexString() function, this uses the more standard RRGGBB / RRGGBBWW order
bool colorFromHexString(byte* rgb, const char* in) {
  if (in == nullptr) return false;
  size_t inputSize = strnlen(in, 9);
  if (inputSize != 6 && inputSize != 8) return false;

  uint32_t c = strtoul(in, NULL, 16);

  if (inputSize == 6) {
    rgb[0] = (c >> 16);
    rgb[1] = (c >>  8);
    rgb[2] =  c       ;
  } else {
    rgb[0] = (c >> 24);
    rgb[1] = (c >> 16);
    rgb[2] = (c >>  8);
    rgb[3] =  c       ;
  }
  return true;
}

static inline float minf(float v, float w)
{
  if (w > v) return v;
  return w;
}

static inline float maxf(float v, float w)
{
  if (w > v) return w;
  return v;
}

// adjust RGB values based on color temperature in K (range [2800-10200]) (https://en.wikipedia.org/wiki/Color_balance)
// called from bus manager when color correction is enabled!
uint32_t colorBalanceFromKelvin(uint16_t kelvin, uint32_t rgb)
{
  //remember so that slow colorKtoRGB() doesn't have to run for every setPixelColor()
  static byte correctionRGB[4] = {0,0,0,0};
  static uint16_t lastKelvin = 0;
  if (lastKelvin != kelvin) colorKtoRGB(kelvin, correctionRGB);  // convert Kelvin to RGB
  lastKelvin = kelvin;
  byte rgbw[4];
  rgbw[0] = ((uint16_t) correctionRGB[0] * R(rgb)) /255; // correct R
  rgbw[1] = ((uint16_t) correctionRGB[1] * G(rgb)) /255; // correct G
  rgbw[2] = ((uint16_t) correctionRGB[2] * B(rgb)) /255; // correct B
  rgbw[3] =                                W(rgb);
  return RGBW32(rgbw[0],rgbw[1],rgbw[2],rgbw[3]);
}

//approximates a Kelvin color temperature from an RGB color.
//this does no check for the "whiteness" of the color,
//so should be used combined with a saturation check (as done by auto-white)
//values from http://www.vendian.org/mncharity/dir3/blackbody/UnstableURLs/bbr_color.html (10deg)
//equation spreadsheet at https://bit.ly/30RkHaN
//accuracy +-50K from 1900K up to 8000K
//minimum returned: 1900K, maximum returned: 10091K (range of 8192)
uint16_t approximateKelvinFromRGB(uint32_t rgb) {
  //if not either red or blue is 255, color is dimmed. Scale up
  uint8_t r = R(rgb), b = B(rgb);
  if (r == b) return 6550; //red == blue at about 6600K (also can't go further if both R and B are 0)

  if (r > b) {
    //scale blue up as if red was at 255
    uint16_t scale = 0xFFFF / r; //get scale factor (range 257-65535)
    b = ((uint16_t)b * scale) >> 8;
    //For all temps K<6600 R is bigger than B (for full bri colors R=255)
    //-> Use 9 linear approximations for blackbody radiation blue values from 2000-6600K (blue is always 0 below 2000K)
    if (b < 33)  return 1900 + b       *6;
    if (b < 72)  return 2100 + (b-33)  *10;
    if (b < 101) return 2492 + (b-72)  *14;
    if (b < 132) return 2900 + (b-101) *16;
    if (b < 159) return 3398 + (b-132) *19;
    if (b < 186) return 3906 + (b-159) *22;
    if (b < 210) return 4500 + (b-186) *25;
    if (b < 230) return 5100 + (b-210) *30;
                 return 5700 + (b-230) *34;
  } else {
    //scale red up as if blue was at 255
    uint16_t scale = 0xFFFF / b; //get scale factor (range 257-65535)
    r = ((uint16_t)r * scale) >> 8;
    //For all temps K>6600 B is bigger than R (for full bri colors B=255)
    //-> Use 2 linear approximations for blackbody radiation red values from 6600-10091K (blue is always 0 below 2000K)
    if (r > 225) return 6600 + (254-r) *50;
    uint16_t k = 8080 + (225-r) *86;
    return (k > 10091) ? 10091 : k;
  }
}

namespace {
struct GammaCurve {
  // generate gamma curves with a "linear toe" for better low end colors
  static constexpr float SRGB_BLACK = 0.0009f; // lower black level means shorter toe (0 is what WLED 16.0 used, 0.003 = sRGB but it does not look good)

  float g = 1.0f, ginv = 1.0f;
  float b = 0.0f, c = 0.0f;
  float c1 = 1.0f;
  float k = 1.0f, kinv = 1.0f;

  explicit GammaCurve(float gamma) {
    setup(gamma);
  }

  // setup constants so the exp. curve & toe generate a continuous function with a continuouse derivative
  void setup(float gamma) {
    // note: gamma must be > 0, this is ensured in set.cpp and cfg.cpp
    g = gamma;
    ginv = 1.0f / gamma;
    const float t = powf(SRGB_BLACK, ginv);
    b = t / (g - t * (g - 1.0f)); // horizontal coordinate of transition point
    c = b * (g - 1.0f);           // horizontal offset for exponential part
    c1 = 1.0f + c;                // factor for exponential normalisation (so curve ends at 1.0)
    k = SRGB_BLACK / b;           // slope for linear toe
    kinv = b / SRGB_BLACK;        // inverse slope for linear toe
  }

  float decode(float x) const {
    return (x <= b) ? x * k : powf((x + c) / c1, g); // decode sRGB to linear RGB
  }

  float encode(float y) const {
    return (y <= SRGB_BLACK) ? y * kinv : c1 * powf(y, ginv) - c; // encode sRGB from linear RGB
  }

  void fillTables(uint8_t *dec, uint8_t *enc) const {
    for (int i = 0; i < 256; i++) {
      const float x = (float)i * (1.0f / 255.0f);
      dec[i] = (uint8_t)(decode(x) * 255.0f + 0.5f);
      if (enc) enc[i] = (uint8_t)(encode(x) * 255.0f + 0.5f);
    }
  }
};
}

// gamma lookup tables used for color correction (filled on 1st use (cfg.cpp & set.cpp), updated in BusManager::updateGammaUse())
uint8_t WLEDGamma::gammaT[256];
uint8_t WLEDGamma::gammaT_inv[256];

// re-calculates & fills gamma tables
void WLEDGamma::calcGammaTable(float gamma)
{
  const GammaCurve curve(gamma);
  curve.fillTables(gammaT, gammaT_inv);
}

uint32_t WLEDGamma::inverseGamma32(uint32_t color)
{
  uint8_t w = W(color);
  uint8_t r = R(color);
  uint8_t g = G(color);
  uint8_t b = B(color);
  w = gammaT_inv[w];
  r = gammaT_inv[r];
  g = gammaT_inv[g];
  b = gammaT_inv[b];
  return RGBW32(r, g, b, w);
}
