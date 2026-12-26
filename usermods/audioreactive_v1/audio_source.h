#pragma once
#ifdef ARDUINO_ARCH_ESP32
#include "wled.h"

#include <driver/i2s_std.h>
#include <driver/i2s_pdm.h>
#if defined(CONFIG_IDF_TARGET_ESP32)
#include <soc/i2s_reg.h>  // needed for SPH0645 timing workaround (classic ESP32 only)
#endif


#ifndef I2S_PIN_NO_CHANGE
#define I2S_PIN_NO_CHANGE (-1)  // common "pin unused" marker (not defined in IDF V5 driver so define it here)
#endif

// IDF V5 renamed the PDM RX slot config macro (raw PDM format support) - map back to the classic name
#if !defined(I2S_PDM_RX_SLOT_DEFAULT_CONFIG) && defined(I2S_PDM_RX_SLOT_PCM_FMT_DEFAULT_CONFIG)
#define I2S_PDM_RX_SLOT_DEFAULT_CONFIG I2S_PDM_RX_SLOT_PCM_FMT_DEFAULT_CONFIG
#endif

// matches i2s_std_clk_config_t.sample_rate_hz of the IDF V5 driver
#define SRate_t uint32_t

// analog microphone support
#if (ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)) && defined(SOC_ADC_SUPPORTED)
#define AR_ANALOG_MIC_ADC_CONTINUOUS   // ADC manager is used to take care of continuous DMA ADC sampling, compatible with analogRead()
#define AR_ANALOG_MIC_SUPPORTED
#endif

// see https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/hw-reference/chip-series-comparison.html#related-documents
// and https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/i2s.html#overview-of-all-modes
#if defined(CONFIG_IDF_TARGET_ESP32C2) || defined(CONFIG_IDF_TARGET_ESP32C61) || defined(CONFIG_IDF_TARGET_ESP32H2) || defined(ESP8266) || defined(ESP8265)
  // there are two things in these MCUs that could lead to problems with audio processing:
  // * no floating point hardware (FPU) support - FFT uses float calculations. If done in software, a strong slow-down can be expected (between 8x and 20x)
  // * single core, so FFT task might slow down other things like LED updates
  #if !defined(SOC_I2S_NUM) || (SOC_I2S_NUM < 1)
  #error This audio reactive usermod does not support your MCU yet.
  #else
  #warning This audio reactive usermod does not support your MCU yet.
  #endif
#endif

/* ToDo: remove. ES7243 is controlled via compiler defines
   Until this configuration is moved to the webinterface
*/

// if you have problems to get your microphone work on the left channel, uncomment the following line
//#define I2S_USE_RIGHT_CHANNEL    // (experimental) define this to use right channel (digital mics only)

// data type requested from the I2S driver - currently we always use 32bit
//#define I2S_USE_16BIT_SAMPLES   // (experimental) define this to request 16bit - more efficient but possibly less compatible

#ifdef I2S_USE_16BIT_SAMPLES
#define I2S_datatype int16_t
#define I2S_unsigned_datatype uint16_t
#undef  I2S_SAMPLE_DOWNSCALE_TO_16BIT
#else
#define I2S_datatype int32_t
#define I2S_unsigned_datatype uint32_t
#define I2S_SAMPLE_DOWNSCALE_TO_16BIT
#endif

// I2S driver channel selection is done via slot mask
#ifdef I2S_USE_RIGHT_CHANNEL
#define AR_MIC_SLOT_MASK I2S_STD_SLOT_RIGHT
#define I2S_MIC_CHANNEL_TEXT "right channel only."
#else
#define AR_MIC_SLOT_MASK I2S_STD_SLOT_LEFT
#define I2S_MIC_CHANNEL_TEXT "left channel only."
#endif
#define I2S_PDM_MIC_CHANNEL_TEXT I2S_MIC_CHANNEL_TEXT


/* Interface class
   AudioSource serves as base class for all microphone types
   This enables accessing all microphones with one single interface
   which simplifies the caller code
*/
class AudioSource {
  public:
    /* All public methods are virtual, so they can be overridden
       Everything but the destructor is also removed, to make sure each mic
       Implementation provides its version of this function
    */
    virtual ~AudioSource() {};

    /* Initialize
       This function needs to take care of anything that needs to be done
       before samples can be obtained from the microphone.
    */
    virtual void initialize(int8_t = I2S_PIN_NO_CHANGE, int8_t = I2S_PIN_NO_CHANGE, int8_t = I2S_PIN_NO_CHANGE, int8_t = I2S_PIN_NO_CHANGE) = 0;

    /* Deinitialize
       Release all resources and deactivate any functionality that is used
       by this microphone
    */
    virtual void deinitialize() = 0;

    /* getSamples
       Read num_samples from the microphone, and store them in the provided
       buffer
    */
    virtual void getSamples(FFTsampleType *buffer, uint16_t num_samples) = 0;

    /* check if the audio source driver was initialized successfully */
    virtual bool isInitialized(void) {return(_initialized);}

