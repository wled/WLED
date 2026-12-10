/*-------------------------------------------------------------------------

WLEDpixelBus - ESP8266 driver implementation

written by Damian Schneider @dedehai 2026

-------------------------------------------------------------------------*/
#pragma once

#include "WLEDpixelBus.h"

#if defined(ESP8266)

namespace WLEDpixelBus {


// ESP8266 UART Bus (Asynchronous via UART1/UART0)
class Esp8266UartBus : public PixelBus {
public:
  Esp8266UartBus(int8_t pin, const LedTiming& timing, uint8_t ledType = 0);
  ~Esp8266UartBus() override;

  bool begin() override;
  void end() override;

  bool show() override;
  bool canShow() const override;
#ifdef WLED_DEBUG_BUS
  const char* getTypeStr() const override { return "UART"; }
#endif
  static void uartISR(void* arg, void* exceptionFrame);
  static Esp8266UartBus* _uartInstances[2];

private:
  int8_t _pin;
  LedTiming _timing;
  bool _initialized;
  mutable volatile uint8_t* _asyncBuf = nullptr;
  mutable volatile uint8_t* _asyncBufEnd = nullptr;
  mutable uint32_t _txStartMillis = 0;
  mutable uint32_t _fifoEmptyMicros = 0;
  mutable bool _sending = false;
  mutable bool _fifoEmptySeen = false;

  void updateUartTiming();
  bool isIdle() const;
  bool ensureIdle() const;
  void waitForIdle() const;
  void abortTransmit() const;
};


// ESP8266 DMA Bus (Via I2S + SLC linked-list DMA)

// SLC DMA descriptor (matches SDK slc_queue_item layout)
struct SlcQueueItem {
  uint32_t blocksize  : 12;
  uint32_t datalen    : 12;
  uint32_t unused     :  5;
  uint32_t sub_sof    :  1;
  uint32_t eof        :  1;
  uint32_t owner      :  1;
  uint8_t* buf_ptr;
  struct SlcQueueItem* next_link_ptr;
};

class Esp8266DmaBus : public PixelBus {
public:
  Esp8266DmaBus(int8_t pin, const LedTiming& timing, uint8_t ledType = 0);
  ~Esp8266DmaBus() override;

  bool begin() override;
  void end() override;

  bool show() override;
  bool canShow() const override;
#ifdef WLED_DEBUG_BUS
  const char* getTypeStr() const override { return "DMA"; }
#endif

  IRAM_ATTR bool setPixelColor(uint16_t pos, uint32_t c, uint16_t wwcw) override;
  IRAM_ATTR uint32_t getPixelColor(uint16_t pix) const override;
  bool allocateEncodeBuffer(uint16_t numPixels, uint8_t bytesPerPixel) override;
  void clearEncodeBuffer() override;
  void updatePrefix(const uint8_t* data, uint8_t len) override;
  void updateSuffix(const uint8_t* data, uint8_t len) override;
  void scaleEncodeBuffer(uint8_t scale) override;

  static Esp8266DmaBus* _dmaInstance;

private:
  static const uint16_t c_maxDmaBlockSize = 4092; // max 12-bit SLC block size aligned to 4 bytes
  static const uint8_t  c_stateBlockCount = 2;
  static const uint16_t c_idleBufSize     = 256; // size of idle/reset zero buffer

  int8_t _pin; // Only GPIO3 supported for I2S DMA on ESP8266
  LedTiming _timing;
  bool _initialized;
  mutable volatile bool _sending;
  mutable uint32_t _txStartMillis;
  uint8_t _bckDiv;
  uint8_t _clkDiv;

  // SLC DMA linked-list
  SlcQueueItem* _dmaDesc;    // allocated array of all descriptors
  uint16_t      _dmaDescCnt; // total count of descriptors
  uint8_t*      _idleBuf;    // zero-filled buffer shared by state + reset descriptors
  size_t        _idleBufSize;

  void   buildDescriptorChain();
  void   startI2s(uint8_t bckDiv, uint8_t clkDiv) const;
  void   stopI2s() const;
  bool   ensureIdle() const;
  void   waitForIdle() const;
  void   abortTransmit() const;
  void IRAM_ATTR encodeBytes(const uint8_t* src, uint32_t* dst) const;
  void IRAM_ATTR decodeBytes(const uint32_t* src, uint8_t* dst) const;
  static void IRAM_ATTR slcISR();

  // DmaItemInit helper
  static void dmaItemInit(SlcQueueItem* item, uint8_t* data, size_t sz, SlcQueueItem* next) {
    item->owner = 1; item->eof = 0; item->sub_sof = 0; item->unused = 0;
    item->datalen = sz; item->blocksize = sz;
    item->buf_ptr = data; item->next_link_ptr = next;
  }
};



} // namespace WLEDpixelBus

#endif // ESP8266