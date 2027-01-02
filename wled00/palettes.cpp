#include "wled.h"
#include "src/dependencies/fastled_slim/fastled_slim.h"

/*
 * WLED Color palettes
 *
 * Note: palettes imported from http://seaviewsensing.com/pub/cpt-city are gamma corrected using gammas (1.182, 1.0, 1.136)
 *       this is done to match colors of the palettes after applying the (default) global gamma of 2.2 to versions
 *       prior to WLED 0.16 which used pre-applied gammas of (2.6,2.2,2.5) for these palettes.
 *       Palettes from FastLED are intended to be used without gamma correction, an inverse gamma of 2.2 is applied to original colors
 */

// FastLED Palettes
// ----------------
// Palettes imported from FastLED @ 3.6.0 (https://github.com/FastLED/FastLED) are licensed under the MIT license
// See /src/dependencies/fastled_slim/LICENSE.txt for details

// Cloudy color palette
const uint8_t CloudColors_gp[] PROGMEM = {
    0,   0,   0, 255, // Blue
   17,   0,   0, 139, // DarkBlue
  119,   0,   0, 139, // DarkBlue
  136,   0,   0, 255, // Blue
  153,   0,   0, 139, // DarkBlue
  170, 135, 206, 235, // SkyBlue
  187, 135, 206, 235, // SkyBlue
  204, 173, 216, 230, // LightBlue
  221, 255, 255, 255, // White
  238, 173, 216, 230, // LightBlue
  255, 135, 206, 235}; // SkyBlue

// Lava color palette
const uint8_t LavaColors_gp[] PROGMEM = {
    0,   0,   0,   0, // Black
   17, 128,   0,   0, // Maroon
   34,   0,   0,   0, // Black
   51, 128,   0,   0, // Maroon
   68, 139,   0,   0, // DarkRed
   85, 139,   0,   0, // DarkRed
  102, 128,   0,   0, // Maroon
  119, 139,   0,   0, // DarkRed
  153, 139,   0,   0, // DarkRed
  170, 255,   0,   0, // Red
  187, 255, 165,   0, // Orange
  204, 255, 255, 255, // White
  221, 255, 165,   0, // Orange
  238, 255,   0,   0, // Red
  255, 139,   0,   0}; // DarkRed

// Ocean colors, blues and whites
const uint8_t OceanColors_gp[] PROGMEM = {
    0,  25,  25, 112, // MidnightBlue
   17,   0,   0, 139, // DarkBlue
   34,  25,  25, 112, // MidnightBlue
   51,   0,   0, 128, // Navy
   68,   0,   0, 139, // DarkBlue
   85,   0,   0, 205, // MediumBlue
  102,  46, 139,  87, // SeaGreen
  119,   0, 128, 128, // Teal
  136,  95, 158, 160, // CadetBlue
  153,   0,   0, 255, // Blue
  170,   0, 139, 139, // DarkCyan
  187, 100, 149, 237, // CornflowerBlue
  204, 127, 255, 212, // Aquamarine
  221,  46, 139,  87, // SeaGreen
  238,   0, 255, 255, // Aqua
  255, 135, 206, 250}; // LightSkyBlue

// Forest colors, greens
const uint8_t ForestColors_gp[] PROGMEM = {
    0,   0, 100,   0, // DarkGreen
   17,   0, 100,   0, // DarkGreen
   34,  85, 107,  47, // DarkOliveGreen
   51,   0, 100,   0, // DarkGreen
   68,   0, 128,   0, // Green
   85,  34, 139,  34, // ForestGreen
  102, 107, 142,  35, // OliveDrab
  119,   0, 128,   0, // Green
  136,  46, 139,  87, // SeaGreen
  153, 102, 205, 170, // MediumAquamarine
  170,  50, 205,  50, // LimeGreen
  187, 154, 205,  50, // YellowGreen
  204, 144, 238, 144, // LightGreen
  221, 124, 252,   0, // LawnGreen
  238, 102, 205, 170, // MediumAquamarine
  255,  34, 139,  34}; // ForestGreen

// Gradient palette "ib_jul01_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/ing/xmas/ib_jul01.c3g
const uint8_t ib_jul01_gp[] PROGMEM = {
    0, 226,   6,  12,
   94,  26,  96,  78,
  132, 130, 189,  94,
  255, 177,   3,   9};

// Gradient palette "es_vintage_57_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/es/vintage/es_vintage_57.c3g
const uint8_t es_vintage_57_gp[] PROGMEM = {
    0,  29,   8,   3,
   53,  76,   1,   0,
  104, 142,  96,  28,
  153, 211, 191,  61,
  255, 117, 129,  42};

// Gradient palette "es_vintage_01_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/es/vintage/es_vintage_01.c3g
const uint8_t es_vintage_01_gp[] PROGMEM = {
    0,  41,  18,  24,
   51,  73,   0,  22,
   76, 165, 170,  38,
  101, 255, 189,  80,
  127, 139,  56,  40,
  153,  73,   0,  22,
  229,  41,  18,  24,
  255,  41,  18,  24};

// Gradient palette "es_rivendell_15_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/es/rivendell/es_rivendell_15.c3g
const uint8_t es_rivendell_15_gp[] PROGMEM = {
    0,  24,  69,  44,
  101,  73, 105,  70,
  165, 129, 140,  97,
  242, 200, 204, 166,
  255, 200, 204, 166};

// Gradient palette "rgi_15_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/ds/rgi/rgi_15.c3g
const uint8_t rgi_15_gp[] PROGMEM = {
    0,  41,  14,  99,
   31, 128,  24,  74,
   63, 227,  34,  50,
   95, 132,  31,  76,
  127,  47,  29, 102,
  159, 109,  47, 101,
  191, 176,  66, 100,
  223, 129,  57, 104,
  255,  84,  48, 108};

// Gradient palette "retro2_16_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/ma/retro2/retro2_16.c3g
const uint8_t retro2_16_gp[] PROGMEM = {
    0, 222, 191,   8,
  255, 117,  52,   1};

// Gradient palette "Analogous_1_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/nd/red/Analogous_1.c3g
const uint8_t Analogous_1_gp[] PROGMEM = {
    0,  38,   0, 255,
   63,  86,   0, 255,
  127, 139,   0, 255,
  191, 196,   0, 117,
  255, 255,   0,   0};

// Gradient palette "es_pinksplash_08_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/es/pink_splash/es_pinksplash_08.c3g
const uint8_t es_pinksplash_08_gp[] PROGMEM = {
    0, 186,  63, 255,
  127, 227,   9,  85,
  175, 234, 205, 213,
  221, 205,  38, 176,
  255, 205,  38, 176,
};

// Gradient palette "es_ocean_breeze_036_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/es/ocean_breeze/es_ocean_breeze_036.c3g
const uint8_t es_ocean_breeze_036_gp[] PROGMEM = {
    0,  16,  48,  51,
   89,  27, 166, 175,
  153, 197, 233, 255,
  255,   0, 145, 152};

