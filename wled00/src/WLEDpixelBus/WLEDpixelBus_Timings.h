/*-------------------------------------------------------------------------
WLEDpixelBus - Lightweight LED driver library for WLED

written by Damian Schneider @dedehai 2026
-------------------------------------------------------------------------*/

#pragma once

#include <stdint.h>
#include <stddef.h>
#include "../../const.h"

namespace WLEDpixelBus {

// Note on timings regarding I2S/LCD/SPI buses (4 step cadence):
// the drivers will always use a 1/4 - 3/4 duty cycle for '0' and '1' bits (e.g. 250ns high + 750ns low for a 1us period)
// since the t0h timing is the most critical (according to my testing) make it accurate and derive the rest

// LED timing
struct LedTiming {
  uint16_t t0h_ns;    // '0' bit high time
  uint16_t t0l_ns;    // '0' bit low time
  uint16_t t1h_ns;    // '1' bit high time
  uint16_t t1l_ns;    // '1' bit low time
  uint32_t reset_us;  // Reset/latch time in microseconds

  constexpr LedTiming(uint16_t t0h, uint16_t t0l, uint16_t t1h, uint16_t t1l, uint32_t reset)
    : t0h_ns(t0h), t0l_ns(t0l), t1h_ns(t1h), t1l_ns(t1l), reset_us(reset) {}

  // Calculate bit period in ns: used in hw-parallel buses only. since t0h is most critical and we do 4-step encoding, make the period 4*t0h
  // we do not have the flexibility of RMT or BB outputs: t1h is fixed at t0h*3
  constexpr uint32_t bitPeriod() const {
    return t0h_ns * 4;
  }
};

// timings for legacy types to support backwards compatibility (old configs only contain the LED type)
static const PROGMEM LedTiming _ledTimings[] = {
// t0h   t0l   t1h   t1l  reset_us
 { 300,  900,  700,  500,  300 },  // WS281x
 { 800, 1700, 1600,  900,  300 },  // Generic 400Kbps
 { 300,  900,  800,  400,  200 },  // TM1829 - output inverted!
 { 420,  850,  840,  430,  300 },  // UCS8903 / UCS8904 (16-bit)
 { 350, 1350, 1350,  350,   50 },  // APA106 / PL9823
 { 360,  890,  720,  530,  250 },  // TM1814 / TM1914 - output inverted!
 { 300,  900,  700,  500,  200 },  // SK6812 / SK6812 RGBW
 { 400,  850,  800,  450,  300 },  // FW1906 GRBCW
 { 300,  790,  790,  300,  300 },  // WS2805 RGBCW
 { 300,  900,  900,  300,  250 },  // SM16825 (16-bit)
 { 4000, 4000, 4000, 6500, 300 }, // Powerline RGB (pin side, marker and sync are in WLEDpixelBus_Powerline.h)
};

static inline uint8_t getTimingIndex(uint8_t wledType) {
  switch (wledType) {
    case TYPE_WS2812_RGB:
    case TYPE_WS2812_1CH_X3:
    case TYPE_WS2812_1CH:
    case TYPE_WS2812_WWA:    return  0; // migration: WWA kept for timing selection only
    case TYPE_WS2811_400KHZ: return  1;
    case TYPE_TM1829:        return  2;
    case TYPE_UCS8903:
    case TYPE_UCS8904:       return  3; // identical 800 kHz timing
    case TYPE_APA106:        return  4;
    case TYPE_TM1914:
    case TYPE_TM1814:        return  5; // identical timing
    case TYPE_SK6812_RGBW:   return  6;
    case TYPE_FW1906:        return  7;
    case TYPE_WS2805:        return  8;
    case TYPE_SM16825:       return  9;
    case TYPE_POWERLINE_RGB: return 10;
    default:                 return  0; // WS281x fallback: SPI buses ignore LED bit timing; use WS281x as metadata stub
  }
}

// Scale LED timings by a factor (1=100%), pulse timings (ns) are scaled, reset_us is preserved
inline LedTiming scaleTiming(const LedTiming& timing, float factor) {
  auto s = [&](uint32_t v)->uint16_t {
    uint32_t r = (uint32_t)(v * factor + 0.5f);
    if (r < 1) r = 1;
    if (r > 0xFFFF) r = 0xFFFF;
    return (uint16_t)r;
  };
  return LedTiming(s(timing.t0h_ns), s(timing.t0l_ns), s(timing.t1h_ns), s(timing.t1l_ns), timing.reset_us);
}

LedTiming getLedTiming(uint8_t wledType);

} // namespace WLEDpixelBus
