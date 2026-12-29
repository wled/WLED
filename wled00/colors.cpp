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

// derived from FastLED: replacement of fastled function optimized for ESP, slightly faster, more accurate and uses less flash (~ -200bytes)
uint32_t ColorFromPalette(const CRGBPalette16& pal, unsigned index, uint8_t brightness, TBlendType blendType) {
  if (blendType == LINEARBLEND_NOWRAP) {
    index = (index * 0xF0) >> 8; // Blend range is affected by lo4 blend of values, remap to avoid wrapping
  }
  unsigned hi4 = byte(index) >> 4;
  unsigned lo4 = (index & 0x0F);
  const CRGB* entry = (CRGB*)&(pal[0]) + hi4;
  unsigned red1   = entry->r;
  unsigned green1 = entry->g;
  unsigned blue1  = entry->b;
  if (lo4 && blendType != NOBLEND) {
    if (hi4 == 15) entry = &(pal[0]);
    else ++entry;
    unsigned f2 = (lo4 << 4);
    unsigned f1 = 256 - f2;
    red1   = (red1   * f1 + (unsigned)entry->r * f2) >> 8; // note: using color_blend() is slower
    green1 = (green1 * f1 + (unsigned)entry->g * f2) >> 8;
    blue1  = (blue1  * f1 + (unsigned)entry->b * f2) >> 8;
  }
  if (brightness < 255) { // note: zero checking could be done to return black but that is hardly ever used so it is omitted
    // actually same as color_fade(), using color_fade() is slower
    uint32_t scale = brightness + 1; // adjust for rounding (bitshift)
    red1   = (red1   * scale) >> 8;
    green1 = (green1 * scale) >> 8;
    blue1  = (blue1  * scale) >> 8;
  }
  return RGBW32(red1,green1,blue1,0);
}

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
CRGBPalette16 generateHarmonicRandomPalette(const CRGBPalette16 &basepalette)
{
  CHSV palettecolors[4]; // array of colors for the new palette
  uint8_t keepcolorposition = hw_random8(4); // color position of current random palette to keep
  palettecolors[keepcolorposition] = rgb2hsv(basepalette.entries[keepcolorposition*5]); // read one of the base colors of the current palette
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

  return CRGBPalette16(RGBpalettecolors[0],
                       RGBpalettecolors[1],
                       RGBpalettecolors[2],
                       RGBpalettecolors[3]);
}

CRGBPalette16 generateRandomPalette()  // generate fully random palette
{
  return CRGBPalette16(CHSV(hw_random8(), hw_random8(160, 255), hw_random8(128, 255)),
                       CHSV(hw_random8(), hw_random8(160, 255), hw_random8(128, 255)),
                       CHSV(hw_random8(), hw_random8(160, 255), hw_random8(128, 255)),
                       CHSV(hw_random8(), hw_random8(160, 255), hw_random8(128, 255)));
}

void loadCustomPalettes() {
  byte tcp[72]; //support gradient palettes with up to 18 entries
  CRGBPalette16 targetPalette;
  customPalettes.clear(); // start fresh
  StaticJsonDocument<1536> pDoc; // barely enough to fit 72 numbers -> TODO: current format uses 214 bytes max per palette, why is this buffer so large?
  unsigned emptyPaletteGap = 0; // count gaps in palette files to stop looking for more (each exists() call takes ~5ms)
  for (int index = 0; index < WLED_MAX_CUSTOM_PALETTES; index++) {
    char fileName[32];
    sprintf_P(fileName, "/palette%d.json", index);
    if (WLED_FS.exists(fileName)) {
      // add gray placeholders to preserve palette IDs for subsequent slots (is omitted in UI but shown in cpal.htm)
      for (unsigned g = 0; g < emptyPaletteGap; g++)
        customPalettes.push_back(CRGBPalette16(CRGB(128, 128, 128)));
      emptyPaletteGap = 0;  // reset gap counter if file exists
      DEBUGFX_PRINTF_P("Reading palette from %s\n", fileName);
      if (readObjectFromFile(fileName, nullptr, &pDoc)) {
        JsonArray pal = pDoc["palette"];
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
                DEBUGFX_PRINTF_P("%2u -> %3d [%3d,%3d,%3d]\n", i, int(tcp[j]), int(tcp[j+1]), int(tcp[j+2]), int(tcp[j+3]));
                j += 4;
              }
            }
          } else {
            size_t palSize = MIN(pal.size(), 72);
            palSize -= palSize % 4; // make sure size is multiple of 4
            for (size_t i=0; i<palSize && pal[i].as<int>()<256; i+=4) {
              tcp[ i ] = (uint8_t) pal[ i ].as<int>(); // index
              for (size_t c=0; c<3; c++) tcp[i+1+c] = (uint8_t) pal[i+1+c].as<int>();
              DEBUGFX_PRINTF_P("%2u -> %3d [%3d,%3d,%3d]\n", i, int(tcp[i]), int(tcp[i+1]), int(tcp[i+2]), int(tcp[i+3]));
            }
          }
          customPalettes.push_back(targetPalette.loadDynamicGradientPalette(tcp));
        } else {
          DEBUGFX_PRINTLN("Wrong palette format.");
        }
      }
    } else {
      emptyPaletteGap++;
      if (emptyPaletteGap > WLED_MAX_CUSTOM_PALETTE_GAP) break; // stop looking for more palettes
    }
  }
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