    /* identify Audiosource type - I2S-ADC or I2S-digital */
    typedef enum{Type_unknown=0, Type_I2SAdc=1, Type_I2SDigital=2} AudioSourceType;  // note: Type_I2SAdc also covers the ADC-continuous source (IDF v5/v6), TODO: should be renamed to Type_Analog
    virtual AudioSourceType getType(void) {return(Type_I2SDigital);}               // default is "I2S digital source" - ADC type overrides this method
 
  protected:
    /* Post-process audio sample - currently on needed for I2SAdcSource*/
    virtual I2S_datatype postProcessSample(I2S_datatype sample_in) {return(sample_in);}   // default method can be overriden by instances (ADC) that need sample postprocessing

    // Private constructor, to make sure it is not callable except from derived classes
    AudioSource(SRate_t sampleRate, int blockSize, float sampleScale) :
      _sampleRate(sampleRate),
      _blockSize(blockSize),
      _initialized(false),
      _sampleScale(sampleScale)
    {};

    SRate_t _sampleRate;            // Microphone sampling rate
    int _blockSize;                 // I2S block size
    bool _initialized;              // Gets set to true if initialization is successful
    float _sampleScale;             // pre-scaling factor for I2S samples
};

/* Basic I2S microphone source
   All functions are marked virtual, so derived classes can replace them
*/
class I2SSource : public AudioSource {
  public:
    I2SSource(SRate_t sampleRate, int blockSize, float sampleScale = 1.0f) :
      AudioSource(sampleRate, blockSize, sampleScale) {
  #ifdef I2S_USE_16BIT_SAMPLES
      _dataBitWidth = I2S_DATA_BIT_WIDTH_16BIT;
  #else
      _dataBitWidth = I2S_DATA_BIT_WIDTH_32BIT;
  #endif
    }

    virtual void initialize(int8_t i2swsPin = I2S_PIN_NO_CHANGE, int8_t i2ssdPin = I2S_PIN_NO_CHANGE, int8_t i2sckPin = I2S_PIN_NO_CHANGE, int8_t mclkPin = I2S_PIN_NO_CHANGE) {
      DEBUGSR_PRINTLN("I2SSource:: initialize().");
      if (i2swsPin != I2S_PIN_NO_CHANGE && i2ssdPin != I2S_PIN_NO_CHANGE) {
        if (!PinManager::allocatePin(i2swsPin, true, PinOwner::UM_Audioreactive) ||
            !PinManager::allocatePin(i2ssdPin, false, PinOwner::UM_Audioreactive)) { // #206
          DEBUGSR_PRINTF("\nAR: Failed to allocate I2S pins: ws=%d, sd=%d\n",  i2swsPin, i2ssdPin); 
          return;
        }
      }

      // i2ssckPin needs special treatment, since it might be unused on PDM mics
      if (i2sckPin != I2S_PIN_NO_CHANGE) {
        if (!PinManager::allocatePin(i2sckPin, true, PinOwner::UM_Audioreactive)) {
          DEBUGSR_PRINTF("\nAR: Failed to allocate I2S pins: sck=%d\n",  i2sckPin); 
          return;
        }
      }

      // Reserve the master clock pin if provided
      if (mclkPin != I2S_PIN_NO_CHANGE) {
        if(!PinManager::allocatePin(mclkPin, true, PinOwner::UM_Audioreactive)) { 
          DEBUGSR_PRINTF("\nAR: Failed to allocate I2S pin: MCLK=%d\n",  mclkPin); 
          return;
        }
      }

      _wsPin = i2swsPin; _sdPin = i2ssdPin; _ckPin = i2sckPin; _mclkPin = mclkPin;

      bool usePDM = false;
      if (i2sckPin == I2S_PIN_NO_CHANGE) {
        // This is an I2S PDM microphone, these microphones only use a clock and
        // data line, to make it simpler to debug, use the WS pin as CLK and SD pin as DATA
        // TODO: see the note below for V4 drivers: do the issues for S3 and C3 persist in V5 or is was there a fix / workaround?
              // also check which ICs have SOC_I2S_SUPPORTS_PDM_RX defined (C6 does not)
#if defined(SOC_I2S_SUPPORTS_PDM_RX)
        usePDM = true;
#else
        #warning this MCU does not support PDM microphones
        DEBUGSR_PRINTLN("AR: PDM microphone requested, but this MCU does not support PDM RX.");
        return;
#endif
      }

      // aPLL clock source improves sampling quality (only on MCUs that have one, and only when a MCLK pin is used)
      bool wantAPLL = false;
      if (mclkPin != I2S_PIN_NO_CHANGE) {
        #if !defined(WLED_USE_ETHERNET)  // fix for #5391 aPLL resource conflict - aPLL is needed for ethernet boards with internal RMII clock
        wantAPLL = true;
        #endif
        #if !defined(SOC_I2S_SUPPORTS_APLL)
        // S3: not supported; S2: supported; C3: not supported
        wantAPLL = false; // APLL not supported on this MCU
        #endif
        #if defined(CONFIG_IDF_TARGET_ESP32)
        if (ESP.getChipRevision() == 0) wantAPLL = false; // APLL is broken on ESP32 revision 0
        #endif
      }

      i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER); // note: I2S_NUM_AUTO might fail on some targets (AI warned about it, might not be true), V4 uses I2S_NUM_0 unconditionally
      chan_cfg.dma_desc_num  = 8;           // matches legacy dma_buf_count
      chan_cfg.dma_frame_num = _blockSize;  // matches legacy dma_buf_len
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 1, 0)
      chan_cfg.intr_priority = 2;           // matches legacy ESP_INTR_FLAG_LEVEL2