// Gradient palette "departure_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/mjf/departure.c3g
const uint8_t departure_gp[] PROGMEM = {
    0,  53,  34,   0,
   42,  86,  51,   0,
   63, 147, 108,  49,
   84, 212, 166, 108,
  106, 235, 212, 180,
  116, 255, 255, 255,
  138, 191, 255, 193,
  148,  84, 255,  88,
  170,   0, 255,   0,
  191,   0, 192,   0,
  212,   0, 128,   0,
  255,   0, 128,   0};

// Gradient palette "es_landscape_64_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/es/landscape/es_landscape_64.c3g
const uint8_t es_landscape_64_gp[] PROGMEM = {
    0,   0,   0,   0,
   37,  31,  89,  19,
   76,  72, 178,  43,
  127, 150, 235,   5,
  128, 186, 234, 119,
  130, 222, 233, 252,
  153, 197, 219, 231,
  204, 132, 179, 253,
  255,  28, 107, 225};

// Gradient palette "es_landscape_33_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/es/landscape/es_landscape_33.c3g
const uint8_t es_landscape_33_gp[] PROGMEM = {
    0,  12,  45,   0,
   19, 101,  86,   2,
   38, 207, 128,   4,
   63, 243, 197,  18,
   66, 109, 196, 146,
  255,   5,  39,   7};

// Gradient palette "rainbowsherbet_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/ma/icecream/rainbowsherbet.c3g
const uint8_t rainbowsherbet_gp[] PROGMEM = {
    0, 255, 102,  41,
   43, 255, 140,  90,
   86, 255,  51,  90,
  127, 255, 153, 169,
  170, 255, 255, 249,
  209, 113, 255,  85,
  255, 157, 255, 137};

// Gradient palette "gr65_hult_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/hult/gr65_hult.c3g
const uint8_t gr65_hult_gp[] PROGMEM = {
    0, 251, 216, 252,
   48, 255, 192, 255,
   89, 239,  95, 241,
  160,  51, 153, 217,
  216,  24, 184, 174,
  255,  24, 184, 174};

// Gradient palette "gr64_hult_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/hult/gr64_hult.c3g
const uint8_t gr64_hult_gp[] PROGMEM = {
    0,  24, 184, 174,
   66,   8, 162, 150,
  104, 124, 137,   7,
  130, 178, 186,  22,
  150, 124, 137,   7,
  201,   6, 156, 144,
  239,   0, 128, 117,
  255,   0, 128, 117};

// Gradient palette "GMT_drywet_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/gmt/GMT_drywet.c3g
const uint8_t GMT_drywet_gp[] PROGMEM = {
    0, 119,  97,  33,
   42, 235, 199,  88,
   84, 169, 238, 124,
  127,  37, 238, 232,
  170,   7, 120, 236,
  212,  27,   1, 175,
  255,   4,  51, 101};

// Gradient palette "ib15_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/ing/general/ib15.c3g
const uint8_t ib15_gp[] PROGMEM = {
    0, 177, 160, 199,
   72, 205, 158, 149,
   89, 233, 155, 101,
  107, 255,  95,  63,
  141, 192,  98, 109,
  255, 132, 101, 159};

// Gradient palette "Tertiary_01_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/nd/vermillion/Tertiary_01.c3g
const uint8_t Tertiary_01_gp[] PROGMEM = {
    0,   0,  25, 255,
   63,  38, 140, 117,
  127,  86, 255,   0,
  191, 167, 140,  19,
  255, 255,  25,  41};

// Gradient palette "lava_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/neota/elem/lava.c3g
const uint8_t lava_gp[] PROGMEM = {
    0,   0,   0,   0,
   46,  77,   0,   0,
   96, 177,   0,   0,
  108, 196,  38,   9,
  119, 215,  76,  19,
  146, 235, 115,  29,
  174, 255, 153,  41,
  188, 255, 178,  41,
  202, 255, 204,  41,
  218, 255, 230,  41,
  234, 255, 255,  41,
  244, 255, 255, 143,
  255, 255, 255, 255};

// Gradient palette "fierce-ice_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/neota/elem/fierce-ice.c3g
const uint8_t fierce_ice_gp[] PROGMEM = {
    0,   0,   0,   0,
   59,   0,  51, 117,
  119,   0, 102, 255,
  149,  38, 153, 255,
  180,  86, 204, 255,
  217, 167, 230, 255,
  255, 255, 255, 255};

// Gradient palette "Colorfull_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/nd/atmospheric/Colorfull.c3g
const uint8_t Colorfull_gp[] PROGMEM = {
    0,  61, 155,  44,
   25,  95, 174,  77,
   60, 132, 193, 113,
   93, 154, 166, 125,
  106, 175, 138, 136,
  109, 183, 121, 137,
  113, 194, 104, 138,
  116, 225, 179, 165,
  124, 255, 255, 192,
  168, 167, 218, 203,
  255,  84, 182, 215};

// Gradient palette "Pink_Purple_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/nd/atmospheric/Pink_Purple.c3g
const uint8_t Pink_Purple_gp[] PROGMEM = {
    0,  79,  32, 109,
   25,  90,  40, 117,
   51, 102,  48, 124,
   76, 141, 135, 185,
  102, 180, 222, 248,
  109, 208, 236, 252,
  114, 237, 250, 255,
  122, 206, 200, 239,
  149, 177, 149, 222,
  183, 187, 130, 203,
  255, 198, 111, 184};

// Gradient palette "Sunset_Real_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/nd/atmospheric/Sunset_Real.c3g
const uint8_t Sunset_Real_gp[] PROGMEM = {
    0, 181,   0,   0,
   22, 218,  85,   0,
   51, 255, 170,   0,
   85, 211,  85,  77,
  135, 167,   0, 169,
  198,  73,   0, 188,
  255,   0,   0, 207};

// Gradient palette "Sunset_Yellow_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/nd/atmospheric/Sunset_Yellow.c3g
const uint8_t Sunset_Yellow_gp[] PROGMEM = {
    0,  61, 135, 184,
   36, 129, 188, 169,
   87, 203, 241, 155,
  100, 228, 237, 141,
  107, 255, 232, 127,
  115, 251, 202, 130,
  120, 248, 172, 133,
  128, 251, 202, 130,
  180, 255, 232, 127,
  223, 255, 242, 120,
  255, 255, 252, 113};

// Gradient palette "Beech_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/nd/atmospheric/Beech.c3g
const uint8_t Beech_gp[] PROGMEM = {
    0, 255, 254, 236,
   12, 255, 254, 236,
   22, 255, 254, 236,
   26, 223, 224, 178,
   28, 192, 195, 124,
   28, 176, 255, 231,
   50, 123, 251, 236,
   71,  74, 246, 241,
   93,  33, 225, 228,
  120,   0, 204, 215,
  133,   4, 168, 178,
  136,  10, 132, 143,
  136,  51, 189, 212,
  208,  23, 159, 201,
  255,   0, 129, 190};

// Gradient palette "Another_Sunset_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/nd/atmospheric/Another_Sunset.c3g
const uint8_t Another_Sunset_gp[] PROGMEM = {
    0, 175, 121,  62,
   29, 128, 103,  60,
   68,  84,  84,  58,
   68, 248, 184,  55,
   97, 239, 204,  93,
  124, 230, 225, 133,
  178, 102, 125, 129,
  255,   0,  26, 125};

