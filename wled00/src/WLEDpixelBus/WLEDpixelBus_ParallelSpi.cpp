/*-------------------------------------------------------------------------

WLEDpixelBus - parallel SPI output driver implementation

written by Damian Schneider @dedehai 2026

supports ESP32 C3, other chips may work but are untested
uses 4 parallel outputs and double DMA buffering on SPI2
Data is output in 4-step cadence meaning each LED bit is encoded into 4 bits. '0' is 0b1000 and '1' is 0b1110
Encoding is highly optimized for speed as encoding is done "on the fly" while the other buffer is being sent out using DMA.
The RAM usage of the sendout buffer is number of LEDs * bytes per LED + DMA buffer size
2k per DMA buffer works well, enough for 42 RGB LEDs or roughly 1.2ms between buffer swaps
Each bus can have individual configuration of color channels but all must share the same timing

-------------------------------------------------------------------------*/

#include "WLEDpixelBus.h"
#ifdef WLEDPB_PARALLELSPI_SUPPORT
#include "WLEDpixelBus_ParallelSpi.h"

#undef FLAG_ATTR
#define FLAG_ATTR(TYPE)
#include "hal/spi_ll.h"
#include "driver/periph_ctrl.h"
#include "esp_rom_gpio.h"
#include "esp_private/gdma.h"

