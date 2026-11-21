/*
 * Class implementation for addressing various light types
 */

#include <Arduino.h>
#include <IPAddress.h>
#ifdef ARDUINO_ARCH_ESP32
#include <ESPmDNS.h>
#include "src/dependencies/network/Network.h" // for isConnected() (& WiFi)
#include "driver/ledc.h"
#include "soc/ledc_struct.h"
#include "soc/ledc_periph.h" // needed for signal inversion
#endif
#ifdef ESP8266
#include "core_esp8266_waveform.h"
#endif
#include "bus_manager.h"
#include "bus_wrapper.h"
#include "wled.h"

// functions to get/set bits in an array - based on functions created by Brandon for GOL
//  toDo : make this a class that's completely defined in a header file
// note: these functions are automatically inline by the compiler
static inline bool getBitFromArray(const uint8_t* byteArray, size_t position) { // get bit value
  size_t byteIndex = position >> 3;    // divide by 8
  unsigned bitIndex = position & 0x07; // modulo 8
  uint8_t byteValue = byteArray[byteIndex];
  return (byteValue >> bitIndex) & 1;
}

static inline void setBitInArray(uint8_t* byteArray, size_t position, bool value) {  // set bit - with error handling for nullptr
    //if (byteArray == nullptr) return;
    size_t byteIndex = position >> 3;    // divide by 8
    unsigned bitIndex = position & 0x07; // modulo 8
    if (value)
        byteArray[byteIndex] |= (1 << bitIndex);
    else
        byteArray[byteIndex] &= ~(1 << bitIndex);
}

static inline size_t getBitArrayBytes(size_t num_bits) { // number of bytes needed for an array with num_bits bits
  return (num_bits + 7) >> 3;
}

static inline void setBitArray(uint8_t* byteArray, size_t numBits, bool value) {  // set all bits to same value
  if (byteArray == nullptr) return;
  size_t len =  getBitArrayBytes(numBits);
  if (value) memset(byteArray, 0xFF, len);
  else memset(byteArray, 0x00, len);
}

static ColorOrderMap _colorOrderMap = {};

// Convert between two color orders to reproduce legacy color order on the wire (legacy color order is not "absolute" but relative to wire order from NPB methods)
bool ColorOrderMap::add(uint16_t start, uint16_t len, uint8_t colorOrder) {
  if (count() >= WLED_MAX_COLOR_ORDER_MAPPINGS || len == 0 || (colorOrder & 0x0F) > COL_ORDER_MAX) return false; // upper nibble contains W swap information
  _mappings.push_back({start,len,colorOrder});
  DEBUGBUS_PRINTF_P(PSTR("Bus: Add COM (%d,%d,%d)\n"), (int)start, (int)len, (int)colorOrder);
  return true;
}

uint8_t ColorOrderMap::getPixelColorOrder(uint16_t pix, uint8_t defaultColorOrder) const {
  // upper nibble contains W swap information
  // when ColorOrderMap's upper nibble contains value >0 then swap information is used from it, otherwise global swap is used
  for (const auto& map : _mappings) {
    if (pix >= map.start && pix < (map.start + map.len)) return map.colorOrder | ((map.colorOrder >> 4) ? 0 : (defaultColorOrder & 0xF0));
  }
  return defaultColorOrder;
}


// Computes the warm/cold white split using the supplied CCT Value
CctPixel Bus::calculateCCT(uint32_t c, int16_t cctValue) {
  unsigned cct = 0; //0 - full warm white, 255 - full cold white
  unsigned w = W(c);

  if (cctValue > -1) {                                       // using RGB?
    if (cctValue >= 1900)    cct = (cctValue - 1900) >> 5;   // convert K in relative format
    else if (cctValue < 256) cct = cctValue;                 // already relative
  } else {
    cct = (approximateKelvinFromRGB(c) - 1900) >> 5;  // convert K (from RGB value) to relative format
  }

  // CCT blending modes (_cctBlend):
  // blend<0: ww: ▓▓▒░__  | blend=0: ww: ▓▒▒░░ |  blend>0 ww: ▓▓▓▒░
  //          cw: __░▒▓▓  |          cw: ░░▒▒▓ |          cw: ░▒▓▓▓
  int32_t ww_val, cw_val;
  if (_cctBlend < 0) {
    uint16_t range = 255 - 2 * (uint16_t)(-_cctBlend);
    if (range > 255) range = 255; // prevent overflow
    ww_val = range ? ((int32_t)(255 + _cctBlend - cct) * 255) / range : (cct < 128 ? 255 : 0); // exclusive blending
    cw_val = 255 - ww_val;
  } else {
    ww_val = _cctBlend ? ((int32_t)(255 - cct) * 255) / (255 - _cctBlend) : 255 - cct; // additive blending
    cw_val = _cctBlend ? ((int32_t) cct      * 255) / (255 - _cctBlend) : cct;
  }
  CctPixel cctResult{};
  cctResult.ww = (uint8_t)(ww_val < 0 ? 0 : ww_val > 255 ? 255 : ww_val);
  cctResult.cw = (uint8_t)(cw_val < 0 ? 0 : cw_val > 255 ? 255 : cw_val);

  cctResult.ww = (w * cctResult.ww) / 255; //brightness scaling
  cctResult.cw = (w * cctResult.cw) / 255;
  return cctResult;
}

// calculates white channel and CCT values based on given settings
uint32_t Bus::autoWhiteCalc(uint32_t c, CctPixel &cctResult, int16_t cctValue) const {
  cctResult = CctPixel{};
  unsigned aWM = _autoWhiteMode;
  if (_gAWM < AW_GLOBAL_DISABLED) aWM = _gAWM;
  CRGBW cIn = c; // save original color for CCT calculation
  unsigned w = W(c);
  if (aWM != RGBW_MODE_MANUAL_ONLY) {
    unsigned r = R(c); // note: using uint8_t generates larger code
    unsigned g = G(c);
    unsigned b = B(c);
    if (aWM == RGBW_MODE_DUAL && w > 0) {
      //ignore auto-white calculation if w>0 and mode DUAL (DUAL behaves as BRIGHTER if w==0)
    } else if (aWM == RGBW_MODE_MAX) {
      w = r > g ? (r > b ? r : b) : (g > b ? g : b); // brightest RGB channel
    } else {
      w = r < g ? (r < b ? r : b) : (g < b ? g : b); // darkest RGB channel
      if (aWM == RGBW_MODE_AUTO_ACCURATE) { r -= w; g -= w; b -= w; } //subtract w in ACCURATE mode
    }
    c = RGBW32(r, g, b, w);
  }
  if (_hasCCT) {
    cIn.w = w; // need original rgb values in case CCT is derived from RGB
    cctResult = calculateCCT(cIn, cctValue);
  }
  return c;
}

// Default implementation for Bus::getBusProperties() — returns static defaults.
// BusDigital and BusPlaceholder return their stored properties instead.
const WLEDpixelBus::BusProperties& Bus::getBusProperties() const {
  static const WLEDpixelBus::BusProperties _defaultProperties;
  return _defaultProperties;
}

BusDigital::BusDigital(const BusConfig &bc)
: Bus(bc.type, bc.start, bc.autoWhite, bc.count, bc.reversed, (bc.refreshReq || bc.type == TYPE_TM1814 || bc.type == TYPE_TM1815))
, _skip(bc.skipAmount) //sacrificial pixels
, _colorOrder(bc.colorOrder)
, _protocolType(bc.type)
, _milliAmpsPerLed(bc.milliAmpsPerLed)
, _milliAmpsMax(bc.milliAmpsMax)
, _milliAmpsLimit(0)
, _driverType(bc.driverType) // Store driver preference (0=RMT, 1=I2S)
, _busPtr(nullptr)
, _properties(bc.properties)
{
  DEBUGBUS_PRINTLN(F("Bus: Creating digital bus."));
  _busSpeedFactor = bc.busSpeedFactor;
  if (!isDigital(bc.type) || !bc.count) { DEBUGBUS_PRINTLN(F("Not digital or empty bus!")); return; }
  if (!PinManager::allocatePin(bc.pins[0], true, PinOwner::BusDigital)) { DEBUGBUS_PRINTLN(F("Pin 0 allocated!")); return; }
  _frequencykHz = 0U;
  _pins[0] = bc.pins[0];
  if (is2Pin(bc.type)) {
    if (!PinManager::allocatePin(bc.pins[1], true, PinOwner::BusDigital)) {
      cleanup();
      DEBUGBUS_PRINTLN(F("Pin 1 allocated!"));
      return;
    }
    _pins[1] = bc.pins[1];
    _frequencykHz = bc.frequency ? bc.frequency : 1000U; // 1MHz clock if undefined
  }

  _hasRgb = hasRGB(bc.type);
  _hasWhite = hasWhite(bc.type);
  _hasCCT = hasCCT(bc.type);
  uint16_t lenToCreate = bc.count;

  // Channel-map capabilities for one-wire bus layouts.
  auto applyChannelCapabilities = [&](const uint8_t* colors, uint8_t nch) {
    _hasRgb = false; _hasWhite = false; _hasCCT = false;
    bool hasWW = false, hasCW = false;
    for (uint8_t i = 0; i < nch; i++) {
      switch (colors[i]) {
        case WLEDpixelBus::CH_R:
        case WLEDpixelBus::CH_G:
        case WLEDpixelBus::CH_B:  _hasRgb = true; break;
        case WLEDpixelBus::CH_W:  _hasWhite = true; break;
        case WLEDpixelBus::CH_WW: hasWW = true; break;
        case WLEDpixelBus::CH_CW: hasCW = true; break;
      }
    }
    if (hasWW || hasCW) _hasWhite = true;
    if (hasWW && hasCW) _hasCCT = true;
  };

  bool colorOrderMapApplies = true;
  if (!is2Pin(bc.type)) {
    _protocolType = bc.type; // parallel drivers share the first bus's timing, not its complete wire protocol
    if (!_properties.custom && _properties.numChannels == 0)
      resolveChannelLayout(_properties, _protocolType, bc.colorOrder);
    WLEDpixelBus::BusProperties wireProperties = makeWireProperties(_properties, _protocolType);
    if (wireProperties.numChannels == 0 || wireProperties.numChannels > WLEDpixelBus::MAX_CUSTOM_CHANNELS) {
      cleanup();
      return;
    }
    _properties.prefixLen = wireProperties.prefixLen;
    memcpy(_properties.prefixData, wireProperties.prefixData, sizeof(_properties.prefixData));
    _properties.prefixCustom = wireProperties.prefixCustom;
    _properties.suffixLen = wireProperties.suffixLen;
    memcpy(_properties.suffixData, wireProperties.suffixData, sizeof(_properties.suffixData));
    _properties.suffixCustom = wireProperties.suffixCustom;
    _busPtr = PixelBusAllocator::create(_protocolType, _pins, lenToCreate + _skip, bc.colorOrder, _driverType, bc.busSpeedFactor, _frequencykHz, &wireProperties);
    applyChannelCapabilities(wireProperties.channelMap, wireProperties.numChannels);
    if (_hasWhite) _autoWhiteMode = bc.autoWhite;
    // A custom map can still use ColorOrderMap when it is the saved color-order permutation. Anything else cannot.
    colorOrderMapApplies = !_properties.custom ? !legacyHasFixedChannelMap(_protocolType) : legacyChannelMapMatchesColorOrder(wireProperties, _colorOrder, _protocolType);
  } else {
    _busPtr = PixelBusAllocator::create(bc.type, _pins, lenToCreate + _skip, bc.colorOrder, _driverType, bc.busSpeedFactor, _frequencykHz);
    // note: bc.properties.custom ignored for 2-pin buses as it is not supported, only permutations of RGB/W are used
  }
  _valid = (_busPtr != nullptr) && bc.count > 0;

  if (colorOrderMapApplies) {
    const ColorOrderMap& colorOrderMap = BusManager::getColorOrderMap();
    for (uint8_t i = 0; i < colorOrderMap.count(); i++) {
      const ColorOrderMapEntry* map = colorOrderMap.get(i);
      if ((map->start < (_start + _len)) && ((map->start + map->len) > _start)) {
        _hasColorOrderMap = true;
        break;
      }
    }
  }

  // fix for wled#4759
  if (_valid) {
    _busPtr->setNumPixels(lenToCreate + _skip);
  }

  if (!_valid)
    cleanup();

  DEBUGBUS_PRINTF_P(PSTR("Bus len:%u, type:%u (RGB:%d, W:%d, CCT:%d), pins:%u,%u [driver:%s] mA=%d/%d %s\n"),
    (int)bc.count,
    (int)bc.type,
    (int)_hasRgb, (int)_hasWhite, (int)_hasCCT,
    (unsigned)_pins[0], is2Pin(bc.type)?(unsigned)_pins[1]:255U,
    (_valid && _busPtr) ? _busPtr->getTypeStr() : "none",
    (int)_milliAmpsPerLed, (int)_milliAmpsMax,
    _valid ? " " : "FAILED"
  );
}

//DISCLAIMER
//The following function attemps to calculate the current LED power usage,
//and will limit the brightness to stay below a set amperage threshold.
//It is NOT a measurement and NOT guaranteed to stay within the ablMilliampsMax margin.
//Stay safe with high amperage and have a reasonable safety margin!
//I am NOT to be held liable for burned down garages or houses!

// note on ABL implementation:
// ABL is set up in finalizeInit()
// scaled color channels are summed in BusDigital::setPixelColor()
// the used current is estimated and limited in BusManager::show()
// if limit is set too low, brightness is limited to 1 to at least show some light
// to disable brightness limiter for a bus, set LED current to 0

void BusDigital::setBrightness16(uint16_t b) {
  _bri16 = b;
  if (!_busPtr) return;
  if (_type == TYPE_TM1814 || _type == TYPE_TM1815) {
    // coarse brightness via per-strip hardware drive current (64 steps), 0 is 6.5mA, 63 is 38mA
    // residual applied via color_fade() in setPixelColor().
    uint8_t currentStep, residualBri;
    WLEDpixelBus::mapBrightnessToCurrentStep(b, 64, 44, currentStep, residualBri);
    uint8_t prefix[8];
    memset(prefix,     currentStep,  4);  // C1: W R G B
    memset(prefix + 4, ~currentStep, 4);  // C2: ~W ~R ~G ~B
    _busPtr->updatePrefix(prefix, 8);
    _busPtr->setBusBri(residualBri);      // used by color_fade() in setPixelColor()
  } else if (_type == TYPE_APA102) {
    // coarse brightness via per-pixel hardware drive current (32 steps), 0 is 0mA, 31 is 24mA
    // residual applied via color_fade() in setPixelColor().
    uint8_t hwStep, residualBri;
    WLEDpixelBus::mapBrightnessToCurrentStep(b, 31, 8, hwStep, residualBri);
    _busPtr->setApa102HwBri(hwStep + 1); // 0 is off so use 1..31
    _busPtr->setBusBri(residualBri);     // used by color_fade() in setPixelColor()
  } else if (_properties.is16bit) {
    // 16-bit LED types (SM16825, UCS8903/04/7604): color_fade() is a no-op (_busBri=255);
    // encoder applies full 16-bit precision via channel*_encBri.
    _busPtr->setBusBri(255);
    _busPtr->setEncBri(b);
  } else {
    _busPtr->setBusBri(b >> 8);           // used by color_fade() in setPixelColor()
  }
}