#endif
      esp_err_t err = i2s_new_channel(&chan_cfg, nullptr, &_rx_handle);  // RX only channel
      if (err != ESP_OK) {
        DEBUGSR_PRINTF("AR: Failed to allocate I2S channel: %d\n", err);
        return;
      }

      if (usePDM) {
#if defined(SOC_I2S_SUPPORTS_PDM_RX)
        i2s_pdm_rx_config_t pdm_cfg = {
          .clk_cfg  = I2S_PDM_RX_CLK_DEFAULT_CONFIG(_sampleRate),       // note: no aPLL for PDM (fix for #5391)
          .slot_cfg = I2S_PDM_RX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO), // PDM RX always delivers 16bit PCM
          .gpio_cfg = {
            .clk = (gpio_num_t)i2swsPin,   // legacy driver used the WS pin as PDM clock
            .din = (gpio_num_t)i2ssdPin,   // single data line (din is a union with dins[] in the driver)
            .invert_flags = { .clk_inv = false },
          },
        };
        err = i2s_channel_init_pdm_rx_mode(_rx_handle, &pdm_cfg);
        _bytesPerSample = 2;
#endif
      } else {
        i2s_std_clk_config_t clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(_sampleRate);
        // AI: below section was generated by an AI
        clk_cfg.mclk_multiple = _mclkMultiple; // preserve the default 256 ratio; codecs may request another ratio
        // AI: end
#if defined(SOC_I2S_SUPPORTS_APLL)
        if (wantAPLL) clk_cfg.clk_src = I2S_CLK_SRC_APLL;
#endif
        i2s_std_slot_config_t slot_cfg;
        if (_useMSBFormat) slot_cfg = I2S_STD_MSB_SLOT_DEFAULT_CONFIG(_dataBitWidth, I2S_SLOT_MODE_MONO);     // MSB format mics (SPH0645)  note: the "narrowing conversion" error still compiles fine
        else               slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(_dataBitWidth, I2S_SLOT_MODE_MONO); // standard I2S mics
        slot_cfg.slot_mask = _slotMask;                    // left / right channel selection
        i2s_std_config_t std_cfg = {
          .clk_cfg  = clk_cfg,
          .slot_cfg = slot_cfg,
          .gpio_cfg = {
            .mclk = (mclkPin == I2S_PIN_NO_CHANGE) ? I2S_GPIO_UNUSED : (gpio_num_t)mclkPin,  // "classic" ESP32 supports MCK on GPIO0/GPIO1/GPIO3 only
            .bclk = (gpio_num_t)i2sckPin,
            .ws   = (gpio_num_t)i2swsPin,
            .dout = I2S_GPIO_UNUSED,
            .din  = (gpio_num_t)i2ssdPin,
            .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false },
          },
        };
        err = i2s_channel_init_std_mode(_rx_handle, &std_cfg);
        _bytesPerSample = (_dataBitWidth == I2S_DATA_BIT_WIDTH_32BIT) ? 4 : 2;
      }
      if (err != ESP_OK) {
        DEBUGSR_PRINTF("AR: Failed to configure I2S channel: %d\n", err);
        i2s_del_channel(_rx_handle);
        _rx_handle = nullptr;
        return;
      }

      err = i2s_channel_enable(_rx_handle);
      if (err != ESP_OK) {
        DEBUGSR_PRINTF("AR: Failed to enable I2S channel: %d\n", err);
        i2s_del_channel(_rx_handle);
        _rx_handle = nullptr;
        return;
      }

      DEBUGSR_PRINTF("AR: I2S driver %s aPLL.\n", wantAPLL ? "uses":"without");
      DEBUGSR_PRINTF("AR: %d bits, Sample scaling factor = %6.4f\n",  int(_bytesPerSample) * 8, _sampleScale);
      if (usePDM) {
          DEBUGSR_PRINTLN("AR: I2S driver installed in PDM MASTER mode.");
      } else { 
          DEBUGSR_PRINTLN("AR: I2S driver installed in MASTER mode.");
      }
      _initialized = true;
    }

    virtual void deinitialize() {
      _initialized = false;
      if (_rx_handle != nullptr) {
        i2s_channel_disable(_rx_handle);
        i2s_del_channel(_rx_handle);
        _rx_handle = nullptr;
      }
      // release the pins
      if (_wsPin != I2S_PIN_NO_CHANGE) PinManager::deallocatePin(_wsPin, PinOwner::UM_Audioreactive);
      if (_sdPin != I2S_PIN_NO_CHANGE) PinManager::deallocatePin(_sdPin, PinOwner::UM_Audioreactive);
      if (_ckPin != I2S_PIN_NO_CHANGE) PinManager::deallocatePin(_ckPin, PinOwner::UM_Audioreactive);
      if (_mclkPin != I2S_PIN_NO_CHANGE) PinManager::deallocatePin(_mclkPin, PinOwner::UM_Audioreactive);
    }

    virtual void getSamples(FFTsampleType *buffer, uint16_t num_samples) {
      if (_initialized) {
        esp_err_t err;
        size_t bytes_read = 0;        /* Counter variable to check if we actually got enough data */

        const size_t bytes_wanted = (size_t)num_samples * _bytesPerSample;
        uint8_t rawBuf[bytes_wanted]; // intermediate sample storage on stack

        err = i2s_channel_read(_rx_handle, rawBuf, bytes_wanted, &bytes_read, portMAX_DELAY);
        if (err != ESP_OK) {
          DEBUGSR_PRINTF("Failed to get samples: %d\n", err);
          return;
        }

        // For correct operation, we need to read exactly sizeof(samples) bytes from i2s
        if (bytes_read != bytes_wanted) {
          DEBUGSR_PRINTF("Failed to get enough samples: wanted: %d read: %d\n", bytes_wanted, bytes_read);
          return;
        }

        // Store samples in sample buffer
        for (int i = 0; i < num_samples; i++) {
          I2S_datatype newSample;
          if (_bytesPerSample == 4) newSample = ((const int32_t *)rawBuf)[i];
          else                      newSample = (I2S_datatype)((const int16_t *)rawBuf)[i];
          newSample = postProcessSample(newSample);  // perform postprocessing (needed for ADC samples)

#if !defined(UM_AUDIOREACTIVE_USE_INTEGER_FFT)
          float currSample = (_bytesPerSample == 4) ? ((float)newSample / 65536.0f) : (float)newSample;  // 32bit input -> 16bit, keeping lower 16bits as decimal places
          buffer[i] = currSample;
          buffer[i] *= _sampleScale;                               // scale samples
#else
          // note on sample scaling: scaling is only used for inputs with master clock and those are better suited for ESP32 or S3
          // execution speed is critical on single core MCUs
          int16_t currSample = (_bytesPerSample == 4) ? (int16_t)(newSample >> 16) : (int16_t)newSample;  // no sample scaling, just shift down to 16bit
          buffer[i] = currSample;
#endif
        }
      }
    }

  protected:
    i2s_chan_handle_t _rx_handle = nullptr;
    i2s_data_bit_width_t _dataBitWidth = I2S_DATA_BIT_WIDTH_32BIT;
    i2s_std_slot_mask_t _slotMask = AR_MIC_SLOT_MASK;
    // AI: below section was generated by an AI
    i2s_mclk_multiple_t _mclkMultiple = I2S_MCLK_MULTIPLE_256; // ES8388 uses 256; ES7210 requires 512
    // AI: end
    uint8_t _bytesPerSample = 4;
    bool _useMSBFormat = false;          // set by SPH0645 - selects MSB slot format instead of Philips
    int8_t _wsPin = I2S_PIN_NO_CHANGE;
    int8_t _sdPin = I2S_PIN_NO_CHANGE;
    int8_t _ckPin = I2S_PIN_NO_CHANGE;
    int8_t _mclkPin = I2S_PIN_NO_CHANGE;
};

