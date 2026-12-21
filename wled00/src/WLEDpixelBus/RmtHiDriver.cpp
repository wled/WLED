/*-------------------------------------------------------------------------
WLEDpixelBus - high priority RMT interrupts for ESP32
by @willmmiles, 2026
IDF V5 support: rmt_ll compatibility layer, no legacy driver dependency
-------------------------------------------------------------------------*/

#include <Arduino.h>
#include "RmtHIDriver.h"
#include "WLEDpixelBus_Powerline.h"

#if defined(WLEDPB_USE_RMTHI)

#include <algorithm>
#include "soc/soc.h"
#include "soc/rmt_reg.h"
#include "esp_idf_version.h"

#ifdef __riscv
#include "riscv/interrupt.h"
#endif

// ---- IDF V5 compatibility layer ----
// The legacy RMT driver (driver/rmt.h) is deprecated on IDF5; the few legacy types, constants and rmt_ll helpers this driver relies on are re-declared here
#include "soc/rmt_struct.h"
#include "hal/rmt_ll.h"
#include "hal/rmt_types.h"
#include "esp_intr_alloc.h"

#define RMT_CHANNEL_MAX  SOC_RMT_CHANNELS_PER_GROUP
#define RMT_MEM_ITEM_NUM SOC_RMT_MEM_WORDS_PER_CHANNEL

typedef rmt_symbol_word_t rmt_item32_t; // same 32-bit layout as the legacy rmt_item32_t

// RMTMEM: the channel memory view struct moved to the private RMT driver headers in IDF5, but the symbol is still provided by the linker (<target>.peripherals.ld).
extern "C" volatile rmt_item32_t RMTMEM[RMT_CHANNEL_MAX * RMT_MEM_ITEM_NUM];

#define RMTMEM_WORD(chan, idx) RMTMEM[(chan) * RMT_MEM_ITEM_NUM + (idx)]

// the per-event interrupt helpers were removed in IDF5, map them to the generic mask-based functions
static inline void rmt_ll_enable_tx_end_interrupt(rmt_dev_t *dev, uint32_t channel, bool enable)   { rmt_ll_enable_interrupt(dev, RMT_LL_EVENT_TX_DONE(channel), enable); }
static inline void rmt_ll_enable_tx_err_interrupt(rmt_dev_t *dev, uint32_t channel, bool enable)   { rmt_ll_enable_interrupt(dev, RMT_LL_EVENT_TX_ERROR(channel), enable); }
static inline void rmt_ll_enable_tx_thres_interrupt(rmt_dev_t *dev, uint32_t channel, bool enable) { rmt_ll_enable_interrupt(dev, RMT_LL_EVENT_TX_THRES(channel), enable); }
static inline void rmt_ll_clear_tx_end_interrupt(rmt_dev_t *dev, uint32_t channel)   { rmt_ll_clear_interrupt_status(dev, RMT_LL_EVENT_TX_DONE(channel)); }
static inline void rmt_ll_clear_tx_err_interrupt(rmt_dev_t *dev, uint32_t channel)   { rmt_ll_clear_interrupt_status(dev, RMT_LL_EVENT_TX_ERROR(channel)); }
static inline void rmt_ll_clear_tx_thres_interrupt(rmt_dev_t *dev, uint32_t channel) { rmt_ll_clear_interrupt_status(dev, RMT_LL_EVENT_TX_THRES(channel)); }

// renamed in IDF5
static inline void rmt_ll_tx_enable_pingpong(rmt_dev_t *dev, uint32_t channel, bool enable) { rmt_ll_tx_enable_wrap(dev, channel, enable); }

// rmt_ll_tx_stop() is missing in the esp32 (classic) IDF5 hal
#if defined(CONFIG_IDF_TARGET_ESP32)
static inline void rmt_ll_tx_stop(rmt_dev_t *dev, uint32_t channel)
{
  RMTMEM_WORD(channel, 0).val = 0; // append end marker, stops the transmitter
  dev->conf_ch[channel].conf1.tx_start = 0;
  dev->conf_ch[channel].conf1.mem_rd_rst = 1;
  dev->conf_ch[channel].conf1.mem_rd_rst = 0;
}
#endif