// Gradient palette "es_autumn_19_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/es/autumn/es_autumn_19.c3g
const uint8_t es_autumn_19_gp[] PROGMEM = {
    0,  90,  14,   5,
   51, 139,  41,  13,
   84, 180,  70,  17,
  104, 192, 202, 125,
  112, 177, 137,   3,
  122, 190, 200, 131,
  124, 192, 202, 124,
  135, 177, 137,   3,
  142, 194, 203, 118,
  163, 177,  68,  17,
  204, 128,  35,  12,
  249,  74,   5,   2,
  255,  74,   5,   2};

// Gradient palette "BlacK_Blue_Magenta_White_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/nd/basic/BlacK_Blue_Magenta_White.c3g
const uint8_t BlacK_Blue_Magenta_White_gp[] PROGMEM = {
    0,   0,   0,   0,
   42,   0,   0, 117,
   84,   0,   0, 255,
  127, 113,   0, 255,
  170, 255,   0, 255,
  212, 255, 128, 255,
  255, 255, 255, 255};

// Gradient palette "BlacK_Magenta_Red_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/nd/basic/BlacK_Magenta_Red.c3g
const uint8_t BlacK_Magenta_Red_gp[] PROGMEM = {
    0,   0,   0,   0,
   63, 113,   0, 117,
  127, 255,   0, 255,
  191, 255,   0, 117,
  255, 255,   0,   0};

// Gradient palette "BlacK_Red_Magenta_Yellow_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/nd/basic/BlacK_Red_Magenta_Yellow.c3g
const uint8_t BlacK_Red_Magenta_Yellow_gp[] PROGMEM = {
    0,   0,   0,   0,
   42, 113,   0,   0,
   84, 255,   0,   0,
  127, 255,   0, 117,
  170, 255,   0, 255,
  212, 255, 128, 117,
  255, 255, 255,   0};

// Gradient palette "Blue_Cyan_Yellow_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/nd/basic/Blue_Cyan_Yellow.c3g
const uint8_t Blue_Cyan_Yellow_gp[] PROGMEM = {
    0,   0,   0, 255,
   63,   0, 128, 255,
  127,   0, 255, 255,
  191, 113, 255, 117,
  255, 255, 255,   0};

//Custom palette by Aircoookie
const byte Orange_Teal_gp[] PROGMEM = {
    0,   0,150, 92,
   55,   0,150, 92,
  200, 255, 72,  0,
  255, 255, 72,  0};

//Custom palette by Aircoookie
const byte Tiamat_gp[] PROGMEM = {
    0,   1,  2, 14, //gc
   33,   2,  5, 35, //gc from 47, 61,126
  100,  13,135, 92, //gc from 88,242,247
  120,  43,255,193, //gc from 135,255,253
  140, 247,  7,249, //gc from 252, 69,253
  160, 193, 17,208, //gc from 231, 96,237
  180,  39,255,154, //gc from 130, 77,213
  200,   4,213,236, //gc from 57,122,248
  220,  39,252,135, //gc from 177,254,255
  240, 193,213,253, //gc from 203,239,253
  255, 255,249,255};

//Custom palette by Aircoookie (phase-shifted -10 so the 5 evenly spaced color peaks fit in 16 stops)
const byte April_Night_gp[] PROGMEM = {
    0,   1,  5, 45, //deep blue
   15,   5,169,175, //light blue
   30,   1,  5, 45,
   51,   1,  5, 45,
   66,  45,175, 31, //green
   81,   1,  5, 45,
  102,   1,  5, 45,
  117, 249,150,  5, //yellow
  133,   1,  5, 45,
  152,   1,  5, 45,
  168, 255, 92,  0, //pastel orange
  183,   1,  5, 45,
  204,   1,  5, 45,
  219, 223, 45, 72, //pink
  234,   1,  5, 45,
  255,   1,  5, 45};

const byte Orangery_gp[] PROGMEM = {
    0, 255, 95, 23,
   30, 255, 82,  0,
   60, 223, 13,  8,
   90, 144, 44,  2,
  120, 255,110, 17,
  150, 255, 69,  0,
  180, 158, 13, 11,
  210, 241, 82, 17,
  255, 213, 37,  4};

//inspired by Mark Kriegsman https://gist.github.com/kriegsman/756ea6dcae8e30845b5a
const byte C9_gp[] PROGMEM = {
    0, 184,  4,  0, //red
   60, 184,  4,  0,
   65, 144, 44,  2, //amber
  125, 144, 44,  2,
  130,   4, 96,  2, //green
  190,   4, 96,  2,
  195,   7,  7, 88, //blue
  255,   7,  7, 88};

const byte Sakura_gp[] PROGMEM = {
    0, 196, 19, 10,
   65, 255, 69, 45,
  130, 223, 45, 72,
  195, 255, 82,103,
  255, 223, 13, 17};

const byte Aurora_gp[] PROGMEM = {
    0,   1,  5, 45, //deep blue
   64,   0,200, 23,
  128,   0,255,  0, //green
  170,   0,243, 45,
  200,   0,135,  7,
  255,   1,  5, 45};//deep blue

const byte Atlantica_gp[] PROGMEM = {
    0,   0, 28,112, //#001C70
   50,  32, 96,255, //#2060FF
  100,   0,243, 45,
  150,  12, 95, 82, //#0C5F52
  200,  25,190, 95, //#19BE5F
  255,  40,170, 80};//#28AA50

  const byte C9_2_gp[] PROGMEM = {
    0,   6, 126,   2, //green
   45,   6, 126,   2,
   46,   4,  30, 114, //blue
   90,   4,  30, 114,
   91, 255,   5,   0, //red
  135, 255,   5,   0,
  136, 196,  57,   2, //amber
  180, 196,  57,   2,
  181, 137,  85,   2, //yellow
  255, 137,  85,   2};

  //C9, but brighter and with a less purple blue
  const byte C9_new_gp[] PROGMEM = {
    0, 255,   5,   0, //red
   60, 255,   5,   0,
   61, 196,  57,   2, //amber (start 61?)
  120, 196,  57,   2,
  121,   6, 126,   2, //green (start 126?)
  180,   6, 126,   2,
  181,   4,  30, 114, //blue (start 191?)
  255,   4,  30, 114};

// Gradient palette "temperature_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/arendal/temperature.c3g
// Reduced from 18 to 16 stops by dropping near-linear stops at 14 and 28 (max error 4 LSB, RMS 0.73 LSB)
const uint8_t temperature_gp[] PROGMEM = {
    0,  20,  92, 171,
   42,   2, 161, 227,
   56,  16, 181, 239,
   70,  38, 188, 201,
   84,  86, 204, 200,
   99, 139, 219, 176,
  113, 182, 229, 125,
  127, 196, 230,  63,
  141, 241, 240,  22,
  155, 254, 222,  30,
  170, 251, 199,   4,
  184, 247, 157,   9,
  198, 243, 114,  15,
  226, 213,  30,  29,
  240, 151,  38,  35,
  255, 151,  38,  35};