/*
 * ES7210 Microphone
 *
 * Generic ES7210 I2S ADC source for AudioReactive.
 *
 * WLED samples at 22050 Hz. The ES7210 is configured for:
 *   - 22050 Hz LRCK
 *   - 11.2896 MHz MCLK (512 * sample rate)
 *   - 24-bit I2S output
 *   - MIC1 / MIC2 enabled
 *
 * Board-specific pin assignments remain in the build configuration.
 */
#ifndef ES7210_ADDR
#define ES7210_ADDR 0x40
#endif

#if defined(SR_DMTYPE) && (SR_DMTYPE == 10) && (ESP_IDF_VERSION_MAJOR < 5)
#error "ES7210 audio source requires ESP-IDF 5.x or newer"
#endif

#if ESP_IDF_VERSION_MAJOR >= 5
// AI: below section was generated by an AI
class ES7210Source : public I2SSource {
  private:
    struct RegisterValue {
      uint8_t reg;
      uint8_t value;
    };

    bool _es7210I2cWrite(uint8_t reg, uint8_t value) {
      Wire.beginTransmission(ES7210_ADDR);
      Wire.write(reg);
      Wire.write(value);

      uint8_t i2cErr = Wire.endTransmission();

      if (i2cErr != 0) {
        DEBUGSR_PRINTF("AR: ES7210 I2C write failed with error=%d (addr=0x%X, reg=0x%X, val=0x%X).\n",
                       i2cErr, ES7210_ADDR, reg, value);
        return false;
      }

      return true;
    }