// Refill the 16-bit decode LUT (if allocated) with the given gamma curve.
static void updateColorCalGamma(const GammaCurve &curve);

// re-calculates & fills gamma tables
void WLEDGamma::calcGammaTable(float gamma)
{
  const GammaCurve curve(gamma);
  curve.fillTables(gammaT, gammaT_inv);
  updateColorCalGamma(curve);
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

// ---------------- LED color calibration (RGB / RGBW / RGBCCT) ----------------
// Calibration model: decode gamma -> linear, map through a matrix derived from the LED primaries (CIE xy,
// luminous intensity) into drive space, optionally extract a white (cool or warm/cool CCT mix) and apply a vividness
// compensation that restores peak brightness. Output is linear 16-bit, so no further gamma must be applied.

// Default LED primaries: CIE 1931 xy chromaticities and luminous intensities (mcd) for typical LEDs: 620/524/467nm at 99%/79%/98% purity
// Data is a "common denominator" of measurements by @wladi for WS2812, WS2814, WS2815, WS2805, APA102, SK6812
#ifndef LED_R_X
  #define LED_R_X 0.6903f
  #define LED_R_Y 0.3070f
#endif
#ifndef LED_G_X
  #define LED_G_X 0.1497f
  #define LED_G_Y 0.7228f
#endif
#ifndef LED_B_X
  #define LED_B_X 0.1365f
  #define LED_B_Y 0.0527f
#endif
#ifndef LED_R_MCD
  #define LED_R_MCD 650
#endif
#ifndef LED_G_MCD
  #define LED_G_MCD 1480
#endif
#ifndef LED_B_MCD
  #define LED_B_MCD 290
#endif
#ifndef LED_COOL_MCD
  #define LED_COOL_MCD 2200
#endif
#ifndef LED_WARM_MCD
  #define LED_WARM_MCD 2200
#endif

// Compute luminance share (Q16) relative to the combined RGB luminous intensity.
static constexpr uint16_t ledFracQ16(uint32_t mcd) {
  constexpr uint64_t sum = (uint64_t)(LED_R_MCD) + (LED_G_MCD) + (LED_B_MCD);
  const uint64_t q = ((uint64_t)mcd * 65535ull + sum / 2ull) / sum;
  return q > 65535ull ? 65535u : (uint16_t)q;
}
static constexpr uint16_t LED_Y_R      = ledFracQ16(LED_R_MCD);
static constexpr uint16_t LED_Y_G      = ledFracQ16(LED_G_MCD);
static constexpr uint16_t LED_Y_B      = ledFracQ16(LED_B_MCD);
static constexpr uint16_t LED_VCAP_W   = ledFracQ16(LED_COOL_MCD);
static constexpr uint16_t LED_VCAP_CCT = ledFracQ16((LED_COOL_MCD) < (LED_WARM_MCD) ? (LED_COOL_MCD) : (LED_WARM_MCD));

// 16-bit linear decode LUT (512 bytes), allocated once when a calibrated >8-bit bus is active (PWM, 16bit)
static uint16_t *calDecodeLut16 = nullptr;

// Shared runtime CCT/tint cache (single render thread; keyed by active ColorCalState*).
struct ColorCalCctCache {
  const ColorCalState *mixOwner  = nullptr;
  const ColorCalState *tintOwner = nullptr;
  uint16_t mixDrive[3];
  uint16_t mixMaxScale = 0;
  uint16_t mixWarmWeight = 0, mixCoolWeight = 0;
  uint16_t tintGain[3] = { 256, 256, 256 }; // linear sRGB white-point tint (Q8, max = 256)
  int16_t  lastTintCct = -2;
  int8_t   lastBlend = 0;
  uint8_t  lastCct = 255;
  bool     mixValid = false;
  bool     tintActive = false;              // true when tintGain != {256, 256, 256}
  bool     tintFull = false;                // true: full RGB WB tint (Kelvin >= 1900); false: achromatic-only tint (relative CCT)
};
static ColorCalCctCache calCct;

// All fields are always stored and sent to the UI, so white settings survive switching to a mode or type not using them.
const ColorCalField colorCalFields[11] PROGMEM = {
  { "gr", (uint8_t)offsetof(ColorCalConfig, corrR),     LED_CORR_R,    0,         100 },
  { "gg", (uint8_t)offsetof(ColorCalConfig, corrG),     LED_CORR_G,    0,         100 },
  { "gb", (uint8_t)offsetof(ColorCalConfig, corrB),     LED_CORR_B,    0,         100 },
  { "tr", (uint8_t)offsetof(ColorCalConfig, trimR),     LED_TRIM_R,    0,         100 },
  { "tg", (uint8_t)offsetof(ColorCalConfig, trimG),     LED_TRIM_G,    0,         100 },
  { "tb", (uint8_t)offsetof(ColorCalConfig, trimB),     LED_TRIM_B,    0,         100 },
  { "vv", (uint8_t)offsetof(ColorCalConfig, vividness), LED_VIVIDNESS, 0,         100 },
  { "kc", (uint8_t)offsetof(ColorCalConfig, kCool),     LED_K_COOL,    LED_K_MIN, LED_K_MAX },
  { "tc", (uint8_t)offsetof(ColorCalConfig, trimCool),  LED_TRIM_CW,   0,         100 },
  { "kw", (uint8_t)offsetof(ColorCalConfig, kWarm),     LED_K_WARM,    LED_K_MIN, LED_K_MAX },
  { "tw", (uint8_t)offsetof(ColorCalConfig, trimWarm),  LED_TRIM_WW,   0,         100 },
};

bool colorCalIsDefault(const ColorCalConfig &cfg) {
  for (const auto &field : colorCalFields) {
    const ColorCalField f = colorCalReadField(field);
    if (colorCalGetField(cfg, f) != f.defVal) return false;
  }
  return true;
}

bool colorCalValidate(ColorCalConfig &cfg, uint8_t whiteCh) {
  if (whiteCh >= 2 && cfg.kCool <= cfg.kWarm) {
    // Ensure a valid warm < cool range for dual-white buses without rejecting single-white warm strips
    if (cfg.kWarm < LED_K_MAX) cfg.kCool = (uint16_t)(cfg.kWarm + 1);
    else cfg.kWarm = (uint16_t)(cfg.kCool - 1);
    return false;
  }
  return true;
}

bool colorCalHasLut16() {
  return calDecodeLut16 != nullptr;
}

void colorCalInvalidateCache(const ColorCalState *state) {
  if (!state || calCct.mixOwner == state)  { calCct.mixOwner  = nullptr; calCct.mixValid = false; }
  if (!state || calCct.tintOwner == state) { calCct.tintOwner = nullptr; calCct.lastTintCct = -2; calCct.tintActive = false; }
}

static void updateColorCalGamma(const GammaCurve &curve) {
  if (!calDecodeLut16) return;
  for (int i = 0; i < 256; i++) {
    calDecodeLut16[i] = (uint16_t)(curve.decode((float)i * (1.0f / 255.0f)) * 65535.0f + 0.5f);
  }
}

// Invert a 3x3 matrix; returns false if it is singular.
[[gnu::noinline]] static bool invertMatrix3x3(const float m[3][3], float out[3][3]) {
  float a=m[0][0],b=m[0][1],c=m[0][2],d=m[1][0],e=m[1][1],f=m[1][2],g=m[2][0],h=m[2][1],i=m[2][2];
  float A=e*i-f*h, B=f*g-d*i, C=d*h-e*g, det=a*A+b*B+c*C;
  if (det > -1e-9f && det < 1e-9f) return false;
  float invDet = 1.0f / det;
  out[0][0]=A*invDet; out[0][1]=(c*h-b*i)*invDet; out[0][2]=(b*f-c*e)*invDet;
  out[1][0]=B*invDet; out[1][1]=(a*i-c*g)*invDet; out[1][2]=(c*d-a*f)*invDet;
  out[2][0]=C*invDet; out[2][1]=(b*g-a*h)*invDet; out[2][2]=(a*e-b*d)*invDet;
  return true;
}

// Multiply a 3x3 matrix with a column vector.
static void mulMatrix3x3Vec3(const float m[3][3], const float v[3], float out[3]) {
  for (int i = 0; i < 3; i++) out[i] = m[i][0]*v[0] + m[i][1]*v[1] + m[i][2]*v[2];
}

// Evaluate a cubic polynomial, highest order coefficient first.
static float poly3(const float c[4], float u) {
  return ((c[0] * u + c[1]) * u + c[2]) * u + c[3];
}

// Black-body xy chromaticity (Kim et al. cubic spline approximation), see https://en.wikipedia.org/wiki/Planckian_locus#Approximation
static void kelvinToXY(float kelvin, float &x, float &y) {
  static const float xCoeff[2][4] PROGMEM = {
    { -0.2661239f, -0.2343589f, 0.8776956f, 0.179910f },
    { -3.0258469f,  2.1070379f, 0.2226347f, 0.240390f }
  };
  static const float yCoeff[2][4] PROGMEM = {
    { -0.9549476f, -1.37418593f, 2.09137015f, -0.16748867f },
    {  3.0817580f, -5.87338670f, 3.75112997f, -0.37001483f }
  };
  const int hi = kelvin >= 4000.0f ? 1 : 0;
  x = poly3(xCoeff[hi], 1000.0f / kelvin);
  y = poly3(yCoeff[hi], x);
}

// Convert CIE xyY (chromaticity + luminance) to XYZ.
[[gnu::noinline]] static void xyYToXYZ(float x, float y, float Y, float out[3]) {
  float s = Y / y;
  out[0] = x * s; out[1] = Y; out[2] = (1.0f - x - y) * s;
}

// Convert to unsigned Q14 fixed point; negative values become 0.
static uint16_t toQ14(float v) {
  v = v < 0 ? 0 : v * 16384.f + .5f;
  return v > 65535.f ? 65535 : (uint16_t)v;
}

// Limit a white LED color temperature to the supported range.
static float clampKelvin(uint16_t k) {
  return k < LED_K_MIN ? (float)LED_K_MIN : (k > LED_K_MAX ? (float)LED_K_MAX : (float)k);
}

bool colorCalInit(ColorCalState &state, const ColorCalConfig &config, bool use16bit) {
  if (use16bit && !calDecodeLut16) {
    calDecodeLut16 = (uint16_t*)d_malloc(256 * sizeof(uint16_t));
    if (!calDecodeLut16) return false;
    WLEDGamma::calcGammaTable(applyGamma ? gammaCorrectVal : 1.0f);
  }
  static const float ledPrimaries[3][3] PROGMEM = {
    { LED_R_X, LED_R_Y, (float)LED_R_MCD },
    { LED_G_X, LED_G_Y, (float)LED_G_MCD },
    { LED_B_X, LED_B_Y, (float)LED_B_MCD }
  };
  static const float d65White[3] PROGMEM = { 0.9504700f, 1.0000000f, 1.0888300f }; // sRGB D65 white
  float ledToXYZ[3][3], xyzToLed[3][3], whiteDrive[3];
  for (int c = 0; c < 3; c++) {
    float xyz[3]; xyYToXYZ(ledPrimaries[c][0], ledPrimaries[c][1], ledPrimaries[c][2], xyz);
    for (int r = 0; r < 3; r++) ledToXYZ[r][c] = xyz[r];
  }
  if (!invertMatrix3x3(ledToXYZ, xyzToLed)) return false;
  mulMatrix3x3Vec3(xyzToLed, d65White, whiteDrive);
  float maxWD = whiteDrive[0] > whiteDrive[1] ? whiteDrive[0] : whiteDrive[1];
  if (whiteDrive[2] > maxWD) maxWD = whiteDrive[2];
  if (maxWD <= 1e-9f) return false;
  const float whiteScale = 1.0f / maxWD;

  static const float srgbXY[3][2] PROGMEM = {{.64f,.33f},{.30f,.60f},{.15f,.06f}};
  const uint8_t corr[3] = { config.corrR, config.corrG, config.corrB };
  float srcNorm[3][3], srcNormInv[3][3], srcWhite[3], srcToXYZ[3][3];
  for (int c = 0; c < 3; c++) {
    // 0 = native LED gamut (g=1.0), 100 = sRGB (g=0.0)
    float g = (100 - (corr[c] > 100 ? 100 : corr[c])) * 0.01f;
    float x = srgbXY[c][0] + g * (ledPrimaries[c][0] - srgbXY[c][0]);
    float y = srgbXY[c][1] + g * (ledPrimaries[c][1] - srgbXY[c][1]);
    float xyz[3]; xyYToXYZ(x, y, 1.f, xyz);
    for (int r = 0; r < 3; r++) srcNorm[r][c] = xyz[r];
  }
  if (!invertMatrix3x3(srcNorm, srcNormInv)) return false;
  mulMatrix3x3Vec3(srcNormInv, d65White, srcWhite);
  for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) srcToXYZ[r][c] = srcNorm[r][c] * srcWhite[c];

  float mat[3][3];
  for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) {
    float v = 0; for (int k = 0; k < 3; k++) v += xyzToLed[i][k] * srcToXYZ[k][j];
    mat[i][j] = v * whiteScale;
  }
  // Normalize so the positive part of each row sums to <= 1 (no clipping in the integer pipeline)
  float maxRowSum = 1.0f;
  for (int i = 0; i < 3; i++) {
    float posSum = 0; for (int j = 0; j < 3; j++) if (mat[i][j] > 0) posSum += mat[i][j];
    if (posSum > maxRowSum) maxRowSum = posSum;
  }
  const float matScale = 16384.0f / (maxRowSum + 0.0002f);
  for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) {
    float v = mat[i][j] * matScale;
    if (v > 32767.0f) v = 32767.0f;
    else if (v < -32767.0f) v = -32767.0f;
    state.matrix[3*i+j] = (int16_t)(v >= 0.0f ? v + 0.5f : v - 0.5f);
  }

  const float whiteK[2]   = { clampKelvin(config.kCool), clampKelvin(config.kWarm) };
  const float whiteMcd[2] = { (float)LED_COOL_MCD, (float)LED_WARM_MCD };
  uint16_t *whiteDst[2]   = { state.coolWhiteDrive, state.warmWhiteDrive };
  for (int w = 0; w < 2; w++) {
    float x, y, xyz[3], coeff[3];
    kelvinToXY(whiteK[w], x, y);
    xyYToXYZ(x, y, whiteMcd[w], xyz);
    mulMatrix3x3Vec3(xyzToLed, xyz, coeff);
    for (int i = 0; i < 3; i++) whiteDst[w][i] = toQ14(coeff[i]);
  }

  const uint32_t viv = config.vividness > 100 ? 100 : config.vividness;
  state.vividnessQ12 = (uint16_t)((viv * 4096u + 50u) / 100u);
  state.config       = &config;
  state.kelvinScale  = (config.kCool > config.kWarm) ? (255u << 16) / (config.kCool - config.kWarm) : 0;
  state.gainsValid   = false;
  colorCalInvalidateCache(&state);
  return true;
}

