/*-------------------------------------------------------------------------
WLEDpixelBus — Parallel bit-bang LED output driver

written by Damian Schneider @dedehai 2026

works on all ESP32 variants and ESP8266

Uses software bit-bang timing and outputs data on all set-up pins in parallel.
Interrupts are re-enabled after each LED data is written, if the return time is too long, output is aborted
The frame is then sent again to avoid effect tearing, this is repeated a few times before giving up
If reset period is set to zero, interrupts are disabled and the sendout is blocking (flicker free but conflicts with anything that requires timed ISRs, like IR receiver)
Each bus can have individual configuration of color channels but all must share the same timing
-------------------------------------------------------------------------*/

#include "WLEDpixelBus_BitBang.h"
#if (WLED_MAX_BB_CHANNELS > 0)
#if defined(ARDUINO_ARCH_ESP32)
#include "esp_private/esp_clk.h"


#include "esp_cpu.h"
#elif defined(ESP8266)
#include <Arduino.h>
#define REG_WRITE(addr, val) GPIO_REG_WRITE(addr, val)
#define GPIO_OUT_W1TS_REG    GPIO_OUT_W1TS_ADDRESS
#define GPIO_OUT_W1TC_REG    GPIO_OUT_W1TC_ADDRESS
#endif

namespace WLEDpixelBus {
// BB state, shared among all buses
BitBangBus::BBstate* BitBangBus::_bitBangState = nullptr;

// critical section macros
#if defined(ESP8266)
    #define WLEDPB_BB_ENTERCRITICAL() os_intr_lock()
    #define WLEDPB_BB_EXITCRITICAL()  os_intr_unlock()
#else
    #define WLEDPB_BB_ENTERCRITICAL() portENTER_CRITICAL(&_bitBangState->mux)
    #define WLEDPB_BB_EXITCRITICAL()  portEXIT_CRITICAL(&_bitBangState->mux)
#endif


// getCycleCount() reads the CPU cycle counter for precise timing
#if defined(ESP8266)
  static inline uint32_t getCycleCount() {
    uint32_t ccount;
    __asm__ __volatile__("rsr %0,ccount" : "=a"(ccount));
    return ccount;
  }
  static constexpr uint32_t LATENCY_CYCLES = 17; // best values: 16 for 160MHz, 18 for 80MHz, 17 is the compromise
  static constexpr uint32_t GPIO16_LOOPTEST_CYCLES = 4;
  static constexpr uint32_t MAX_NO_INT_MS = 250u;
  static inline uint32_t getCpuMHz() { return ESP.getCpuFreqMHz(); }
#else
  static inline uint32_t getCpuMHz() { return esp_clk_cpu_freq() / 1000000u; }
#ifdef CONFIG_ESP_INT_WDT_TIMEOUT_MS
  static constexpr uint32_t MAX_NO_INT_MS = (CONFIG_ESP_INT_WDT_TIMEOUT_MS > 50) ? (CONFIG_ESP_INT_WDT_TIMEOUT_MS - 50) : 200u;
#else
  static constexpr uint32_t MAX_NO_INT_MS = 200u;
#endif