    bool _es7210InitAdc() {
      if (_sampleRate != 22050) {
        DEBUGSR_PRINTF("AR: ES7210 requires 22050 Hz sampling; requested %u Hz.\n", (unsigned)_sampleRate);
        return false;
      }

      // Reset before applying the ES7210 ADC profile.
      if (!_es7210I2cWrite(0x00, 0xFF)) {
        return false;
      }

      delay(1);

      /*
       * The CoreS3 hardware-validated ES7210 sequence is retained for
       * analog power, microphone bias, HPF and MIC1/MIC2 selection.
       *
       * The clock and sample-format registers are changed from the old
       * 16 kHz / 16-bit profile to WLED's standard:
       *
       *   22050 Hz
       *   MCLK = 22050 * 512 = 11.2896 MHz
       *   24-bit I2S
       *
       * ES7210 22.05 kHz coefficient:
       *   REG02 = 0x81
       *   REG07 = 0x20
       *   REG04 = 0x02
       *   REG05 = 0x00
       *
       * ES7210 24-bit sample format:
       *   REG11 = 0x00
       */
      static constexpr RegisterValue registers[] = {
        { 0x00, 0x41 },
        { 0x01, 0x1F },
        { 0x06, 0x00 },
        { 0x07, 0x20 },
        { 0x08, 0x10 },
        { 0x09, 0x30 },
        { 0x0A, 0x30 },

        { 0x20, 0x0A },
        { 0x21, 0x2A },
        { 0x22, 0x0A },
        { 0x23, 0x2A },

        // 22.05 kHz with 11.2896 MHz MCLK.
        { 0x02, 0x81 },
        { 0x04, 0x02 },
        { 0x05, 0x00 },

        // 24-bit I2S output.
        { 0x11, 0x00 },

        // Analog / microphone configuration.
        { 0x40, 0x42 },
        { 0x41, 0x70 },
        { 0x42, 0x70 },

        // MIC1 / MIC2 enabled using the validated gain profile.
        { 0x43, 0x1B },
        { 0x44, 0x1B },

        // MIC3 / MIC4 remain unused.
        { 0x45, 0x00 },
        { 0x46, 0x00 },
        { 0x47, 0x00 },
        { 0x48, 0x00 },
        { 0x49, 0x00 },
        { 0x4A, 0x00 },

        { 0x4B, 0x00 },
        { 0x4C, 0xFF },

        // Enable the required ES7210 clocks.
        { 0x01, 0x14 }
      };

      for (const auto& item : registers) {
        if (!_es7210I2cWrite(item.reg, item.value)) {
          return false;
        }
      }

      return true;
    }

  public:
    ES7210Source(SRate_t sampleRate, int blockSize, float sampleScale = 1.0f) : I2SSource(sampleRate, blockSize, sampleScale) {

      /*
       * ES7210 22.05 kHz uses an 11.2896 MHz master clock.
       * 22050 * 512 = 11289600.
       *
       * Keep the standard WLED I2S source and request the supported
       * 512x MCLK multiplier from the ESP-IDF standard I2S driver.
       */
      _mclkMultiple = I2S_MCLK_MULTIPLE_512;
    }

    void initialize(int8_t i2swsPin, int8_t i2ssdPin, int8_t i2sckPin, int8_t mclkPin) override {
      DEBUGSR_PRINTLN(F("ES7210Source:: initialize();"));

      if ((i2c_sda < 0) || (i2c_scl < 0)) {
        DEBUGSR_PRINTLN(F("AR: ES7210 requires global I2C pins."));
        return;
      }

      if ((i2swsPin < 0) || (i2ssdPin < 0) || (i2sckPin < 0) || (mclkPin < 0)) {
        DEBUGSR_PRINTF("\nAR: invalid ES7210 I2S pins: WS=%d, SD=%d, SCK=%d, MCLK=%d\n", i2swsPin, i2ssdPin, i2sckPin, mclkPin);
        return;
      }

      if (!_es7210InitAdc()) {
        DEBUGSR_PRINTLN(F("AR: ES7210 codec initialization failed."));
        return;
      }

      /*
       * Standard I2SSource owns:
       *   - PinManager allocation
       *   - I2S channel allocation
       *   - I2S driver lifecycle
       *   - standard sample acquisition
       */
      I2SSource::initialize(i2swsPin, i2ssdPin, i2sckPin, mclkPin);
    }
};
// AI: end
#endif // ESP_IDF_VERSION_MAJOR >= 5

/* ES7243 Microphone
   This is an I2S microphone that requires initialization over
   I2C before I2S data can be received
*/
class ES7243 : public I2SSource {
  private:

    void _es7243I2cWrite(uint8_t reg, uint8_t val) {
      #ifndef ES7243_ADDR
        #define ES7243_ADDR 0x13   // default address
      #endif
      Wire.beginTransmission(ES7243_ADDR);
      Wire.write((uint8_t)reg);
      Wire.write((uint8_t)val);
      uint8_t i2cErr = Wire.endTransmission();  // i2cErr == 0 means OK
      if (i2cErr != 0) {
        DEBUGSR_PRINTF("AR: ES7243 I2C write failed with error=%d  (addr=0x%X, reg 0x%X, val 0x%X).\n", i2cErr, ES7243_ADDR, reg, val);
      }
    }