// Compute warm/cool mix weights honoring Bus::_cctBlend (exclusive < 0, linear == 0, additive > 0).
static void prepareWhiteMix(const ColorCalState &state, uint8_t cctRel, int8_t cctBlend) {
  uint32_t warmW, coolW;
  if (cctBlend == 0) {
    coolW = cctRel + (cctRel >> 7);
    warmW = 256u - coolW;
  } else {
    int32_t wwVal, cwVal;
    if (cctBlend < 0) {
      int32_t range = 255 + 2 * (int32_t)cctBlend;
      wwVal = range > 0 ? ((int32_t)(255 + cctBlend - cctRel) * 255) / range : (cctRel < 128 ? 255 : 0);
      cwVal = 255 - wwVal;
    } else {
      wwVal = ((int32_t)(255 - cctRel) * 255) / (255 - cctBlend);
      cwVal = ((int32_t) cctRel        * 255) / (255 - cctBlend);
    }
    uint32_t ww = (uint32_t)(wwVal < 0 ? 0 : (wwVal > 255 ? 255 : wwVal));
    uint32_t cw = (uint32_t)(cwVal < 0 ? 0 : (cwVal > 255 ? 255 : cwVal));
    uint32_t sum = ww + cw;
    warmW = sum ? (ww * 256u + (sum >> 1)) / sum : 128u;
    coolW = 256u - warmW;
  }
  for (int i = 0; i < 3; i++) {
    calCct.mixDrive[i] = (uint16_t)((warmW * state.warmWhiteDrive[i] + coolW * state.coolWhiteDrive[i]) >> 8);
  }
  uint32_t maxW = coolW > warmW ? coolW : warmW;
  uint32_t maxScale = (1u << 23) / maxW;
  calCct.mixMaxScale   = maxScale > 65535u ? 65535u : maxScale;
  calCct.mixWarmWeight = warmW;
  calCct.mixCoolWeight = coolW;
}