// Gradient palette "bhw1_01_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/bhw/bhw1/bhw1_01.c3g
const uint8_t retro_clown_gp[] PROGMEM = {
    0, 242, 168,  38,
  117, 226,  78,  80,
  255, 161,  54, 225,
};

// Gradient palette "bhw1_04_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/bhw/bhw1/bhw1_04.c3g
const uint8_t candy_gp[] PROGMEM = {
    0, 243, 242,  23,
   15, 242, 168,  38,
  142, 111,  21, 151,
  198,  74,  22, 150,
  255,   0,   0, 117};

// Gradient palette "bhw1_05_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/bhw/bhw1/bhw1_05.c3g
const uint8_t toxy_reaf_gp[] PROGMEM = {
    0,   2, 239, 126,
  255, 145,  35, 217};

// Gradient palette "bhw1_06_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/bhw/bhw1/bhw1_06.c3g
const uint8_t fairy_reaf_gp[] PROGMEM = {
    0, 220,  19, 187,
  160,  12, 225, 219,
  219, 203, 242, 223,
  255, 255, 255, 255};

// Gradient palette "bhw1_14_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/bhw/bhw1/bhw1_14.c3g
const uint8_t semi_blue_gp[] PROGMEM = {
    0,   0,   0,   0,
   12,  24,   4,  38,
   53,  55,   8,  84,
   80,  43,  48, 159,
  119,  31,  89, 237,
  145,  50,  59, 166,
  186,  71,  30,  98,
  233,  31,  15,  45,
  255,   0,   0,   0};

// Gradient palette "bhw1_three_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/bhw/bhw1/bhw1_three.c3g
const uint8_t pink_candy_gp[] PROGMEM = {
    0, 255, 255, 255,
   45,  50,  64, 255,
  112, 242,  16, 186,
  140, 255, 255, 255,
  155, 242,  16, 186,
  196, 116,  13, 166,
  255, 255, 255, 255};

// Gradient palette "bhw1_w00t_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/bhw/bhw1/bhw1_w00t.c3g
const uint8_t red_reaf_gp[] PROGMEM = {
    0,  36,  68, 114,
  104, 149, 195, 248,
  188, 255,   0,   0,
  255,  94,  14,   9};

// Gradient palette "bhw2_23_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/bhw/bhw2/bhw2_23.c3g
const uint8_t aqua_flash_gp[] PROGMEM = {
    0,   0,   0,   0,
   66, 130, 242, 245,
   96, 255, 255,  53,
  124, 255, 255, 255,
  153, 255, 255,  53,
  188, 130, 242, 245,
  255,   0,   0,   0};

// Gradient palette "bhw2_xc_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/bhw/bhw2/bhw2_xc.c3g
const uint8_t yelblu_hot_gp[] PROGMEM = {
    0,  43,  30,  57,
   58,  73,   0, 119,
  122,  87,   0,  74,
  158, 197,  57,  22,
  183, 218, 117,  27,
  219, 239, 177,  32,
  255, 246, 247,  27,
};

// Gradient palette "bhw2_45_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/bhw/bhw2/bhw2_45.c3g
const uint8_t lite_light_gp[] PROGMEM = {
    0,   0,   0,   0,
    9,  20,  21,  22,
   40,  46,  43,  49,
   66,  46,  43,  49,
  101,  61,  16,  65,
  255,   0,   0,   0};

// Gradient palette "bhw2_22_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/bhw/bhw2/bhw2_22.c3g
const uint8_t red_flash_gp[] PROGMEM = {
    0,   0,   0,   0,
   99, 242,  12,   8,
  130, 253, 228, 163,
  155, 242,  12,   8,
  255,   0,   0,   0};

// Gradient palette "bhw3_40_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/bhw/bhw3/bhw3_40.c3g
const uint8_t blink_red_gp[] PROGMEM = {
    0,   4,   7,   4,
   43,  40,  25,  62,
   76,  61,  15,  36,
  109, 207,  39,  96,
  127, 255, 156, 184,
  165, 185,  73, 207,
  204, 105,  66, 240,
  255,  77,  29,  78};

// Gradient palette "bhw3_52_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/bhw/bhw3/bhw3_52.c3g
const uint8_t red_shift_gp[] PROGMEM = {
    0,  98,  22,  93,
   45, 103,  22,  73,
   99, 192,  45,  56,
  132, 235, 187,  59,
  175, 228,  85,  26,
  201, 228,  56,  48,
  255,   2,   0,   2};

// Gradient palette "bhw4_097_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/bhw/bhw4/bhw4_097.c3g
const uint8_t red_tide_gp[] PROGMEM = {
    0, 251,  46,   0,
   28, 255, 139,  25,
   43, 246, 158,  63,
   58, 246, 216, 123,
   84, 243,  94,  10,
  114, 177,  65,  11,
  140, 255, 241, 115,
  168, 177,  65,  11,
  196, 250, 233, 158,
  216, 255,  94,   6,
  255, 126,   8,   4};

// Gradient palette "bhw4_017_gp", originally from
// http://seaviewsensing.com/pub/cpt-city/bhw/bhw4/bhw4_017.c3g
const uint8_t candy2_gp[] PROGMEM = {
    0, 109, 102, 102,
   25,  42,  49,  71,
   48, 121,  96,  84,
   73, 241, 214,  26,
   89, 216, 104,  44,
  130,  42,  49,  71,
  163, 255, 177,  47,
  186, 241, 214,  26,
  211, 109, 102, 102,
  255,  20,  19,  13};

const byte trafficlight_gp[] PROGMEM = {
    0,   0,   0, 0,   //black
   85,   0, 255, 0,   //green
  170, 255, 255, 0,   //yellow
  255, 255,   0, 0};  //red

const byte Aurora2_gp[] PROGMEM = {
    0,  17, 177,  13,    //Greenish
   64, 121, 242,   5,    //Greenish
  128,  25, 173, 121,    //Turquoise
  192, 250,  77, 127,    //Pink
  255, 171, 101, 221};   //Purple

// typical fireworks colors, based on idea by @RussStringham (#5492)
const byte fireworks_gp[] PROGMEM = {
    0,   255,  40,   0, // RED
   47,   255,  80,   0,
   48,   255, 100,   0, // ORANGE
   79,   255, 160,   0,
   80,   255, 200,   0, // YELLOW
   95,   255, 255,   0,
   96,   120, 255,   0, // GREEN
  127,     0, 255,  80,
  128,     0, 120, 255, // BLUE
  159,     0,  80, 255,
  160,   120,   0, 255, // PURPLE
  191,   180,  40, 255,
  192,   255, 255, 255, // WHITE
  255,   255, 255, 180};

// FastLed palettes, corrected with inverse gamma of 2.2 to match original looks