    void _es7243InitAdc() {
      _es7243I2cWrite(0x00, 0x01);
      _es7243I2cWrite(0x06, 0x00);
      _es7243I2cWrite(0x05, 0x1B);
      _es7243I2cWrite(0x01, 0x00); // 0x00 for 24 bit to match INMP441 - not sure if this needs adjustment to get 16bit samples from I2S
      _es7243I2cWrite(0x08, 0x43);
      _es7243I2cWrite(0x05, 0x13);
    }

public:
    ES7243(SRate_t sampleRate, int blockSize, float sampleScale = 1.0f) :
      I2SSource(sampleRate, blockSize, sampleScale) {
      _slotMask = I2S_STD_SLOT_RIGHT;   // right channel via slot mask
    };

    void initialize(int8_t i2swsPin, int8_t i2ssdPin, int8_t i2sckPin, int8_t mclkPin) {
      DEBUGSR_PRINTLN("ES7243:: initialize();");
      if ((i2sckPin < 0) || (mclkPin < 0)) {
        DEBUGSR_PRINTF("\nAR: invalid I2S pin: SCK=%d, MCLK=%d\n", i2sckPin, mclkPin); 
        return;
      }

      // First route mclk, then configure ADC over I2C, then configure I2S
      _es7243InitAdc();
      I2SSource::initialize(i2swsPin, i2ssdPin, i2sckPin, mclkPin);
    }

    void deinitialize() {
      I2SSource::deinitialize();
    }
};

/* ES8388 Sound Module
   This is an I2S sound processing unit that requires initialization over
   I2C before I2S data can be received. 
*/
class ES8388Source : public I2SSource {
  private:

    void _es8388I2cWrite(uint8_t reg, uint8_t val) {
#ifndef ES8388_ADDR
      Wire.beginTransmission(0x10);
      #define ES8388_ADDR 0x10   // default address
#else
      Wire.beginTransmission(ES8388_ADDR);
#endif
      Wire.write((uint8_t)reg);
      Wire.write((uint8_t)val);
      uint8_t i2cErr = Wire.endTransmission();  // i2cErr == 0 means OK
      if (i2cErr != 0) {
        DEBUGSR_PRINTF("AR: ES8388 I2C write failed with error=%d  (addr=0x%X, reg 0x%X, val 0x%X).\n", i2cErr, ES8388_ADDR, reg, val);
      }
    }