// Select the warm/cool white mix. cctValue: 0-255 = relative CCT, >=1900 = Kelvin, otherwise derive from RGB.
static void updateWhiteMix(const ColorCalState &state, int16_t cctValue, int8_t cctBlend, uint32_t color) {
  uint8_t cctRel;
  if (cctValue >= 0 && cctValue <= 255) cctRel = (uint8_t)cctValue;
  else if (!state.kelvinScale) cctRel = 128;
  else {
    const uint16_t k = (cctValue >= 1900) ? (uint16_t)cctValue : approximateKelvinFromRGB(color);
    if (k <= state.config->kWarm) cctRel = 0;
    else if (k >= state.config->kCool) cctRel = 255;
    else cctRel = (uint8_t)(((uint32_t)(k - state.config->kWarm) * state.kelvinScale) >> 16);
    // Color-derived CCT changes per pixel: quantize in steps of 4 while preserving the 255 cool endpoint
    if (cctValue < 1900) cctRel = cctRel >= 254u ? 255u : (uint8_t)((cctRel + 2u) & ~3u);
  }
  if (!calCct.mixValid || calCct.mixOwner != &state || calCct.lastCct != cctRel || calCct.lastBlend != cctBlend) {
    prepareWhiteMix(state, cctRel, cctBlend);
    calCct.mixOwner  = &state;
    calCct.lastCct   = cctRel;
    calCct.lastBlend = cctBlend;
    calCct.mixValid  = true;
  }
}