// Party colors
const uint8_t PartyColors_gc22_gp[] PROGMEM = {
    0, 155,   0, 213,
   17, 189,   0, 184,
   34, 218,   0, 146,
   51, 243,   0,  92,
   68, 244,  85,   0,
   85, 220, 143,   0,
  102, 213, 180,   0,
  119, 213, 213,   0,
  136, 213, 155,   0,
  153, 239, 102,   0,
  170, 249,   0,  68,
  187, 225,   0, 134,
  204, 196,   0, 176,
  221, 163,   0, 207,
  238, 118,   0, 232,
  255,   0,  50, 252};

// Rainbow colors
const uint8_t RainbowColors_gc22_gp[] PROGMEM = {
    0, 255,   0,   0,
   17, 235, 112,   0,
   34, 213, 155,   0,
   51, 213, 186,   0,
   68, 213, 213,   0,
   85, 156, 235,   0,
  102,   0, 255,   0,
  119,   0, 235, 112,
  136,   0, 213, 155,
  153,   0, 156, 212,
  170,   0,   0, 255,
  187, 112,   0, 235,
  204, 155,   0, 213,
  221, 186,   0, 187,
  238, 213,   0, 155,
  255, 235,   0, 114};

// Rainbow colors with alternatating stripes of black
const uint8_t RainbowStripeColors_gc22_gp[] PROGMEM = {
    0, 255,   0,   0,
   17,   0,   0,   0,
   34, 213, 155,   0,
   51,   0,   0,   0,
   68, 213, 213,   0,
   85,   0,   0,   0,
  102,   0, 255,   0,
  119,   0,   0,   0,
  136,   0, 213, 155,
  153,   0,   0,   0,
  170,   0,   0, 255,
  187,   0,   0,   0,
  204, 155,   0, 213,
  221,   0,   0,   0,
  238, 213,   0, 155,
  255,   0,   0,   0};

// Single array of all built-in gradient color palettes (FastLED + cpt-city + custom).
// This will let us programmatically choose one based on
// a number, rather than having to activate each explicitly
// by name every time.
const uint8_t* const gGradientPalettes[] PROGMEM = {
  PartyColors_gc22_gp,          //06-00 Party
  CloudColors_gp,               //07-01 Cloud
  LavaColors_gp,                //08-02 Lava
  OceanColors_gp,               //09-03 Ocean
  ForestColors_gp,              //10-04 Forest
  RainbowColors_gc22_gp,        //11-05 Rainbow
  RainbowStripeColors_gc22_gp,  //12-06 Rainbow Bands
  Sunset_Real_gp,               //13-07 Sunset
  es_rivendell_15_gp,           //14-08 Rivendell
  es_ocean_breeze_036_gp,       //15-09 Breeze
  rgi_15_gp,                    //16-10 Red & Blue
  retro2_16_gp,                 //17-11 Yellowout
  Analogous_1_gp,               //18-12 Analogous
  es_pinksplash_08_gp,          //19-13 Splash
  Sunset_Yellow_gp,             //20-14 Pastel
  Another_Sunset_gp,            //21-15 Sunset2
  Beech_gp,                     //22-16 Beech
  es_vintage_01_gp,             //23-17 Vintage
  departure_gp,                 //24-18 Departure
  es_landscape_64_gp,           //25-19 Landscape
  es_landscape_33_gp,           //26-20 Beach
  rainbowsherbet_gp,            //27-21 Sherbet
  gr65_hult_gp,                 //28-22 Hult
  gr64_hult_gp,                 //29-23 Hult64
  GMT_drywet_gp,                //30-24 Drywet
  ib_jul01_gp,                  //31-25 Jul
  es_vintage_57_gp,             //32-26 Grintage
  ib15_gp,                      //33-27 Rewhi
  Tertiary_01_gp,               //34-28 Tertiary
  lava_gp,                      //35-29 Fire
  fierce_ice_gp,                //36-30 Icefire
  Colorfull_gp,                 //37-31 Cyane
  Pink_Purple_gp,               //38-32 Light Pink
  es_autumn_19_gp,              //39-33 Autumn
  BlacK_Blue_Magenta_White_gp,  //40-34 Magenta
  BlacK_Magenta_Red_gp,         //41-35 Magred
  BlacK_Red_Magenta_Yellow_gp,  //42-36 Yelmag
  Blue_Cyan_Yellow_gp,          //43-37 Yelblu
  Orange_Teal_gp,               //44-38 Orange & Teal
  Tiamat_gp,                    //45-39 Tiamat
  April_Night_gp,               //46-40 April Night
  Orangery_gp,                  //47-41 Orangery
  C9_gp,                        //48-42 C9
  Sakura_gp,                    //49-43 Sakura
  Aurora_gp,                    //50-44 Aurora
  Atlantica_gp,                 //51-45 Atlantica
  C9_2_gp,                      //52-46 C9 2
  C9_new_gp,                    //53-47 C9 New
  temperature_gp,               //54-48 Temperature
  Aurora2_gp,                   //55-49 Aurora 2
  retro_clown_gp,               //56-50 Retro Clown
  candy_gp,                     //57-51 Candy
  toxy_reaf_gp,                 //58-52 Toxy Reaf
  fairy_reaf_gp,                //59-53 Fairy Reaf
  semi_blue_gp,                 //60-54 Semi Blue
  pink_candy_gp,                //61-55 Pink Candy
  red_reaf_gp,                  //62-56 Red Reaf
  aqua_flash_gp,                //63-57 Aqua Flash
  yelblu_hot_gp,                //64-58 Yelblu Hot
  lite_light_gp,                //65-59 Lite Light
  red_flash_gp,                 //66-60 Red Flash
  blink_red_gp,                 //67-61 Blink Red
  red_shift_gp,                 //68-62 Red Shift
  red_tide_gp,                  //69-63 Red Tide
  candy2_gp,                    //70-64 Candy2
  trafficlight_gp,              //71-65 Traffic Light
  fireworks_gp                  //72-66 Fireworks
  // note: when adding a new gradient palette, also update GRADIENT_PALETTE_COUNT in const.h and add the name to JSON_palette_names in FX_fcn.cpp
};

// Default 4-key palette constructor: solid black at positions 0, 85, 170, 255
WLEDpalette4::WLEDpalette4() {
  clrKeys[0] = 0x00000000U;
  clrKeys[1] = 85U  << 24;
  clrKeys[2] = 170U << 24;
  clrKeys[3] = 0xFF000000U;
}

// Create 4-key palette from four RGB colors
WLEDpalette4::WLEDpalette4(uint32_t c1, uint32_t c2, uint32_t c3, uint32_t c4) {
  clrKeys[0] = c1 & 0x00FFFFFFU;
  clrKeys[1] = (85U  << 24) | (c2 & 0x00FFFFFFU);
  clrKeys[2] = (170U << 24) | (c3 & 0x00FFFFFFU);
  clrKeys[3] = 0xFF000000U  | (c4 & 0x00FFFFFFU);
}

// Default palette constructor: solid black (pos 0 and pos 255)
WLEDpalette16::WLEDpalette16() {
  memset(clrKeys, 0, sizeof(clrKeys));
  clrKeys[1] = 0xFF000000U;
}

