/*-------------------------------------------------------------------------
WLEDpixelBus - Lightweight LED driver library for WLED

written by Damian Schneider @dedehai 2026

I would like to thank Michael C. Miller (@Makuna):
NeoPixelBus served me well as a reference to proper hardware initialisation
as well as figuring out the more exotic digital LED types

Features:
- Runtime LED timing configuration
- Support for ESP32, ESP32-S2, ESP32-S3, ESP32-C3, ESP32-C6, ESP32-C5 and ESP8266 (maybe other ESP32 flavours work too)
- RMT, I2S parallel, LCD parallel, SPI parallel, BitBang parallel, PARLIO parallel
- 2-Pin LED support (hardware SPI and BitBang)
- RGBW uint32_t pixel buffer format (WLED native)
- Support for up to MAX_CUSTOM_CHANNELS color channels, 8bit or 16bit
- Supports output inversion (ESP32 only) and individual color channel inversion
- Supports hardware LED brightness for improved color resolution if available

Tested working on IDF V5 API functions and low-level HAL

-------------------------------------------------------------------------*/

/*
TODO List
- need to verify custom bus start indices and color-order overrides on hardware (both should now work)
- ESP32 C61 has no RMT and no PARLIO, uses bit bang. check if parallel SPI can be used
- I2S/LCD requires more stress-testing to ensure glitch-free outputs, for 16-parallel maybe even 4 buffers are needed under heavy load
- the DMA buffer count and size need to be checked against memory usage formulas, they may be incorrect (we could do "worst case" in the UI as it wont matter much for a small amount of LEDs)
- stress-test all parallel drivers for missed interrupts, descriptor races, and watchdog recovery
- color orders of some strips may differ from NPB implementation, needs checking and reordering to match legacy behaviour or users will complain (see legacy bus_wrapper where this is defined in neoXXXtype)
- move gamma down to bus level, see pending PR
- brightness scaling for special buses with LED current (or 16bit) may need fine-tuning
- SPI 2-wire bus types need testing on all platforms (tested working in the past but not recently)
- SPI 2-wire types do not support signal inversion (_inverted flag)
- SPI-2-wire Optimisation: C3 (maybe also C5, C6?) can output much faster if using CPU pin groups i.e. direct CPU to GPIO access, would speed up SPI BB outputs
- ESP32_DATA_IDLE_HIGH flag is a hack to fix bad hardware design and uses the legacy RMT driver, we should drop support for that
- parallel SPI driver: the reset pulse is now derived from the LED timing (calc4StepResetDmaBytes); needs testing on hardware
- PARLIO bus needs further target-hardware testing
- use chip capabilities instead of individual target ifdefs in buswrapper
- SM16825_SUFFIX should be made dynamic to increase color range at lower brightness (scale with global brightness)
- The config rework is unfinished: with the updated workflow the goal is to fully drop "custom" bus handling and tread every bus the same (UI needs rework to do that) -> partially done
- RMT driver has no canShow() timeout yet, could adopt the "ensureIdle()" approach from I2S/PARLIO
- the bus capability definitions in const.h should probably be moved to driver level or use driver level constants instead of "overriding" low level hardware capabilities
- LPD6803 and LPD8806 encoding is done on RGB only, need to add support for more color channels if such stripes exist
- ESP8266 DMA output uses a slow path to scale and reset buffers, needs optimisation
- the "non global buffer" path is not optimised, check if this path should not color-encode on the fly so reading buffer back is faster, then do an encode pass before sending
- ESP8266 BitBang output does not handle signal inversion, inverted buses (like TM1814) will not work -> is now supported but needs testing (check if inversion works, check bit timing)
- BB bus should now be faster (no pointer lookups in hot loop) so needs retesting on all platforms to check if timings are still correct
*/


#include "WLEDpixelBus.h"
#include "../../const.h" // needed for color orders