// channel status word: holds the RMT_STATE_CHx transmitter state field (see soc/rmt_reg.h)
__attribute__((always_inline))
static inline uint32_t rmt_ll_tx_get_channel_status(rmt_dev_t *dev, uint32_t channel) {
#if defined(CONFIG_IDF_TARGET_ESP32)
  return dev->status_ch[channel];
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
  return dev->tx_status[channel].state;
#elif defined(CONFIG_IDF_TARGET_ESP32C5) || defined(CONFIG_IDF_TARGET_ESP32C6) || defined(CONFIG_IDF_TARGET_ESP32H2)
  // C5, C6 and H2 share the same RMT register layout; only the state field may be returned here
  // (the RISC-V _RmtStatusIsTransmitting() tests status != 0, and chnstatus.val also contains
  // the memory address counters, which stay non-zero when idle)
  return dev->chnstatus[channel].state_chn;
#else // S2/S3: the state field lives in the chnstatus register
  return dev->chnstatus[channel].val;
#endif
}


// *********************************
// Select method for binding interrupt
//
// - If the Bluetooth driver has registered a high-level interrupt, piggyback on that API
// - If we're on a modern core, allocate the interrupt with the API (old cores are bugged)
// - Otherwise use the low-level hardware API to manually bind the interrupt


#if defined(CONFIG_BTDM_CTRL_HLI) && !defined(__riscv)
// Espressif's bluetooth driver offers a helpful sharing layer; bring in the interrupt management calls
#include "esp_cpu.h"      // esp_cpu_get_core_id()
#include "rom/ets_sys.h"  // intr_matrix_set()
extern "C" esp_err_t hli_intr_register(intr_handler_t handler, void* arg, uint32_t intr_reg, uint32_t intr_mask);

#else /* !CONFIG_BTDM_CTRL_HLI*/

// Declare the our high-priority ISR handler
extern "C" void ld_include_hli_vectors_rmt();   // an object with an address, but no space

#if defined(CONFIG_IDF_TARGET_ESP32S2) || defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32C5) || defined(CONFIG_IDF_TARGET_ESP32C6) || defined(CONFIG_IDF_TARGET_ESP32H2)
#include "soc/periph_defs.h"
#endif

// Select level flag
#if defined(__riscv)
// RISCV chips don't block interrupts while scheduling; all we need to do is be higher than the WiFi ISR
#define INT_LEVEL_FLAG ESP_INTR_FLAG_LEVEL3 // on RISC-V, higher-level interrupts are not RTOS-safe  TODO: may need revisiting
#elif defined(CONFIG_ESP_SYSTEM_CHECK_INT_LEVEL_5)
#define INT_LEVEL_FLAG ESP_INTR_FLAG_LEVEL4
#else
#define INT_LEVEL_FLAG ESP_INTR_FLAG_LEVEL5
#endif

#define NEOESP32_RMT_CAN_USE_INTR_ALLOC

#ifndef __XTENSA__
#define HI_IRQ_HANDLER NeoEsp32RmtMethodISR
#define HI_IRQ_HANDLER_ARG nullptr
#endif
#endif  /* CONFIG_BTDM_CTRL_HLI */


// RMT driver implementation
struct NeoEsp32RmtHIChannelState {
  uint32_t rmtBit0, rmtBit1;
  uint32_t resetDuration;

  const byte* txDataStart;    // data array
  const byte* txDataEnd;      // one past end
  const byte* txDataCurrent;  // current location
  size_t rmtOffset;
  size_t batchSize;           // memory blocks assigned
  // powerline mode (plMode), see RmtFillPowerline()
  uint32_t rmtMarker, rmtSync;  // RMT item words for the packet marker and the stretched frame-sync start bit
  uint32_t plLo, plHi;          // bits of the packet being sent (WLEDpixelBus::Powerline::packetBits)
  uint16_t plNumPixels;         // LEDs (packets) per frame
  uint8_t  plBytesPerPixel;     // stride of the source buffer
  bool     plMode;              // true: expand RGB bytes to powerline packets instead of sending a plain bit stream
  uint16_t plPixel;             // packet being sent
  uint8_t  plSlot;              // item within the packet: 0 = marker, 1..35 = bits
};

// Global variables
#if defined(NEOESP32_RMT_CAN_USE_INTR_ALLOC)
static intr_handle_t isrHandle = nullptr;
#endif

static NeoEsp32RmtHIChannelState** driverState = nullptr;