namespace WLEDpixelBus {

#if ESP_IDF_VERSION < ESP_IDF_VERSION_VAL(5, 0, 0)
// low level functions not available in IDF V4
static inline void IRAM_ATTR spi_ll_apply_config(spi_dev_t *hw) {
  hw->cmd.update = 1;
  while (hw->cmd.update);    //waiting config applied
}

static inline void IRAM_ATTR spi_ll_user_start(spi_dev_t *hw) {
  hw->cmd.usr = 1;
}
#define GPIO_HW &GPIO
#define gpio_ll_set_func_sel(pin, sig) GPIO_HW->func_out_sel_cfg[pin].func_sel = sig
#else
#include "hal/gpio_ll.h" // need low level GPIO register access to disconnect pin inside the ISR
#define GPIO_HW GPIO_LL_GET_HW(0)
#define gpio_ll_set_func_sel(pin, sig) GPIO_HW->func_out_sel_cfg[pin].out_sel = SIG_GPIO_OUT_IDX;
#endif



// Pin assignments for SPI2 quad mode on C3
// SPI2 signals: FSPID (MOSI/D0), FSPIQ (MISO/D1), FSPIWP (D2), FSPIHD (D3)
static const int WLEDPB_PARALLELSPI_SIGNAL_INDICES[] = { FSPID_OUT_IDX, FSPIQ_OUT_IDX, FSPIWP_OUT_IDX, FSPIHD_OUT_IDX };

// Minimum/maximum 4-step SPI clock bounds (allows 400 kHz WS2811 @ 1.25 MHz and TM1815 @ 1.35 MHz)
static constexpr uint32_t WLEDPB_PARALLELSPI_MIN_CLOCK_HZ = 500000;
static constexpr uint32_t WLEDPB_PARALLELSPI_MAX_CLOCK_HZ = 5000000;

// Maximum bits per SPI user transfer: 18-bit length register SPI_MS_DATA_BITLEN=262143, we need 16bits per source bit (4x parallel, 4 steps) or 128bits per byte
static constexpr uint32_t WLEDPB_PARALLELSPI_MAX_BITS = (2047 * 128); // 262016 is the max bits that fit in a single SPI transfer (full encoded bytes), multiple transfers can be chained

ParallelSpiBusContext* ParallelSpiBusContext::_instance = nullptr;
uint8_t ParallelSpiBusContext::_refCount = 0;

ParallelSpiBusContext* ParallelSpiBusContext::get(uint8_t /*busNum*/) {
  if (_instance == nullptr) {
    _instance = new ParallelSpiBusContext();
  }
  _refCount++;
  return _instance;
}

void ParallelSpiBusContext::release(uint8_t /*busNum*/) {
  if (_refCount == 0) return;
  _refCount--;
  if (_refCount == 0 && _instance) {
    delete _instance;
    _instance = nullptr;
  }
}

ParallelSpiBusContext::ParallelSpiBusContext()
  : _peripheralsEnabled(false)
  , _activeBuffer(0)
  , _gdmaChan(nullptr)
  , _dmaChanId(-1)
  , _spiIsrHandle(nullptr)
  , _hw(&GPSPI2)
  , _numBytes(0)
  , _bitsLeft(0)
  , _resetBits(0)
{
  _isrMux = portMUX_INITIALIZER_UNLOCKED;
  for (int i = 0; i < WLEDPB_PARALLELSPI_DMA_BUFFER_COUNT; i++) {
    _dmaBuffer[i] = nullptr;
  }
}

ParallelSpiBusContext::~ParallelSpiBusContext() {
  deinit();
}

bool ParallelSpiBusContext::ensureIdle() {
  if (isIdle()) return true;
  if (_hw->cmd.usr == 0) {
    // A chained segment may briefly clear usr before trans_done restarts it.
    const uint32_t waitStart = micros();
    while ((uint32_t)(micros() - waitStart) < 30) {
      if (_hw->cmd.usr != 0) return false;
      if (isIdle()) return true;
    }
    abortTransmit();
    return true;
  }
  if ((uint32_t)(millis() - _txStartMillis) <= WLEDPB_TRANSFER_TIMEOUT_MS) return false;
  abortTransmit();
  return true;
}

// Recovery path for error conditions, cleanly stops DMA, SPI, and disconnects pins to prevent glitches
void ParallelSpiBusContext::abortTransferHw() {
  portENTER_CRITICAL(&_isrMux); // make sure no ISR will disturb the sequence
  // disconnect pins from SPI and set to idle level
  for (int i = 0; i < WLEDPB_PARALLELSPI_MAX_CHANNELS; i++) {
    if (_channels[i].active && _channels[i].pin >= 0) {
      esp_rom_gpio_connect_out_signal(_channels[i].pin, SIG_GPIO_OUT_IDX, false, false);
      gpio_set_level((gpio_num_t)_channels[i].pin, _channels[i].inverted ? 1 : 0);
    }
  }
  if (_peripheralsEnabled) {
    _hw->cmd.usr = 0;
    _hw->dma_int_ena.val = 0; // disable all SPI interrupts
    _hw->dma_int_clr.val = 0xFFFFFFFF;

    // Reset FIFOs after stopping the SPI user transfer.
    spi_ll_dma_tx_fifo_reset(_hw);
    spi_ll_outfifo_empty_clr(_hw);
  }

  if (_dmaChanId >= 0) {
    gdma_dev_t* dma = &GDMA;
    dma->intr[_dmaChanId].ena.out_eof = 0;
    gdma_ll_tx_reset_channel(dma, _dmaChanId);
  }

  _state = DriverState::Idle;
  _stagedMask = 0;
  portEXIT_CRITICAL(&_isrMux);
}

//note: using O2 optimization has little to no effect on FPS
void IRAM_ATTR __attribute__((noinline)) ParallelSpiBusContext::fillBuffer(uint8_t bufIdx) {
  uint32_t bytesToEncode = 0;
  uint8_t maxCh = 0;
  for (int ch = 0; ch < WLEDPB_PARALLELSPI_MAX_CHANNELS; ch++) {
    if (_channels[ch].active) {
      maxCh = ch + 1;
      uint32_t channelBytesLeft = _channels[ch].srcLen - _channels[ch].srcPos;
      if (channelBytesLeft > bytesToEncode) bytesToEncode = channelBytesLeft;
    }
  }

  size_t translatedBytes = bytesToEncode * WLEDPB_PARALLELSPI_DMABYTES;
  if (translatedBytes > _bufferSize) translatedBytes = _bufferSize;
  translatedBytes -= translatedBytes % WLEDPB_PARALLELSPI_DMABYTES;

  // Clear only the unused tail / pure-reset region; encode4Step4 overwrites [0, translatedBytes).
  // Note: memset is not IRAM safe and may crash.
  if (translatedBytes < _bufferSize) {
    uint32_t* buf32 = (uint32_t*)(_dmaBuffer[bufIdx] + translatedBytes);
    const uint32_t* end = (uint32_t*)(_dmaBuffer[bufIdx] + _bufferSize);
    while (buf32 < end) *buf32++ = 0;
  }

  if (translatedBytes > 0) {
    encode4Step4(_dmaBuffer[bufIdx], translatedBytes, maxCh, _channels);
  }
}

// SPI ISR: handles trans_done (normal completion) and outfifo_empty_err
void IRAM_ATTR ParallelSpiBusContext::spiISR(void* arg) {
  // Both paths are synchronized with gdmaISR via _isrMux.
  ParallelSpiBusContext* ctx = (ParallelSpiBusContext*)arg;
  uint32_t status = ctx->_hw->dma_int_st.val;
  ctx->_hw->dma_int_clr.val = status; // Clear all flags immediately

  if (status & SPI_DMA_OUTFIFO_EMPTY_ERR_INT_ST) {
    if (ctx->_state == DriverState::Idle) return; // state machine finished cleanly, ignore
    // SPI FIFO starved (ISR latency too high). The frame is lost, abort and recover immediately
    portENTER_CRITICAL_ISR(&ctx->_isrMux); // note: on C3 this is not really needed as GDMA interrupt has the same priority, keep it just in case
    // disconnect pins from SPI to prevent garbage output (usr=0 outputs a fast clock)
    for (int i = 0; i < WLEDPB_PARALLELSPI_MAX_CHANNELS; i++) {
      if (ctx->_channels[i].active && ctx->_channels[i].pin >= 0) {
        gpio_ll_set_func_sel(ctx->_channels[i].pin, SIG_GPIO_OUT_IDX); // disconnect from SPI using direct register write (ISR safe)
        GPIO_HW->func_out_sel_cfg[ctx->_channels[i].pin].inv_sel = 0;  // clear matrix inversion so out_w1ts/w1tc drives the true level
        // set the pin to static level immediately,  note: if implementing this for other ESPs: need to also set the high register for pins >31
        if (ctx->_channels[i].inverted)
          GPIO_HW->out_w1ts.out_w1ts = (1 << ctx->_channels[i].pin); // set output high (set) to avoid glitches
        else
          GPIO_HW->out_w1tc.out_w1tc = (1 << ctx->_channels[i].pin); // set output low (clear) to avoid glitches
      }
    }
    ctx->_hw->cmd.usr = 0;                    // stop SPI user transfer
    ctx->_hw->dma_int_ena.val = 0;            // startTransmit() re-arms these
    gdma_dev_t* dma = &GDMA;
    dma->intr[ctx->_dmaChanId].ena.out_eof = 0;
    gdma_ll_tx_reset_channel(dma, ctx->_dmaChanId);
    spi_ll_dma_tx_fifo_reset(ctx->_hw);
    spi_ll_outfifo_empty_clr(ctx->_hw);
    ctx->_stagedMask = 0;
    ctx->_state = DriverState::Idle;             // recovered: next show() can send immediately
    portEXIT_CRITICAL_ISR(&ctx->_isrMux);
    return;
  }

  if (status & SPI_TRANS_DONE_INT_ST) {
    portENTER_CRITICAL_ISR(&ctx->_isrMux);
    if (ctx->_state != DriverState::Sending) {
      portEXIT_CRITICAL_ISR(&ctx->_isrMux);
      return;
    }
    if (ctx->_bitsLeft > 0) {
      // Chain the next segment: the circular DMA never stopped, re-arm the SPI transfer
      uint32_t bits = (ctx->_bitsLeft > (int32_t)WLEDPB_PARALLELSPI_MAX_BITS) ? WLEDPB_PARALLELSPI_MAX_BITS : (uint32_t)ctx->_bitsLeft;
      ctx->_bitsLeft -= (int32_t)bits;
      spi_ll_set_mosi_bitlen(ctx->_hw, bits);
      spi_ll_apply_config(ctx->_hw); // fast handshake, sub-microsecond
      spi_ll_user_start(ctx->_hw);   // clock resumes ~1-2us after the last bit
      // state stays Sending; encode/DMA are unaffected by segment boundaries
    } else {
      ctx->_state = DriverState::Idle; // last segment finished (includes the reset tail)
    }
    portEXIT_CRITICAL_ISR(&ctx->_isrMux);
  }
}

bool IRAM_ATTR ParallelSpiBusContext::gdmaISR(gdma_channel_handle_t dma_chan, gdma_event_data_t* event_data, void* user_data) {
  ParallelSpiBusContext* ctx = (ParallelSpiBusContext*)user_data;
  gdma_dev_t* dma = &GDMA;
  portENTER_CRITICAL_ISR(&ctx->_isrMux); // make sure we are not disturbed filling the buffer to prevent underruns
  dma->intr[ctx->_dmaChanId].clr.out_eof = 1;  // clear interrupt immediately, harmless if driver already cleared it

  // If we're idle, ignore spurious interrupts
  if (ctx->_state == DriverState::Idle) {
    portEXIT_CRITICAL_ISR(&ctx->_isrMux);
    return false;
  }

  // Match the hardware-reported EOF descriptor so coalesced EOFs refill every completed buffer in order
  int8_t completedBuf = -1;
  const intptr_t eofAddr = event_data->tx_eof_desc_addr;
  for (uint8_t i = 0; i < WLEDPB_PARALLELSPI_DMA_BUFFER_COUNT; i++) {
    if ((intptr_t)&ctx->_dmaDesc[i] == eofAddr) { completedBuf = (int8_t)i; break; }
  }
  if (completedBuf < 0) completedBuf = (int8_t)ctx->_activeBuffer;

  const uint8_t lastFilled = (ctx->_activeBuffer + WLEDPB_PARALLELSPI_DMA_BUFFER_COUNT - 1) % WLEDPB_PARALLELSPI_DMA_BUFFER_COUNT;
  if ((uint8_t)completedBuf != lastFilled) {
    uint8_t b = ctx->_activeBuffer;
    for (;;) {
      ctx->fillBuffer(b);
      ctx->_dmaDesc[b].eof = 1;
      ctx->_dmaDesc[b].owner = 1;
      const uint8_t next = (b + 1) % WLEDPB_PARALLELSPI_DMA_BUFFER_COUNT;
      ctx->_activeBuffer = next;
      if (b == (uint8_t)completedBuf) break;
      b = next;
    }
  }
  portEXIT_CRITICAL_ISR(&ctx->_isrMux);
  return false; // no higher-priority task woken
}

bool ParallelSpiBusContext::_allocDmaBuffers() {
  if (_dmaAllocated) return true;
  _bufferSize = calc4StepBufferSize(_maxSrcBytes, WLEDPB_PARALLELSPI_DMABYTES, WLEDPB_PARALLELSPI_DMA_BUFFER_COUNT, MIN_DMA_BUFFER_SIZE, DEFAULT_DMA_BUFFER_SIZE);
  if (_bufferSize == 0) return false;

  // Allocate DMA buffers
  for (uint8_t i = 0; i < WLEDPB_PARALLELSPI_DMA_BUFFER_COUNT; ++i) {
    _dmaBuffer[i] = (uint8_t*)heap_caps_aligned_alloc(4, _bufferSize, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!_dmaBuffer[i]) {
      for (uint8_t j = 0; j < WLEDPB_PARALLELSPI_DMA_BUFFER_COUNT; ++j) {
        if (_dmaBuffer[j]) heap_caps_free(_dmaBuffer[j]);
        _dmaBuffer[j] = nullptr;
      }
      _bufferSize = 0;
      return false;
    }
    // Setup DMA descriptors - circular linked list
    memset(_dmaBuffer[i], 0, _bufferSize);
    _dmaDesc[i] = {};
    _dmaDesc[i].size = _bufferSize;
    _dmaDesc[i].length = _bufferSize;
    _dmaDesc[i].owner = 1;
    _dmaDesc[i].eof = 1;
    _dmaDesc[i].buf = _dmaBuffer[i];
    _dmaDesc[i].qe.stqe_next = &_dmaDesc[(i + 1) % WLEDPB_PARALLELSPI_DMA_BUFFER_COUNT];
  }
  _dmaAllocated = true;
  return true;
}

bool ParallelSpiBusContext::hwInit() {
  // Enable peripheral clocks and force-reset SPI2.
  // periph_module_enable() uses ref counting and may be a no-op if the
  // peripheral was already enabled. Explicit reset ensures clean state.
  periph_module_enable(PERIPH_SPI2_MODULE);
  periph_module_reset(PERIPH_SPI2_MODULE);
  periph_module_enable(PERIPH_GDMA_MODULE); // GDMA may be shared with other drivers so do not reset. If we call enable, we are also allowed to call disable (calls stack)
  _peripheralsEnabled = true;

  // Configure SPI2 master
  spi_ll_master_init(_hw);
  spi_ll_master_set_mode(_hw, 0);
  spi_ll_set_tx_lsbfirst(_hw, true);

  // skip all SPI phases and jump directly to user mosi phase
  _hw->user.usr_command = 0;
  _hw->user.usr_addr = 0;
  _hw->user.usr_dummy = 0;
  _hw->user.usr_miso = 0;
  _hw->user.usr_mosi = 1;

  // Clear idle output polarities for D2/D3
  _hw->ctrl.q_pol = 0;
  _hw->ctrl.d_pol = 0;
  _hw->ctrl.hold_pol = 0;
  _hw->ctrl.wp_pol = 0;

  spi_line_mode_t linemode = {};
  linemode.data_lines = 4;  // quad mode
  spi_ll_master_set_line_mode(_hw, linemode);

  // Clock: 4 steps per bit → 4 SPI clock cycles per bit period.
  // targetFreq = 4 / (bitPeriod_ns * 1e-9) = 4,000,000,000 / bitPeriod_ns
  uint32_t targetFreq = calc4StepClockHz(_timing);
  if (targetFreq < WLEDPB_PARALLELSPI_MIN_CLOCK_HZ) targetFreq = WLEDPB_PARALLELSPI_MIN_CLOCK_HZ;
  if (targetFreq > WLEDPB_PARALLELSPI_MAX_CLOCK_HZ) targetFreq = WLEDPB_PARALLELSPI_MAX_CLOCK_HZ;

  spi_ll_master_set_clock(_hw, 80000000, targetFreq, 128);

  // reset pulse: zeroes appended after the last data bit. 2 DMA bytes per 4-step bit, transfer length counts 8 bits per DMA byte.
  _resetBits = (uint32_t)calc4StepResetDmaBytes(_timing, 2) * 8;

  // Route SPI clock to a dummy pin (needed for DMA to work) -> seems to work fine without this (maybe an IDF V5 issue?)
  //pinMatrixOutAttach(11, FSPICLK_OUT_IDX, false, false);

  //  spi_ll_set_mosi_bitlen(_hw, 16384); // dummy init value, not required (set properly when transfer starts)
  spi_ll_enable_mosi(_hw, true);

  spi_ll_dma_tx_enable(_hw, true);
  spi_ll_dma_tx_fifo_reset(_hw);
  spi_ll_outfifo_empty_clr(_hw);
  spi_ll_apply_config(_hw);

  // Configure GDMA
  gdma_channel_alloc_config_t allocCfg = {};
  allocCfg.direction = GDMA_CHANNEL_DIRECTION_TX;
  esp_err_t err = gdma_new_ahb_channel(&allocCfg, &_gdmaChan); // get a DMA channel
  if (err != ESP_OK) {
    return false; // no free TX channel -> clean failure instead of silent corruption
  }
  err = gdma_get_channel_id(_gdmaChan, &_dmaChanId);
  if (err != ESP_OK || _dmaChanId < 0 || _dmaChanId >= SOC_GDMA_PAIRS_PER_GROUP_MAX) {
    _dmaChanId = -1;
    return false; // never use an invalid channel ID to index GDMA registers
  }

  gdma_dev_t* dma = &GDMA;
  gdma_ll_tx_reset_channel(dma, _dmaChanId);

  err = gdma_connect(_gdmaChan, GDMA_MAKE_TRIGGER(GDMA_TRIG_PERIPH_SPI, 2));
  if (err != ESP_OK) { return false; }

  gdma_ll_tx_set_desc_addr(dma, _dmaChanId, (uint32_t)&_dmaDesc[0]);

  gdma_tx_event_callbacks_t cbs = {};
  cbs.on_trans_eof = gdmaISR; // signature changes, see below
  err = gdma_register_tx_event_callbacks(_gdmaChan, &cbs, this);
  if (err != ESP_OK) {
    //Serial.printf("[SPI] GDMA ISR alloc failed: %d\n", err);
    return false;
  }
  gdma_ll_tx_reset_channel(dma, _dmaChanId);
  gdma_ll_tx_set_desc_addr(dma, _dmaChanId, (uint32_t)&_dmaDesc[0]);
  //  gdma_ll_tx_start(dma, _dmaChanId); // note: do not start yet, done in startTransmit()

  // Install SPI ISR for trans_done and outfifo_empty_err recovery
  _hw->dma_int_clr.val = 0xFFFFFFFF;
  _hw->dma_int_ena.trans_done = 1;
  _hw->dma_int_ena.outfifo_empty_err = 1;
  // _hw->dma_int_ena.val = 0xFFFFFFFF; // REMOVED: Do not enable all interrupts, they trigger false aborts!
  err = esp_intr_alloc(ETS_SPI2_INTR_SOURCE, ESP_INTR_FLAG_LEVEL2 | ESP_INTR_FLAG_IRAM, spiISR, this, &_spiIsrHandle); // note: use level 2 for SPI, must be lower than RMT to avoid RMT glitches
  if (err != ESP_OK) {
    //Serial.printf("[SPI] SPI ISR alloc failed: %d\n", err);
    return false;
  }

  return true;
}

void ParallelSpiBusContext::releaseResources() {
  for (int i = 0; i < WLEDPB_PARALLELSPI_DMA_BUFFER_COUNT; i++) {
    if (_dmaBuffer[i]) heap_caps_free(_dmaBuffer[i]);
    _dmaBuffer[i] = nullptr;
  }
}

void ParallelSpiBusContext::hwDeinit() {
  if (_gdmaChan) {
    gdma_del_channel(_gdmaChan); // also tears down the callback/interrupt it installed
    _gdmaChan = nullptr;
  }
  _dmaChanId = -1;

  if (_spiIsrHandle) {
    esp_intr_free(_spiIsrHandle);
    _spiIsrHandle = nullptr;
  }

  if (_peripheralsEnabled) {
    periph_module_disable(PERIPH_SPI2_MODULE);
    // do not call disable on the GDMA, we use a legacy driver here, it may interfere with the modern gdma handling
    // periph_module_disable(PERIPH_GDMA_MODULE);
    _peripheralsEnabled = false;
  }
}

// Route SPI data signal to GPIO
void ParallelSpiBusContext::channelAttached(int8_t idx, int8_t pin, bool inverted) {
  pinMode(pin, OUTPUT);
  esp_rom_gpio_connect_out_signal(pin, WLEDPB_PARALLELSPI_SIGNAL_INDICES[idx], inverted, false);
}

void ParallelSpiBusContext::channelDetached(int8_t /*idx*/, int8_t pin) {
  if (pin >= 0) {
    gpio_reset_pin((gpio_num_t)pin);
  }
}

bool ParallelSpiBusContext::startTransmit() {
  if (_state != DriverState::Idle) return false; // must be idle to start a new frame, skip frame
  if (_channelCount == 0) return false;

  // Only start transmission once ALL active channels have populated data
  if (_stagedMask != _channelMask) return true; // report success while other buses are still being staged
  if (!_allocDmaBuffers()) return false;
  _stagedMask = 0;

  // Calculate actual data length from staged channels and reset read positions
  size_t newBytes = 0;
  for (int ch = 0; ch < WLEDPB_PARALLELSPI_MAX_CHANNELS; ch++) {
    if (_channels[ch].active) {
      _channels[ch].srcPos = 0;
      if (_channels[ch].srcLen > newBytes) newBytes = _channels[ch].srcLen;
    }
  }
  _numBytes = newBytes;

  // Total bits: 16 DMA bytes per source byte * 8 bits/byte = 128 bits per source byte plus reset: extra zero bits at the end (in the last segment).
  // Note: frames longer than one transfer of WLEDPB_PARALLELSPI_MAX_BITS are chained in the trans_done ISR into multiple SPI user transfers
  uint32_t dataBits = _numBytes * WLEDPB_PARALLELSPI_DMABYTES * 8;
  uint32_t totalBits = dataBits + _resetBits;

  uint32_t firstBits = (totalBits > WLEDPB_PARALLELSPI_MAX_BITS) ? WLEDPB_PARALLELSPI_MAX_BITS : totalBits;
  _bitsLeft = (int32_t)(totalBits - firstBits); // remaining bits are chained by the ISR

  // wait for SPI hardware to finish the last transfer (this is another hardware guard for unexpected race conditions, should never happen)
  uint32_t timeout = 10;
  while (_hw->cmd.usr && timeout--) delay(1);
  if (_hw->cmd.usr) abortTransmit(); // SPI is still busy after timeout. Something went horribly wrong. Force it idle.

  // init hardware, must not be interrupted, otherwise it breaks for some reason
  portENTER_CRITICAL(&_isrMux);
  _hw->cmd.usr = 0;
  gdma_dev_t* dma = &GDMA;
  dma->intr[_dmaChanId].ena.out_eof = 0;
  gdma_ll_tx_reset_channel(dma, _dmaChanId);

  spi_ll_clear_int_stat(_hw);
  _hw->dma_int_ena.trans_done = 1; // re-enable interrupts in case they got disabled due to error
  _hw->dma_int_ena.outfifo_empty_err = 1;
  spi_ll_dma_tx_fifo_reset(_hw);
  spi_ll_outfifo_empty_clr(_hw);
  spi_ll_set_mosi_bitlen(_hw, firstBits);

  // Re-initialize DMA descriptors and encode initial buffers
  _activeBuffer = 0;
  _state = DriverState::Sending;

  for (int i = 0; i < WLEDPB_PARALLELSPI_DMA_BUFFER_COUNT; i++) {
    // Restore circular linked list
    _dmaDesc[i].qe.stqe_next = &_dmaDesc[(i + 1) % WLEDPB_PARALLELSPI_DMA_BUFFER_COUNT];
    _dmaDesc[i].size = _bufferSize;
    _dmaDesc[i].length = _bufferSize;
    _dmaDesc[i].owner = 1;
    _dmaDesc[i].eof = 1;
    fillBuffer(i);
  }

  // Phase 4: Brief critical section to start DMA and SPI atomically.
  gdma_ll_tx_set_desc_addr(dma, _dmaChanId, (uint32_t)&_dmaDesc[0]);
  gdma_ll_tx_start(dma, _dmaChanId);
  dma->intr[_dmaChanId].clr.out_eof = 1;
  dma->intr[_dmaChanId].ena.out_eof = 1;

  // Re-attach pins to SPI signals
  for (int i = 0; i < WLEDPB_PARALLELSPI_MAX_CHANNELS; i++) {
    if (_channels[i].active && _channels[i].pin >= 0) {
      pinMatrixOutAttach(_channels[i].pin, WLEDPB_PARALLELSPI_SIGNAL_INDICES[i], _channels[i].inverted, false);
    }
  }
  spi_ll_dma_tx_enable(_hw, true);
  spi_ll_apply_config(_hw);  // apply SPI config AFTER starting DMA to make sure they are in sync

  // Short hardware handshake sync: adding a few nops is enough to ensure there is DMA data in the SPI buffer (without this, SPI can immediately quit its duty due to FIFO unterrun)
  //asm volatile("nop\nnop\nnop\nnop\nnop\nnop\nnop\nnop\n"); // might not be needed but just in case
  spi_ll_user_start(_hw); // start SPI user transfer
  _txStartMillis = millis();
  portEXIT_CRITICAL(&_isrMux);
  return true;
}

// ParallelSpiBus implementation
// the bus handling (begin/end/show/canShow) is provided by ParallelBusBase
ParallelSpiBus::ParallelSpiBus(int8_t pin, const LedTiming& timing, uint8_t ledType)
  : ParallelBusBase<ParallelSpiBusContext>(pin, timing, 0)
{
  // encoder is installed by createBus() from BusProperties
  _ledType = ledType;
}

} // namespace WLEDpixelBus
#endif // WLEDPB_PARALLELSPI_SUPPORT