// Cache linear sRGB white-point tint (Q8) from Kelvin / CCT so WB and RGBCCT white shifting act in linear light.
// Kelvin (>=1900, correctWB enabled) tints all RGB; relative CCT (0..255 on RGBCCT) tints only the achromatic component.
static void updateCctTint(const ColorCalState &state, int16_t cctValue, ColorCalMode mode) {
  const int16_t key = (cctValue >= 1900) ? cctValue : (mode == ColorCalMode::RGBCCT && cctValue >= 0 && cctValue <= 255) ? cctValue : -1;
  if (calCct.tintOwner == &state && calCct.lastTintCct == key) return;
  calCct.tintOwner   = &state;
  calCct.lastTintCct = key;
  if (key < 0) {
    calCct.tintGain[0] = calCct.tintGain[1] = calCct.tintGain[2] = 256;
    calCct.tintActive = false;
    calCct.tintFull   = false;
    return;
  }
  const uint16_t kW = state.config->kWarm, kC = state.config->kCool;
  const float k = (key >= 1900) ? (float)key : (kC > kW ? kW + (float)key * (kC - kW) * (1.0f / 255.0f) : (float)kW);
  static const float xyzToSrgb[3][3] PROGMEM = { // XYZ -> linear sRGB (D65)
    {  3.2404542f, -1.5371385f, -0.4985314f },
    { -0.9692660f,  1.8760108f,  0.0415560f },
    {  0.0556434f, -0.2040259f,  1.0572252f }
  };
  float x, y, xyz[3], rgb[3];
  kelvinToXY(k, x, y);
  xyYToXYZ(x, y, 1.0f, xyz);
  mulMatrix3x3Vec3(xyzToSrgb, xyz, rgb);
  float maxC = 0.0f;
  for (int i = 0; i < 3; i++) { if (rgb[i] < 0.0f) rgb[i] = 0.0f; if (rgb[i] > maxC) maxC = rgb[i]; }
  const float scale = maxC > 1e-4f ? 256.0f / maxC : 0.0f;
  for (int i = 0; i < 3; i++) calCct.tintGain[i] = scale ? (uint16_t)(rgb[i] * scale + 0.5f) : 256;
  calCct.tintActive = (calCct.tintGain[0] != 256 || calCct.tintGain[1] != 256 || calCct.tintGain[2] != 256);
  calCct.tintFull   = (key >= 1900);
}