#if defined(ARDUINO_ARCH_ESP32)
  #include "WLEDpixelBus_RMT.h"
  #include "WLEDpixelBus_BitBang.h"
  #include "WLEDpixelBus_I2S.h"
  #include "WLEDpixelBus_ParallelSpi.h"
  #include "WLEDpixelBus_PARLIO.h"
#elif defined(ESP8266)
  #include "WLEDpixelBus_ESP8266.h"
  #include "WLEDpixelBus_BitBang.h"
#endif

namespace WLEDpixelBus {

// LED Timing Lookup
LedTiming getLedTiming(uint8_t wledType) {
  const uint8_t idx = getTimingIndex(wledType);
  #ifdef ESP8266
  return LedTiming(
    (uint16_t)pgm_read_word(&_ledTimings[idx].t0h_ns),
    (uint16_t)pgm_read_word(&_ledTimings[idx].t0l_ns),
    (uint16_t)pgm_read_word(&_ledTimings[idx].t1h_ns),
    (uint16_t)pgm_read_word(&_ledTimings[idx].t1l_ns),
    (uint32_t)pgm_read_dword(&_ledTimings[idx].reset_us)
  );
  #else
  return _ledTimings[idx];
  #endif
}

// Color Encoder
//--------------

// custom encoder from channel map, if a standard permutation is detected and no inversion it uses fast path
ColorEncoder::ColorEncoder(const uint8_t* channelMap, uint8_t numChannels, uint32_t invertMask, bool is16bit)
  : _pixelFormat(0)
  , _bytesPerPixel(0)
  , _idxR(0), _idxG(1), _idxB(2), _idxW(3), _idxCW(4)
  , _invertMask(0)
  , _channelMap{}
{
  if (numChannels > MAX_CUSTOM_CHANNELS) numChannels = MAX_CUSTOM_CHANNELS;
  const uint8_t logicalChannels = numChannels;
  const uint32_t validInvertMask = (logicalChannels >= 32) ? 0xFFFFFFFFu : (1u << logicalChannels) - 1u;
  _invertMask = invertMask & validInvertMask;

  // Try to detect a standard permutation usable with direct index lookups
  // Requirements: each color source appears at most once, channel count {3,4,5}
  bool isPermutation = (logicalChannels >= 3) && (logicalChannels <= 5) && (channelMap != nullptr);
  uint8_t rIdx = 0, gIdx = 1, bIdx = 2, wIdx = 3, cwIdx = 4;
  bool hasR = false, hasG = false, hasB = false, hasW = false, hasCW = false;

  if (isPermutation) {
    for (uint8_t i = 0; i < logicalChannels; i++) {
      switch (channelMap[i]) {
        case CH_R:    if (hasR)  isPermutation = false; else { hasR  = true; rIdx  = i; } break;
        case CH_G:    if (hasG)  isPermutation = false; else { hasG  = true; gIdx  = i; } break;
        case CH_B:    if (hasB)  isPermutation = false; else { hasB  = true; bIdx  = i; } break;
        case CH_W:    // fallthrough
        case CH_WW:   if (hasW)  isPermutation = false; else { hasW  = true; wIdx  = i; } break;
        case CH_CW:   if (hasCW) isPermutation = false; else { hasCW = true; cwIdx = i; } break;
        default:      isPermutation = false; break; // CH_UNUSED or unknown: not a fast-path permutation
      }
      if (!isPermutation) break;
    }
    // Validate that the present sources match the expected fast-path dispatch case exactly
    if (logicalChannels == 3) {
      // encodeRGB: exactly R+G+B, no W/CW
      if (!hasR || !hasG || !hasB || hasW || hasCW) isPermutation = false;
    } else if (logicalChannels == 4) {
      // encodeRGBW: R+G+B+W where W must be CH_W (not CH_WW — encodeRGBW uses W(c))
      if (!hasR || !hasG || !hasB || !hasW || hasCW) isPermutation = false;
      else if (channelMap[wIdx] != CH_W) isPermutation = false;
    } else if (logicalChannels == 5) {
      // encodeCCT: R+G+B+WW+CW; _idxW stores the WW position, _idxCW the CW position
      if (!hasR || !hasG || !hasB || !hasW || !hasCW) isPermutation = false;
      else if (channelMap[wIdx] != CH_WW) isPermutation = false;
    } else {
      isPermutation = false; // unsupported count for fast path
    }
  }

  uint8_t flags = is16bit ? NCHF_16BIT : 0;
  if (_invertMask != 0) flags |= NCHF_INVERT; // forces default case switch in encodeGeneric()/decodeGeneric()
  _bytesPerPixel = is16bit ? (uint8_t)(logicalChannels * 2) : logicalChannels;
  if (isPermutation) {
    // Standard permutation: populate fast-path indices, skip NCHF_CUSTOM
    _idxR = rIdx; _idxG = gIdx; _idxB = bIdx; _idxW = wIdx; _idxCW = cwIdx;
    _pixelFormat = _bytesPerPixel | flags;
  } else {
    // True custom/inverted map: use generic encodeGeneric() loop with dynamic channel map
    _pixelFormat = flags | NCHF_CUSTOM;
    if (logicalChannels > 0 && channelMap != nullptr) memcpy(_channelMap, channelMap, logicalChannels);
  }
}

// Generic encoder for non-fast-path cases: NCHF_CUSTOM maps, and inverted channels (hasInvertedChannels()) in any bit mode
void ColorEncoder::encodeGeneric(uint32_t c, const CctPixel& cct, uint8_t* out, uint16_t bri) const {
  const uint8_t numLogi = getLogicalChannels();
  const bool is16bit = is16Bit(); // cache for speed

  if (isCustom()) {
    // Custom channel map: each wire byte is assigned a color source from _channelMap (up to MAX_CUSTOM_CHANNELS supported)
    for (uint8_t i = 0; i < numLogi; i++) {
      uint8_t val;
      switch (_channelMap[i]) {
        case CH_R:  val = R(c); break;
        case CH_G:  val = G(c); break;
        case CH_B:  val = B(c); break;
        case CH_W:  val = W(c); break;
        case CH_WW: val = cct.ww;  break;
        case CH_CW: val = cct.cw;  break;
        default:    val = 0;      break; // CH_UNUSED
      }
      if (is16bit) {
        uint16_t v16 = ((uint32_t)val * bri) >> 8; // Note: this can "only" reach 99% as "255×255" = 65025. We do not care.
        if (_invertMask & (1u << i)) v16 ^= 0xFFFF; // invert all bits
        out[i*2]   = v16 >> 8;
        out[i*2+1] = v16 & 0xFF;
      } else {
        if (_invertMask & (1u << i)) val ^= 0xFF;
        out[i] = val; // note: for 8bit colors, scaling happens in BusDigital, only 16bit colors scale during encoding
      }
    }
    return;
  }

  // wire bytes: 6/8/10 for 16-bit, 3/4/5 for 8-bit (standard encoding supports up to 5 channels)
  if (is16bit) {
    switch (_bytesPerPixel) {
      case WB_RGB16:  encodeRGB16(c, out, bri);       break;
      case WB_RGBW16: encodeRGBW16(c, out, bri);      break;
      default:        encodeCCT16(c, cct, out, bri);  break; // WB_CCT16
    }
  } else {
    switch (_bytesPerPixel) {
      case WB_RGB:  encodeRGB(c, out);        break;
      case WB_RGBW: encodeRGBW(c, out);       break;
      default:      encodeCCT(c, cct, out);  break; // WB_CCT
    }
  }

  if (!hasInvertedChannels()) return;
  // Handle color inversion (per color channel)
  if (is16bit) {
    for (uint8_t i = 0; i < numLogi; i++) {
      if (_invertMask & (1u << i)) {
        out[i*2] ^= 0xFF;
        out[i*2+1] ^= 0xFF;
      }
    }
  } else {
    for (uint8_t i = 0; i < _bytesPerPixel; i++) {
      if (_invertMask & (1u << i)) out[i] ^= 0xFF;
    }
  }
}

// AI: below section was generated by an AI
// Generic 16-bit encoder for custom channel maps / inverted channels (mirrors encodeGeneric()).
// On 8-bit buses the values are truncated to 8-bit (with rounding).
void ColorEncoder::encodeGeneric16(uint16_t r, uint16_t g, uint16_t b, uint16_t w, uint16_t ww, uint16_t cw, uint8_t* out, uint16_t bri) const {
  const uint8_t numLogi = getLogicalChannels();
  const bool is16bit = is16Bit();

  if (!isCustom()) {
    // Standard permutation with inverted channels: encode via fast paths, then invert.
    // (Fast-path formats are handled by the caller; this covers NCHF_INVERT cases.)
    if (is16bit) {
      switch (_bytesPerPixel) {
        case WB_RGB16:  encodeRGB16Full(r, g, b, out, bri);       break;
        case WB_RGBW16: encodeRGBW16Full(r, g, b, w, out, bri);   break;
        default:        encodeCCT16Full(r, g, b, ww, cw, out, bri); break;
      }
      if (!hasInvertedChannels()) return;
      for (uint8_t i = 0; i < numLogi; i++) {
        if (_invertMask & (1u << i)) { out[i*2] ^= 0xFF; out[i*2+1] ^= 0xFF; }
      }
    } else {
      switch (_bytesPerPixel) {
        case WB_RGB:  encodeRGB(RGBW32(scale16To8(r), scale16To8(g), scale16To8(b), 0), out); break;
        case WB_RGBW: encodeRGBW(RGBW32(scale16To8(r), scale16To8(g), scale16To8(b), scale16To8(w)), out); break;
        default:      encodeCCT(RGBW32(scale16To8(r), scale16To8(g), scale16To8(b), 0), CctPixel{(uint16_t)((scale16To8(cw) << 8) | scale16To8(ww))}, out); break;
      }
      if (!hasInvertedChannels()) return;
      for (uint8_t i = 0; i < _bytesPerPixel; i++) {
        if (_invertMask & (1u << i)) out[i] ^= 0xFF;
      }
    }
    return;
  }

  for (uint8_t i = 0; i < numLogi; i++) {
    uint16_t val16;
    switch (_channelMap[i]) {
      case CH_R:  val16 = r;  break;
      case CH_G:  val16 = g;  break;
      case CH_B:  val16 = b;  break;
      case CH_W:  val16 = w;  break;
      case CH_WW: val16 = ww; break;
      case CH_CW: val16 = cw; break;
      default:    val16 = 0;  break;
    }
    if (is16bit) {
      uint16_t v16 = (uint16_t)(((uint32_t)val16 * bri) >> 16);
      if (_invertMask & (1u << i)) v16 ^= 0xFFFF;
      out[i*2]   = v16 >> 8;
      out[i*2+1] = v16 & 0xFF;
    } else {
      uint8_t val = scale16To8(val16);
      if (_invertMask & (1u << i)) val ^= 0xFF;
      out[i] = val;
    }
  }
}
// AI: end

uint32_t ColorEncoder::decodeGeneric(const uint8_t* in) const {
  const uint8_t numLogi = getLogicalChannels();
  const bool is16bit = is16Bit(); // cache for speed

  if (isCustom()) {
    // Custom channel map decode: reconstruct RGBW from wire bytes
    uint8_t r = 0, g = 0, b_ = 0, w = 0;
    for (uint8_t i = 0; i < numLogi; i++) {
      uint8_t val = is16bit ? in[i*2] : in[i]; // take high byte for 16-bit
      if (_invertMask & (1u << i)) val ^= 0xFF;
      switch (_channelMap[i]) {
        case CH_R: r  = val; break;
        case CH_G: g  = val; break;
        case CH_B: b_ = val; break;
        case CH_W: case CH_WW: case CH_CW: // W, WW, CW → map to W (lossy)
          if (val > w) w = val; break;
      }
    }
    return RGBW32(r, g, b_, w);
  }

  uint8_t r, g, b, w = 0;
  if (is16bit) {
    r = readU16Hi(in, _idxR); g = readU16Hi(in, _idxG); b = readU16Hi(in, _idxB);
    if (_bytesPerPixel >= WB_RGBW16) w = readU16Hi(in, _idxW); // WB_RGBW16=RGBW16, WB_CCT16=CCT16
  } else {
    r = in[_idxR]; g = in[_idxG]; b = in[_idxB];
    if (_bytesPerPixel >= WB_RGBW) w = in[_idxW]; // WB_RGBW=RGBW, WB_CCT=CCT
  }
  if (hasInvertedChannels()) {
    if (_invertMask & (1u << _idxR)) r ^= 0xFF;
    if (_invertMask & (1u << _idxG)) g ^= 0xFF;
    if (_invertMask & (1u << _idxB)) b ^= 0xFF;
    const bool hasW = (is16bit) ? (_bytesPerPixel >= WB_RGBW16) : (_bytesPerPixel >= WB_RGBW);
    if (hasW && (_invertMask & (1u << _idxW))) w ^= 0xFF;
  }
  return RGBW32(r, g, b, w);
}

// create a 1-wire digital bus (RMT, I2S, ...)
PixelBus* createBus(BusDriver driver, int8_t pin, const BusProperties& properties, uint8_t ledType, size_t numPixels) {
  if (numPixels > UINT16_MAX) return nullptr;
  PixelBus* bus = nullptr;
  const LedTiming& timing = properties.timing;
  switch (driver) {
#if defined(ARDUINO_ARCH_ESP32)
    case BusDriver::RMT:
      bus = new RmtBus(pin, timing, ledType);
      break;

#ifdef WLEDPB_I2S_SUPPORT
    case BusDriver::I2S:
#if defined(CONFIG_IDF_TARGET_ESP32C3)
  #error C3 hardware does not support parallel I2S output and single channel output is not implemented, use WLEDPB_PARALLELSPI_SUPPORT instead
#endif
#if defined(CONFIG_IDF_TARGET_ESP32S2) || defined(CONFIG_IDF_TARGET_ESP32S3)
      bus = new I2sBus(pin, timing, 0, ledType);
#else
      bus = new I2sBus(pin, timing, 1, ledType);
#endif
      break;
#endif

#ifdef WLEDPB_PARALLELSPI_SUPPORT
    case BusDriver::PARSPI:
      bus = new ParallelSpiBus(pin, timing, ledType);
      break;
#endif
#ifdef WLEDPB_PARLIO_SUPPORT
    case BusDriver::PARLIO:
      // ParlioBus registers itself with the shared ParlioBusContext singleton.
      // numPixels is used for DMA buffer sizing.
      bus = new ParlioBus(pin, timing, 0, ledType);
      break;
#endif
#if (WLED_MAX_BB_CHANNELS > 0)
    case BusDriver::BitBang:
      bus = new BitBangBus(pin, timing, ledType);
      break;
#endif
#elif defined(ESP8266)
    case BusDriver::UART:
      bus = new Esp8266UartBus(pin, timing, ledType);
      break;
    case BusDriver::DMA:
      bus = new Esp8266DmaBus(pin, timing, ledType);
      break;
    case BusDriver::BitBang:
      bus = new BitBangBus(pin, timing, ledType);
      break;
#endif

    default:
      return nullptr;
  }

// we have a bus, set the parameters
  if (bus) {
    bus->setNumPixels((uint16_t)numPixels);
    if (!bus->setFraming(properties.prefixData, properties.prefixLen, properties.suffixData, properties.suffixLen)) {
      delete bus;
      return nullptr;
    }
    bus->setInverted(properties.invertOutput);
    bus->setEncoder(ColorEncoder(properties.channelMap, properties.numChannels, properties.invertMask, properties.is16bit));
  }

  return bus;
} // createBus

} // namespace WLEDpixelBus