void BusDigital::estimateCurrent() {
  uint32_t colorSum = _colorSum;
  uint32_t actualMilliampsPerLed = _milliAmpsPerLed;
  if (_milliAmpsPerLed == 255) {
    // use wacky WS2815 power model, see WLED issue #549
    // WS2815 power model: _colorSum accumulated max(R,G,B) per pixel; multiply by 3 to match clrUnitsPerChannel
    colorSum *= 3;
    actualMilliampsPerLed = 12; // from testing an actual strip
  }
  // TM1814/TM1815/APA102: colors were accumulated with the fine residual brightness (getBusBri()).
  // Scale colorSum back to full brightness so ABL sees the correct hardware power draw.
  if (_type == TYPE_TM1814 || _type == TYPE_TM1815 || _type == TYPE_APA102) {
    const uint8_t busBri = _busPtr->getBusBri();
    if (busBri > 0) colorSum = ((uint64_t)colorSum * _bri16) / ((uint32_t)busBri << 8);
  }
  // colorSum has the physical output channels summed (see setPixelColor()): normalize to their full-scale current
  // WWA drives 3 channels (CW, WW, WW), other CCT types RGB + WW + CW
  uint32_t clrUnitsPerChannel = _type == TYPE_WS2812_WWA ? 3*255 : hasCCT() ? 5*255 : hasWhite() ? 4*255 : 3*255;
  _milliAmpsTotal = ((uint64_t)colorSum * actualMilliampsPerLed) / clrUnitsPerChannel + getLength(); // add 1mA standby current per LED
}

void BusDigital::applyBriLimit(uint8_t newBri) {
  // a newBri of 0 means calculate per-bus brightness limit
  _totalBusBri = 255; // reset, intermediate value is set below, final value is calculated in bus::show()
  if (newBri == 0) {
    if (_milliAmpsLimit == 0 || _milliAmpsTotal == 0) return; // ABL not used for this bus
    newBri = 255;

    if (_milliAmpsLimit > getLength()) { // each LED uses about 1mA in standby
      if (_milliAmpsTotal > _milliAmpsLimit) {
        // scale brightness down to stay in current limit
        newBri = ((uint32_t)_milliAmpsLimit * 255) / _milliAmpsTotal + 1; // +1 to avoid 0 brightness
        _milliAmpsTotal = _milliAmpsLimit;
      }
    } else {
      newBri = 1; // limit too low, set brightness to 1, this will dim down all colors to minimum since we use video scaling
      _milliAmpsTotal = getLength(); // estimate bus current as minimum
    }
  }

  if (newBri < 255) {
    _totalBusBri = newBri; // store value so it can be updated in show() (must be updated even if ABL is not used)
    // Scale complete logical channels, preserving inversion and 16-bit values.
    // in order to enforce the brightness limit, this does not use video scaling and can scale to black if ABL limit is set too low
    _busPtr->scaleEncodeBuffer(newBri);
  }

  _colorSum = 0; // reset for next frame
}

void BusDigital::show() {
  if (!_valid) return;
  if (BusManager::_useABL)
    _totalBusBri = ((uint32_t)_totalBusBri * _bri16) / (255U << 8); // total applied brightness for use in restoreColorLossy (see applyBriLimit())
  else
    _totalBusBri = _bri16 >> 8; // if not using ABL, total bus brightness is just the bus brightness
  _busPtr->show();
}

bool BusDigital::canShow() const {
  if (!_valid) return true;
  return _busPtr->canShow();
}

void BusDigital::clearPixels() {
  _colorSum = 0;
  if (_valid && _busPtr) _busPtr->clearEncodeBuffer();
}

// AI: below section was generated by an AI
static inline uint8_t div255(uint16_t v) { return (uint8_t)((v + 1u + (v >> 8)) >> 8); } // exact v/255 for 0..65025

// Shared 256-byte LUT combining 8-bit brightness scaling ((v * scale) >> 8) and gamma.
// Guarded off on ESP8266 and ESP32-S2 to preserve DRAM; returns gammaT at full scale or nullptr for fallback/identity.
static const uint8_t* getBriGammaLut(uint16_t scale, const uint8_t* gt, uint16_t busLen) {
  if (scale >= 256) return gt;
#if !defined(ESP8266) && !defined(CONFIG_IDF_TARGET_ESP32S2)
  static uint8_t  briGammaT[256];
  static uint16_t cachedScale = 0;
  static bool     cachedGamma = false;
  static uint8_t  cachedGen   = 0;
  const bool useGamma = (gt != nullptr);
  const uint8_t gen = WLEDGamma::gammaGeneration();
  if (cachedScale == scale && cachedGamma == useGamma && (!useGamma || cachedGen == gen)) {
    return briGammaT;
  }
  if (busLen < 64) return nullptr; // avoid filling 256 entries for small buses
  if (useGamma) {
    for (unsigned i = 0; i < 256; ++i) briGammaT[i] = gt[(i * scale) >> 8];
  } else {
    for (unsigned i = 0; i < 256; ++i) briGammaT[i] = (uint8_t)((i * scale) >> 8);
  }
  cachedScale = scale;
  cachedGamma = useGamma;
  cachedGen   = gen;
  return briGammaT;
#else
  (void)busLen;
  return nullptr;
#endif
}

[[gnu::hot]] uint32_t PullPixelContext::composeAffine(uint16_t x, uint16_t y, uint8_t &outCCT) const {
  uint32_t accum = 0;
  for (uint8_t s = 0; s < numPlans; s++) {
    const SegPlan &pl = plans[s];
    if ((uint16_t)(x - pl.x0) >= pl.w || (uint16_t)(y - pl.y0) >= pl.h) continue;
    outCCT = pl.cct;
    if (pl.opacity == 0) continue;
    const uint32_t c_a = pl.pixels[(int32_t)x * pl.tx + (int32_t)y * pl.ty + pl.base];
    if (pl.blendMode == 0 && pl.opacity == 255) {
      accum = c_a;
    } else {
      const uint32_t blended = segblend(pl.blendMode, c_a, accum);
      if (pl.opacity == 255) accum = blended;
      else accum = accum ? color_blend(accum, blended, pl.opacity) : fast_color_scale(blended, (uint8_t)(pl.opacity + 1));
    }
  }
  return accum;
}

uint32_t PullPixelContext::pullPixel(uint16_t globalPix, uint8_t &outCCT) const {
#ifndef WLED_DISABLE_PHYSMAP
  if (globalPix < physMapLen) {
    const uint8_t owner = physOwner[globalPix];
    if (owner < PHYS_SEG_BLACK) {
      uint32_t c = segPixels[owner][physIdx[globalPix]];
      if (!allOpaque) {
        const uint8_t op = segOpacity[owner];
        if (op == 0) c = 0;
        else if (op < 255) c = fast_color_scale(c, (uint8_t)(op + 1));
      }
      outCCT = segCCT[owner];
      return c;
    }
    if (owner > PHYS_SEG_BLACK) {
      // PHYS_SEG_COMPOSE + 0 = 1D, PHYS_SEG_COMPOSE + 1 = 2D
      const bool is2D = (owner > PHYS_SEG_COMPOSE);
      const uint16_t idx = physIdx[globalPix];
      if (useAffine) {
        const uint16_t ax = is2D ? (uint16_t)(idx & 0xFFu) : idx;
        const uint16_t ay = is2D ? (uint16_t)(idx >> 8) : 0;
        return composeAffine(ax, ay, outCCT);
      }
      return composeSlow(fxPtr, idx, is2D, outCCT);
    }
  }
  return 0;
#else
  const uint16_t entry = invMap ? (globalPix < invMapLen ? invMap[globalPix] : 0xFFFFu) : globalPix;
  if (entry == 0xFFFFu) return 0;
  if (invMapPackedXY) {
    if (useAffine) return composeAffine(entry & 0xFFu, entry >> 8, outCCT);
    return composeSlow(fxPtr, entry, true, outCCT);
  }
  if (useAffine) {
    const bool is2D = (matrixSize && entry < matrixSize);
    const uint16_t ax = is2D ? (uint16_t)(entry % matrixW) : entry;
    const uint16_t ay = is2D ? (uint16_t)(entry / matrixW) : 0;
    return composeAffine(ax, ay, outCCT);
  }
  return composeSlow(fxPtr, entry, false, outCCT);
#endif
}

//If LEDs are skipped, it is possible to use the first as a status LED.
//TODO only show if no new show due in the next 50ms
void Bus::updateFromBuffer(const PullPixelContext &ctx) {
  if (!_valid) return;
  const int oldCCT = Bus::getCCT();
  uint8_t lastCCT = 0;
  bool hasLastCCT = false;
  for (uint16_t p = 0; p < _len; ++p) {
    uint8_t pixCCT = 127;
    const uint32_t c = ctx.pullPixel(_start + p, pixCCT);
    if (!ctx.uniformCCT && (!hasLastCCT || pixCCT != lastCCT)) {
      BusManager::setSegmentCCT(pixCCT, ctx.correctWB);
      lastCCT = pixCCT;
      hasLastCCT = true;
    }
    setPixelColor(p, c);
  }
  if (!ctx.uniformCCT) Bus::setCCT(oldCCT);
}