    void _es8388InitAdc() {
      // https://dl.radxa.com/rock2/docs/hw/ds/ES8388%20user%20Guide.pdf Section 10.1
      // http://www.everest-semi.com/pdf/ES8388%20DS.pdf Better spec sheet, more clear. 
      // https://docs.google.com/spreadsheets/d/1CN3MvhkcPVESuxKyx1xRYqfUit5hOdsG45St9BCUm-g/edit#gid=0 generally
      // Sets ADC to around what AudioReactive expects, and loops line-in to line-out/headphone for monitoring.
      // Registries are decimal, settings are binary as that's how everything is listed in the docs
      // ...which makes it easier to reference the docs.
      //
      _es8388I2cWrite( 8,0b00000000); // I2S to slave
      _es8388I2cWrite( 2,0b11110011); // Power down DEM and STM
      _es8388I2cWrite(43,0b10000000); // Set same LRCK
      _es8388I2cWrite( 0,0b00000101); // Set chip to Play & Record Mode
      _es8388I2cWrite(13,0b00000010); // Set MCLK/LRCK ratio to 256
      _es8388I2cWrite( 1,0b01000000); // Power up analog and lbias
      _es8388I2cWrite( 3,0b00000000); // Power up ADC, Analog Input, and Mic Bias
      _es8388I2cWrite( 4,0b11111100); // Power down DAC, Turn on LOUT1 and ROUT1 and LOUT2 and ROUT2 power
      _es8388I2cWrite( 2,0b01000000); // Power up DEM and STM and undocumented bit for "turn on line-out amp"

      // #define use_es8388_mic

    #ifdef use_es8388_mic
      // The mics *and* line-in are BOTH connected to LIN2/RIN2 on the AudioKit
      // so there's no way to completely eliminate the mics. It's also hella noisy. 
      // Line-in works OK on the AudioKit, generally speaking, as the mics really need
      // amplification to be noticeable in a quiet room. If you're in a very loud room, 
      // the mics on the AudioKit WILL pick up sound even in line-in mode. 
      // TL;DR: Don't use the AudioKit for anything, use the LyraT. 
      //
      // The LyraT does a reasonable job with mic input as configured below.

      // Pick one of these. If you have to use the mics, use a LyraT over an AudioKit if you can:
      _es8388I2cWrite(10,0b00000000); // Use Lin1/Rin1 for ADC input (mic on LyraT)
      //_es8388I2cWrite(10,0b01010000); // Use Lin2/Rin2 for ADC input (mic *and* line-in on AudioKit)
      
      _es8388I2cWrite( 9,0b10001000); // Select Analog Input PGA Gain for ADC to +24dB (L+R)
      _es8388I2cWrite(16,0b00000000); // Set ADC digital volume attenuation to 0dB (left)
      _es8388I2cWrite(17,0b00000000); // Set ADC digital volume attenuation to 0dB (right)
      _es8388I2cWrite(38,0b00011011); // Mixer - route LIN1/RIN1 to output after mic gain

      _es8388I2cWrite(39,0b01000000); // Mixer - route LIN to mixL, +6dB gain
      _es8388I2cWrite(42,0b01000000); // Mixer - route RIN to mixR, +6dB gain
      _es8388I2cWrite(46,0b00100001); // LOUT1VOL - 0b00100001 = +4.5dB
      _es8388I2cWrite(47,0b00100001); // ROUT1VOL - 0b00100001 = +4.5dB
      _es8388I2cWrite(48,0b00100001); // LOUT2VOL - 0b00100001 = +4.5dB
      _es8388I2cWrite(49,0b00100001); // ROUT2VOL - 0b00100001 = +4.5dB

      // Music ALC - the mics like Auto Level Control
      // You can also use this for line-in, but it's not really needed.
      //
      _es8388I2cWrite(18,0b11111000); // ALC: stereo, max gain +35.5dB, min gain -12dB 
      _es8388I2cWrite(19,0b00110000); // ALC: target -1.5dB, 0ms hold time
      _es8388I2cWrite(20,0b10100110); // ALC: gain ramp up = 420ms/93ms, gain ramp down = check manual for calc
      _es8388I2cWrite(21,0b00000110); // ALC: use "ALC" mode, no zero-cross, window 96 samples
      _es8388I2cWrite(22,0b01011001); // ALC: noise gate threshold, PGA gain constant, noise gate enabled 
    #else
      _es8388I2cWrite(10,0b01010000); // Use Lin2/Rin2 for ADC input ("line-in")
      _es8388I2cWrite( 9,0b00000000); // Select Analog Input PGA Gain for ADC to 0dB (L+R)
      _es8388I2cWrite(16,0b01000000); // Set ADC digital volume attenuation to -32dB (left)
      _es8388I2cWrite(17,0b01000000); // Set ADC digital volume attenuation to -32dB (right)
      _es8388I2cWrite(38,0b00001001); // Mixer - route LIN2/RIN2 to output

      _es8388I2cWrite(39,0b01010000); // Mixer - route LIN to mixL, 0dB gain
      _es8388I2cWrite(42,0b01010000); // Mixer - route RIN to mixR, 0dB gain
      _es8388I2cWrite(46,0b00011011); // LOUT1VOL - 0b00011110 = +0dB, 0b00011011 = LyraT balance fix
      _es8388I2cWrite(47,0b00011110); // ROUT1VOL - 0b00011110 = +0dB
      _es8388I2cWrite(48,0b00011110); // LOUT2VOL - 0b00011110 = +0dB
      _es8388I2cWrite(49,0b00011110); // ROUT2VOL - 0b00011110 = +0dB
    #endif

    }

  public:
    ES8388Source(SRate_t sampleRate, int blockSize, float sampleScale = 1.0f, bool i2sMaster=true) :
      I2SSource(sampleRate, blockSize, sampleScale) {
      _slotMask = I2S_STD_SLOT_LEFT;    // left channel via slot mask
    };

    void initialize(int8_t i2swsPin, int8_t i2ssdPin, int8_t i2sckPin, int8_t mclkPin) {
      DEBUGSR_PRINTLN("ES8388Source:: initialize();");
      if ((i2sckPin < 0) || (mclkPin < 0)) {
        DEBUGSR_PRINTF("\nAR: invalid I2S pin: SCK=%d, MCLK=%d\n", i2sckPin, mclkPin); 
        return;
      }

      // First route mclk, then configure ADC over I2C, then configure I2S
      _es8388InitAdc();
      I2SSource::initialize(i2swsPin, i2ssdPin, i2sckPin, mclkPin);
    }

    void deinitialize() {
      I2SSource::deinitialize();
    }

};

/* Analog input using ADC continuous sampling  (IDF V5 and up only)
   uses one ADC1 pin sampled by the ADC digital controller with DMA
   notes:
   - on "classic" ESP32 the ADC uses the I2S0 DMA path
   - the conversion frame contains channel + sample, similar to the legacy driver,
     so the "rogue sample" filtering from the original driver can be kept (TODO: should it? or was that a workaround for a bug? Or is it to support analogRead() between samples?)
*/
#if defined(AR_ANALOG_MIC_ADC_CONTINUOUS)
class AdcContinuousSource : public AudioSource {
  public:
    AdcContinuousSource(SRate_t sampleRate, int blockSize, float sampleScale = 1.0f) :
      AudioSource(sampleRate, blockSize, sampleScale) {}

    /* identify Audiosource type - ADC analog (same type as legacy I2S-ADC, so callers treat it identically) */
    AudioSourceType getType(void) {return(Type_I2SAdc);}