// Compute per-channel linear brightness * trim in [0..32768] (Q15).
static void prepareChannelGains(ColorCalState &state, uint8_t bri) {
  const ColorCalConfig &cfg = *state.config;
  const uint32_t b = ((uint32_t)bri * 32768u + 127u) / 255u;
  const uint8_t trim[5] = { cfg.trimR, cfg.trimG, cfg.trimB, cfg.trimCool, cfg.trimWarm };
  for (int i = 0; i < 5; i++) {
    uint32_t pct = trim[i] > 100 ? 100 : trim[i];
    state.channelGain[i] = (uint16_t)((b * pct + 50u) / 100u);
  }
  state.lastBri    = bri;
  state.gainsValid = true;
}

// RGB -> drive space (negative values clamped to 0), including the cached CCT tint. Returns the brightest linear input channel.
template<bool Use16Bit>
static inline uint32_t rgbToDrive(const ColorCalState &state, uint8_t r, uint8_t g, uint8_t b, int32_t drive[3]) {
  int32_t l0, l1, l2;
  if (Use16Bit && calDecodeLut16) {
    l0 = calDecodeLut16[r]; l1 = calDecodeLut16[g]; l2 = calDecodeLut16[b];
  } else {
    l0 = (int32_t)gamma8(r) * 257; l1 = (int32_t)gamma8(g) * 257; l2 = (int32_t)gamma8(b) * 257;
  }
  if (calCct.tintActive) {
    if (calCct.tintFull) {
      l0 = (l0 * calCct.tintGain[0]) >> 8;
      l1 = (l1 * calCct.tintGain[1]) >> 8;
      l2 = (l2 * calCct.tintGain[2]) >> 8;
    } else {
      // Relative CCT with correctWB disabled: shift only the neutral white component so saturated colors stay untouched
      int32_t wIn = l0 < l1 ? (l0 < l2 ? l0 : l2) : (l1 < l2 ? l1 : l2);
      if (wIn) {
        l0 = (l0 - wIn) + ((wIn * calCct.tintGain[0]) >> 8);
        l1 = (l1 - wIn) + ((wIn * calCct.tintGain[1]) >> 8);
        l2 = (l2 - wIn) + ((wIn * calCct.tintGain[2]) >> 8);
      }
    }
  }
  for (int i = 0; i < 3; i++) {
    int32_t v = (state.matrix[3*i] * l0 + state.matrix[3*i+1] * l1 + state.matrix[3*i+2] * l2) >> 14;
    drive[i] = v < 0 ? 0 : v;
  }
  int32_t maxCh = l0 > l1 ? l0 : l1;
  return (uint32_t)(maxCh > l2 ? maxCh : l2);
}