// Create palette from a single RGB color
WLEDpalette16::WLEDpalette16(uint32_t c1) {
  uint32_t rgb = c1 & 0x00FFFFFFU;
  memset(clrKeys, 0, sizeof(clrKeys));
  clrKeys[0] = rgb;
  clrKeys[1] = 0xFF000000U | rgb;
}

// Create palette from two RGB colors
WLEDpalette16::WLEDpalette16(uint32_t c1, uint32_t c2) {
  memset(clrKeys, 0, sizeof(clrKeys));
  clrKeys[0] = c1 & 0x00FFFFFFU;
  clrKeys[1] = 0xFF000000U | (c2 & 0x00FFFFFFU);
}

// Create palette from three RGB colors
WLEDpalette16::WLEDpalette16(uint32_t c1, uint32_t c2, uint32_t c3) {
  memset(clrKeys, 0, sizeof(clrKeys));
  clrKeys[0] = c1 & 0x00FFFFFFU;
  clrKeys[1] = (128U << 24) | (c2 & 0x00FFFFFFU);
  clrKeys[2] = 0xFF000000U  | (c3 & 0x00FFFFFFU);
}

// Create palette from four RGB colors
WLEDpalette16::WLEDpalette16(uint32_t c1, uint32_t c2, uint32_t c3, uint32_t c4)
  : WLEDpalette16(WLEDpalette4(c1, c2, c3, c4)) {}

// Expand a 4-key palette into a 16-key palette
WLEDpalette16::WLEDpalette16(const WLEDpalette4& src) {
  memset(clrKeys, 0, sizeof(clrKeys));
  memcpy(clrKeys, src.clrKeys, sizeof(src.clrKeys));
}

// Return the number of active color keys up to and including pos == 255
uint8_t WLEDpalette16::countClrKeys() const {
  for (uint8_t i = 0; i < MAX_CLR_KEYS; i++) {
    if ((clrKeys[i] >> 24) == 255) return i + 1;
  }
  return MAX_CLR_KEYS;
}

// Load 16 evenly spaced RGB colors (pos = i * 17) from RAM
void WLEDpalette16::loadFrom16Colors(const uint32_t* colors) {
  for (uint8_t i = 0; i < MAX_CLR_KEYS; i++) {
    uint8_t pos = i * 17;
    clrKeys[i] = ((uint32_t)pos << 24) | (colors[i] & 0x00FFFFFFU);
  }
}

// Load 16 evenly spaced RGB colors (pos = i * 17) from PROGMEM
void WLEDpalette16::loadFromProgmem16Colors(const uint32_t* colors) {
  for (uint8_t i = 0; i < MAX_CLR_KEYS; i++) {
    uint8_t pos = i * 17;
    clrKeys[i] = ((uint32_t)pos << 24) | (pgm_read_dword(colors + i) & 0x00FFFFFFU);
  }
}

// Ensure at least 2 stops, monotonic positions, start == 0, and end == 255
static void finalizePaletteStops(uint32_t* clrKeys, uint8_t count) {
  if (count == 0) {
    clrKeys[0] = 0x00000000U;
    clrKeys[1] = 0xFF000000U;
    return;
  }
  if (count == 1) {
    clrKeys[1] = clrKeys[0];
    count = 2;
  }
  clrKeys[0] &= 0x00FFFFFFU;
  clrKeys[count - 1] |= 0xFF000000U;
}