void BusDigital::updateFromBuffer(const PullPixelContext &ctx) {
  if (!_valid || !_busPtr || _len == 0) return;

  _colorSum = 0;
  const uint16_t len = _len;
  const uint16_t start = _start;
  const uint8_t skip = _skip;
  const bool reversed = _reversed;
  const uint8_t busBri = gamma8inv(_busPtr->getBusBri());
  const uint16_t briScale = (uint16_t)busBri + 1; // 1..256 (uint16_t avoids uint8 overflow at busBri == 255)
  const uint8_t* const gt = applyGamma ? WLEDGamma::gammaTable() : nullptr;
  const WLEDpixelBus::ColorEncoder& enc = _busPtr->getEncoder();
  const uint8_t pixelFormat = enc.getPixelFormat();
  uint8_t* const pixelData = _busPtr->getPixelData();
  const bool rawBuf = (pixelData != nullptr) && _busPtr->usesRawPixelBuffer();

  auto clearBusPixels = [&]() {
    if (rawBuf && pixelFormat == 3 && !enc.hasInvertedChannels()) {
      memset(pixelData + (size_t)skip * 3, 0, (size_t)len * 3);
    } else if (skip == 0) {
      _busPtr->clearEncodeBuffer();
    } else {
      for (uint16_t p = 0; p < len; ++p) _busPtr->setPixelColor(p + skip, 0, 0);
    }
  };

  if (ctx.numActive == 0 || busBri == 0) {
    clearBusPixels();
    return;
  }

  // Fast path: 8-bit 3-channel RGB without color-order map, inversion, white/CCT, or per-pixel CCT.
  // Supports inline ABL accumulation and uniform Kelvin white-balance correction (Bus::_cct >= 1900).
  const bool fastRgb3 = pixelFormat == 3 && !_hasColorOrderMap &&
                        !enc.hasInvertedChannels() && !hasWhite() && !hasCCT() &&
                        ctx.uniformCCT;
  const bool singleLinear1D = ctx.linear1D && ctx.useAffine && ctx.numPlans == 1 && ctx.plans[0].h == 1 && ctx.plans[0].blendMode == 0;
  if (fastRgb3) {
#ifdef ESP8266
    if (rawBuf || singleLinear1D) {
#else
    if (rawBuf) {
#endif
      const bool doABL = BusManager::_useABL;
      const bool wackyWS2815 = (_milliAmpsPerLed >= 255);
      const bool doKelvin = (Bus::_cct >= 1900);
      byte kRGB[4] = {255, 255, 255, 0};
      if (doKelvin) colorKtoRGB(Bus::_cct, kRGB);
      const uint8_t kR = kRGB[0], kG = kRGB[1], kB = kRGB[2];
      uint32_t colorSum = 0;

      // Apply brightness/gamma LUT, optional Kelvin WB, and ABL accumulation for one non-black RGB pixel.
      auto encodeRgb3 = [&](uint32_t c, const uint8_t* lut, uint16_t scale, uint8_t &r, uint8_t &g, uint8_t &b) __attribute__((always_inline)) {
        if (lut) {
          r = lut[R(c)]; g = lut[G(c)]; b = lut[B(c)];
        } else {
          if (scale < 256) c = fast_color_scale(c, (uint8_t)scale);
          r = R(c); g = G(c); b = B(c);
          if (gt) { r = gt[r]; g = gt[g]; b = gt[b]; }
        }
        if (doKelvin) {
          r = div255((uint16_t)kR * r); g = div255((uint16_t)kG * g); b = div255((uint16_t)kB * b);
        }
        if (doABL) {
          if (!wackyWS2815) colorSum += (uint32_t)r + g + b;
          else              colorSum += ((r > g) ? ((r > b) ? r : b) : ((g > b) ? g : b));
        }
      };

      // Fast path 1: single 1D affine segment with normal blend (raw buffer or ESP8266 DMA)
      if (singleLinear1D) {
        const SegPlan &pl = ctx.plans[0];
        const uint16_t effScale = (pl.opacity == 0) ? 0
          : ((pl.opacity == 255) ? briScale
            : ((busBri == 255) ? (uint16_t)(pl.opacity + 1)
              : (uint16_t)(((uint32_t)(pl.opacity + 1) * briScale) >> 8)));
        if (effScale == 0) {
          clearBusPixels();
          return;
        }
        const uint16_t plX1 = pl.x0 + pl.w;
        const uint16_t p0 = (pl.x0 > start) ? (uint16_t)std::min<uint32_t>(pl.x0 - start, len) : 0;
        const uint16_t p1 = (plX1  > start) ? (uint16_t)std::min<uint32_t>(plX1  - start, len) : 0;
        const uint16_t activeLen = (p1 > p0) ? (p1 - p0) : 0;
        const uint8_t* const lut = getBriGammaLut(effScale, gt, activeLen);
        const int32_t srcStep = pl.tx;
        const uint32_t* __restrict__ src = activeLen ? (pl.pixels + ((int32_t)(start + p0) * srcStep + pl.base)) : nullptr;
        if (rawBuf) {
          const uint8_t idxR = enc.idxR(), idxG = enc.idxG(), idxB = enc.idxB();
          if (p0 > 0) {
            const size_t off0 = reversed ? (size_t)(skip + len - p0) : (size_t)skip;
            memset(pixelData + off0 * 3, 0, (size_t)p0 * 3);
          }
          if (p1 < len) {
            const size_t off1 = reversed ? (size_t)skip : (size_t)(skip + p1);
            memset(pixelData + off1 * 3, 0, (size_t)(len - p1) * 3);
          }
          const int step = reversed ? -3 : 3;
          uint8_t* __restrict__ out = pixelData + (size_t)(reversed ? (skip + len - 1 - p0) : (skip + p0)) * 3;
          for (uint16_t p = 0; p < activeLen; ++p, out += step, src += srcStep) {
            const uint32_t c = *src;
            if ((c & 0x00FFFFFFu) == 0) { out[0] = 0; out[1] = 0; out[2] = 0; continue; }
            uint8_t r, g, b;
            encodeRgb3(c, lut, effScale, r, g, b);
            out[idxR] = r; out[idxG] = g; out[idxB] = b;
          }
        }
#ifdef ESP8266
        else {
          int busPix = reversed ? (skip + len - 1) : skip;
          const int busStep = reversed ? -1 : 1;
          uint16_t p = 0;
          for (; p < p0; ++p, busPix += busStep) _busPtr->setPixelColor(busPix, 0, 0);
          for (; p < p1; ++p, busPix += busStep, src += srcStep) {
            const uint32_t c = *src;
            if ((c & 0x00FFFFFFu) == 0) { _busPtr->setPixelColor(busPix, 0, 0); continue; }
            uint8_t r, g, b;
            encodeRgb3(c, lut, effScale, r, g, b);
            _busPtr->setPixelColor(busPix, RGBW32(r, g, b, 0), 0);
          }
          for (; p < len; ++p, busPix += busStep) _busPtr->setPixelColor(busPix, 0, 0);
        }
#endif
        _colorSum = colorSum;
        return;
      }

      // Fast path 2: raw 3-channel RGB buffer with hoisted map pointers and direct-owner pull
      const uint8_t idxR = enc.idxR(), idxG = enc.idxG(), idxB = enc.idxB();
      const uint8_t* const lut = getBriGammaLut(briScale, gt, len);
      const int step = reversed ? -3 : 3;
      uint8_t* __restrict__ out = pixelData + (size_t)(reversed ? (skip + len - 1) : skip) * 3;
      const bool useAffine = ctx.useAffine;
#ifndef WLED_DISABLE_PHYSMAP
      const uint16_t pEnd = (ctx.physOwner && ctx.physIdx && ctx.physMapLen > start)
        ? (uint16_t)std::min<uint32_t>(len, ctx.physMapLen - start) : 0;
      const uint8_t*  __restrict__ busOwner   = pEnd ? (ctx.physOwner + start) : nullptr;
      const uint16_t* __restrict__ busIdx     = pEnd ? (ctx.physIdx + start) : nullptr;
      const uint32_t* const* __restrict__ segPixels  = ctx.segPixels;
      const uint8_t*  __restrict__ segOpacity = ctx.segOpacity;
      const bool allOpaque = ctx.allOpaque;
      for (uint16_t p = 0; p < pEnd; ++p, out += step) {
        const uint8_t owner = busOwner[p];
        uint32_t c;
        if (owner < PHYS_SEG_BLACK) {
          c = segPixels[owner][busIdx[p]];
          if (!allOpaque) {
            const uint8_t op = segOpacity[owner];
            if (op == 0) { out[0] = 0; out[1] = 0; out[2] = 0; continue; }
            if (op < 255) c = fast_color_scale(c, (uint8_t)(op + 1));
          }
        } else if (owner == PHYS_SEG_BLACK) {
          out[0] = 0; out[1] = 0; out[2] = 0;
          continue;
        } else {
          const bool is2D = (owner > PHYS_SEG_COMPOSE);
          const uint16_t idx = busIdx[p];
          uint8_t unusedCCT = 127;
          if (useAffine) {
            c = ctx.composeAffine(is2D ? (uint16_t)(idx & 0xFFu) : idx, is2D ? (uint16_t)(idx >> 8) : 0, unusedCCT);
          } else {
            c = ctx.composeSlow(ctx.fxPtr, idx, is2D, unusedCCT);
          }
        }
        if ((c & 0x00FFFFFFu) == 0) { out[0] = 0; out[1] = 0; out[2] = 0; continue; }
        uint8_t r, g, b;
        encodeRgb3(c, lut, briScale, r, g, b);
        out[idxR] = r; out[idxG] = g; out[idxB] = b;
      }
#else
      const uint16_t pEnd = ctx.invMap
        ? ((ctx.invMapLen > start) ? (uint16_t)std::min<uint32_t>(len, ctx.invMapLen - start) : 0)
        : len;
      const uint16_t* __restrict__ busInvMap = (ctx.invMap && pEnd) ? (ctx.invMap + start) : nullptr;
      const bool packedXY = ctx.invMapPackedXY;
      const uint16_t matrixW = ctx.matrixW;
      const uint32_t matrixSize = ctx.matrixSize;
      for (uint16_t p = 0; p < pEnd; ++p, out += step) {
        const uint16_t entry = busInvMap ? busInvMap[p] : (uint16_t)(start + p);
        if (entry == 0xFFFFu) { out[0] = 0; out[1] = 0; out[2] = 0; continue; }
        uint8_t unusedCCT = 127;
        uint32_t c;
        if (packedXY) {
          c = useAffine ? ctx.composeAffine(entry & 0xFFu, entry >> 8, unusedCCT)
                        : ctx.composeSlow(ctx.fxPtr, entry, true, unusedCCT);
        } else if (useAffine) {
          const bool is2D = (matrixSize && entry < matrixSize);
          c = ctx.composeAffine(is2D ? (uint16_t)(entry % matrixW) : entry,
                                is2D ? (uint16_t)(entry / matrixW) : 0, unusedCCT);
        } else {
          c = ctx.composeSlow(ctx.fxPtr, entry, false, unusedCCT);
        }
        if ((c & 0x00FFFFFFu) == 0) { out[0] = 0; out[1] = 0; out[2] = 0; continue; }
        uint8_t r, g, b;
        encodeRgb3(c, lut, briScale, r, g, b);
        out[idxR] = r; out[idxG] = g; out[idxB] = b;
      }
#endif
      if (pEnd < len) {
        const size_t offTail = reversed ? (size_t)skip : (size_t)(skip + pEnd);
        memset(pixelData + offTail * 3, 0, (size_t)(len - pEnd) * 3);
      }
      _colorSum = colorSum;
      return;
    }
  }

  // General path: RGBW, CCT, 16-bit, color-order map, ESP8266 DMA, per-pixel CCT, inverted channels
  Bus::updateFromBuffer(ctx);
}
// AI: end

void BusDigital::setStatusPixel(uint32_t c) {
  if (_valid && _skip) {
    _busPtr->setPixelColor(0, c, 0);
    if (canShow()) _busPtr->show();
  }
}

// TODO: this function may still need some optimization, making better use of the new bus architecture
// Note: using WLED_O2_ATTR makes this function ~7% faster at the expense of 600 bytes of flash
// Note: there is no benefit of putting this in IRAM: IRAM: 34.2fps, no IRAM: 34.3fps
void BusDigital::setPixelColor(unsigned pix, uint32_t c) {
  if (!_valid) return;
  const unsigned globalPix = pix + _start;
  if (_reversed) pix = _len - pix -1;
  pix += _skip;
  CctPixel cct{};
  const uint8_t busBri = gamma8inv(_busPtr->getBusBri()); // gamma-invert brightness so dimming is linear after gamma correction (gammaCorrectBri if used is applied in setBrightness())
  if (c > 0 && busBri > 0) {
    uint8_t bri = busBri;
    c = color_fade(c, bri, false); // apply software brightness scaling (no op for 16bit types, residual scale if HW current scaling is used)
    c = gamma32(c); // apply gamma correction if (currently) used
    if (Bus::_cct >= 1900) c = colorBalanceFromKelvin(Bus::_cct, c); //color correction from CCT
    if (hasWhite()) {
      c = autoWhiteCalc(c, cct, Bus::_cct);
    }
    if (BusManager::_useABL) {
      // Accumulate brightness-scaled channel values for current estimation.
      // For 16-bit types c is unscaled (bri=255 above); ABL slightly over-estimates at low brightness.
      uint8_t r = R(c), g = G(c), b = B(c);
      if (_milliAmpsPerLed < 255) { // normal ABL
        // CCT LEDs drive warm and cold white separately (both can be on), not the combined W;
        // WWA has no RGB and drives WW on two of its three channels (see resolveChannelLayout())
        if (_type == TYPE_WS2812_WWA) _colorSum += cct.cw + 2 * cct.ww;
        else _colorSum += r + g + b + (hasCCT() ? cct.ww + cct.cw : W(c));
      } else { // wacky WS2815 power model, ignore white channel, use max of RGB (issue #549)
        _colorSum += ((r > g) ? ((r > b) ? r : b) : ((g > b) ? g : b));
      }
    }
  } else {
    c = 0;
  }

  if (__builtin_expect(_hasColorOrderMap, 0)) {
    const uint8_t colorOrder = _colorOrderMap.getPixelColorOrder(globalPix, _colorOrder);
    const uint8_t numChannels = hasCCT() ? 5 : (hasWhite() ? 4 : 3);
    translateLegacyColorOrder(c, cct, colorOrder, _colorOrder, numChannels, _protocolType);
  }

  _busPtr->setPixelColor(pix, c, cct.wwcw);
}

// returns lossly restored color from bus
uint32_t IRAM_ATTR BusDigital::getPixelColor(unsigned pix) const {
  if (!_valid) return 0;
  const unsigned globalPix = pix + _start;
  if (_reversed) pix = _len - pix -1;
  pix += _skip;
  uint32_t rawC = _busPtr->getPixelColor(pix);
  uint32_t c = restoreColorLossy(rawC, _totalBusBri);
  if (__builtin_expect(_hasColorOrderMap, 0)) {
    const uint8_t colorOrder = _colorOrderMap.getPixelColorOrder(globalPix, _colorOrder);
    // for CCT buses the bus decode returns WW in W(c) (CW is dropped, lossy)
    CctPixel cct{};
    cct.ww = W(c);
    const uint8_t numChannels = hasCCT() ? 5 : (hasWhite() ? 4 : 3);
    translateLegacyColorOrder(c, cct, _colorOrder, colorOrder, numChannels, _protocolType);
  }
  return c;
}

size_t BusDigital::getPins(uint8_t* pinArray) const {
  unsigned numPins = is2Pin(_type) + 1;
  if (pinArray) for (unsigned i = 0; i < numPins; i++) pinArray[i] = _pins[i];
  return numPins;
}

size_t BusDigital::getBusSize() const {
  return sizeof(BusDigital) + (isOk() && _busPtr ? _busPtr->getEncodeBufferSize() + _busPtr->getFramingDataSize() : 0);  // does not include common I2S DMA buffer
}

uint32_t BusDigital::restoreColorLossy(uint32_t c, uint8_t restoreBri) const {
  // Undo linear brightness & ABL scaling in post-gamma space before gamma32inv()
  if (restoreBri < 255) {
    uint8_t* chan = (uint8_t*) &c;
    for (uint_fast8_t i = 0; i < 4; i++) {
      uint_fast16_t val = (((uint_fast16_t)chan[i] << 8) + restoreBri) / (restoreBri + 1);
      chan[i] = val > 255 ? 255 : (uint8_t)val;
    }
  }
  return gamma32inv(c);
}

void BusDigital::setColorOrder(uint8_t colorOrder) {
  // upper nibble contains W swap information
  if ((colorOrder & 0x0F) > 5) return;
  _colorOrder = colorOrder;
}

bool BusDigital::isParHw() {
  return _driverType == BUSDRV_PARHW; // I2S/LCD/ParallelSPI/PARLIO are all parallel async drivers
}

void BusDigital::begin() {
  if (!_valid) return;
  if (!_busPtr->begin()) { cleanup(); return; }
  // write the static mode-setting prefix once after the encode buffer is allocated.
  if (_properties.prefixLen > 0)
    _busPtr->updatePrefix(_properties.prefixData, _properties.prefixLen);
  setBrightness16(_bri16); // reapply brightnes to update dynamic prefix.
}

void BusDigital::cleanup() {
  DEBUGBUS_PRINTLN(F("Digital Cleanup."));
  if (_busPtr) {
    _busPtr->end();
    delete _busPtr;
    _busPtr = nullptr;
  }
  _valid = false;
  PinManager::deallocatePin(_pins[1], PinOwner::BusDigital);
  PinManager::deallocatePin(_pins[0], PinOwner::BusDigital);
}


#ifdef ESP8266
  // 1 MHz clock
  #define CLOCK_FREQUENCY 1000000UL
#else
  // Arduino uses XTAL clock if available, otherwise defaults to "auto" which chooses the highest available
  // they claim this is to avoid frequency inaccuracy - most (all?) hardware would support 80MHz, we loose 1 bit of resolution
  #ifdef SOC_LEDC_SUPPORT_XTAL_CLOCK
    #define CLOCK_FREQUENCY 40000000UL // XTAL clock is 40MHz for all supported ESP32 variants
  #else
    #define CLOCK_FREQUENCY 80000000UL
  #endif
#endif

#ifdef ESP8266
  #define MAX_BIT_WIDTH 10
#else
  #ifdef SOC_LEDC_TIMER_BIT_WIDTH
    #define MAX_BIT_WIDTH SOC_LEDC_TIMER_BIT_WIDTH // ESP32/C5/C6/C61/H2/P4: 20 bit, S2/S3/C2/C3: 14 bit
  #else
    #define MAX_BIT_WIDTH 14 // fallback, we actually never use more than 13 bits to keep frequency high
  #endif
#endif

BusPwm::BusPwm(const BusConfig &bc)
: Bus(bc.type, bc.start, bc.autoWhite, 1, bc.reversed, bc.refreshReq) // hijack Off refresh flag to indicate usage of dithering
{
  if (!isPWM(bc.type)) return;
  const unsigned numPins = numPWMPins(bc.type);
  // note: the minimum pulse width for PWM signals can be as low as 12ns/25ns requiring very fast FET switching
  //       dithering allows much longer minimum pulse width for "slow" setups without losing the low brightness range
  [[maybe_unused]] const bool dithering = _needsRefresh;
  _frequency = bc.frequency ? bc.frequency : WLED_PWM_FREQ; // Note: 1.2kHz min. is recommended in "IEEE Std 1789-2015" see Fig. 18
  // duty cycle resolution (_depth) can be extracted from this formula: CLOCK_FREQUENCY > _frequency * 2^_depth
  for (_depth = MAX_BIT_WIDTH; _depth > 8; _depth--) if (((CLOCK_FREQUENCY/_frequency) >> _depth) > 0) break;

  managed_pin_type pins[numPins];
  for (unsigned i = 0; i < numPins; i++) pins[i] = {(int8_t)bc.pins[i], true};
  if (PinManager::allocateMultiplePins(pins, numPins, PinOwner::BusPwm)) {
    #ifdef ESP8266
    analogWriteRange((1<<_depth)-1);
    analogWriteFreq(_frequency);
    #else
    // for 2 pin PWM CCT strip pinManager will make sure both LEDC channels are in the same speed group and sharing the same timer
    _ledcStart = PinManager::allocateLedc(numPins);
    if (_ledcStart == 255) { //no more free LEDC channels
      PinManager::deallocateMultiplePins(pins, numPins, PinOwner::BusPwm);
      DEBUGBUS_PRINTLN(F("No more free LEDC channels!"));
      return;
    }
    // if _needsRefresh is true (UI hack) we are using dithering (credit @dedehai & @zalatnaicsongor)
    if (dithering) _depth = 12; // fixed 8 bit depth PWM with 4 bit dithering (ESP8266 has no hardware to support dithering)
    #endif

    for (unsigned i = 0; i < numPins; i++) {
      _pins[i] = bc.pins[i]; // store only after allocateMultiplePins() succeeded
      #ifdef ESP8266
      pinMode(_pins[i], OUTPUT);
      #else
      unsigned channel = _ledcStart + i;
      if (!ledcAttachChannel(_pins[i], _frequency,  _depth - (dithering*4), channel)) { // reduce to 8bit when using dithering
        // clean up on failure
        for (unsigned j = 0; j < i; j++) {
          if (PinManager::isPinOk(_pins[j])) { 
            ledcDetach(_pins[j]);
            esp_rom_gpio_connect_out_signal(_pins[j], SIG_GPIO_OUT_IDX, false, false); // clear signal inversion in case it was set above
          }
        }
        PinManager::deallocateMultiplePins(pins, numPins, PinOwner::BusPwm);
        PinManager::deallocateLedc(_ledcStart, numPins);
        return;
      }
      uint8_t group = channel / SOC_LEDC_CHANNEL_NUM;
      uint8_t ch    = channel % SOC_LEDC_CHANNEL_NUM;
      esp_rom_gpio_connect_out_signal(_pins[i], ledc_periph_signal[group].sig_out0_idx + ch, _reversed, false); // apply hardware inversion if needed
      uint8_t timer = LEDC.channel_group[group].channel[ch].conf0.timer_sel;
      ledc_timer_rst((ledc_mode_t)group, (ledc_timer_t)timer);   // reset timer so all timers are (almost) in sync (for phase shift)
      // reset duty to avoid garbage output during setup
      #if defined(CONFIG_IDF_TARGET_ESP32C5) || defined(CONFIG_IDF_TARGET_ESP32C61) || defined(CONFIG_IDF_TARGET_ESP32P4)
      LEDC.channel_group[group].channel[ch].duty_init.duty = 0;
      #else
      LEDC.channel_group[group].channel[ch].duty.duty = 0;
      #endif
      ledc_update_duty((ledc_mode_t)group, (ledc_channel_t)ch);
      #endif
    }
    _hasRgb = hasRGB(bc.type);
    _hasWhite = hasWhite(bc.type);
    _hasCCT = hasCCT(bc.type);
    _valid = true;
  }
  DEBUGBUS_PRINTF_P(PSTR("%successfully inited PWM strip with type %u, frequency %u, bit depth %u and pins %u,%u,%u,%u,%u\n"), _valid?"S":"Uns", bc.type, _frequency, _depth, _pins[0], _pins[1], _pins[2], _pins[3], _pins[4]);
}

void BusPwm::setPixelColor(unsigned pix, uint32_t c) {
  if (pix != 0 || !_valid) return; //only react to first pixel
  _color = c;
  _PWMcct = Bus::_cct; // store CCT value we got from the segment, used in show()
}

//does no index check
uint32_t BusPwm::getPixelColor(unsigned pix) const {
  if (!_valid) return 0;
  return _color;
}

void BusPwm::show() {
  if (!_valid) return;
  const size_t   numPins = getPins();
#ifdef ESP8266
   const unsigned analogPeriod = F_CPU / _frequency;
   const unsigned maxBri = analogPeriod;  // compute to clock cycle accuracy
   constexpr unsigned bitShift = 8;  // 256 clocks for dead time, ~3us at 80MHz
#else
  // if _needsRefresh is true (UI hack) we are using dithering (credit @dedehai & @zalatnaicsongor)
  // https://github.com/wled/WLED/pull/4115 and https://github.com/zalatnaicsongor/WLED/pull/1)
  const bool     dithering = _needsRefresh; // dithering uses "pulse spreading" with longer pulses for better low duty cycle resolution on slow hardware
  const unsigned maxBri = (1<<_depth);      // possible values: 16384 (14), 8192 (13), 4096 (12), 2048 (11), 1024 (10), 512 (9) and 256 (8)
  const unsigned bitShift = dithering * 4;  // if dithering, _depth is 12 bit but LEDC channel is set to 8 bit (using 4 fractional bits)
#endif
  // use CIE brightness formula (linear + cubic) to approximate human eye perceived brightness
  // see: https://en.wikipedia.org/wiki/Lightness
  float briFloat = float(_bri16) / 256.0f;
  if (briFloat > 255.0f) briFloat = 255.0f; // safety clamp in case _bri16 is larger than 255<<8
  float pwmBri = briFloat;
  if (pwmBri < 20.0f) {                                // linear response for values [0-20]
    pwmBri = (pwmBri * maxBri + 0.5) / 2300.0f;        // adding 0.5 before division for correct rounding, 2300 gives a good match to CIE curve
  } else {                                             // cubic response for values [21-255]
    float temp = (pwmBri + 41.0f) / (255.0f + 41.0f);  // 41 is to match offset & slope to linear part
    pwmBri = temp * temp * temp * maxBri;              // pwmBri is in range [0-maxBri]
  }

  unsigned duty[numPins]; // duty cycle at channel resolution
  unsigned totalDuty = 0; // sum of all channel duties

  const int16_t PWMcct = _PWMcct;
  uint32_t c = _color;
  if (PWMcct >= 1900 && (_type == TYPE_ANALOG_3CH || _type == TYPE_ANALOG_4CH)) {
    c = colorBalanceFromKelvin(PWMcct, c); //color correction from CCT
  }
  CctPixel cct{};
  if (_type != TYPE_ANALOG_3CH) c = autoWhiteCalc(c, cct, PWMcct); // TODO: if we do autoWhite before gamma the outcome may be color skewed. Needs investigation.
  uint8_t r = R(c), g = G(c), b = B(c), w = W(c);

  auto calcChannelDuty = [&](uint8_t val) -> float {
    if (applyGamma) return powf((float)val / 255.0f, gammaCorrectVal) * pwmBri; // apply full resolution gamma correction: way more accurate than using gamma8(val)
    return (val * pwmBri) / 255.0f;
  };

  switch (_type) {
    case TYPE_ANALOG_1CH:
      duty[0] = (unsigned)calcChannelDuty(w);
      break;
    case TYPE_ANALOG_2CH:
      if (cctICused) {
        duty[0] = (unsigned)calcChannelDuty(w);
        uint8_t cctVal = (PWMcct < 0 || PWMcct > 255) ? 127 : PWMcct;
        duty[1] = (unsigned)((cctVal * pwmBri) / 255);
      } else {
        // Apply gamma to white intensity before splitting WW/CW so CCT slider does not dim midpoint
        float wDuty = calcChannelDuty(w);
        duty[0] = w ? (unsigned)(wDuty * cct.ww / w) : 0;
        duty[1] = w ? (unsigned)(wDuty * cct.cw / w) : 0;
      }
      break;
    case TYPE_ANALOG_5CH:
      if (cctICused) {
        duty[3] = (unsigned)calcChannelDuty(w);
        uint8_t cctVal = (PWMcct < 0 || PWMcct > 255) ? 127 : PWMcct;
        duty[4] = (unsigned)((cctVal * pwmBri) / 255);
      } else {
        float wDuty = calcChannelDuty(w);
        duty[3] = w ? (unsigned)(wDuty * cct.ww / w) : 0;
        duty[4] = w ? (unsigned)(wDuty * cct.cw / w) : 0;
      }
      duty[0] = (unsigned)calcChannelDuty(r);
      duty[1] = (unsigned)calcChannelDuty(g);
      duty[2] = (unsigned)calcChannelDuty(b);
      break;
    case TYPE_ANALOG_4CH:
      duty[3] = (unsigned)calcChannelDuty(w);
      // fall through
    case TYPE_ANALOG_3CH:
      duty[0] = (unsigned)calcChannelDuty(r);
      duty[1] = (unsigned)calcChannelDuty(g);
      duty[2] = (unsigned)calcChannelDuty(b);
      break;
  }

  for (unsigned i = 0; i < numPins; i++) {
    totalDuty += duty[i];
  }

  #ifdef ESP8266
  unsigned hPoint = 0;  // phase shift (0 - maxBri)
  for (unsigned i = 0; i < numPins; i++) {
    unsigned deadTime = 0;

    if (_type == TYPE_ANALOG_2CH && Bus::_cctBlend <= 0 && !cctICused) {
      deadTime = 1 << bitShift;
      // only shorten the larger signal at (almost) full brightness, otherwise pulses may overlap
      if ((_bri16 >> 8) >= 254 && duty[i] >= maxBri / 2 && duty[i] < maxBri) {
        duty[i] -= deadTime << 1;
      }
    }
    if (_reversed) {
      if (i) hPoint += duty[i];  // align start at time zero
      duty[i] = maxBri - duty[i];
    }
    //stopWaveform(_pins[i]);  // can cause the waveform to miss a cycle. instead we risk crossovers.
    startWaveformClockCycles(_pins[i], duty[i], analogPeriod - duty[i], 0, i ? _pins[0] : -1, hPoint, false);

    if (!_reversed) hPoint += duty[i];
    hPoint += deadTime;                      // offset to cascade the signals
    if (hPoint >= maxBri) hPoint -= maxBri;  // offset is out of bounds, reset
  }
  return;
  #else
  // TODO: different PWM buses are not shifted towards each other, i.e. 2 PWM white channels run in sync (no load spreading)
  // we will be phase shifting every channel to distribute pulses as evenly as possible across the PWM cycle
  // CCT (2 wire) LED type absolutely require phase shifting, for other cases it helps spread the load on the PSU
  // CCT additive blending must be 0 so WW & CW can never overlap (mendatory for 2 wire CCT LEDs)
  // Accurate phase shifting requires that LEDC timers are synchronised (see setup()). For PWM CCT (and H-bridge) it is
  // also mandatory that both channels use the same timer to make it clock-accurate (pinManager takes care of that)
  // newer LEDC hardware does not support duty wraparound at maxBri i.e. duty+phaseShift must be less than maxBri or duty is reduced by hardware
  // for 2-pin CCT add dead time between signals to prevent shoot-through in case the hardware does not prevent it internally

  int pulseGap = 0; // gap added between pulses, positive: spread apart, negative: overlap
  unsigned runningDuty = 0; // sum of all previous channel duties (+gaps if dutySum < maxBri)

  int undershoot = maxBri - totalDuty;   // >=0 means signals will fit within one period, <0 means they will overlap
  pulseGap = undershoot / (int)numPins;  // if smaller than 0, distribution formula is used, runningDuty + gap otherwise

  for (unsigned i = 0; i < numPins; i++) {
    constexpr unsigned DEADTIME_NS = 500; // 500ns should be safe for most drivers that do not have internal shoot-through protection, with dithering this is a min value
    if (_type == TYPE_ANALOG_2CH && Bus::_cctBlend <= 0 && !cctICused) {
      unsigned deadTime = 0; // dead time prevents both signals being "high" at the same time (even if signal is inverted), intended for discrete h-bridge drivers
      // add dead time between "high" signals to prevent shoot-through +2 ensures proper spacing in dithering as the signal jitters by 1 (8bit) tick
      // a tick when dithering can be higher than 500ns (1/4.8kHz/256 = 800ns), the +2 adds less than 50ns when not dithering, we add it as a safety
      deadTime = (2 << bitShift) + (uint64_t(DEADTIME_NS) * _frequency * maxBri) / 1000000000ULL; // _frequency * maxBri is 1/pwmtick,
      int dutyOvershoot = (totalDuty + (deadTime * 2)) - maxBri;
      // if total pwmBri plus two dead-time zones exceed maxBri, shorten the duty proportionally except if one is at 0%
      if (duty[i] < maxBri && dutyOvershoot > 0 && duty[0] > 0 && duty[1] > 0) {
        int dutyAdjust = (dutyOvershoot * duty[i]) / totalDuty; // adjust proportionally to signals contribution
        if (dutyAdjust < duty[i]) duty[i] -= dutyAdjust; // subtract overshoot, guard against negative values (should never happen)
        pulseGap = deadTime; // we changed duty, now exactly two deadTime gaps fit
      }
      // warning: on ESP8266 dead time is not 100% safe, it has lots of jitter. DO NOT use drivers without internal dead time
    }
    // phase shift the signals to spread the pulses: spreads the load and ensures deadTime gaps
    // formulas ensure that there are no maxBri boundary crossings as it is not supported by newer LEDC hardware (C5, C61, P4)
    // note: perceptually load spreading can cause "rainbow tearing" if the frequency is low (<6kHz), we use 5kHz or more
    unsigned phaseShift = 0;
    if( pulseGap < 0) // signals do not fit one period and will overlap
      phaseShift = (duty[i] < maxBri) ? (uint32_t)((uint64_t)(maxBri - duty[i]) * runningDuty / (totalDuty - duty[i])) : 0;
      // note: phaseShift + duty[i] <= maxBri because runningDuty/(totalDuty - duty[i]) <= 1 so pulses always fit
      // phase shift is proportional to running duty, scaled by "off" duration duty[i] (i.e. shorter pulses get shifted more)
    else
      phaseShift = runningDuty; // previous duties + gaps for an even distribution

    // dithering requires a gap of one pulse at the "top": hardware adds "1 << bitShift" to duty for dithering
    if (dithering && phaseShift > 0) {
      int ditherJitter = 1 << bitShift;
      if (phaseShift + duty[i] >= maxBri - ditherJitter) phaseShift -= ditherJitter;
      if (phaseShift > maxBri) phaseShift = 0; // safeguard if "negative", should not happen
    }

    unsigned channel = _ledcStart + i;
    unsigned gr = channel / SOC_LEDC_CHANNEL_NUM;  // high/low speed group
    unsigned ch = channel % SOC_LEDC_CHANNEL_NUM;  // group channel
    // directly write to LEDC struct as there is no HAL exposed function for dithering, lowest four duty bits are used for dithering if set
    #if defined(CONFIG_IDF_TARGET_ESP32C5) || defined(CONFIG_IDF_TARGET_ESP32C61) || defined(CONFIG_IDF_TARGET_ESP32P4)
    LEDC.channel_group[gr].channel[ch].duty_init.duty = duty[i] << ((!dithering)*4); // C5/C61/P4 name the duty register "duty_init"
    #else
    LEDC.channel_group[gr].channel[ch].duty.duty = duty[i] << ((!dithering)*4);   // lowest 4 bits are used for dithering, shift by 4 bits if not using dithering
    #endif
    unsigned hpoint = duty[i] < maxBri ? phaseShift >> bitShift : 0; // do not shift if fully on (causes duty reduction in LEDC without duty wraparound support)
    LEDC.channel_group[gr].channel[ch].hpoint.hpoint = hpoint; // phaseShift is at _depth resolution, needs shifting if dithering
    ledc_update_duty((ledc_mode_t)gr, (ledc_channel_t)ch);
    runningDuty += duty[i];
    if (pulseGap > 0) runningDuty += pulseGap; // note: calulation of pulseGap ensures runningDuty+duty[i] <= maxBri
  }
  #endif
}

size_t BusPwm::getPins(uint8_t* pinArray) const {
  if (!_valid) return 0;
  unsigned numPins = numPWMPins(_type);
  if (pinArray) for (unsigned i = 0; i < numPins; i++) pinArray[i] = _pins[i];
  return numPins;
}

void BusPwm::deallocatePins() {
  size_t numPins = getPins();
  for (unsigned i = 0; i < numPins; i++) {
    PinManager::deallocatePin(_pins[i], PinOwner::BusPwm);
    if (!PinManager::isPinOk(_pins[i])) continue;
    #ifdef ESP8266
    digitalWrite(_pins[i], LOW); //turn off PWM interrupt
    #else
    if (_ledcStart < WLED_MAX_ANALOG_CHANNELS) ledcDetach(_pins[i]);
    esp_rom_gpio_connect_out_signal(_pins[i], SIG_GPIO_OUT_IDX, false, false); // clear signal inversion (just in case the IDF does not)
    #endif
  }
  #ifdef ARDUINO_ARCH_ESP32
  PinManager::deallocateLedc(_ledcStart, numPins);
  #endif
}


BusOnOff::BusOnOff(const BusConfig &bc)
: Bus(bc.type, bc.start, bc.autoWhite, 1, bc.reversed)
, _data(0)
{
  if (!Bus::isOnOff(bc.type)) return;

  uint8_t currentPin = bc.pins[0];
  if (!PinManager::allocatePin(currentPin, true, PinOwner::BusOnOff)) {
    return;
  }
  _pin = currentPin; //store only after allocatePin() succeeds
  pinMode(_pin, OUTPUT);
  _hasRgb = false;
  _hasWhite = false;
  _hasCCT = false;
  _valid = true;
  DEBUGBUS_PRINTF_P(PSTR("%successfully inited On/Off strip with pin %u\n"), _valid?"S":"Uns", _pin);
}

void BusOnOff::setPixelColor(unsigned pix, uint32_t c) {
  if (pix != 0 || !_valid) return; //only react to first pixel
  _data = (c > 0) && _bri16 ? 0xFF : 0; // if any color channel is on and brightness is not zero, set to on
}

uint32_t BusOnOff::getPixelColor(unsigned pix) const {
  if (!_valid) return 0;
  return RGBW32(_data, _data, _data, _data);
}

void BusOnOff::show() {
  if (!_valid) return;
  digitalWrite(_pin, _reversed ? !(bool)_data : (bool)_data);
}

size_t BusOnOff::getPins(uint8_t* pinArray) const {
  if (!_valid) return 0;
  if (pinArray) pinArray[0] = _pin;
  return 1;
}

BusNetwork::BusNetwork(const BusConfig &bc)
: Bus(bc.type, bc.start, bc.autoWhite, bc.count)
, _broadcastLock(false)
{
  switch (bc.type) {
    case TYPE_NET_ARTNET_RGB:
      _UDPtype = 2;
      break;
    case TYPE_NET_ARTNET_RGBW:
      _UDPtype = 2;
      break;
    case TYPE_NET_E131_RGB:
      _UDPtype = 1;
      break;
    default: // TYPE_NET_DDP_RGB / TYPE_NET_DDP_RGBW
      _UDPtype = 0;
      break;
  }
  _hasRgb = hasRGB(bc.type);
  _hasWhite = hasWhite(bc.type);
  _hasCCT = false;
  _UDPchannels = _hasWhite + 3;
  _client = IPAddress(bc.pins[0],bc.pins[1],bc.pins[2],bc.pins[3]);
  #ifdef ARDUINO_ARCH_ESP32
  _hostname = bc.text;
  if (bc.type != TYPE_VIRTUAL_NULL) resolveHostname(); // resolve hostname to IP address if needed
  #endif
  _data = (uint8_t*)d_calloc(_len, _UDPchannels);
  _valid = (_data != nullptr);
  DEBUGBUS_PRINTF_P(PSTR("%successfully inited virtual strip with type %u and IP %u.%u.%u.%u\n"), _valid?"S":"Uns", bc.type, bc.pins[0], bc.pins[1], bc.pins[2], bc.pins[3]);
}

void BusNetwork::setPixelColor(unsigned pix, uint32_t c) {
  if (!_valid || pix >= _len) return;
  CctPixel cct{}; // dummy, unused
  // note: gamma correction is done by the receiver
  if (_hasWhite) c = autoWhiteCalc(c, cct, Bus::_cct);
  if (Bus::_cct >= 1900) c = colorBalanceFromKelvin(Bus::_cct, c); //color correction from CCT
  unsigned offset = pix * _UDPchannels;
  _data[offset]   = R(c);
  _data[offset+1] = G(c);
  _data[offset+2] = B(c);
  if (_hasWhite) _data[offset+3] = W(c);
}

// returns the buffered color without brightness or gamma applied (TYPE_VIRTUAL_NULL consumers rely on this)
uint32_t BusNetwork::getPixelColor(unsigned pix) const {
  if (!_valid || pix >= _len) return 0;
  unsigned offset = pix * _UDPchannels;
  return RGBW32(_data[offset], _data[offset+1], _data[offset+2], (hasWhite() ? _data[offset+3] : 0));
}

void BusNetwork::show() {
  if (!_valid || !canShow() || _type == TYPE_VIRTUAL_NULL) return;
  _broadcastLock = true;
  realtimeBroadcast(_UDPtype, _client, _len, _data, _bri16 >> 8, hasWhite());
  _broadcastLock = false;
}

size_t BusNetwork::getPins(uint8_t* pinArray) const {
  if (pinArray) for (unsigned i = 0; i < 4; i++) pinArray[i] = _client[i];
  return 4;
}

#ifdef ARDUINO_ARCH_ESP32
void BusNetwork::resolveHostname() {
  static std::shared_ptr<AsyncDNS> DNSlookup; // TODO: make this dynamic? requires to handle the callback properly
  if (WLEDNetwork.isConnected()) {
    IPAddress clnt;
    if (strlen(cmDNS) > 0) {
      clnt = MDNS.queryHost(_hostname);
      if (clnt != IPAddress()) _client = clnt; // update client IP if not null
    }
    else {
      int timeout = 5000; // 5 seconds timeout
      DNSlookup = AsyncDNS::query(_hostname.c_str(), DNSlookup); // start async DNS query
      while (DNSlookup->status() == AsyncDNS::result::Busy && timeout-- > 0) {
        delay(1);
      }
      if (DNSlookup->status() == AsyncDNS::result::Success) {
        _client = DNSlookup->getIP(); // update client IP
      }
    }
  }
}
#endif

void BusNetwork::cleanup() {
  DEBUGBUS_PRINTLN(F("Virtual Cleanup."));
  d_free(_data);
  _data = nullptr;
  _type = TYPE_NONE;
  _valid = false;
}

// ***************************************************************************

#ifdef WLED_ENABLE_HUB75MATRIX
#warning "HUB75 driver enabled (experimental)"
#ifdef ESP8266
#error ESP8266 does not support HUB75
#endif

BusHub75Matrix::BusHub75Matrix(const BusConfig &bc) : Bus(bc.type, bc.start, bc.autoWhite) {
  size_t lastHeap = ESP.getFreeHeap();
  _valid = false;
  _hasRgb = true;
  _hasWhite = false;
  virtualDisp = nullptr; // todo: this should be solved properly, can cause memory leak (if omitted here, nothing seems to work)
  _isVirtual = false;
  _isQuadScan = false;
  // aliases for easier reading
  unsigned panelWidth  = bc.pins[0];
  unsigned panelHeight = bc.pins[1];
  unsigned chainLength = bc.pins[2];
  _rows = bc.pins[3];
  _cols = bc.pins[4];
  unsigned physicalPanelWidth =  max(16U, min(128U, panelWidth)); // keep a copy because QS panels require modified width/height
  unsigned physicalPanelHeight = max(16U, min(64U, panelHeight));

  mxconfig.double_buff = false; // Use our own memory-optimised buffer rather than the driver's own double-buffer

  // mxconfig.driver = HUB75_I2S_CFG::ICN2038S;  // experimental - use specific shift register driver
  // mxconfig.driver = HUB75_I2S_CFG::FM6124;    // try this driver in case you panel stays dark, or when colors look too pastel
  // Other possible shiftreg drivers: HUB75_I2S_CFG::FM6126A, HUB75_I2S_CFG::ICN2038S, HUB75_I2S_CFG::MBI5124, HUB75_I2S_CFG::DP3246

  // mxconfig.latch_blanking = 3;
  // mxconfig.i2sspeed = HUB75_I2S_CFG::HZ_10M;  // experimental - 5MHZ should be enugh, but colours looks slightly better at 10MHz
  // mxconfig.min_refresh_rate = 90;
  // mxconfig.min_refresh_rate = 120;

  mxconfig.clkphase = bc.reversed;
  // allow chain length up to 4, limit to prevent bad data from preventing boot due to low memory
  mxconfig.chain_length = max(1U, min(chainLength, 4U));

  if (panelHeight >= 64 && (mxconfig.chain_length > 1)) { // need to check panelHeight; mxconfig.mx_height not assigned yet
  #if defined(BOARD_HAS_PSRAM)                    // limitation to one panel only applies to boards without PSRAM
    if (!psramFound() || ESP.getPsramSize() == 0) // PSRAM sanity check
  #endif
    {
      DEBUGBUS_PRINTLN(F("WARNING, only single panel can be used of 64 pixel boards due to memory"));
      mxconfig.chain_length = 1;
    }
  }

  if (bc.type == TYPE_HUB75MATRIX_HS) {
      mxconfig.mx_width = min(128U, panelWidth); // UI limit is 128
      mxconfig.mx_height = min(64U, panelHeight);
  } else if (bc.type == TYPE_HUB75MATRIX_QS) {
      _isVirtual = true;
      mxconfig.mx_width = min(128U, panelWidth) * 2;
      mxconfig.mx_height = min(64U, panelHeight) / 2;
      mxconfig.driver = HUB75_I2S_CFG::FM6124;  // use FM6124 for "outdoor" 4-scan panels - workaround until we can make the driver user-configurable
  } else {
    DEBUGBUS_PRINTLN("Unknown type");
    return;
  }
  _isQuadScan = (bc.type == TYPE_HUB75MATRIX_QS);

#if defined(CONFIG_IDF_TARGET_ESP32) || defined(CONFIG_IDF_TARGET_ESP32S2)// classic esp32, or esp32-s2: reduce bitdepth for large panels
  if (mxconfig.mx_height >= 64) {
    if (mxconfig.chain_length * mxconfig.mx_width > 192) mxconfig.setPixelColorDepthBits(3);
    else if (mxconfig.chain_length * mxconfig.mx_width > 64)  mxconfig.setPixelColorDepthBits(4);
    else mxconfig.setPixelColorDepthBits(8);
  } else mxconfig.setPixelColorDepthBits(8);
#else
  if (physicalPanelWidth * physicalPanelHeight * mxconfig.chain_length > 192*64)
    mxconfig.setPixelColorDepthBits(6); // reduce RAM usage for large panels, for the price of reduced color quality (18bit)
  else
    mxconfig.setPixelColorDepthBits(8); // default color resolution = 24bit
#endif


//  HUB75_I2S_CFG::i2s_pins _pins={R1_PIN, G1_PIN, B1_PIN, R2_PIN, G2_PIN, B2_PIN, A_PIN, B_PIN, C_PIN, D_PIN, E_PIN, LAT_PIN, OE_PIN, CLK_PIN};

#if defined(ARDUINO_ADAFRUIT_MATRIXPORTAL_ESP32S3) || defined(MATRIXPORTAL_S3_PINOUT) // MatrixPortal ESP32-S3
  // https://www.adafruit.com/product/5778
  DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA - Matrix Portal S3 config");
  mxconfig.gpio = { 42, 41, 40, 38, 39, 37,  45, 36, 48, 35, 21, 47, 14, 2 };

#elif defined(HD_WF2_PINOUT) || defined(HD_WF2_S3_PINOUT) // Huidu HD-WF2 ESP32-S3 (no PSRAM)
  // https://www.aliexpress.com/item/1005002258734810.html
  // https://github.com/mrcodetastic/ESP32-HUB75-MatrixPanel-DMA/issues/433
  DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA - HD-WF2 S3 config");
  // HUB75_I2S_CFG::i2s_pins _pins={R1_PIN, G1_PIN, B1_PIN, R2_PIN, G2_PIN, B2_PIN, A_PIN, B_PIN, C_PIN, D_PIN, E_PIN, LAT_PIN, OE_PIN, CLK_PIN};
  mxconfig.gpio = { 2, 6, 10, 3, 7, 11, 39, 38, 37, 36, 21, 33, 35, 34 };

#elif defined(HD_WF1_PINOUT) || defined(HD_WF1_S2_PINOUT) || defined(CONFIG_IDF_TARGET_ESP32S2)
  #warning "using HUB75 on esp32-s2 in not recommended due to stability problems and low RAM"
  // Huidu HD-WF1 ESP32-S2 - not recommended !
  // https://github.com/mrcodetastic/ESP32-HUB75-MatrixPanel-DMA/issues/433
  USER_PRINTLN("MatrixPanel_I2S_DMA - HD-WF1 S2 config");
  mxconfig.gpio = {2, 6, 3, 4, 8, 5, 33, 35, 34, 39, 38, 37, 36, 12};

#elif defined(CONFIG_IDF_TARGET_ESP32S3) 
  // specific ESP32-S3 pinouts

  #if defined(MOONHUB_S3_PINOUT)
  DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA - T7 S3, MOONHUB pinout");
  // HUB75_I2S_CFG::i2s_pins _pins={R1_PIN, G1_PIN, B1_PIN, R2_PIN, G2_PIN, B2_PIN, A_PIN, B_PIN, C_PIN, D_PIN, E_PIN, LAT_PIN, OE_PIN, CLK_PIN};
  mxconfig.gpio = { 1, 5, 6, 7, 13, 9, 16, 48, 47, 21, 38, 8, 4, 18 };

  #elif defined(WAVESHARE_S3_PINOUT)
  DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA - Waveshare S3, Waveshare pinout");
  // HUB75_I2S_CFG::i2s_pins _pins={R1_PIN, G1_PIN, B1_PIN, R2_PIN, G2_PIN, B2_PIN, A_PIN, B_PIN, C_PIN, D_PIN, E_PIN, LAT_PIN, OE_PIN, CLK_PIN};
  mxconfig.gpio = {4, 5, 6, 7, 15, 16, 18, 8, 3, 42, 9, 40, 2, 41};
  
  #elif defined(SEENGREAT_V1_S3_PINOUT)
  DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA - S3 devKit-C, SEENGREAT_V1 pinout");
  // https://seengreat.com/wiki/186
  mxconfig.gpio = { 37, 6, 36,         // R1_PIN, G1_PIN, B1_PIN,
                    35, 5,  0,         // R2_PIN, G2_PIN, B2_PIN,
                    45, 1, 48,  2, 4,  //  A_PIN,  B_PIN,  C_PIN,  D_PIN,  E_PIN,
                    38, 21, 47 };      // LAT_PIN, OE_PIN,CLK_PIN

  #elif defined(SEENGREAT_V2_S3_PINOUT)
  DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA - S3 devKit-C, SEENGREAT_V2 pinout");
  // https://seengreat.com/wiki/186
  mxconfig.gpio = { 18, 8, 17,         // R1_PIN, G1_PIN, B1_PIN,
                    16, 1, 15,         // R2_PIN, G2_PIN, B2_PIN,
                    7, 48, 6, 47, 2,   //  A_PIN,  B_PIN,  C_PIN,  D_PIN,  E_PIN,
                    21, 4, 5 };        // LAT_PIN, OE_PIN,CLK_PIN

  #elif defined(SEENGREAT_MATRIX_S3_PINOUT)
  DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA - Seengreat RGB Matrix HUB75 S3 pinout");
  // https://seengreat.com/wiki/214 (dedicated HUB75 board, SKU 260612 - NOT the same board/pinout as SEENGREAT_V1/V2_S3_PINOUT above)
  mxconfig.gpio = {  5,  4,  6,        // R1_PIN, G1_PIN, B1_PIN,
                    15,  7, 17,        // R2_PIN, G2_PIN, B2_PIN,
                     8, 18, 10,  9, 16,//  A_PIN,  B_PIN,  C_PIN,  D_PIN,  E_PIN,
                    11, 13, 12 };      // LAT_PIN, OE_PIN,CLK_PIN

  #else
  DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA - S3 generic pinout");
  // HUB75_I2S_CFG::i2s_pins _pins={R1_PIN, G1_PIN, B1_PIN, R2_PIN, G2_PIN, B2_PIN, A_PIN, B_PIN, C_PIN, D_PIN, E_PIN, LAT_PIN, OE_PIN, CLK_PIN};
  mxconfig.gpio = {1, 2, 42, 41, 40, 39, 45, 48, 47, 21, 38, 8, 3, 18};
  #endif // CONFIG_IDF_TARGET_ESP32S3

#elif defined(CONFIG_IDF_TARGET_ESP32)
  // generic ESP32 pinouts
  #if defined(BOARD_HAS_PSRAM) // all ESP32 pinouts require gpio 16 or 17, which are controlling PSRAM
    #warning "ESP32 HUB75 pinout is not compatible with PSRAM boards."
  #endif
  #if defined(ESP32_FORUM_PINOUT) || defined(FORUM_ESP32_PINOUT) // Common format for boards designed for SmartMatrix
  DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA - ESP32_FORUM_PINOUT");
/*
    ESP32 with SmartMatrix's default pinout - ESP32_FORUM_PINOUT
    https://github.com/pixelmatix/SmartMatrix/blob/teensylc/src/MatrixHardware_ESP32_V0.h
    Can use a board like https://github.com/rorosaurus/esp32-hub75-driver
*/
 mxconfig.gpio = { 2, 15, 4, 16, 27, 17, 5, 18, 19, 21, 12, 26, 25, 22 };

  #elif defined(SEENGREAT_V1_ESP32_PINOUT)
  DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA - EP32-DevKitC V4, SEENGREAT_V1 pinout");
  // https://seengreat.com/wiki/186
  mxconfig.gpio = { 18, 25, 5,         // R1_PIN, G1_PIN, B1_PIN,
                    17, 33, 16,        // R2_PIN, G2_PIN, B2_PIN,
                     4,  3, 0, 21, 32, //  A_PIN,  B_PIN,  C_PIN,  D_PIN,  E_PIN,
                    19, 15, 2};        // LAT_PIN, OE_PIN,CLK_PIN

  #elif defined(SEENGREAT_V2_ESP32_PINOUT)
  DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA - EP32-DevKitC V4, SEENGREAT_V2 pinout, Latch pin IO2");
  // https://seengreat.com/wiki/186
  mxconfig.gpio = { 18, 17, 19,        // R1_PIN, G1_PIN, B1_PIN,
                    21, 23, 27,        // R2_PIN, G2_PIN, B2_PIN,
                    26, 16, 25, 4, 22, //  A_PIN,  B_PIN,  C_PIN,  D_PIN,  E_PIN,
                     2, 32, 33};       // LAT_PIN, OE_PIN,CLK_PIN

  #else
  DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA - ESP32 Default pins");
  /*
   https://github.com/mrfaptastic/ESP32-HUB75-MatrixPanel-DMA?tab=readme-ov-file

   Boards

   https://esp32trinity.com/
   https://www.electrodragon.com/product/rgb-matrix-panel-drive-interface-board-for-esp32-dma/

  */
  mxconfig.gpio = { 25, 26, 27, 14, 12, 13, 23, 19, 5, 17, 18, 4, 15, 16 };
  #endif // CONFIG_IDF_TARGET_ESP32

  #else
    #error "unknown or unsupported HUB75 board."
#endif

  int8_t pins[PIN_COUNT];
  memcpy(pins, &mxconfig.gpio, sizeof(mxconfig.gpio));
  if (!PinManager::allocateMultiplePins(pins, PIN_COUNT, PinOwner::HUB75, true)) {
    DEBUGBUS_PRINTLN("Failed to allocate pins for HUB75");
    return;
  }

  if (bc.colorOrder == COL_ORDER_RGB) {
    DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA = Default color order (RGB)");
  } else if (bc.colorOrder == COL_ORDER_BGR) {
    DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA = color order BGR");
    int8_t tmpPin;
    tmpPin = mxconfig.gpio.r1;
    mxconfig.gpio.r1 = mxconfig.gpio.b1;
    mxconfig.gpio.b1 = tmpPin;
    tmpPin = mxconfig.gpio.r2;
    mxconfig.gpio.r2 = mxconfig.gpio.b2;
    mxconfig.gpio.b2 = tmpPin;
  }
  else {
    DEBUGBUS_PRINTF("MatrixPanel_I2S_DMA = unsupported color order %u\n", bc.colorOrder);
  }

  DEBUGBUS_PRINTF("MatrixPanel_I2S_DMA config - %ux%u length: %u, %d bits per pixel.\n", mxconfig.mx_width, mxconfig.mx_height, mxconfig.chain_length, 3 * mxconfig.getPixelColorDepthBits());
  DEBUGBUS_PRINTF("R1_PIN=%u, G1_PIN=%u, B1_PIN=%u, R2_PIN=%u, G2_PIN=%u, B2_PIN=%u, A_PIN=%u, B_PIN=%u, C_PIN=%u, D_PIN=%u, E_PIN=%u, LAT_PIN=%u, OE_PIN=%u, CLK_PIN=%u\n",
                mxconfig.gpio.r1, mxconfig.gpio.g1, mxconfig.gpio.b1, mxconfig.gpio.r2, mxconfig.gpio.g2, mxconfig.gpio.b2,
                mxconfig.gpio.a, mxconfig.gpio.b, mxconfig.gpio.c, mxconfig.gpio.d, mxconfig.gpio.e, mxconfig.gpio.lat, mxconfig.gpio.oe, mxconfig.gpio.clk);

  // OK, now we can create our matrix object
  display = new(std::nothrow) MatrixPanel_I2S_DMA(mxconfig);
  if (display == nullptr) {
      DEBUGBUS_PRINTLN("****** MatrixPanel_I2S_DMA !KABOOM! driver allocation failed ***********");
      DEBUGBUS_PRINT(F("heap usage: ")); DEBUGBUS_PRINTLN(lastHeap - ESP.getFreeHeap());
      return;
  }

  this->_len = (display->width() * display->height()); // note: this returns correct number of pixels but incorrect dimensions if using virtual display (updated below)

  DEBUGBUS_PRINTF("Length: %u\n", _len);
  if (this->_len > MAX_LEDS) {
    DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA Too many LEDS - playing safe");
    return;
  }

  DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA created");

  // as noted in HUB75_I2S_DMA library, some panels can show ghosting if set higher than 239, so let users override at compile time
  #ifndef WLED_HUB75_MAX_BRIGHTNESS
  #define WLED_HUB75_MAX_BRIGHTNESS 255
  #endif
  // let's adjust default brightness (128), brightness scaling is handled by WLED
  //display->setBrightness8(WLED_HUB75_MAX_BRIGHTNESS); // range is 0-255, 0 - 0%, 255 - 100%

  delay(24); // experimental
  DEBUGBUS_PRINT(F("heap usage: ")); DEBUGBUS_PRINTLN(lastHeap - ESP.getFreeHeap());
  // Allocate memory and start DMA display
  if (!display->begin() ) {
      DEBUGBUS_PRINTLN("****** MatrixPanel_I2S_DMA !KABOOM! I2S memory allocation failed ***********");
      DEBUGBUS_PRINT(F("heap usage: ")); DEBUGBUS_PRINTLN(lastHeap - ESP.getFreeHeap());
      return;
  }
  else {
    DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA begin ok");
    DEBUGBUS_PRINT(F("heap usage: ")); DEBUGBUS_PRINTLN(lastHeap - ESP.getFreeHeap());
    delay(18);   // experiment - give the driver a moment (~ one full frame @ 60hz) to settle
    _valid = true;
    display->clearScreen();   // initially clear the screen buffer
    DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA clear ok");
    #ifdef WLED_HUB75_EXTRA_BUFFER
    if (_ledBuffer) d_free(_ledBuffer);                 // should not happen
    #endif
    if (_ledsDirty) d_free(_ledsDirty);                 // should not happen
    DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA allocate memory");
    _ledsDirty = (byte*) d_malloc(getBitArrayBytes(_len));  // create LEDs dirty bits
    DEBUGBUS_PRINTLN("MatrixPanel_I2S_DMA allocate memory ok");

    if (_ledsDirty == nullptr) {
      display->stopDMAoutput();
      delete display; display = nullptr;
      _valid = false;
      DEBUGBUS_PRINTLN(F("MatrixPanel_I2S_DMA not started - not enough memory for dirty bits!"));
      DEBUGBUS_PRINT(F("heap usage: ")); DEBUGBUS_PRINTLN(lastHeap - ESP.getFreeHeap());
      return;  //  fail is we cannot get memory for the buffer
    }
    setBitArray(_ledsDirty, _len, false);             // reset dirty bits
    #ifdef WLED_HUB75_EXTRA_BUFFER
    // create LEDs buffer (initialized to BLACK), prefer DRAM if enough heap is available (faster in case global _pixels buffer is in PSRAM as not both will fit the cache)
    _ledBuffer = static_cast<CRGB*>(allocate_buffer(_len * sizeof(CRGB), BFRALLOC_PREFER_DRAM | BFRALLOC_CLEAR));
    #endif
  }

  PANEL_CHAIN_TYPE chainType = CHAIN_NONE; // default for quarter-scan panels that do not use chaining
  if (mxconfig.chain_length > 1 && (_rows > 1 || _cols > 1)) chainType = CHAIN_TOP_RIGHT_DOWN; // we need to use a _DOWN chainType, otherwise the first panel is upside-down
  // chained panels with cols and rows define need the virtual display driver, so do quarter-scan panels
  if (chainType != CHAIN_NONE || bc.type == TYPE_HUB75MATRIX_QS) {
    _isVirtual = true;
    DEBUGBUS_PRINTF_P(PSTR("Using virtual matrix: %ux%u panels of %ux%u pixels\n"), _cols, _rows, physicalPanelWidth, physicalPanelHeight);
  }
  else {
    _isVirtual = false;
  }

  if (_isVirtual) {
    virtualDisp = new(std::nothrow) VirtualMatrixPanel((*display), _rows, _cols, physicalPanelWidth, physicalPanelHeight, chainType);
    if (!virtualDisp) { // catch alloc error
      _isVirtual = false;
      DEBUGBUS_PRINTLN(F("HUB75 virtual matrix: alloc failed, falling back to non-virtual driver"));
    } else {
      virtualDisp->setRotation(0);
      if (bc.type == TYPE_HUB75MATRIX_QS) {
        switch(panelHeight) {
        case 16:
          virtualDisp->setPhysicalPanelScanRate(FOUR_SCAN_16PX_HIGH);
          break;
        case 32:
          virtualDisp->setPhysicalPanelScanRate(FOUR_SCAN_32PX_HIGH);
          break;
        case 64:
          virtualDisp->setPhysicalPanelScanRate(FOUR_SCAN_64PX_HIGH);
          break;
        default:
          DEBUGBUS_PRINTLN("Unsupported height");
          cleanup();
          return;
        }
      }
    }
  }

  if (_valid) {
    _panelWidth = virtualDisp ? virtualDisp->width() : display->width();  // cache width - it will never change
  }

  DEBUGBUS_PRINT(F("MatrixPanel_I2S_DMA "));
  DEBUGBUS_PRINTF_P(PSTR("%sstarted, width=%u, %u pixels.\n"), _valid? "":"not ", _panelWidth, _len);
  #ifdef WLED_HUB75_EXTRA_BUFFER
  if (_ledBuffer != nullptr) {
    DEBUGBUS_PRINTLN(F("MatrixPanel_I2S_DMA extra buffer enabled."));
    DEBUGBUS_PRINT(F("Extra buffer uses "));
    DEBUGBUS_PRINT(_len*sizeof(CRGB));
  }
  #endif
  if (_ledsDirty != nullptr) {
    DEBUGBUS_PRINTLN(F("MatrixPanel_I2S_DMA LEDS dirty bit optimization enabled."));
    DEBUGBUS_PRINT(F("Dirty buffer uses "));
    DEBUGBUS_PRINT((getBitArrayBytes(_len)));
  }
}

void BusHub75Matrix::clearPixels() {
  if (!_valid || !display) return;
  display->clearScreen();
  if (_ledsDirty) setBitArray(_ledsDirty, _len, false);
#ifdef WLED_HUB75_EXTRA_BUFFER
  if (_ledBuffer) memset(_ledBuffer, 0, (size_t)_len * sizeof(CRGB));
#endif
}

// AI: below section was generated by an AI
void BusHub75Matrix::updateFromBuffer(const PullPixelContext &ctx) {
  if (!_valid || !_panelWidth) return;
  if (ctx.numActive == 0) { clearPixels(); return; }
  const uint8_t* const gt = applyGamma ? WLEDGamma::gammaTable() : nullptr;
  const uint16_t len = _len;
  const uint16_t start = _start;
#ifndef WLED_DISABLE_PHYSMAP
  const bool useAffine = ctx.useAffine;
  const uint16_t pEnd = (ctx.physOwner && ctx.physIdx && ctx.physMapLen > start)
    ? (uint16_t)std::min<uint32_t>(len, ctx.physMapLen - start) : 0;
  const uint8_t*  __restrict__ busOwner   = pEnd ? (ctx.physOwner + start) : nullptr;
  const uint16_t* __restrict__ busIdx     = pEnd ? (ctx.physIdx + start) : nullptr;
  const uint32_t* const* __restrict__ segPixels  = ctx.segPixels;
  const uint8_t*  __restrict__ segOpacity = ctx.segOpacity;
  const bool allOpaque = ctx.allOpaque;
  auto pull = [&](uint16_t p) -> uint32_t {
    if (p >= pEnd) return 0;
    const uint8_t owner = busOwner[p];
    if (owner < PHYS_SEG_BLACK) {
      uint32_t c = segPixels[owner][busIdx[p]];
      if (!allOpaque) {
        const uint8_t op = segOpacity[owner];
        if (op == 0) return 0;
        if (op < 255) c = fast_color_scale(c, (uint8_t)(op + 1));
      }
      return c;
    }
    if (owner == PHYS_SEG_BLACK) return 0;
    const bool is2D = (owner > PHYS_SEG_COMPOSE);
    const uint16_t idx = busIdx[p];
    uint8_t unusedCCT = 127;
    if (useAffine) return ctx.composeAffine(is2D ? (uint16_t)(idx & 0xFFu) : idx, is2D ? (uint16_t)(idx >> 8) : 0, unusedCCT);
    return ctx.composeSlow(ctx.fxPtr, idx, is2D, unusedCCT);
  };
#else
  auto pull = [&](uint16_t p) -> uint32_t {
    uint8_t unusedCCT = 127;
    return ctx.pullPixel(start + p, unusedCCT);
  };
#endif

#ifdef WLED_HUB75_EXTRA_BUFFER
  if (_ledBuffer) {
    for (uint16_t p = 0; p < len; ++p) {
      const uint32_t c = pull(p);
      uint8_t r = 0, g = 0, b = 0;
      if (c & 0x00FFFFFFu) {
        r = R(c); g = G(c); b = B(c);
        if (gt) { r = gt[r]; g = gt[g]; b = gt[b]; }
      }
      CRGB fastled_col(r, g, b);
      if (_ledBuffer[p] != fastled_col) {
        _ledBuffer[p] = fastled_col;
        setBitInArray(_ledsDirty, p, true);
      }
    }
    return;
  }
#endif
  if (!virtualDisp && !display) return;
  const uint16_t width = _panelWidth;
  uint16_t x = 0, y = 0;
  for (uint16_t p = 0; p < len; ++p) {
    const uint32_t c = pull(p);
    uint8_t r = 0, g = 0, b = 0;
    if (c & 0x00FFFFFFu) {
      r = R(c); g = G(c); b = B(c);
      if (gt) { r = gt[r]; g = gt[g]; b = gt[b]; }
    }
    if ((r | g | b) == 0) {
      if (getBitFromArray(_ledsDirty, p)) {
        setBitInArray(_ledsDirty, p, false);
        if (virtualDisp) virtualDisp->drawPixelRGB888(int16_t(x), int16_t(y), 0, 0, 0);
        else             display->drawPixelRGB888(int16_t(x), int16_t(y), 0, 0, 0);
      }
    } else {
      setBitInArray(_ledsDirty, p, true);
      if (virtualDisp) virtualDisp->drawPixelRGB888(int16_t(x), int16_t(y), r, g, b);
      else             display->drawPixelRGB888(int16_t(x), int16_t(y), r, g, b);
    }
    if (++x == width) { x = 0; ++y; }
  }
}
// AI: end

void BusHub75Matrix::setPixelColor(unsigned pix, uint32_t c) {
  if (!_valid) return; // note: no need to check pix >= _len as that is checked in containsPixel()
  c = gamma32(c); // apply gamma correction if (currently) used  Note: brightness scaling is done by hardware driver, see setBrightness16()
  // if (_cct >= 1900) c = colorBalanceFromKelvin(_cct, c); //color correction from CCT
  #ifdef WLED_HUB75_EXTRA_BUFFER
  if (_ledBuffer) {
    CRGB fastled_col = CRGB(c);
    if (_ledBuffer[pix] != fastled_col) {
      _ledBuffer[pix] = fastled_col;
      setBitInArray(_ledsDirty, pix, true);  // flag pixel as "dirty"
    }
  }
  #else
  if (false) {} // placeholder
  #endif
  else {
    if ((c == IS_BLACK) && (getBitFromArray(_ledsDirty, pix) == false)) return; // ignore black if pixel is already black
    setBitInArray(_ledsDirty, pix, c != IS_BLACK);                              // dirty = true means "color is not BLACK"

    uint8_t r = R(c);
    uint8_t g = G(c);
    uint8_t b = B(c);

    if (virtualDisp != nullptr) {
      int x = pix % _panelWidth; // TODO: check if using & and shift would be faster here, it limits to power-of-2 widths though
      int y = pix / _panelWidth;
      virtualDisp->drawPixelRGB888(int16_t(x), int16_t(y), r, g, b);
    } else {
      int x = pix % _panelWidth;
      int y = pix / _panelWidth;
      display->drawPixelRGB888(int16_t(x), int16_t(y), r, g, b);
    }
  }
}

uint32_t BusHub75Matrix::getPixelColor(unsigned pix) const {
  if (!_valid) return IS_BLACK; // note: no need to check pix >= _len as that is checked in containsPixel()
  #ifdef WLED_HUB75_EXTRA_BUFFER
  if (_ledBuffer)
    return gamma32inv(uint32_t(_ledBuffer[pix]));  // fastled-slim already returns RGB, no need to mask out the upper byte
  else
    return getBitFromArray(_ledsDirty, pix) ? IS_DARKGREY: IS_BLACK;   // just a hack - we only know if the pixel is black or not
  #else
  return getBitFromArray(_ledsDirty, pix) ? IS_DARKGREY: IS_BLACK;   // just a hack - we only know if the pixel is black or not
  #endif
}

void BusHub75Matrix::setBrightness16(uint16_t b) {
  _bri16 = b;
  if (!_valid || !display) return;
  display->setBrightness(b >> 8);
}

void BusHub75Matrix::show(void) {
  #ifdef WLED_HUB75_EXTRA_BUFFER
  if (!_valid) return;
  if (_ledBuffer) {
    // write out buffered LEDs
    unsigned height = _isVirtual ? virtualDisp->height() : display->height();
    unsigned width = _panelWidth;

    //while(!previousBufferFree) delay(1);   // experimental - Wait before we allow any writing to the buffer. Stop flicker.
    size_t pix = 0; // running pixel index
    for (int y=0; y<height; y++) for (int x=0; x<width; x++) {
      if (getBitFromArray(_ledsDirty, pix) == true) {        // only repaint the "dirty"  pixels
        CRGB c = _ledBuffer[pix];
        //c.nscale8_video(_bri16 >> 8); // apply brightness
        if (_isVirtual) virtualDisp->drawPixelRGB888(int16_t(x), int16_t(y), c.r, c.g, c.b);
        else                display->drawPixelRGB888(int16_t(x), int16_t(y), c.r, c.g, c.b);
      }
      pix++;
    }
    setBitArray(_ledsDirty, _len, false);  // buffer shown - reset all dirty bits
  }
  #endif
  // show() is a no-op if WLED_HUB75_EXTRA_BUFFER is not defined: pixels were already written directly in setPixelColor(),
  // the DMA driver handles continuous refresh asynchronously
}

void BusHub75Matrix::cleanup() {
  if (display && _valid) display->stopDMAoutput();  // terminate DMA driver (display goes black)
  _valid = false;
  delay(30); // give some time to finish DMA
  _panelWidth = 0;
  deallocatePins();
  DEBUGBUS_PRINTLN(F("HUB75 output ended."));
  #ifndef CONFIG_IDF_TARGET_ESP32S3 // on ESP32-S3 deleting display/virtualDisp does not work and leads to crash (DMA issues), request reboot from user instead
  if (virtualDisp != nullptr) delete virtualDisp; // note: in MM there is a warning to not do this but if using "NO_GFX" this is safe
  if (display != nullptr) delete display;
  display = nullptr;
  virtualDisp = nullptr; // note: when not using "NO_GFX" this causes a memory leak
  #else  // runtime reconfiguration is not working on -S3, request reboot from user instead
    errorFlag = ERR_REBOOT_NEEDED;
  #endif
  #ifdef WLED_HUB75_EXTRA_BUFFER
  if (_ledBuffer != nullptr) d_free(_ledBuffer); _ledBuffer = nullptr;
  #endif
  if (_ledsDirty != nullptr) d_free(_ledsDirty); _ledsDirty = nullptr;
}

void BusHub75Matrix::deallocatePins() {
  uint8_t pins[PIN_COUNT];
  memcpy(pins, &mxconfig.gpio, sizeof(mxconfig.gpio));
  PinManager::deallocateMultiplePins(pins, PIN_COUNT, PinOwner::HUB75);
}

size_t BusHub75Matrix::getPins(uint8_t* pinArray) const {
  if (pinArray) {
    pinArray[0] = _isQuadScan ? mxconfig.mx_width  /2 : mxconfig.mx_width;
    pinArray[1] = _isQuadScan ? mxconfig.mx_height *2 : mxconfig.mx_height;
    pinArray[2] = mxconfig.chain_length;
    pinArray[3] = _rows;
    pinArray[4] = _cols;
  }
  return 5;
}

#endif
// ***************************************************************************

BusPlaceholder::BusPlaceholder(const BusConfig &bc)
: Bus(bc.type, bc.start, bc.autoWhite, bc.count, bc.reversed, bc.refreshReq)
, _colorOrder(bc.colorOrder)
, _skipAmount(bc.skipAmount)
, _driverType(bc.driverType)
, _frequency(bc.frequency)
, _milliAmpsPerLed(bc.milliAmpsPerLed)
, _milliAmpsMax(bc.milliAmpsMax)
, _text(bc.text)
, _properties(bc.properties) // preserve the configured properties if hardware initialization fails
{
  _busSpeedFactor = bc.busSpeedFactor; // preserve so config is restored faithfully on reboot
  memcpy(_pins, bc.pins, sizeof(_pins));
  PinOwner pinOwner = PinOwner::None;
  if (Bus::isDigital(bc.type) && bc.type != TYPE_ONOFF) pinOwner = PinOwner::BusDigital;
  else if (Bus::isOnOff(bc.type)) pinOwner = PinOwner::BusOnOff;
  else if (Bus::isPWM(bc.type)) pinOwner = PinOwner::BusPwm;
  #ifdef WLED_ENABLE_HUB75MATRIX
  else if (Bus::isHub75(bc.type)) pinOwner = PinOwner::HUB75;
  #endif

  size_t nPins = Bus::getNumberOfPins(bc.type);
  for (size_t i = 0; i < nPins; i++) {
    if (_pins[i] != 255) PinManager::allocatePin(_pins[i], true, pinOwner);
  }
}

void BusPlaceholder::cleanup() {
  PinOwner pinOwner = PinOwner::None;
  if (Bus::isDigital(_type) && _type != TYPE_ONOFF) pinOwner = PinOwner::BusDigital;
  else if (Bus::isOnOff(_type)) pinOwner = PinOwner::BusOnOff;
  else if (Bus::isPWM(_type)) pinOwner = PinOwner::BusPwm;
  #ifdef WLED_ENABLE_HUB75MATRIX
  else if (Bus::isHub75(_type)) pinOwner = PinOwner::HUB75;
  #endif

  size_t nPins = Bus::getNumberOfPins(_type);
  for (size_t i = 0; i < nPins; i++) {
    if (_pins[i] != 255) PinManager::deallocatePin(_pins[i], pinOwner);
  }
}

size_t BusPlaceholder::getPins(uint8_t* pinArray) const {
  size_t nPins = Bus::getNumberOfPins(_type);
  if (pinArray) {
    for (size_t i = 0; i < nPins; i++) pinArray[i] = _pins[i];
  }
  return nPins;
}

int BusManager::add(const BusConfig &bc, bool placeholder) {
  DEBUGBUS_PRINTF_P(PSTR("Bus: Config (%d-%d, type:%d, CO:%d, rev:%d, skip:%d, AW:%d kHz:%d, mA:%d/%d, driver:%s)\n"),
    (int)bc.start, (int)(bc.start+bc.count),
    (int)bc.type,
    (int)bc.colorOrder,
    (int)bc.reversed,
    (int)bc.skipAmount,
    (int)bc.autoWhite,
    (int)bc.frequency,
    (int)bc.milliAmpsPerLed, (int)bc.milliAmpsMax,
    bc.driverType == BUSDRV_RMT ? "RMT" : bc.driverType == BUSDRV_PARHW ? "PAR" : "BitBang"
  );
  DEBUGBUS_PRINTF_P(PSTR("Bus: Adding bus (p:%d v:%d)\n"), getNumBusses(), getNumVirtualBusses());
  unsigned digital = 0;
  unsigned analog  = 0;
  unsigned twoPin  = 0;
  for (const auto &bus : busses) {
    if (bus->isPWM()) analog += bus->getPins(); // number of analog channels used
    if (bus->isDigital() && !bus->is2Pin()) digital++;
    if (bus->is2Pin()) twoPin++;
  }
  digital += (Bus::isDigital(bc.type) && !Bus::is2Pin(bc.type));
  analog  += (Bus::isPWM(bc.type) ? Bus::numPWMPins(bc.type) : 0);
  if (digital > WLED_MAX_DIGITAL_CHANNELS || analog > WLED_MAX_ANALOG_CHANNELS) placeholder = true;
  if (placeholder) {
    busses.push_back(make_unique<BusPlaceholder>(bc));
  } else if (Bus::isVirtual(bc.type)) {
    busses.push_back(make_unique<BusNetwork>(bc));
#ifdef WLED_ENABLE_HUB75MATRIX
  } else if (Bus::isHub75(bc.type)) {
    busses.push_back(make_unique<BusHub75Matrix>(bc));
#endif
  } else if (Bus::isDigital(bc.type)) {
    busses.push_back(make_unique<BusDigital>(bc));
  } else if (Bus::isOnOff(bc.type)) {
    busses.push_back(make_unique<BusOnOff>(bc));
  } else {
    busses.push_back(make_unique<BusPwm>(bc));
  }
  // If the newly constructed bus failed to acquire resources (OOM, DMA failure, pin conflict, etc.)
  // replace it with a BusPlaceholder so the configuration is preserved for the next reboot,
  // where memory may be available and the bus can initialize successfully.
  if (!placeholder && !busses.back()->isOk()) {
    DEBUG_PRINTF_P(PSTR("Bus %u (type %u) failed initialization; replacing with placeholder.\n"), (unsigned)busses.size(), (unsigned)bc.type);
    errorFlag = ERR_NORAM;
    busses.back() = make_unique<BusPlaceholder>(bc);
  }
  return busses.size();
}

bool BusManager::allocateHardware(uint8_t busType, const uint8_t* pins, uint8_t& driverType) {
  return PixelBusAllocator::allocateHardware(busType, pins, driverType);
}

void BusManager::setExpectedRmtChannelCount(uint8_t count) {
  PixelBusAllocator::setExpectedRmtChannelCount(count);
}

//do not call this method from system context (network callback)
void BusManager::removeAll() {
  DEBUGBUS_PRINTLN(F("Removing all."));
  //prevents crashes due to deleting busses while in use.
  while (!canAllShow()) yield();
  busses.clear();
  // Reset channel tracking for fresh allocation
  PixelBusAllocator::resetChannelTracking();
}

#ifdef ESP32_DATA_IDLE_HIGH
// #2478
// If enabled, RMT idle level is set to HIGH when off
// to prevent leakage current when using an N-channel MOSFET to toggle LED power
// since I2S outputs are known only during config of buses, lets just assume RMT is used for digital buses
// unused RMT channels should have no effect
void BusManager::esp32RMTInvertIdle() {
#if defined(CONFIG_IDF_TARGET_ESP32C5) || defined(CONFIG_IDF_TARGET_ESP32C6) || defined(CONFIG_IDF_TARGET_ESP32C61) || defined(CONFIG_IDF_TARGET_ESP32P4)
  // ESP32-C5/C6/P4 use shared RMT method - idle level inversion not supported
  return;
#else
  bool idle_out;
  unsigned rmt = 0;
  unsigned u = 0;
  for (auto &bus : busses) {
    if (bus->getLength()==0 || !bus->isDigital() || bus->is2Pin()) continue;
    if (static_cast<BusDigital*>(bus.get())->isParHw()) continue;
    if (u >= WLED_MAX_RMT_CHANNELS) return;
    //assumes that bus number to rmt channel mapping stays 1:1
    rmt_channel_t ch = static_cast<rmt_channel_t>(rmt);
    rmt_idle_level_t lvl;
    rmt_get_idle_level(ch, &idle_out, &lvl);
    if (lvl == RMT_IDLE_LEVEL_HIGH) lvl = RMT_IDLE_LEVEL_LOW;
    else if (lvl == RMT_IDLE_LEVEL_LOW) lvl = RMT_IDLE_LEVEL_HIGH;
    else continue;
    rmt_set_idle_level(ch, idle_out, lvl);
    u++;
  }
#endif
}
#endif

void BusManager::on() {
  #ifdef ESP8266
  //Fix for turning off onboard LED breaking bus
  if (PinManager::getPinOwner(LED_BUILTIN) == PinOwner::BusDigital) {
    for (auto &bus : busses) {
      uint8_t pins[2] = {255,255};
      if (bus->isDigital() && bus->getPins(pins) && bus->isOk()) {
        if (pins[0] == LED_BUILTIN || pins[1] == LED_BUILTIN) {
          BusDigital &b = static_cast<BusDigital&>(*bus);
          b.begin();
          break;
        }
      }
    }
  }
  #else
  static uint32_t nextResolve = 0;  // initial resolve is done on bus creation
  bool resolveNow = (millis() - nextResolve >= 600000); // wait at least 10 minutes between hostname resolutions (blocking call)
  for (auto &bus : busses) if (bus->isVirtual()) {
    // virtual/network bus should check for IP change if hostname is specified
    // otherwise there are no endpoints to force DNS resolution
    BusNetwork &b = static_cast<BusNetwork&>(*bus);
    if (resolveNow)
      b.resolveHostname();
  }
  if (resolveNow)
    nextResolve = millis();
  #endif
  #ifdef ESP32_DATA_IDLE_HIGH
  esp32RMTInvertIdle();
  #endif
}

void BusManager::off() {
  #ifdef ESP8266
  // turn off built-in LED if strip is turned off
  // this will break digital bus so will need to be re-initialised on On
  if (PinManager::getPinOwner(LED_BUILTIN) == PinOwner::BusDigital) {
    for (const auto &bus : busses) if (bus->isOffRefreshRequired()) return;
    pinMode(LED_BUILTIN, OUTPUT);
    digitalWrite(LED_BUILTIN, HIGH);
  }
  #endif
  #ifdef ESP32_DATA_IDLE_HIGH
  esp32RMTInvertIdle();
  #endif
  _gMilliAmpsUsed = 0; // reset, assume no LED idle current if relay is off
}

void BusManager::updateGammaUse(bool forceTableUpdate) {
  const bool useGamma = gammaCorrectCol && !(realtimeMode && arlsDisableGammaCorrection && !realtimeOverride);
  const bool changed = useGamma != applyGamma;
  applyGamma = useGamma;
  if (changed || forceTableUpdate) {
    WLEDGamma::calcGammaTable(useGamma ? gammaCorrectVal : 1.0f);
    BusManager::setBrightness16(scaledBri16(strip.getBrightness16())); // refresh all buses brightness (can be affected by gamma value)
  }
}

void BusManager::show() {
  applyABL(); // apply brightness limit, updates _gMilliAmpsUsed
  for (auto &bus : busses) {
    if (bus->getDriverType() == BUSDRV_BITBANG) bus->show(); // run bit bang buses first, they do block interrupts and cant run in parallel with other types
  }
  for (auto &bus : busses) {
    if (bus->getDriverType() != BUSDRV_BITBANG) bus->show();
  }
}

void BusManager::blank() {
  // Set all pixels to black (preserve sacrificial _skip status pixel when present)
  for (auto &bus : busses) {
    if ((bus->isDigital() && bus->skippedLeds() == 0) || bus->isHub75()) { bus->clearPixels(); continue; }
    for (uint16_t pix = 0; pix < bus->getLength(); ++pix) {
      bus->setPixelColor(pix, BLACK);
    }
  }
}

void BusManager::updateFromBuffer(const PullPixelContext &ctx) {
  for (auto &bus : busses) {
    bus->updateFromBuffer(ctx);
  }
}

void IRAM_ATTR BusManager::setPixelColor(unsigned pix, uint32_t c) {
  for (auto &bus : busses) {
    if (!bus->containsPixel(pix)) continue;
    bus->setPixelColor(pix - bus->getStart(), c);
  }
}

void BusManager::setSegmentCCT(int16_t cct, bool allowWBCorrection) {
  if (cct > 255) cct = 255;
  if (cct >= 0) {
    //if white balance correction allowed, save as kelvin value instead of 0-255
    if (allowWBCorrection) cct = 1900 + (cct << 5);
  } else cct = -1; // will use kelvin approximation from RGB
  Bus::setCCT(cct);
}

uint32_t BusManager::getPixelColor(unsigned pix) {
  for (auto &bus : busses) {
    if (!bus->containsPixel(pix)) continue;
    return bus->getPixelColor(pix - bus->getStart());
  }
  return 0;
}

void BusManager::clearPixels(size_t n) {
  // memset each bus encode buffer directly — vastly faster than N encode calls.
  // All-zero bytes encode as black for all supported LED protocols (RGB, RGBW, GRB, I2S 4-step, etc).
  for (auto &bus : busses) {
    if (bus->getStart() < n) bus->clearPixels();
  }
}

bool BusManager::canAllShow() {
  for (const auto &bus : busses) if (!bus->canShow()) return false;
  return true;
}

void BusManager::initializeABL() {
  _useABL = false; // reset
  if (_gMilliAmpsMax > 0) {
    // check global brightness limit
    for (auto &bus : busses) {
      if (bus->isDigital() && bus->getLEDCurrent() > 0) {
        _useABL = true; // at least one bus has valid LED current
        return;
      }
    }
  } else {
    // check per bus brightness limit
    unsigned numABLbuses = 0;
    for (auto &bus : busses) {
      if (bus->isDigital() && bus->getLEDCurrent() > 0 && bus->getMaxCurrent() > 0)
        numABLbuses++; // count ABL enabled buses
    }
    if (numABLbuses > 0) {
      _useABL = true; // at least one bus has ABL set
      uint32_t ESPshare = MA_FOR_ESP / numABLbuses; // share of ESP current per ABL bus
      for (auto &bus : busses) {
        if (bus->isDigital() && bus->isOk()) {
          BusDigital &busd = static_cast<BusDigital&>(*bus);
          uint32_t busLength = busd.getLength();
          uint32_t busDemand = busLength * busd.getLEDCurrent();
          uint32_t busMax    = busd.getMaxCurrent();
          if (busMax > ESPshare)  busMax -= ESPshare;
          if (busMax < busLength) busMax  = busLength; // give each LED 1mA, ABL will dim down to minimum
          if (busDemand == 0) busMax = 0; // no LED current set, disable ABL for this bus
          busd.setCurrentLimit(busMax);
        }
      }
    }
  }
}

void BusManager::applyABL() {
  if (_useABL) {
    unsigned milliAmpsSum = 0; // use temporary variable to always return a valid _gMilliAmpsUsed to UI
    unsigned totalLEDs = 0;
    for (auto &bus : busses) {
      if (bus->isDigital() && bus->isOk()) {
        BusDigital &busd = static_cast<BusDigital&>(*bus);
        busd.estimateCurrent(); // sets _milliAmpsTotal, current is estimated for all buses even if they have the limit set to 0
        if (_gMilliAmpsMax == 0)
          busd.applyBriLimit(0); // apply per bus ABL limit, updates _milliAmpsTotal if limit reached
        milliAmpsSum += busd.getUsedCurrent();
        totalLEDs += busd.getLength(); // sum total number of LEDs for global Limit
      }
    }
    // check global current limit and apply global ABL limit, total current is summed above
    if (_gMilliAmpsMax > 0) {
      uint8_t  newBri = 255;
      uint32_t globalMax = _gMilliAmpsMax > MA_FOR_ESP ? _gMilliAmpsMax - MA_FOR_ESP : 1; // subtract ESP current consumption, fully limit if too low
      if (milliAmpsSum > globalMax) { // check if global current limit is exceeded
        newBri = globalMax * 255 / milliAmpsSum + 1; // scale brightness down to stay in current limit, +1 to avoid 0 brightness
        if (newBri == 0) newBri = 1; // safety clamp
        milliAmpsSum = globalMax; // update total used current
      }

      // apply brightness limit to each bus; resets bus _colorSum and updates _totalBusBri for next frame
      for (auto &bus : busses) {
        if (bus->isDigital() && bus->isOk()) {
          BusDigital &busd = static_cast<BusDigital&>(*bus);
          busd.applyBriLimit(busd.getLEDCurrent() > 0 ? newBri : 255);
        }
      }
    }
    _gMilliAmpsUsed = milliAmpsSum;
  }
  else
    _gMilliAmpsUsed = 0; // reset, we have no current estimation without ABL
}

ColorOrderMap& BusManager::getColorOrderMap() { return _colorOrderMap; }

// PixelBusAllocator channel tracking for dynamic allocation
#ifndef ESP8266
uint8_t PixelBusAllocator::_rmtChannelsAssigned = 0; // number of RMT channels assigned during allocateHardware()
uint8_t PixelBusAllocator::_parHwChannelsAssigned = 0; // parallel output channels assigned (I2S/LCD/SPI/PARLIO depending on chip)
uint8_t PixelBusAllocator::_parHwBusType = 0;
uint8_t PixelBusAllocator::_bitBangChannelsAssigned = 0;
uint8_t PixelBusAllocator::_bitBangBusType = 0;
uint8_t PixelBusAllocator::_hardwareSPIused = 0;
#else
uint8_t PixelBusAllocator::_bitBangBusType = 0;
#endif

// Bus static member definition
int16_t Bus::_cct = -1;     // -1 means use approximateKelvinFromRGB(), 0-255 is standard, >1900 use colorBalanceFromKelvin()
int8_t  Bus::_cctBlend = 0; // -128 to +127 mapped from UI input of -100 to + 100 (percent)
uint8_t Bus::_gAWM = 255;

uint16_t BusDigital::_milliAmpsTotal = 0;

std::vector<std::unique_ptr<Bus>> BusManager::busses;
uint16_t BusManager::_gMilliAmpsUsed = 0;
uint16_t BusManager::_gMilliAmpsMax = ABL_MILLIAMPS_DEFAULT;
bool BusManager::_useABL = false;