    void initialize(int8_t audioPin, int8_t = I2S_PIN_NO_CHANGE, int8_t = I2S_PIN_NO_CHANGE, int8_t = I2S_PIN_NO_CHANGE) {
      DEBUGSR_PRINTLN("AdcContinuousSource:: initialize().");
      if(!PinManager::allocatePin(audioPin, false, PinOwner::UM_Audioreactive)) {
        DEBUGSR_PRINTF("failed to allocate GPIO for audio analog input: %d\n", audioPin);
        return;
      }
      _audioPin = audioPin;

      if (!WLEDAdcManager::instance().begin((uint8_t)_audioPin, (uint32_t)_sampleRate, (uint16_t)_blockSize)) {
        DEBUGSR_PRINTF("Failed to initialize ADC manager for analog audio input: %d\n", _audioPin);
        PinManager::deallocatePin(_audioPin, PinOwner::UM_Audioreactive);
        _audioPin = -1;
        return;
      }
      _initialized = true;
    }

    void getSamples(FFTsampleType *buffer, uint16_t num_samples) {
      if (_initialized && num_samples > 0) {
        int16_t rawBuf[num_samples];
        uint16_t samplesRead = WLEDAdcManager::instance().readSamples(rawBuf, num_samples, 5);
        if (samplesRead != num_samples) {
          memset(buffer, 0, num_samples * sizeof(FFTsampleType)); // clear the buffer, it contains FFT data from last round
          DEBUGSR_PRINTF("AR partial ADC read (requested %d, got %d)\n", num_samples, samplesRead);
        }

        for (int i = 0; i < samplesRead; i++) {
          int16_t finalSample = _postProcessAdcSample(rawBuf[i]);

#if !defined(UM_AUDIOREACTIVE_USE_INTEGER_FFT)
          float currSample = (float)finalSample;
          buffer[i] = currSample;
          buffer[i] *= _sampleScale;                          // scale samples (1.0f for ADC source)
#else
          buffer[i] = finalSample;
#endif
        }
      }
    }

    void deinitialize() {
      PinManager::deallocatePin(_audioPin, PinOwner::UM_Audioreactive);
      _initialized = false;
      WLEDAdcManager::instance().end();
    }

  private:
    /* decode one ADC conversion frame, filter rogue samples, apply low-pass filter.
       Mimics the scaling of the legacy I2S-ADC driver: 12bit unsigned -> signed 10bit range */
    int16_t _postProcessAdcSample(int16_t rawSample) {
      int finalSample = (int(rawSample) - 2048);  // center at 0 TODO: the original ESP32 adc driver scales down to 10bits but that makes MAX9814 mic very insensitive, I see no noise using all bits (we got squelch if its an issue)

      finalSample = (3 * finalSample + _lastADCsample) >> 2;  // apply low-pass filter (2-tap FIR) gets rid of high freqency noise and aliasing
      //finalSample = (finalSample + _lastADCsample) >> 1;      // apply stronger low-pass filter (2-tap FIR)
      // TODO: IDF V5 ADC sampling supports doing on-the-fly IIR filtering while sampling, the minimum filter may already be too strong though

      _lastADCsample = finalSample;                            // update ADC last sample
      return (int16_t)finalSample;
    }

    int8_t _audioPin = -1;
    int _lastADCsample = 0; // for filtering
};
#endif // AR_ANALOG_MIC_ADC_CONTINUOUS

/* SPH0645 Microphone
   This is an I2S microphone with some timing quirks that need
   special consideration.
*/

// https://github.com/espressif/esp-idf/issues/7192  SPH0645 i2s microphone issue when migrate from legacy esp-idf version (IDFGH-5453)
// a user recommended this: Try to set .communication_format to I2S_COMM_FORMAT_STAND_I2S and call i2s_set_clk() after i2s_set_pin().
// note: with the IDF V5 I2S driver the MSB slot format is selected via I2S_STD_MSB_SLOT_DEFAULT_CONFIG instead of the I2S_RX_MSB_SHIFT register poke.
class SPH0654 : public I2SSource {
  public:
    SPH0654(SRate_t sampleRate, int blockSize, float sampleScale = 1.0f) :
      I2SSource(sampleRate, blockSize, sampleScale)
    {
      _useMSBFormat = true;  // SPH0645 sends MSB format (no 1-bit shift like Philips) - handled by the slot config
    }

    void initialize(int8_t i2swsPin, int8_t i2ssdPin, int8_t i2sckPin, int8_t = I2S_PIN_NO_CHANGE) {
      DEBUGSR_PRINTLN("SPH0654:: initialize();");
      I2SSource::initialize(i2swsPin, i2ssdPin, i2sckPin);
#if defined(CONFIG_IDF_TARGET_ESP32)
      // MSB format is already selected via _useMSBFormat (slot config) - only the timing tweak remains.
      // TODO: test if this is still needed with the V5 driver and remove it if possible.
      REG_SET_BIT(I2S_TIMING_REG(I2S_NUM_0), BIT(9));
#else
      #warning FIX ME! Please.
#endif
    }
};
#endif