// Fill the RMT buffer memory
// This is implemented using many arguments instead of passing the structure object to ensure we do only one lookup
// All the arguments are passed in registers, so they don't need to be looked up again
static void IRAM_ATTR RmtFillBuffer(uint8_t channel, const byte** src_ptr, const byte* end, uint32_t bit0, uint32_t bit1, size_t* offset_ptr, size_t reserve, size_t batchSize) {
  // We assume that (rmtToWrite % 8) == 0
  size_t rmtToWrite = batchSize - reserve;
  rmt_item32_t* dest = (rmt_item32_t*) &RMTMEM_WORD(channel, *offset_ptr + reserve); // write directly in to RMT memory
  const byte* psrc = *src_ptr;

  *offset_ptr ^= batchSize;

  if (psrc != end) {
    while (rmtToWrite > 0) {
      uint8_t data = *psrc;
      // unrolled loop for speed: do not depend on compiler to do it for us
      dest[0].val = (data & 0x80) ? bit1 : bit0;
      dest[1].val = (data & 0x40) ? bit1 : bit0;
      dest[2].val = (data & 0x20) ? bit1 : bit0;
      dest[3].val = (data & 0x10) ? bit1 : bit0;
      dest[4].val = (data & 0x08) ? bit1 : bit0;
      dest[5].val = (data & 0x04) ? bit1 : bit0;
      dest[6].val = (data & 0x02) ? bit1 : bit0;
      dest[7].val = (data & 0x01) ? bit1 : bit0;
      dest += 8; // Advance destination pointer by 8 items at once
      rmtToWrite -= 8;
      psrc++;
      if (psrc == end) {
        break;
      }
    }

    *src_ptr = psrc;
  }

  if (rmtToWrite > 0) {
    // Add end event (zero durations = EOF marker); the output keeps the level of bit0's second phase (low)
    rmt_item32_t bit0Word;
    bit0Word.val = bit0;
    rmt_item32_t endMark = {};
    endMark.duration0 = 0;
    endMark.level0 = bit0Word.level1;
    endMark.duration1 = 0;
    endMark.level1 = bit0Word.level1;
    *dest = endMark;
  }
}

// AI: below section was generated by an AI
// Fill the RMT buffer for the powerline protocol: expands 3 source bytes (R, G, B) per LED into a packet of
// 36 items (marker + 35 bits) while the items are written, so no per-frame item buffer is needed.
// The packet is not aligned to the buffer half size, so the position (plPixel, plSlot) is kept between calls.
// Only integer 32-bit operations are used: this runs in the high-priority ISR with the flash cache possibly off.
static void IRAM_ATTR RmtFillPowerline(uint8_t channel, NeoEsp32RmtHIChannelState& s, size_t reserve) {
  using namespace WLEDpixelBus::Powerline;
  size_t toWrite = s.batchSize - reserve;
  rmt_item32_t* dest = (rmt_item32_t*) &RMTMEM_WORD(channel, s.rmtOffset + reserve);
  s.rmtOffset ^= s.batchSize;

  uint32_t pixel = s.plPixel;
  uint32_t slot = s.plSlot;
  const uint32_t numPixels = s.plNumPixels;
  while (toWrite > 0 && pixel < numPixels) {
    if (slot == 0) {
      packetBits(pixel + 1, s.txDataStart + pixel * s.plBytesPerPixel, s.plLo, s.plHi);
      dest->val = s.rmtMarker;
    } else if (slot == 1 && pixel == 0) {
      dest->val = s.rmtSync; // first start bit (always a 1) of the frame is stretched
    } else {
      dest->val = packetBit(s.plLo, s.plHi, slot - 1) ? s.rmtBit1 : s.rmtBit0;
    }
    dest++;
    toWrite--;
    if (++slot == ITEMS_PER_PACKET) { slot = 0; pixel++; }
  }
  s.plPixel = pixel;
  s.plSlot = slot;

  if (toWrite > 0) { // frame done: end marker, the output keeps the low level of bit0's second phase
    rmt_item32_t bit0Word;
    bit0Word.val = s.rmtBit0;
    rmt_item32_t endMark = {};
    endMark.level0 = bit0Word.level1;
    endMark.level1 = bit0Word.level1;
    *dest = endMark;
  }
}
// AI: end