// Extract the largest white amount the drive values can supply and subtract it from them.
static inline uint32_t extractWhiteChannel(const int32_t drive[3], const uint16_t whiteDrive[3], uint32_t maxScale, int32_t rem[3]) {
  uint32_t amount = maxScale;
  for (int i = 0; i < 3; i++) {
    if (whiteDrive[i]) {
      uint32_t w = ((uint32_t)drive[i] << 13) / whiteDrive[i];
      if (w < amount) amount = w;
    }
  }
  for (int i = 0; i < 3; i++) {
    int32_t v = drive[i] - (int32_t)(((uint32_t)amount * whiteDrive[i]) >> 13);
    rem[i] = v < 0 ? 0 : v;
  }
  return amount;
}

// Largest of three values.
static inline uint32_t max3u(uint32_t a, uint32_t b, uint32_t c) {
  uint32_t m = a > b ? a : b;
  return m > c ? m : c;
}

// 5-bit reciprocal seed for x in [1, 2) in Q8 (<<7 -> Q15), refined by 1 Newton-Raphson step (~0.03% max error)
static const uint8_t calRecip5[32] PROGMEM = {
  252, 245, 237, 231, 224, 218, 213, 207, 202, 197, 193, 188, 184, 180, 176, 172,
  169, 165, 162, 159, 156, 153, 150, 148, 145, 142, 140, 138, 135, 133, 131, 129
};

// Scale (Q12) blending unmodified drive values toward peak-restored values; cap limits luminance gain when white adds light.
static inline uint32_t computeVividScale(uint32_t maxIn, uint32_t luma, uint32_t peak, uint32_t cap, uint32_t vivQ12) {
  uint32_t num = maxIn, den = peak;
  if (cap && luma && luma * 65535u > cap * peak) { num = (cap * maxIn) >> 16; den = luma; }
  const unsigned lz = (unsigned)__builtin_clz(den); // den in [1..65535] -> lz in [16..31]
  const uint32_t d16 = den << (lz - 16u);           // normalized to [32768..65535] (Q15)
  const uint32_t r0 = (uint32_t)pgm_read_byte(&calRecip5[(d16 >> 10) & 31u]) << 7;
  const uint32_t r1 = (r0 * (65536u - ((d16 * r0) >> 15))) >> 15;
  uint32_t k = (num * r1) >> (34u - lz);            // (num << 12) / den
  if (k > 65535u) k = 65535u;
  return ((4096u - vivQ12) * 4096u + vivQ12 * k) >> 12;
}

// Relative luminance of RGB drive values (same scale as drive).
static inline uint32_t rgbLuminance(const int32_t drive[3]) {
  return (((uint32_t)LED_Y_R * (uint32_t)drive[0]) >> 16) +
         (((uint32_t)LED_Y_G * (uint32_t)drive[1]) >> 16) +
         (((uint32_t)LED_Y_B * (uint32_t)drive[2]) >> 16);
}

// Apply a Q15 channel gain to a 16-bit value; returns 8 or 16 bits.
// 8-bit output is rounded to nearest: truncating shifts the hue of dim colors as weak channels turn off too early
static inline uint8_t  scaleChannel8(uint32_t v16, uint16_t gain)  { return (uint8_t)((((v16 * gain) >> 15) * 255u + 32768u) >> 16); }
static inline uint16_t scaleChannel16(uint32_t v16, uint16_t gain) { return (uint16_t)((v16 * gain) >> 15); }