  static inline __attribute__((always_inline)) uint32_t getCycleCount() {
    return esp_cpu_get_cycle_count();
  }
#if defined(CONFIG_IDF_TARGET_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32C6) || defined(CONFIG_IDF_TARGET_ESP32H2) || defined(CONFIG_IDF_TARGET_ESP32P4)
  static constexpr uint32_t LATENCY_CYCLES = 8;
#elif defined(CONFIG_IDF_TARGET_ESP32C5)
  static constexpr uint32_t LATENCY_CYCLES = 56; // C5 has high latency from CPU to AHB bus for some reason TODO: needs investigation
#elif defined(CONFIG_IDF_TARGET_ESP32S2)
  static constexpr uint32_t LATENCY_CYCLES = 24;
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
  static constexpr uint32_t LATENCY_CYCLES = 10;
#else // ESP32 classic
  static constexpr uint32_t LATENCY_CYCLES = 12;
#endif
#endif

// Constructor / Destructor
BitBangBus::BitBangBus(int8_t pin, const LedTiming& timing, uint8_t ledType)
  : _pin(pin)
  , _timing(timing)
  , _initialized(false)
{
  _ledType = ledType;
}

BitBangBus::~BitBangBus() {
  end();
}

bool BitBangBus::begin() {
  if (_initialized) return true;

  // GPIO pin range check
#if defined(ARDUINO_ARCH_ESP32)
  if (_pin < 0 || _pin >= SOC_GPIO_PIN_COUNT || !((SOC_GPIO_VALID_OUTPUT_GPIO_MASK >> _pin) & 1ULL)) return false;
#elif defined(ESP8266)
  if (_pin < 0 || _pin > 16) return false;
  // GPIO16 can not run in parallel due to timing issues, it needs its own bus
  if (_pin == 16) {
    digitalWrite(16, _inverted ? HIGH : LOW);
    pinMode(16, OUTPUT);
    if (!allocateEncodeBuffer(_numPixels, _encoder.getBytesPerPixel())) {
      pinMode(16, INPUT);
      return false;
    }
    _initialized = true;
    return true;
  }
#endif

  if (!_bitBangState) {
    _bitBangState = (BBstate*)calloc(1, sizeof(BBstate)); // Allocate shared state struct on first channel
    if (!_bitBangState) return false;
#if defined(ARDUINO_ARCH_ESP32)
    _bitBangState->mux = portMUX_INITIALIZER_UNLOCKED; // init spinlock
#endif
  }
  if (_bitBangState->channelCount >= WLED_MAX_BB_CHANNELS) return false;

  // Configure idle level & hardware inversion before enabling GPIO output
#if defined(ARDUINO_ARCH_ESP32)
  esp_rom_gpio_pad_select_gpio(_pin); // make sure IO_MUX routes the pad to GPIO
  gpio_set_level((gpio_num_t)_pin, 0);
  esp_rom_gpio_connect_out_signal(_pin, SIG_GPIO_OUT_IDX, _inverted, false);  // route output pin, inverts signal in hardware if needed
  gpio_set_direction((gpio_num_t)_pin, GPIO_MODE_OUTPUT);
#elif defined(ESP8266)
  digitalWrite(_pin, _inverted ? HIGH : LOW);
  pinMode(_pin, OUTPUT);
#endif

  // Convert nanosecond timings to CPU cycles
#if defined(ARDUINO_ARCH_ESP32)
  const uint32_t cpuMHz = esp_clk_cpu_freq() / 1000000u;
#elif defined(ESP8266)
  const uint32_t cpuMHz = ESP.getCpuFreqMHz();
#endif

  // Subtract the while-loop test overhead (one extra iteration) to compensate for the latency between the condition passing and the actual GPIO write.
  const uint32_t lo = LATENCY_CYCLES;

  constexpr uint32_t maxHighNs = 5000u;
  constexpr uint32_t maxLowNs = 15000u;
  constexpr uint32_t maxResetUs = 10000u;
  uint32_t t0hNs = (_timing.t0h_ns > maxHighNs) ? maxHighNs : _timing.t0h_ns;
  uint32_t t1hNs = (_timing.t1h_ns > maxHighNs) ? maxHighNs : _timing.t1h_ns;
  uint32_t t0lNs = (_timing.t0l_ns > maxLowNs) ? maxLowNs : _timing.t0l_ns;
  uint32_t t1lNs = (_timing.t1l_ns > maxLowNs) ? maxLowNs : _timing.t1l_ns;
  uint32_t periodNs = (t0hNs + t0lNs >= t1hNs + t1lNs) ? (t0hNs + t0lNs) : (t1hNs + t1lNs);
  uint32_t resetUs = (_timing.reset_us > maxResetUs) ? maxResetUs : _timing.reset_us;

  uint32_t t0h    = (t0hNs * cpuMHz) / 1000u;
  uint32_t t1h    = (t1hNs * cpuMHz) / 1000u;
  t0h             = (t0h > lo) ? t0h - lo : 0u;
  t1h             = (t1h > lo) ? t1h - lo : 0u;
  uint32_t period = (periodNs * cpuMHz) / 1000u;
  period          = (period > lo) ? period - lo : 0u;
 // max time allowed before we assume a latch, use a quarter of the reset period.
 // Note: there are strips that latch after just ~10us maybe even less, users can customize this period and set it to 10us if there are issues.
  //      if the reset period is set to 0, interrupts are disabled
  uint32_t latch_us = resetUs >> 2;
  if (latch_us < 10) latch_us = 10; // note: below 10us the output will starve due to short interrupts
  const uint32_t latchCycles = latch_us * cpuMHz;

  // Register in the shared static table
  const uint8_t idx  = _bitBangState->channelCount;
  _bitBangState->pins[idx]        = _pin;
#ifdef ESP_HAS_HIGH_GPIO_BANK
  if (_pin >= 32) _bitBangState->allMaskHigh |= (1u << (_pin - 32));
  else            _bitBangState->allMask     |= (1u << _pin);
#else
  _bitBangState->allMask         |= (1u << _pin);
#endif
#if defined(ESP8266)
  if (_inverted) _bitBangState->invertMask |= (1u << _pin);
#endif
  _bitBangState->channelCount++;

  // Allocate the per-pixel encode buffer (via PixelBus helper)
  if (!allocateEncodeBuffer(_numPixels, _encoder.getBytesPerPixel())) {
    _bitBangState->channelCount--;
#ifdef ESP_HAS_HIGH_GPIO_BANK
    if (_pin >= 32) _bitBangState->allMaskHigh &= ~(1u << (_pin - 32));
    else            _bitBangState->allMask     &= ~(1u << _pin);
#else
    _bitBangState->allMask &= ~(1u << _pin);
#endif
#if defined(ESP8266)
    _bitBangState->invertMask &= ~(1u << _pin);
#elif defined(ARDUINO_ARCH_ESP32)
    gpio_reset_pin((gpio_num_t)_pin);
#endif
    return false;
  }

  // Publish per-channel data pointers into the shared static arrays.
  _bitBangState->encodeBuffer[idx] = _encodeBuffer;
  _bitBangState->encodeBufferSize[idx] = _encodeBufferSize;
  // The first successfully initialized channel sets the timing for all channels.
  if (idx == 0) {
    _bitBangState->t0h = t0h;
    _bitBangState->t1h = t1h;
    _bitBangState->period = period;
    _bitBangState->latchCycles = latchCycles;
    _bitBangState->allowInterrupts = _timing.reset_us > 0;
  }

  _initialized = true;
  return true;
}

void BitBangBus::end() {
#if defined(ESP8266)
  if (_pin == 16) {
    if (_initialized) pinMode(16, INPUT);
    _initialized = false;
    releaseEncodeBuffer();
    return;
  }
#endif
  if (_initialized) {
    // Find our slot by scanning _bitBangState->pins (no stored index needed).
    uint8_t slot = _bitBangState->channelCount; // sentinel: not found
    for (uint8_t i = 0; i < _bitBangState->channelCount; i++) {
      if (_bitBangState->pins[i] == _pin) { slot = i; break; }
    }
    if (slot < _bitBangState->channelCount) {
      // Shift remaining entries down to fill the gap.
      for (uint8_t i = slot; i + 1 < _bitBangState->channelCount; i++) {
        _bitBangState->pins[i] = _bitBangState->pins[i + 1];
        _bitBangState->encodeBuffer[i] = _bitBangState->encodeBuffer[i + 1];
        _bitBangState->encodeBufferSize[i] = _bitBangState->encodeBufferSize[i + 1];
      }
      _bitBangState->channelCount--;
      _bitBangState->allMask = 0;
#if defined(ESP8266)
      _bitBangState->invertMask &= ~(1u << _pin);
#endif
#ifdef ESP_HAS_HIGH_GPIO_BANK
      _bitBangState->allMaskHigh = 0;
      for (uint8_t i = 0; i < _bitBangState->channelCount; i++) {
        if (_bitBangState->pins[i] >= 32) _bitBangState->allMaskHigh |= (1u << (_bitBangState->pins[i] - 32));
        else                  _bitBangState->allMask     |= (1u << _bitBangState->pins[i]);
      }
#else
      for (uint8_t i = 0; i < _bitBangState->channelCount; i++) _bitBangState->allMask |= (1u << _bitBangState->pins[i]);
#endif
      _bitBangState->stagedCount = 0;
    }
#if defined(ARDUINO_ARCH_ESP32)
    if (_pin >= 0) gpio_reset_pin((gpio_num_t)_pin); // reset all pin settings, including inversion
#elif defined(ESP8266)
    if (_pin >= 0) pinMode(_pin, INPUT);
#endif
  }
  _initialized = false;

  // Release the encode buffer via base class helper.
  releaseEncodeBuffer();

  // If no channels left, free the shared state struct
  if (_bitBangState && _bitBangState->channelCount == 0) {
    free(_bitBangState);
    _bitBangState = nullptr;
  }
}

#if defined(ESP8266)
// Sequential single-pin bit-bang for ESP8266 GPIO16 (RTC_GPIO_OUT / GP16O).
// GPIO16 sits in the slow RTC clock domain (~260 ns per write), so it can't be mixed into a parallel bus with other pins
static bool IRAM_ATTR __attribute__((noinline)) outputGpio16(
    const uint8_t* ptr, size_t len, uint32_t t0h, uint32_t t1h, uint32_t period,
    uint32_t latchCycles, bool allowInterrupts, bool inverted) {
  if (!ptr || len == 0) return true;
  const uint8_t* const end = ptr + len;
  uint8_t subpix = *ptr++;
  uint8_t mask = 0x80u;
  uint8_t byteCount = 0;

  WLEDPB_BB_ENTERCRITICAL();
  uint32_t clearVal = READ_PERI_REG(RTC_GPIO_OUT) & ~1u; // read current value and clear bit 0
  uint32_t setVal   = clearVal | 1u;
  if (inverted) {
    uint32_t tmp = setVal;
    setVal = clearVal; // swap if inverted
    clearVal = tmp;
  }
  uint32_t cyclesStart = getCycleCount() - period;

  for (;;) {
    const uint32_t cyclesBit = (subpix & mask) ? t1h : t0h;
    while ((getCycleCount() - cyclesStart) < period) {}
    WRITE_PERI_REG(RTC_GPIO_OUT, setVal);
    cyclesStart = getCycleCount();
    while ((getCycleCount() - cyclesStart) < cyclesBit) {}
    WRITE_PERI_REG(RTC_GPIO_OUT, clearVal);

    mask >>= 1;
    if (mask == 0) {
      if (ptr >= end) break;
      mask = 0x80u;
      subpix = *ptr++;
      if (allowInterrupts && (++byteCount == 3u)) {
        byteCount = 0;
        const uint32_t idleStart = getCycleCount();
        WLEDPB_BB_EXITCRITICAL();
        WLEDPB_BB_ENTERCRITICAL();
        if ((getCycleCount() - idleStart) > latchCycles) {
          WLEDPB_BB_EXITCRITICAL();
          return false;
        }
      }
    }
  }
  WLEDPB_BB_EXITCRITICAL();
  return true;
}
#endif
// AI: end

// show() stages this channel's data.  When the last channel stages, run outputParallel()
bool BitBangBus::show() {
  if (!_initialized || !_encodeBuffer) return false;

#if defined(ESP8266)
  if (_pin == 16) {
    const uint32_t cpuMHz = ESP.getCpuFreqMHz();
      // Subtract the while-loop test overhead (one extra iteration) to compensate for the latency between the condition passing and the actual GPIO write.
    const uint32_t lo = GPIO16_LOOPTEST_CYCLES;

    constexpr uint32_t maxHighNs = 5000u;
    constexpr uint32_t maxLowNs = 15000u;
    constexpr uint32_t maxResetUs = 10000u;
    uint32_t t0hNs = (_timing.t0h_ns > maxHighNs) ? maxHighNs : _timing.t0h_ns;
    uint32_t t1hNs = (_timing.t1h_ns > maxHighNs) ? maxHighNs : _timing.t1h_ns;
    uint32_t t0lNs = (_timing.t0l_ns > maxLowNs) ? maxLowNs : _timing.t0l_ns;
    uint32_t t1lNs = (_timing.t1l_ns > maxLowNs) ? maxLowNs : _timing.t1l_ns;
    uint32_t periodNs = (t0hNs + t0lNs >= t1hNs + t1lNs) ? (t0hNs + t0lNs) : (t1hNs + t1lNs);
    uint32_t resetUs = (_timing.reset_us > maxResetUs) ? maxResetUs : _timing.reset_us;

    uint32_t t0h    = (t0hNs * cpuMHz) / 1000u;
    uint32_t t1h    = (t1hNs * cpuMHz) / 1000u;
    t0h             = (t0h > lo) ? t0h - lo : 0u;
    t1h             = (t1h > lo) ? t1h - lo : 0u;
    uint32_t period = (periodNs * cpuMHz) / 1000u;
    period          = (period > lo) ? period - lo : 0u;
    uint32_t latch_us = resetUs >> 2;
    if (latch_us < 10) latch_us = 10;
    const uint32_t latchCycles = latch_us * cpuMHz;
    // Guard against WDT timeout when reset_us == 0 disables interrupts for the entire frame
    bool allowInterrupts = (_timing.reset_us > 0) || (((uint64_t)_encodeBufferSize * 8u * periodNs / 1000000u) > MAX_NO_INT_MS);
    for (uint8_t retry = 0; retry < 3; ++retry) {
      ESP.wdtFeed();
      if (outputGpio16(_encodeBuffer, _encodeBufferSize, t0h, t1h, period, latchCycles, allowInterrupts, _inverted)) return true;
      const uint32_t resetStart = getCycleCount();
      while ((getCycleCount() - resetStart) < (latchCycles << 2)) yield();
    }
    return false;
  }
#endif

  _bitBangState->stagedCount++;
  if (_bitBangState->stagedCount < _bitBangState->channelCount) {
    return true;  // not all channels have been staged, we need all of them triggered before sending
  }

  _bitBangState->stagedCount = 0;   // reset for next frame
  // Guard against WDT timeout when reset_us == 0 disables interrupts for the entire frame
  if (!_bitBangState->allowInterrupts) {
    size_t maxBytes = 0;
    for (uint8_t ch = 0; ch < _bitBangState->channelCount; ++ch) {
      if (_bitBangState->encodeBufferSize[ch] > maxBytes) maxBytes = _bitBangState->encodeBufferSize[ch];
    }
    uint32_t bitCycles = ((_bitBangState->period > _bitBangState->t1h) ? _bitBangState->period : _bitBangState->t1h) + LATENCY_CYCLES;
    uint64_t frameCycles = (uint64_t)maxBytes * 8u * bitCycles;
    if (frameCycles > (uint64_t)MAX_NO_INT_MS * getCpuMHz() * 1000ULL) _bitBangState->allowInterrupts = true;
  }
  for (uint8_t retry = 0; retry < 3; ++retry) {
#if defined(ESP8266)
    ESP.wdtFeed();
#endif
    if (outputParallel()) return true;
    // Let every strip latch the partial frame before restarting from pixel zero.
    const uint32_t resetStart = getCycleCount();
    while ((getCycleCount() - resetStart) < (_bitBangState->latchCycles << 2)) yield();
  }
  return false;
}

// resetChannelTracking() — called by PixelBusAllocator::resetChannelTracking()
void BitBangBus::resetChannelTracking() {
  if (_bitBangState) {
    memset(_bitBangState, 0, sizeof(BBstate));
#if defined(ARDUINO_ARCH_ESP32)
    _bitBangState->mux = portMUX_INITIALIZER_UNLOCKED;
#endif
  }
}

// outputParallel() is the hot path and MUST remain in IRAM. Completed channels emit zero bits.
// ISRs are enabled after every LED, an over-long gap aborts the frame (and retries)
// ---------------------------------------------------------------------------
bool IRAM_ATTR __attribute__((noinline)) BitBangBus::outputParallel() {
  if (!_bitBangState || _bitBangState->channelCount == 0) return true;
  const uint32_t t0h = _bitBangState->t0h;
  const uint32_t t1h = _bitBangState->t1h;
  const uint32_t period = _bitBangState->period;
  const uint32_t latchCycles = _bitBangState->latchCycles;
  static constexpr uint8_t maxBbCh = WLED_MAX_BB_CHANNELS;
  const uint8_t nCh = _bitBangState->channelCount;
  const bool allowInterrupts = _bitBangState->allowInterrupts;
#ifdef ESP_HAS_HIGH_GPIO_BANK
  const uint32_t setOutputMaskLow = _bitBangState->allMask;
  const uint32_t setOutputMaskHigh = _bitBangState->allMaskHigh;
#else
  const uint32_t setOutputMask = _bitBangState->allMask;
#if defined(ESP8266)
  const uint32_t invertMask = _bitBangState->invertMask;
  const uint32_t startHighMask = setOutputMask & ~invertMask;
  const uint32_t startLowMask  = setOutputMask & invertMask;
#endif
#endif

  // Cache channel pointers, sizes, and pin masks locally (avoid VLAs and hot-loop pointer chasing)
  size_t maxBytes = 0;
  const uint8_t* chanPtr[maxBbCh];
  size_t chanLen[maxBbCh];
  uint8_t curByte[maxBbCh];
  uint32_t chanPinMask[maxBbCh];
#ifdef ESP_HAS_HIGH_GPIO_BANK
  uint32_t chanPinMaskHigh[maxBbCh];
#endif
  for (uint8_t ch = 0; ch < nCh; ++ch) {
    chanPtr[ch] = _bitBangState->encodeBuffer[ch];
    chanLen[ch] = _bitBangState->encodeBufferSize[ch];
    curByte[ch] = 0;
    if (chanLen[ch] > maxBytes) maxBytes = chanLen[ch];
#ifdef ESP_HAS_HIGH_GPIO_BANK
    if (_bitBangState->pins[ch] >= 32) {
      chanPinMask[ch] = 0;
      chanPinMaskHigh[ch] = 1u << (_bitBangState->pins[ch] - 32);
    } else {
      chanPinMask[ch] = 1u << _bitBangState->pins[ch];
      chanPinMaskHigh[ch] = 0;
    }
#else
    chanPinMask[ch] = 1u << _bitBangState->pins[ch];
#endif
  }
  if (maxBytes == 0) return true;
  const uint32_t totalBits = maxBytes * 8u;
  uint32_t cyclesStart = getCycleCount() - period;
  WLEDPB_BB_ENTERCRITICAL();

  for (uint32_t bitIndex = 0; bitIndex < totalBits; ++bitIndex) {
    if ((bitIndex & 7u) == 0) {
      const size_t byteIndex = bitIndex >> 3;
      for (uint8_t ch = 0; ch < nCh; ++ch) {
        curByte[ch] = (byteIndex < chanLen[ch]) ? chanPtr[ch][byteIndex] : 0;
      }
    }
#ifdef ESP_HAS_HIGH_GPIO_BANK
    uint32_t zeroMaskLow = 0, zeroMaskHigh = 0;
    for (uint8_t ch = 0; ch < nCh; ++ch) {
      if (!(curByte[ch] & 0x80u)) {
        zeroMaskLow |= chanPinMask[ch];
        zeroMaskHigh |= chanPinMaskHigh[ch];
      }
      curByte[ch] <<= 1;
    }
#else
    uint32_t zeroMask = 0;
    for (uint8_t ch = 0; ch < nCh; ++ch) {
      if (!(curByte[ch] & 0x80u)) {
        zeroMask |= chanPinMask[ch];
      }
      curByte[ch] <<= 1;
    }
#endif

    while ((getCycleCount() - cyclesStart) < period) {}
#ifdef ESP_HAS_HIGH_GPIO_BANK
    REG_WRITE(GPIO_OUT_W1TS_REG, setOutputMaskLow);
    REG_WRITE(GPIO_OUT1_W1TS_REG, setOutputMaskHigh);
#elif defined(ESP8266)
    REG_WRITE(GPIO_OUT_W1TS_REG, startHighMask);
    REG_WRITE(GPIO_OUT_W1TC_REG, startLowMask);
#else
    REG_WRITE(GPIO_OUT_W1TS_REG, setOutputMask);
#endif
    cyclesStart = getCycleCount();
    while ((getCycleCount() - cyclesStart) < t0h) {}
#ifdef ESP_HAS_HIGH_GPIO_BANK
    REG_WRITE(GPIO_OUT_W1TC_REG, zeroMaskLow);
    REG_WRITE(GPIO_OUT1_W1TC_REG, zeroMaskHigh);
#elif defined(ESP8266)
    const uint32_t clearZeroMask = zeroMask & ~invertMask;
    const uint32_t setZeroMask   = zeroMask & invertMask;
    REG_WRITE(GPIO_OUT_W1TC_REG, clearZeroMask);
    REG_WRITE(GPIO_OUT_W1TS_REG, setZeroMask);
#else
    REG_WRITE(GPIO_OUT_W1TC_REG, zeroMask);
#endif
    while ((getCycleCount() - cyclesStart) < t1h) {}
#ifdef ESP_HAS_HIGH_GPIO_BANK
    REG_WRITE(GPIO_OUT_W1TC_REG, setOutputMaskLow);
    REG_WRITE(GPIO_OUT1_W1TC_REG, setOutputMaskHigh);
#elif defined(ESP8266)
    REG_WRITE(GPIO_OUT_W1TC_REG, startHighMask);
    REG_WRITE(GPIO_OUT_W1TS_REG, startLowMask);
#else
    REG_WRITE(GPIO_OUT_W1TC_REG, setOutputMask);
#endif

    if (allowInterrupts && ((bitIndex + 1) % 24u == 0)) {
      const uint32_t idleStart = getCycleCount();
      WLEDPB_BB_EXITCRITICAL();
      WLEDPB_BB_ENTERCRITICAL();
      if ((getCycleCount() - idleStart) > latchCycles) {
        WLEDPB_BB_EXITCRITICAL();
        return false;
      }
    }
  }
  WLEDPB_BB_EXITCRITICAL();
  return true;
}
} // namespace WLEDpixelBus
#endif // WLED_MAX_BB_CHANNELS > 0