static inline void IRAM_ATTR RmtFill(uint8_t channel, NeoEsp32RmtHIChannelState& state, size_t reserve) {
  if (state.plMode) RmtFillPowerline(channel, state, reserve);
  else RmtFillBuffer(channel, &state.txDataCurrent, state.txDataEnd, state.rmtBit0, state.rmtBit1, &state.rmtOffset, reserve, state.batchSize);
}

static void IRAM_ATTR RmtStartWrite(uint8_t channel, NeoEsp32RmtHIChannelState& state) {

  // Reset context state
  state.rmtOffset = 0;

  // Fill the first part of the buffer with a reset event
  // FUTURE: we could do timing analysis with the last interrupt on this channel
  // Use 8 words to stay aligned with the buffer fill logic

  rmt_item32_t bit0Word;
  bit0Word.val = state.rmtBit0;
  rmt_item32_t fill = {};
  fill.duration0 = 100;
  fill.level0 = bit0Word.level1;
  fill.duration1 = 100;
  fill.level1 = bit0Word.level1;
  rmt_item32_t* dest = (rmt_item32_t*) &RMTMEM_WORD(channel, 0);
  for (auto i = 0; i < 7; ++i) dest[i] = fill;
  fill.duration1 = state.resetDuration > 1400 ? (state.resetDuration - 1400) : 100;
  dest[7] = fill;

  // Fill the remaining buffer with real data
  state.plPixel = 0;
  state.plSlot = 0;
  RmtFill(channel, state, 8);
  RmtFill(channel, state, 0);

  // Start operation
  rmt_ll_clear_tx_thres_interrupt(&RMT, channel);
  #if defined(CONFIG_IDF_TARGET_ESP32C5)
  RMT.chnconf0[channel].tx_stop_chn = 0; // C5: tx_stop_chn has been observed to remain asserted after  rmt_ll_tx_stop(), preventing subsequent transmissions.
  #endif
  rmt_ll_tx_reset_pointer(&RMT, channel);
  rmt_ll_tx_start(&RMT, channel);

}

extern "C" void IRAM_ATTR NeoEsp32RmtMethodISR(void *arg) {
  // Tx threshold interrupt
  uint32_t status = rmt_ll_get_tx_thres_interrupt_status(&RMT);
  while (status) {
    uint8_t channel = __builtin_ffs(status) - 1;
    if (driverState[channel]) {
      // Normal case
      NeoEsp32RmtHIChannelState& state = *driverState[channel];
      RmtFill(channel, state, 0);
    } else {
      // Danger - another driver got invoked?
      rmt_ll_tx_stop(&RMT, channel);
    }
    rmt_ll_clear_tx_thres_interrupt(&RMT, channel);
    status = rmt_ll_get_tx_thres_interrupt_status(&RMT);
  }
};

// Wrapper around the register analysis defines
// For all currently supported chips, this is constant for all channels; but this is not true of *all* ESP32
static inline bool _RmtStatusIsTransmitting(uint8_t channel, uint32_t status) {
#if defined(__riscv)
  return status != 0;
#else
  uint32_t v;
  switch(channel) {
#ifdef RMT_STATE_CH0
    case 0: v = (status >> RMT_STATE_CH0_S) & RMT_STATE_CH0_V; break;
#endif
#ifdef RMT_STATE_CH1
    case 1: v = (status >> RMT_STATE_CH1_S) & RMT_STATE_CH1_V; break;
#endif
#ifdef RMT_STATE_CH2
    case 2: v = (status >> RMT_STATE_CH2_S) & RMT_STATE_CH2_V; break;
#endif
#ifdef RMT_STATE_CH3
    case 3: v = (status >> RMT_STATE_CH3_S) & RMT_STATE_CH3_V; break;
#endif
#ifdef RMT_STATE_CH4
    case 4: v = (status >> RMT_STATE_CH4_S) & RMT_STATE_CH4_V; break;
#endif
#ifdef RMT_STATE_CH5
    case 5: v = (status >> RMT_STATE_CH5_S) & RMT_STATE_CH5_V; break;
#endif
#ifdef RMT_STATE_CH6
    case 6: v = (status >> RMT_STATE_CH6_S) & RMT_STATE_CH6_V; break;
#endif
#ifdef RMT_STATE_CH7
    case 7: v = (status >> RMT_STATE_CH7_S) & RMT_STATE_CH7_V; break;
#endif
    default: v = 0;
  }

  return v != 0;
#endif
}