// Calibrate one color: tint, matrix, white extraction, vividness. out[] is linear 16-bit in order R, G, B, W | CW, WW, before gains.
template<bool Use16Bit>
static inline void computeCalibratedChannels(const ColorCalState &state, ColorCalMode mode, uint8_t r, uint8_t g, uint8_t b, uint16_t out[5]) {
  if (!(r | g | b)) { out[0] = out[1] = out[2] = out[3] = out[4] = 0; return; }
  int32_t drive[3], rem[3];
  const uint32_t maxIn = rgbToDrive<Use16Bit>(state, r, g, b, drive);
  uint32_t ch[5];
  unsigned count = 3;
  uint32_t cap = 0, peak;
  if (mode == ColorCalMode::RGB) {
    ch[0] = (uint32_t)drive[0]; ch[1] = (uint32_t)drive[1]; ch[2] = (uint32_t)drive[2];
    peak = max3u(ch[0], ch[1], ch[2]);
  } else if (mode == ColorCalMode::RGBW) {
    const uint32_t amount = extractWhiteChannel(drive, state.coolWhiteDrive, 32768u, rem);
    uint32_t w = amount << 1; if (w > 65535u) w = 65535u;
    ch[0] = (uint32_t)rem[0]; ch[1] = (uint32_t)rem[1]; ch[2] = (uint32_t)rem[2]; ch[3] = w;
    peak = max3u(ch[0], ch[1], ch[2]);
    if (w > peak) peak = w;
    cap = LED_VCAP_W;
    count = 4;
  } else {
    const uint32_t amount = extractWhiteChannel(drive, calCct.mixDrive, calCct.mixMaxScale, rem);
    uint32_t ww = (amount * calCct.mixWarmWeight) >> 7, cw = (amount * calCct.mixCoolWeight) >> 7;
    if (ww > 65535u) ww = 65535u;
    if (cw > 65535u) cw = 65535u;
    ch[0] = (uint32_t)rem[0]; ch[1] = (uint32_t)rem[1]; ch[2] = (uint32_t)rem[2]; ch[3] = cw; ch[4] = ww;
    peak = max3u(max3u(ch[0], ch[1], ch[2]), ww, cw);
    cap = LED_VCAP_CCT;
    count = 5;
  }
  if (!state.vividnessQ12 || (!cap && peak == maxIn)) {
    for (unsigned i = 0; i < count; i++) out[i] = (uint16_t)ch[i];
  } else if (peak) {
    const uint32_t luma = cap ? rgbLuminance(drive) : 0u;
    const uint32_t k = computeVividScale(maxIn, luma, peak, cap, state.vividnessQ12);
    for (unsigned i = 0; i < count; i++) {
      uint32_t scaled = (ch[i] * k) >> 12;
      out[i] = scaled > 65535u ? 65535u : (uint16_t)scaled;
    }
  } else {
    for (unsigned i = 0; i < count; i++) out[i] = 0;
  }
}

WLED_O2_ATTR uint32_t colorCalApply8(ColorCalState &state, uint32_t color, uint8_t bri, int16_t cctValue, int8_t cctBlend, ColorCalMode mode, uint8_t &outCW, uint8_t &outWW) {
  if (!state.gainsValid || state.lastBri != bri) prepareChannelGains(state, bri);
  const uint16_t *gain = state.channelGain;
  updateCctTint(state, cctValue, mode);
  if (mode == ColorCalMode::RGBCCT) updateWhiteMix(state, cctValue, cctBlend, color);
  uint16_t v[5];
  computeCalibratedChannels<false>(state, mode, R(color), G(color), B(color), v);
  uint8_t w = 0;
  if (mode == ColorCalMode::RGBCCT) {
    outCW = scaleChannel8(v[3], gain[3]);
    outWW = scaleChannel8(v[4], gain[4]);
    w = outWW;
  } else if (mode == ColorCalMode::RGBW) {
    w = scaleChannel8(v[3], gain[3]);
  }
  return RGBW32(scaleChannel8(v[0], gain[0]), scaleChannel8(v[1], gain[1]), scaleChannel8(v[2], gain[2]), w);
}

void colorCalApplyPwm(ColorCalState &state, uint32_t color, int16_t cctValue, int8_t cctBlend, float pwmBri, ColorCalMode mode, unsigned *duty) {
  if (!state.gainsValid || state.lastBri != 255) prepareChannelGains(state, 255);
  const float scale = pwmBri * (1.0f / 65535.0f); // 16-bit linear channel -> PWM duty
  const uint16_t *gain = state.channelGain;
  updateCctTint(state, cctValue, mode);
  if (mode == ColorCalMode::RGBCCT) updateWhiteMix(state, cctValue, cctBlend, color);
  uint16_t v[5];
  computeCalibratedChannels<true>(state, mode, R(color), G(color), B(color), v);
  const unsigned directCount = (mode == ColorCalMode::RGBW) ? 4 : 3;
  for (unsigned i = 0; i < directCount; i++) duty[i] = (unsigned)(scaleChannel16(v[i], gain[i]) * scale + 0.5f);
  if (mode == ColorCalMode::RGBCCT) { // v[3] is cool, v[4] is warm; PWM duty order is warm, cool
    duty[3] = (unsigned)(scaleChannel16(v[4], gain[4]) * scale + 0.5f);
    duty[4] = (unsigned)(scaleChannel16(v[3], gain[3]) * scale + 0.5f);
  }
}