// Load stops from a PROGMEM gradient byte array ([pos, r, g, b], terminated by pos == 255)
void WLEDpalette16::loadFromProgmemGradient(const uint8_t* gp) {
  memset(clrKeys, 0, sizeof(clrKeys));
  uint8_t count = 0;
  uint8_t prevPos = 0;
  for (uint8_t i = 0; i < MAX_CLR_KEYS; i++) {
    uint8_t pos = pgm_read_byte(gp++);
    uint8_t r   = pgm_read_byte(gp++);
    uint8_t g   = pgm_read_byte(gp++);
    uint8_t b   = pgm_read_byte(gp++);
    if (pos < prevPos) pos = prevPos; // clamp positions to non-decreasing order
    prevPos = pos;
    clrKeys[i] = ((uint32_t)pos << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    count++;
    if (pos == 255) break;
  }
  finalizePaletteStops(clrKeys, count);
}

// Load stops from a RAM gradient byte array; resamples to 16 uniform stops if >16 stops.
// Guarantees monotonic positions, >= 2 stops, start pos == 0, and end pos == 255.
void WLEDpalette16::loadFromDynamicGradient(const uint8_t* gp, uint8_t maxStops) {
  memset(clrKeys, 0, sizeof(clrKeys));
  // Bound stop scanning to avoid walking past unterminated external buffers
  uint8_t limit = maxStops ? maxStops : 32;
  const uint8_t* scan = gp;
  uint8_t count = 0;
  while (count < limit) {
    uint8_t pos = *scan;
    scan += 4;
    count++;
    if (pos == 255) break;
  }
  if (count > MAX_CLR_KEYS) {
    // Resample arbitrary >16-stop external gradient onto 16 uniformly spaced color keys (pos = i * 17)
    uint8_t stopIdx = 0;
    for (uint8_t i = 0; i < MAX_CLR_KEYS; i++) {
      uint8_t targetPos = i * 17;                                                  // uniform 0, 17, 34, ..., 255
      while (stopIdx + 1 < count && gp[stopIdx * 4] < 255 && gp[(stopIdx + 1) * 4] <= targetPos) stopIdx++; // advance to enclosing stop
      uint8_t pos0 = gp[stopIdx * 4];
      uint32_t col0 = ((uint32_t)gp[stopIdx * 4 + 1] << 16) | ((uint32_t)gp[stopIdx * 4 + 2] << 8) | gp[stopIdx * 4 + 3];
      uint32_t rgb = col0;
      if (pos0 < 255 && stopIdx + 1 < count && targetPos > pos0) {
        uint8_t pos1 = gp[(stopIdx + 1) * 4];
        if (pos1 > pos0) {
          uint32_t col1 = ((uint32_t)gp[(stopIdx + 1) * 4 + 1] << 16) | ((uint32_t)gp[(stopIdx + 1) * 4 + 2] << 8) | gp[(stopIdx + 1) * 4 + 3];
          uint8_t frac = (uint8_t)(((uint32_t)(targetPos - pos0) * 255U) / (pos1 - pos0)); // 0..255 blend factor inside [pos0, pos1]
          rgb = color_blend(col0, col1, frac) & 0x00FFFFFFU;
        }
      }
      clrKeys[i] = ((uint32_t)targetPos << 24) | rgb;
    }
    return;
  }
  uint8_t prevPos = 0;
  for (uint8_t i = 0; i < count; i++) {
    uint8_t pos = *gp++;
    uint8_t r   = *gp++;
    uint8_t g   = *gp++;
    uint8_t b   = *gp++;
    if (pos < prevPos) pos = prevPos; // clamp positions to non-decreasing order
    prevPos = pos;
    clrKeys[i] = ((uint32_t)pos << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
  }
  finalizePaletteStops(clrKeys, count);
}

// Default constructor: solid black with built lookup tables
WLEDpalette::WLEDpalette() : WLEDpalette16() {
  buildTables();
}

// Create active palette from a WLEDpalette16 and build lookup tables
WLEDpalette::WLEDpalette(const WLEDpalette16& src) {
  loadFromClrKeys(src);
}

// Copy assignment operator from a WLEDpalette16
WLEDpalette& WLEDpalette::operator=(const WLEDpalette16& src) {
  loadFromClrKeys(src);
  return *this;
}

// Precompute Q0.16 interval reciprocals and 64-entry nibble bucket lookup table
// reciprocals are used to blend fast between two colors: precalculate the width and store the inverse
// so we save the width calculation and a division (per-led hot path): (delta / width = delta * invWidth)
// Buckets are used to find the key-index quickly: bucket gives us a group of 4 to check
void WLEDpalette::buildTables() {
  numClrKeys = countClrKeys();
  // Precompute reciprocals for each interval (0xFFFF = 1.0)
  for (uint8_t i = 0; i + 1 < numClrKeys; i++) {
    uint8_t keyPos0 = clrKeys[i] >> 24;
    uint8_t keyPos1 = clrKeys[i + 1] >> 24;
    uint8_t w = keyPos1 - keyPos0; // interval width
    invWidth[i] = (keyPos1 > keyPos0) ?
                  ((w == 0) ? 0 : (uint16_t)((65535UL + (w >> 1)) / w)) : 0; // = 1 / width
  }
  invWidth[numClrKeys - 1] = 0;

  // Build 64-entry nibble bucket table (each bucket covers 4 indices: [b*4 .. b*4+3])
  // lookup from 8bit idx to 16-key index:  (bucket[idx >> 3] >> (idx & 4)) & 0x0F
  memset(buckets, 0, sizeof(buckets));
  uint8_t stopIdx = 0;
  for (uint8_t bucket = 0; bucket < 64; bucket++) {
    uint8_t idx = bucket << 2;                                 // bucket start index (multiple of 4)
    while (stopIdx + 1 < numClrKeys && (clrKeys[stopIdx + 1] >> 24) <= idx) stopIdx++;
    if (bucket & 1) buckets[bucket >> 1] |= (stopIdx << 4);    // odd bucket in high nibble
    else            buckets[bucket >> 1] |= (stopIdx & 0x0F);  // even bucket in low nibble
  }
}

// Copy color keys from a WLEDpalette16 and rebuild lookup tables
void WLEDpalette::loadFromClrKeys(const WLEDpalette16& src) {
  memcpy(clrKeys, src.clrKeys, sizeof(clrKeys));
  buildTables();
}

// Load stops from a PROGMEM gradient byte array and rebuild lookup tables
void WLEDpalette::loadFromProgmemGradient(const uint8_t* gp) {
  WLEDpalette16::loadFromProgmemGradient(gp);
  buildTables();
}

// Load stops from a RAM gradient byte array and rebuild lookup tables
void WLEDpalette::loadFromDynamicGradient(const uint8_t* gp, uint8_t maxStops) {
  WLEDpalette16::loadFromDynamicGradient(gp, maxStops);
  buildTables();
}

// Sample a color from a WLEDpalette using nibble-bucket lookup, Q8.8 reciprocal interpolation,
// and optional wrap-around (LINEARBLEND wraps over 240..255) and brightness scaling
uint32_t ColorFromPalette(const WLEDpalette& pal, unsigned index, uint8_t brightness, TBlendType blendType) {
  uint8_t idx = (uint8_t)index;
  uint8_t last = pal.numClrKeys - 1;
  uint32_t c0, c1 = 0;
  uint32_t blend = 0;

  if (blendType == LINEARBLEND && idx >= 240) {
    // Wrap zone (240..255): smoothly blend from the last key back to the first key
    c0 = pal.clrKeys[last];
    c1 = pal.clrKeys[0];
    blend = (uint32_t)(idx - 240) << 4; // 0, 16, 32, ..., 240
  } else {
    // NOWRAP or not in wrap zone
    if (blendType == LINEARBLEND) {
      // Stretch 0..239 across 0..254 so 240 lands cleanly on clrKeys[last] (and k*16 -> k*17 for 16-key palettes)
      idx = (uint8_t)(((uint32_t)idx * 273U) >> 8);
    }
    uint8_t stopIdx = (pal.buckets[idx >> 3] >> (idx & 4)) & 0x0F; // O(1) nibble lookup (idx&4 selects 0 or 4 bit shift)
    // bucket lookup only gives us the index within a group of 4, need to check for actual stop index (condition is usually false so still fast)
    while (stopIdx < last && (pal.clrKeys[stopIdx + 1] >> 24) <= idx) {
      stopIdx++;
    }
    c0 = pal.clrKeys[stopIdx];
    if (blendType != NOBLEND && stopIdx < last) {
      uint8_t delta = idx - (uint8_t)(c0 >> 24);
      if (delta != 0) {
        c1 = pal.clrKeys[stopIdx + 1];
        blend = ((uint32_t)delta * pal.invWidth[stopIdx]) >> 8; // Q8.8 reciprocal replaces integer division
      }
    }
  }

  constexpr uint32_t RB_MASK = 0x00FF00FFU;
  constexpr uint32_t G_MASK  = 0x0000FF00U;
  uint32_t rb, g;
  if (blend == 0) {
    rb = c0 & RB_MASK; // unpack so we can keep the default blend code fast and efficient
    g  = c0 & G_MASK;
  } else {
    uint32_t invBlend = 256U - blend;
    rb = (((c0 & RB_MASK) * invBlend + (c1 & RB_MASK) * blend) >> 8) & RB_MASK; // blend R and B channels in parallel
    g  = (((c0 & G_MASK)  * invBlend + (c1 & G_MASK)  * blend) >> 8) & G_MASK;
  }

  if (brightness < 255) {
    uint32_t scale = (uint32_t)brightness + 1U;
    rb = ((rb * scale) >> 8) & RB_MASK;
    g  = ((g  * scale) >> 8) & G_MASK;
  }

  return rb | g;
}

// Equalize color-key counts of `a` and `b` to max(len(a), len(b)) <= 16 by bisecting
// the widest intervals in the shorter palette while preserving sampled colors.
void equalizePaletteKeys(WLEDpalette16 &a, WLEDpalette16 &b) {
  uint8_t countA = a.countClrKeys();
  uint8_t countB = b.countClrKeys();
  if (countA == countB) return;

  WLEDpalette16 &shorter = (countA < countB) ? a : b;
  uint8_t shortCount = (countA < countB) ? countA : countB;
  uint8_t longCount  = (countA < countB) ? countB : countA;
  WLEDpalette src(shorter);

  while (shortCount < longCount) {
    uint8_t bestIdx = 0, maxGap = 0;
    for (uint8_t i = 0; i + 1 < shortCount; i++) {
      uint8_t gap = (shorter.clrKeys[i + 1] >> 24) - (shorter.clrKeys[i] >> 24);
      if (gap > maxGap) { maxGap = gap; bestIdx = i; }
    }
    uint8_t pos = (shorter.clrKeys[bestIdx] >> 24) + (maxGap >> 1); // midpoint of widest interval
    uint32_t rgb = ColorFromPalette(src, pos, 255, LINEARBLEND_NOWRAP) & 0x00FFFFFFU;
    memmove(&shorter.clrKeys[bestIdx + 2], &shorter.clrKeys[bestIdx + 1], (shortCount - bestIdx - 1) * sizeof(uint32_t)); // make room for new stop
    shorter.clrKeys[bestIdx + 1] = ((uint32_t)pos << 24) | rgb;
    shortCount++;
  }
}

// Morph color-key positions and RGB colors from `from` to `to` using 16-bit progress (0..65535).
// Alias-safe in-place (`out` may alias `from` or `to`); assumes equal color-key counts.
void morphPalette(WLEDpalette16 &out, const WLEDpalette16 &from, const WLEDpalette16 &to, uint16_t prog16) {
  uint32_t prog = (uint32_t)prog16 + (prog16 >> 15); // 0..65536 (exact endpoints at 0 and 0xFFFF)
  uint32_t inv  = 65536U - prog;
  uint8_t count = from.countClrKeys();
  for (uint8_t i = 0; i < count; i++) {
    uint32_t key0 = from.clrKeys[i], key1 = to.clrKeys[i], res = 0;
    for (uint8_t shift = 0; shift < 32; shift += 8) {
      uint32_t val = (((key0 >> shift) & 0xFFU) * inv + ((key1 >> shift) & 0xFFU) * prog + 32768U) >> 16; // interpolate B, G, R, pos with rounding
      res |= (val << shift);
    }
    out.clrKeys[i] = res;
  }
  if (count < WLEDpalette16::MAX_CLR_KEYS)
    memset(&out.clrKeys[count], 0, (WLEDpalette16::MAX_CLR_KEYS - count) * sizeof(uint32_t));
}

// Legacy support (unused, for external usermods, see fastled-slim)
// Do not use in core code! Use equalizePaletteKeys + morphPalette instead
static void nblendColorKeysToward(uint32_t *currentKeys, const uint32_t *targetKeys, uint8_t count, uint8_t maxChanges) {
  uint32_t changes = 0;
  for (uint8_t i = 0; i < count && changes < maxChanges; i++) {
    uint32_t currentKey = currentKeys[i], targetKey = targetKeys[i];
    if (currentKey == targetKey) continue;
    uint32_t res = 0;
    for (uint8_t shift = 0; shift < 32; shift += 8) {
      uint8_t currentByte = (uint8_t)(currentKey >> shift), targetByte = (uint8_t)(targetKey >> shift);
      if (changes < maxChanges && currentByte != targetByte) {
        // Clamp target key position to neighbor bounds before counting a change
        // so positions stay monotonic without starving later keys when maxChanges is small
        if (shift == 24) {
          if (i > 0) {
            uint8_t minPos = (uint8_t)(currentKeys[i - 1] >> 24);
            if (targetByte < minPos) targetByte = minPos;
          }
          if (i + 1 < count) {
            uint8_t maxPos = (uint8_t)(currentKeys[i + 1] >> 24);
            if (targetByte > maxPos) targetByte = maxPos;
          }
        }
        if (currentByte != targetByte) {
          if (currentByte < targetByte) { currentByte++; changes++; }
          else { currentByte--; changes++; if (currentByte > targetByte) currentByte--; }
        }
      }
      res |= ((uint32_t)currentByte << shift);
    }
    currentKeys[i] = res;
  }
}

// Compatibility shim for legacy callers / external usermods
void nblendPaletteTowardPalette(WLEDpalette16 &current, const WLEDpalette16 &target, uint8_t maxChanges) {
  WLEDpalette16 tgtCopy = target;
  equalizePaletteKeys(current, tgtCopy);
  nblendColorKeysToward(current.clrKeys, tgtCopy.clrKeys, current.countClrKeys(), maxChanges);
}

/*
 * generates a random palette based on harmonic color theory
 * takes a base palette as the input, it will choose one color of the base palette and keep it
 */
WLEDpalette4 generateHarmonicRandomPalette(const WLEDpalette4 &basepalette)
{
  CHSV palettecolors[4]; // array of colors for the new palette
  uint8_t keepcolorposition = hw_random8(4); // color position of current random palette to keep
  palettecolors[keepcolorposition] = rgb2hsv(CRGB(basepalette.clrKeys[keepcolorposition] & 0x00FFFFFFU)); // read one of the base colors of the current palette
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

void loadCustomPalettes() {
  byte tcp[72]; //support gradient palettes with up to 18 entries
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
          // Pack exact color keys (4 bytes/key); if >16 keys, resample once at load time
          WLEDpalette16 norm;
          norm.loadFromDynamicGradient(tcp, sizeof(tcp) / 4); // bound scan to 18 entries in tcp[72]
          offsets.push_back((uint16_t)packedData.size());     // byte offset into stop data region
          for (uint8_t s = 0; s < WLEDpalette16::MAX_CLR_KEYS; s++) {
            uint32_t colorKey = norm.clrKeys[s];
            uint8_t pos = (uint8_t)(colorKey >> 24);
            packedData.push_back(pos);
            packedData.push_back((uint8_t)(colorKey >> 16));
            packedData.push_back((uint8_t)(colorKey >> 8));
            packedData.push_back((uint8_t)colorKey);
            if (pos == 255) break;
          }
        } else {
          DEBUGFX_PRINTLN(F("Wrong palette format."));
        }
      }
    } else {
      emptyPaletteGap++;
      if (emptyPaletteGap > WLED_MAX_CUSTOM_PALETTE_GAP) break; // stop looking for more palettes
    }
  }
  // Build the new buffer first, then swap: the previous palettes stay usable while loading and if allocation fails
  uint8_t *newBuf = nullptr;
  if (!offsets.empty()) {
    size_t tableBytes = offsets.size() * sizeof(uint16_t);
    newBuf = static_cast<uint8_t*>(p_malloc(tableBytes + packedData.size()));
    if (!newBuf) {
      DEBUGFX_PRINTLN(F("Custom palettes: allocation failed, keeping previous."));
      errorFlag = ERR_LOW_MEM;
      return;
    }
    memcpy(newBuf, offsets.data(), tableBytes);
    memcpy(newBuf + tableBytes, packedData.data(), packedData.size());
  }
  // may be called from the async web server task: make sure no effect is reading the old buffer while it is replaced
  strip.suspend();
  strip.waitForIt();
  uint8_t *oldBuf = customPalettes.buf;
  customPalettes.buf   = newBuf;
  customPalettes.count = (uint8_t)offsets.size();
  p_free(oldBuf);
  strip.resume();
}

size_t removeUsermodPalettes(const char *name) {
  size_t before = usermodPalettes.size();
  for (int i = usermodPalettes.size() - 1; i >= 0; i--) {
    if (usermodPalettes[i].name == name)
      usermodPalettes.erase(usermodPalettes.begin() + i);
  }
  return before - usermodPalettes.size();
}