esp_err_t RmtHiDriver::Install(uint8_t channel, uint32_t rmtBit0, uint32_t rmtBit1, uint32_t reset, uint8_t blocksToUse) {
  // Validate channel number
  if (channel >= RMT_CHANNEL_MAX) {
  return ESP_ERR_INVALID_ARG;
  }

  esp_err_t err = ESP_OK;
  if (!driverState) {
  // First time init
  driverState = reinterpret_cast<NeoEsp32RmtHIChannelState**>(heap_caps_calloc(RMT_CHANNEL_MAX, sizeof(NeoEsp32RmtHIChannelState*), MALLOC_CAP_INTERNAL));
  if (!driverState) return ESP_ERR_NO_MEM;
  // Ensure all interrupts are cleared before binding
  RMT.int_ena.val = 0;
  RMT.int_clr.val = 0xFFFFFFFF;

  // Bind interrupt handler
#if defined(CONFIG_BTDM_CTRL_HLI)
  // Bluetooth driver has taken the empty high-priority interrupt.  Fortunately, it allows us to
  // hook up another handler.
  err = hli_intr_register(NeoEsp32RmtMethodISR, nullptr, (uintptr_t) &RMT.int_st, 0xFF000000);
  // 25 is the magic number of the bluetooth ISR on ESP32 - see soc/soc.h.
  intr_matrix_set(esp_cpu_get_core_id(), ETS_RMT_INTR_SOURCE, 25);
  ESP_INTR_ENABLE(25);
#else
  // Use the platform code to allocate the interrupt
#if defined(__XTENSA__)
  // IDF5 requires handler and arg to be NULL for high level (assembly vectored) interrupts;
  // reference the bridge's guard symbol so the linker keeps the .S file
  static volatile const void*  __attribute__((used)) pleaseLinkAssembly = (void*) ld_include_hli_vectors_rmt;
  err = esp_intr_alloc(ETS_RMT_INTR_SOURCE, INT_LEVEL_FLAG | ESP_INTR_FLAG_IRAM, nullptr, nullptr, &isrHandle);
#else
  err = esp_intr_alloc(ETS_RMT_INTR_SOURCE, INT_LEVEL_FLAG | ESP_INTR_FLAG_IRAM, HI_IRQ_HANDLER, (void*) HI_IRQ_HANDLER_ARG, &isrHandle);
#endif
#endif

  if (err != ESP_OK) {
    heap_caps_free(driverState);
    driverState = nullptr;
    return err;
    }
  }

  if (driverState[channel] != nullptr) {
  return ESP_ERR_INVALID_STATE;   // already in use
  }

  NeoEsp32RmtHIChannelState* state = reinterpret_cast<NeoEsp32RmtHIChannelState*>(heap_caps_calloc(1, sizeof(NeoEsp32RmtHIChannelState), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  if (state == nullptr) {
  return ESP_ERR_NO_MEM;
  }

  // Store timing information
  state->rmtBit0 = rmtBit0;
  state->rmtBit1 = rmtBit1;
  state->resetDuration = reset;

  // Calculate batch size based on number of blocks (64 items per block)
  state->batchSize = (RMT_MEM_ITEM_NUM * blocksToUse) / 2;

  // Initialize hardware
  rmt_ll_tx_stop(&RMT, channel);
  #if defined(CONFIG_IDF_TARGET_ESP32C5)
  RMT.chnconf0[channel].tx_stop_chn = 0; // The peripheral/channel reset has already made TX idle. Avoid leaving tx_stop_chn asserted on C5.
  #else
  //rmt_ll_tx_stop(&RMT, channel);
  #endif
  rmt_ll_tx_reset_pointer(&RMT, channel);
  rmt_ll_tx_set_mem_blocks(&RMT, channel, blocksToUse);
  rmt_ll_enable_tx_err_interrupt(&RMT, channel, false);
  rmt_ll_enable_tx_end_interrupt(&RMT, channel, false);
  rmt_ll_enable_tx_thres_interrupt(&RMT, channel, false);
  rmt_ll_clear_tx_err_interrupt(&RMT, channel);
  rmt_ll_clear_tx_end_interrupt(&RMT, channel);
  rmt_ll_clear_tx_thres_interrupt(&RMT, channel);
  rmt_ll_tx_enable_loop(&RMT, channel, false);
  rmt_ll_tx_enable_pingpong(&RMT, channel, true);
  rmt_ll_tx_set_limit(&RMT, channel, state->batchSize);
  rmt_ll_tx_enable_carrier_modulation(&RMT, channel, false); // disable carrier modulation, its enabled by default in V5
  rmt_ll_tx_fix_idle_level(&RMT, channel, 0, true);          // just in case, set idle low (TODO: need to invert if inverted output)

  driverState[channel] = state;

  rmt_ll_enable_tx_thres_interrupt(&RMT, channel, true);

  return err;
}

// AI: below section was generated by an AI
esp_err_t RmtHiDriver::InstallPowerline(uint8_t channel, uint32_t rmtBit0, uint32_t rmtBit1, uint32_t rmtMarker, uint32_t rmtSync, uint32_t reset, uint8_t bytesPerPixel, uint8_t blocksToUse) {
  if (bytesPerPixel == 0) return ESP_ERR_INVALID_ARG;
  esp_err_t err = Install(channel, rmtBit0, rmtBit1, reset, blocksToUse);
  if (err != ESP_OK) return err;
  NeoEsp32RmtHIChannelState& state = *driverState[channel];
  state.rmtMarker = rmtMarker;
  state.rmtSync = rmtSync;
  state.plBytesPerPixel = bytesPerPixel;
  state.plMode = true; // the LED count is set in Write()
  return ESP_OK;
}
// AI: end

esp_err_t  RmtHiDriver::Uninstall(uint8_t channel) {
  if ((channel >= RMT_CHANNEL_MAX) || !driverState || !driverState[channel]) return ESP_ERR_INVALID_ARG;

  NeoEsp32RmtHIChannelState* state = driverState[channel];

  WaitForTxDone(channel, 10000 / portTICK_PERIOD_MS);

  // Done or not, we're out of here
  rmt_ll_tx_stop(&RMT, channel);
  rmt_ll_enable_tx_thres_interrupt(&RMT, channel, false);
  driverState[channel] = nullptr;
  heap_caps_free(state);

#if !defined(CONFIG_BTDM_CTRL_HLI)  /* Cannot unbind from bluetooth ISR */
  // Turn off the driver ISR and release global state if none are left
  for (uint8_t channelIndex = 0; channelIndex < RMT_CHANNEL_MAX; ++channelIndex) {
  if (driverState[channelIndex]) return ESP_OK; // done
  }

  esp_intr_free(isrHandle);

  heap_caps_free(driverState);
  driverState = nullptr;
#endif /* !defined(CONFIG_BTDM_CTRL_HLI) */

  return ESP_OK;
}

esp_err_t  RmtHiDriver::Write(uint8_t channel, const uint8_t *src, size_t srcSize) {
  if ((channel >= RMT_CHANNEL_MAX) || !driverState || !driverState[channel]) return ESP_ERR_INVALID_ARG;

  NeoEsp32RmtHIChannelState& state = *driverState[channel];
  esp_err_t result = WaitForTxDone(channel, 10000 / portTICK_PERIOD_MS);

  if (result == ESP_OK) {
  state.txDataStart = src;
  state.txDataCurrent = src;
  state.txDataEnd = src + srcSize;
  if (state.plMode) {
    size_t leds = srcSize / state.plBytesPerPixel;
    state.plNumPixels = leds > WLEDpixelBus::Powerline::MAX_ADDRESS ? WLEDpixelBus::Powerline::MAX_ADDRESS : (uint16_t)leds;
  }
  RmtStartWrite(channel, state);
  }
  return result;
}

esp_err_t RmtHiDriver::WaitForTxDone(uint8_t channel, TickType_t wait_time) {
  if ((channel >= RMT_CHANNEL_MAX) || !driverState || !driverState[channel]) return ESP_ERR_INVALID_ARG;

  NeoEsp32RmtHIChannelState& state = *driverState[channel];
  // yield-wait until wait_time
  esp_err_t rv = ESP_OK;
  uint32_t status;
  while(1) {
  status = rmt_ll_tx_get_channel_status(&RMT, channel);
  if (!_RmtStatusIsTransmitting(channel, status)) break;
  if (wait_time == 0) { rv = ESP_ERR_TIMEOUT; break; };

  TickType_t sleep = std::min(wait_time, (TickType_t) 5);
  vTaskDelay(sleep);
  wait_time -= sleep;
  };

  return rv;
}

#endif
