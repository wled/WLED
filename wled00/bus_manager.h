#pragma once
#ifndef BusManager_h
#define BusManager_h

#ifdef WLED_ENABLE_HUB75MATRIX

#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <ESP32-VirtualMatrixPanel-I2S-DMA.h>
#include "src/dependencies/fastled_slim/fastled_slim.h"

#endif
/*
 * Class for addressing various light types
 */

#include "const.h"
#include "bus_config.h"
#include "colors.h"
#include "pin_manager.h"
#include <vector>
#include <memory>
#ifdef ARDUINO_ARCH_ESP32
#include "asyncDNS.h"
#endif

#if __cplusplus >= 201402L
using std::make_unique;
#else
// Really simple C++11 shim for non-array case; implementation from cppreference.com
template<class T, class... Args>
std::unique_ptr<T>
make_unique(Args&&... args)
{
    return std::unique_ptr<T>(new T(std::forward<Args>(args)...));
}
#endif

// enable additional debug output
#if defined(WLED_DEBUG_HOST)
  #include "net_debug.h"
  #define DEBUGOUT NetDebug
#else
  #define DEBUGOUT Serial
#endif

#ifdef WLED_DEBUG_BUS
  #ifndef ESP8266
  #include <rom/rtc.h>
  #endif
  #define DEBUGBUS_PRINT(x) DEBUGOUT.print(x)
  #define DEBUGBUS_PRINTLN(x) DEBUGOUT.println(x)
  #define DEBUGBUS_PRINTF(x...) DEBUGOUT.printf(x)
  #define DEBUGBUS_PRINTF_P(x...) DEBUGOUT.printf_P(x)
#else
  #define DEBUGBUS_PRINT(x)
  #define DEBUGBUS_PRINTLN(x)
  #define DEBUGBUS_PRINTF(x...)
  #define DEBUGBUS_PRINTF_P(x...)
#endif

//colors.cpp
uint16_t approximateKelvinFromRGB(uint32_t rgb);

#define GET_BIT(var,bit)    (((var)>>(bit))&0x01)
#define SET_BIT(var,bit)    ((var)|=(uint16_t)(0x0001<<(bit)))
#define UNSET_BIT(var,bit)  ((var)&=(~(uint16_t)(0x0001<<(bit))))

// Defines an LED Strip and its color ordering.
typedef struct {
  uint16_t start;
  uint16_t len;
  uint8_t colorOrder;
} ColorOrderMapEntry;

struct ColorOrderMap {
    bool add(uint16_t start, uint16_t len, uint8_t colorOrder);

    inline uint8_t count() const { return _mappings.size(); }
    inline void reserve(size_t num) { _mappings.reserve(num); }

    void reset() {
      _mappings.clear();
      _mappings.shrink_to_fit();
    }

    const ColorOrderMapEntry* get(uint8_t n) const {
      if (n >= count()) return nullptr;
      return &(_mappings[n]);
    }

    [[gnu::hot]] uint8_t getPixelColorOrder(uint16_t pix, uint8_t defaultColorOrder) const;

  private:
    std::vector<ColorOrderMapEntry> _mappings;
};


//parent class of BusDigital, BusPwm, and BusNetwork
class Bus {
  public:
    Bus(uint8_t type, uint16_t start, uint8_t aw, uint16_t len = 1, bool reversed = false, bool refresh = false)
    : _type(type)
    , _bri16(255U << 8)
    , _totalBusBri(255)
    , _start(start)
    , _len(std::max(len,(uint16_t)1))
    , _reversed(reversed)
    , _valid(false)
    , _needsRefresh(refresh)
    , _colorCalCfg(colorCalDefaults())
    {
      _autoWhiteMode = Bus::hasWhite(type) ? aw : RGBW_MODE_MANUAL_ONLY;
    };

    virtual ~Bus() { if (_cal && _cal != _gCal) { colorCalInvalidateCache(_cal); delete _cal; } } //throw the bus under the bus

    virtual void     begin()                                    {};
    virtual void     show()                                     = 0;
    virtual bool     canShow() const                            { return true; }
    virtual void     clearPixels()                              {} // zero encode buffer to black (no-op for non-digital buses)
    virtual void     setStatusPixel(uint32_t c)                 {}
    virtual void     setPixelColor(unsigned pix, uint32_t c)    = 0;
    virtual void     setBrightness(uint8_t b)                   { setBrightness16((uint16_t)b << 8); };
    virtual void     setBrightness16(uint16_t b)                { _bri16 = b; };
    virtual void     setColorOrder(uint8_t co)                  {}
    virtual uint32_t getPixelColor(unsigned pix) const          { return 0; }
    virtual size_t   getPins(uint8_t* pinArray = nullptr) const { return 0; }
    virtual uint16_t getLength() const                          { return _len; }
    virtual uint8_t  getColorOrder() const                      { return COL_ORDER_RGB; }
    virtual unsigned skippedLeds() const                        { return 0; }
    virtual uint16_t getFrequency() const                       { return 0U; }
    virtual uint16_t getLEDCurrent() const                      { return 0; }
    virtual uint16_t getUsedCurrent() const                     { return 0; }
    virtual uint16_t getMaxCurrent() const                      { return 0; }
    virtual uint8_t  getDriverType() const                      { return BUSDRV_RMT; }  // default to RMT (overridden by BusDigital)
    virtual size_t   getBusSize() const                         { return sizeof(Bus); } // currently unused
    virtual const String getCustomText() const                  { return String(); }

    inline  bool     hasRGB() const                             { return _hasRgb; }
    inline  bool     hasWhite() const                           { return _hasWhite; }
    inline  bool     hasCCT() const                             { return _hasCCT; }
    inline  bool     isDigital() const                          { return isDigital(_type); }
    inline  bool     is2Pin() const                             { return is2Pin(_type); }
    inline  bool     isOnOff() const                            { return isOnOff(_type); }
    inline  bool     isPWM() const                              { return isPWM(_type); }
    inline  bool     isVirtual() const                          { return isVirtual(_type); }
    inline  bool     is16bit() const                            { const WLEDpixelBus::BusProperties *p = getBusProperties(); return p && p->is16bit; }
    virtual bool     isPlaceholder() const                      { return false; }
    inline  bool     mustRefresh() const                        { return mustRefresh(_type); }
    inline  void     setReversed(bool reversed)                 { _reversed = reversed; }
    inline  void     setStart(uint16_t start)                   { _start = start; }
    inline  void     setAutoWhiteMode(uint8_t m)                { if (m < 5) _autoWhiteMode = m; }
    inline  uint8_t  getAutoWhiteMode() const                   { return _autoWhiteMode; }
    inline  uint16_t getStart() const                           { return _start; }
    inline  uint8_t  getType() const                            { return _type; } // 7-bit bus index, highest bit is "off refresh"
    inline  bool     isOk() const                               { return _valid; }
    inline  bool     isReversed() const                         { return _reversed; }
    inline  bool     isOffRefreshRequired() const               { return _needsRefresh; }
    inline  bool     containsPixel(uint16_t pix) const          { return pix >= _start && pix < _start + _len; }
    inline  uint8_t  getBusSpeedFactor() const                  { return _busSpeedFactor; }
    virtual const WLEDpixelBus::BusProperties* getBusProperties() const { return nullptr; } // nullptr for non-digital buses

    // Type traits delegate to the free functions in bus_config.h (single source of truth).
    static constexpr size_t getNumberOfPins(uint8_t type)       { return busTypeGetNumberOfPins(type); }
    static constexpr size_t getNumberOfChannels(uint8_t type)   { return busTypeGetNumberOfChannels(type); }
    static constexpr bool  hasRGB(uint8_t type)       { return busTypeHasRGB(type); }
    static constexpr bool  hasWhite(uint8_t type)     { return busTypeHasWhite(type); }
    static constexpr bool  hasCCT(uint8_t type)       { return busTypeHasCCT(type); }
    static constexpr bool  isTypeValid(uint8_t type)  { return busTypeIsValid(type); }
    static constexpr bool  isDigital(uint8_t type)    { return busTypeIsDigital(type); }
    static constexpr bool  is2Pin(uint8_t type)       { return busTypeIs2Pin(type); }
    static constexpr bool  isOnOff(uint8_t type)      { return busTypeIsOnOff(type); }
    static constexpr bool  isPWM(uint8_t type)        { return busTypeIsPWM(type); }
    static constexpr bool  isVirtual(uint8_t type)    { return busTypeIsVirtual(type); }
    static constexpr bool  isHub75(uint8_t type)      { return busTypeIsHub75(type); }
    static constexpr bool  is16bit(uint8_t type)      { return busTypeIs16bit(type); }
    static constexpr bool  mustRefresh(uint8_t type)  { return busTypeMustRefresh(type); }
    static constexpr int   numPWMPins(uint8_t type)   { return busTypeNumPWMPins(type); }

    static inline int16_t  getCCT()                   { return _cct; }
    static inline void     setGlobalAWMode(uint8_t m) { if (m < 5) _gAWM = m; else _gAWM = AW_GLOBAL_DISABLED; }
    static inline uint8_t  getGlobalAWMode()          { return _gAWM; }
    static inline void     setCCT(int16_t cct)        { _cct = cct; }
    static inline int8_t   getCCTBlend()              { return (_cctBlend * 100 + (_cctBlend >= 0 ? 64 : -64)) / 127; } // returns -100 to +100, +/-100% = +/-127. +/-64 for rounding 
    static inline void     setCCTBlend(int8_t b) {    // input is -100 to +100
      _cctBlend = (std::max(-100, std::min(100, (int)b)) * 127 + (b >= 0 ? 50 : -50)) / 100; // +/-50 for rounding, b=+/-100% -> +/-127
      //compile-time limiter for hardware that can't power both white channels at max
      #ifdef WLED_MAX_CCT_BLEND
        if (_cctBlend > WLED_MAX_CCT_BLEND) _cctBlend = WLED_MAX_CCT_BLEND;
      #endif
    }
    static CctPixel calculateCCT(uint32_t c, int16_t cctValue);

    // auto-white mode in use: global override if set, else the bus setting
    inline uint8_t               effectiveAWMode() const      { return _gAWM < AW_GLOBAL_DISABLED ? _gAWM : _autoWhiteMode; }
    uint8_t                      colorCalWhiteCh() const;
    ColorCalMode                 colorCalMode() const;
    inline bool                  hasColorCal() const          { return _cal != nullptr; }
    inline bool                  isColorCalEnabled() const    { return _colorCalEn; }
    inline const ColorCalConfig& getColorCalConfig() const    { return _colorCalCfg; }
    void                         updateColorCal();
    // stop using the global calibration state; call before freeing it
    inline void                  detachGlobalColorCal()       { if (_cal == _gCal) _cal = nullptr; }
    static void                  setGlobalColorCal(bool en, const ColorCalConfig& cfg, bool immediate = false);
    static bool                  commitPendingGlobalColorCal();
    static bool                  prepareGlobalColorCal(bool use16bit, uint8_t maxWhiteCh);
    static inline bool           hasPendingGlobalColorCal()   { return _gColorCalPending; }
    // global settings, including an update that is queued but not applied yet
    static inline bool           isGlobalColorCalEnabled()    { return _gColorCalPending ? _gColorCalPendingEn : _gColorCalEn; }
    // release the global calibration state; no bus may use it anymore
    static inline void           freeGlobalColorCal()         { if (_gCal) { colorCalInvalidateCache(_gCal); delete _gCal; _gCal = nullptr; } }
    static inline const ColorCalConfig& getGlobalColorCalConfig() { return _gColorCalPending ? _gColorCalPendingCfg : _gColorCalCfg; }

  protected:
    uint8_t  _type;
    uint16_t _bri16;         // Q8.8 bus brightness
    uint8_t  _totalBusBri;   // total brightness applied to colors in bus buffers (_bri16>>8 + ABL)
    uint8_t  _autoWhiteMode; // global Auto White Calculation override
    uint16_t _start;
    uint16_t _len;
    //struct { //using bitfield struct adds abour 250 bytes to binary size
      bool _reversed;//     : 1;
      bool _valid;//        : 1;
      bool _needsRefresh;// : 1;
      bool _hasRgb;//       : 1;
      bool _hasWhite;//     : 1;
      bool _hasCCT;//       : 1;
    //} __attribute__ ((packed));
    ColorCalState* _cal = nullptr; // active calibration: nullptr = off, _gCal = shared global state, otherwise owned by this bus
    ColorCalConfig _colorCalCfg;
    uint8_t _busSpeedFactor = 100; // percent, default 100 = default timings
    bool    _colorCalEn = false;
    static ColorCalState* _gCal;
    static uint8_t _gAWM;
    static bool    _gColorCalEn;
    static ColorCalConfig _gColorCalCfg;
    static volatile bool  _gColorCalPending; // settings queued by a network callback, applied by commitPendingGlobalColorCal()
    static bool           _gColorCalPendingEn;
    static ColorCalConfig _gColorCalPendingCfg;
    // _cct has the following meanings (see calculateCCT() & BusManager::setSegmentCCT()):
    //    -1 means to extract approximate CCT value in K from RGB (in calculateCCT())
    //    [0,255] is the exact CCT value where 0 means warm and 255 cold
    //    [1900,10060] only for color correction expressed in K (colorBalanceFromKelvin())
    static int16_t _cct;
    // _cctBlend determines WW/CW blending, see calculateCCT()
    //  < 0 - linear blending in center, single white at both ends, single white zone extends with decreased value (-127 min)
    //    0 - linear (CCT 127 => 50% warm, 50% cold)
    //   63 - semi additive/nonlinear (CCT 127 => 66% warm, 66% cold)
    //  127 - additive CCT blending (CCT 127 => 100% warm, 100% cold)
    static int8_t _cctBlend;

    uint32_t autoWhiteCalc(uint32_t c, CctPixel &cctResult, int16_t cctValue) const;
};


class BusDigital : public Bus {
  public:
    BusDigital(const BusConfig &bc);
    ~BusDigital() { cleanup(); }

    void show() override;
    bool canShow() const override;
    void clearPixels() override;
    void setStatusPixel(uint32_t c) override;
    [[gnu::hot]] void setPixelColor(unsigned pix, uint32_t c) override;
    void setColorOrder(uint8_t colorOrder) override;
    [[gnu::hot]] uint32_t getPixelColor(unsigned pix) const override;
    uint8_t  getColorOrder() const override  { return _colorOrder; }
    size_t   getPins(uint8_t* pinArray = nullptr) const override;
    unsigned skippedLeds() const override    { return _skip; }
    uint16_t getFrequency() const override   { return _frequencykHz; }
    uint16_t getLEDCurrent() const override  { return _milliAmpsPerLed; }
    uint16_t getUsedCurrent() const override { return _milliAmpsTotal; }
    uint16_t getMaxCurrent() const override  { return _milliAmpsMax; }
    uint8_t  getDriverType() const override  { return _driverType; }
    void     setCurrentLimit(uint16_t milliAmps) { _milliAmpsLimit = milliAmps; }
    void     setBrightness16(uint16_t b) override;
    void     estimateCurrent(); // estimate used current from summed colors
    void     applyBriLimit(uint8_t newBri);
    size_t   getBusSize() const override;
    bool isParHw(); // true if this bus uses a parallel hardware driver (I2S/LCD/SPI/PARLIO)
    void begin() override;
    void cleanup();
    uint32_t restoreColorLossy(uint32_t c, uint8_t restoreBri) const;
    const WLEDpixelBus::BusProperties* getBusProperties() const override { return &_properties; }

  private:
    [[gnu::noinline]] uint32_t applyColorCal8(uint32_t c, CctPixel &cct);
    uint8_t  _skip;
    uint8_t  _colorOrder;   // saved color-order byte. Encoder indices are built from it once, at creation.
    uint8_t  _protocolType; // used wire protocol: timing is shared in parallel buses, color channels can differ
    bool     _hasColorOrderMap = false;
    uint8_t  _pins[2] = {255, 255};
    uint8_t  _driverType; // BusDriverType: BUSDRV_RMT / BUSDRV_PARHW / BUSDRV_BITBANG
    uint8_t  _milliAmpsPerLed;
    uint16_t _milliAmpsMax;
    uint16_t _milliAmpsLimit;
    uint16_t _frequencykHz;
    uint32_t _colorSum = 0;           // sum of brightness-scaled channel bytes; updated in setPixelColor() when ABL active
    WLEDpixelBus::PixelBus* _busPtr = nullptr;
    WLEDpixelBus::BusProperties _properties; // configured properties retained for UI/config readback

    static uint16_t _milliAmpsTotal; // is overwitten/recalculated on each show()
};


class BusPwm : public Bus {
  public:
    BusPwm(const BusConfig &bc);
    ~BusPwm() { cleanup(); }

    void setPixelColor(unsigned pix, uint32_t c) override;
    uint32_t getPixelColor(unsigned pix) const override; //does no index check
    size_t   getPins(uint8_t* pinArray = nullptr) const override;
    uint16_t getFrequency() const override { return _frequency; }
    size_t   getBusSize() const override   { return sizeof(BusPwm); }
    void show() override;
    inline void cleanup() { deallocatePins(); }

  private:
    uint8_t _pins[OUTPUT_MAX_PINS];
    uint32_t _color = 0;
    int16_t  _PWMcct = -1;
    #ifdef ARDUINO_ARCH_ESP32
    uint8_t _ledcStart;
    #endif
    uint8_t _depth;
    uint16_t _frequency;

    void deallocatePins();
    bool applyColorCalPwm(uint32_t c, int16_t PWMcct, float pwmBri, unsigned* duty);
};


class BusOnOff : public Bus {
  public:
    BusOnOff(const BusConfig &bc);
    ~BusOnOff() { cleanup(); }

    void setPixelColor(unsigned pix, uint32_t c) override;
    uint32_t getPixelColor(unsigned pix) const override;
    size_t   getPins(uint8_t* pinArray) const override;
    size_t   getBusSize() const override { return sizeof(BusOnOff); }
    void show() override;
    inline void cleanup() { PinManager::deallocatePin(_pin, PinOwner::BusOnOff); }

  private:
    uint8_t _pin = 255;
    uint8_t _data = 0;
};


class BusNetwork : public Bus {
  public:
    BusNetwork(const BusConfig &bc);
    ~BusNetwork() { cleanup(); }

    bool canShow() const override  { return !_broadcastLock; } // this should be a return value from UDP routine if it is still sending data out
    [[gnu::hot]] void setPixelColor(unsigned pix, uint32_t c) override;
    [[gnu::hot]] uint32_t getPixelColor(unsigned pix) const override;
    size_t getPins(uint8_t* pinArray = nullptr) const override;
    size_t getBusSize() const override  { return sizeof(BusNetwork) + (isOk() ? _len * _UDPchannels : 0); }
    void   show() override;
    void   cleanup();
    #ifdef ARDUINO_ARCH_ESP32
    void   resolveHostname();
    const String getCustomText() const override { return _hostname; }
    #endif

  private:
    IPAddress _client;
    uint8_t   _UDPtype;
    uint8_t   _UDPchannels;
    bool      _broadcastLock;
    uint8_t   *_data;
    #ifdef ARDUINO_ARCH_ESP32
    String    _hostname;
    #endif
};

// Placeholder for buses that we can't construct due to resource limitations
// This preserves the configuration so it can be read back to the settings pages
// Function calls "mimic" the replaced bus, isPlaceholder() can be used to identify a placeholder
class BusPlaceholder : public Bus {
  public:
    BusPlaceholder(const BusConfig &bc);
    ~BusPlaceholder() { cleanup(); }
    void cleanup();

    // Actual calls are stubbed out
    void setPixelColor(unsigned pix, uint32_t c) override {};
    void show() override {};

    // Accessors
    uint8_t  getColorOrder() const override  { return _colorOrder; }
    size_t   getPins(uint8_t* pinArray) const override;
    unsigned skippedLeds() const override    { return _skipAmount; }
    uint16_t getFrequency() const override   { return _frequency; }
    uint16_t getLEDCurrent() const override  { return _milliAmpsPerLed; }
    uint16_t getMaxCurrent() const override  { return _milliAmpsMax; }
    uint8_t  getDriverType() const override  { return _driverType; }
    const String getCustomText() const override { return _text; }
    bool     isPlaceholder() const override  { return true; }
    const WLEDpixelBus::BusProperties* getBusProperties() const override { return &_properties; }

    size_t   getBusSize() const override   { return sizeof(BusPlaceholder); }

  private:
    uint8_t _colorOrder;
    uint8_t _skipAmount;
    uint8_t _pins[OUTPUT_MAX_PINS];
    uint8_t _driverType;
    uint16_t _frequency;
    uint8_t _milliAmpsPerLed;
    uint16_t _milliAmpsMax;
    String _text;
    WLEDpixelBus::BusProperties _properties; // configured properties retained when hardware initialization fails
};

#ifdef WLED_ENABLE_HUB75MATRIX
class BusHub75Matrix : public Bus {
  public:
    BusHub75Matrix(const BusConfig &bc);
    [[gnu::hot]] void setPixelColor(unsigned pix, uint32_t c) override;
    [[gnu::hot]] uint32_t getPixelColor(unsigned pix) const override;
    void show() override;
    void setBrightness16(uint16_t b) override;
    size_t getPins(uint8_t* pinArray = nullptr) const override;
    void deallocatePins();
    void cleanup();

    ~BusHub75Matrix() {
      cleanup();
    }

  private:
    MatrixPanel_I2S_DMA *display = nullptr;
    VirtualMatrixPanel  *virtualDisp = nullptr;
    HUB75_I2S_CFG mxconfig;
    unsigned _panelWidth = 0;
    uint8_t _rows = 1; // panels per row
    uint8_t _cols = 1; // panels per column
    bool _isVirtual = false; // note: this is not strictly needed but there are padding bytes here anyway
    bool _isQuadScan = false;
    CRGB *_ledBuffer = nullptr; // note: using uint32_t buffer is only 2% faster and not worth the extra RAM
    byte *_ledsDirty = nullptr;
    // workaround for missing constants on include path for non-MM
    static constexpr uint32_t IS_BLACK = 0x000000u;
    static constexpr uint32_t IS_DARKGREY = 0x333333u;
    static constexpr int PIN_COUNT = 14;
};
#endif

// milliamps used by ESP (for power estimation)
// you can set it to 0 if the ESP is powered by USB and the LEDs by external
#ifndef MA_FOR_ESP
  #ifdef ESP8266
    #define MA_FOR_ESP         80 //how much mA does the ESP use (Wemos D1 about 80mA)
  #else
    #define MA_FOR_ESP        120 //how much mA does the ESP use (ESP32 about 120mA)
  #endif
#endif

namespace BusManager {

  extern std::vector<std::unique_ptr<Bus>> busses;
  //extern std::vector<Bus*> busses;
  extern uint16_t _gMilliAmpsUsed;
  extern uint16_t _gMilliAmpsMax;
  extern bool     _useABL;

  #ifdef ESP32_DATA_IDLE_HIGH
  void    esp32RMTInvertIdle() ;
  #endif
  inline size_t   getNumVirtualBusses() {
    size_t j = 0;
    for (const auto &bus : busses) j += bus->isVirtual();
    return j;
  }

  inline uint16_t currentMilliamps()            { return _gMilliAmpsUsed + MA_FOR_ESP; }
  //inline uint16_t ablMilliampsMax()             { unsigned sum = 0; for (auto &bus : busses) sum += bus->getMaxCurrent(); return sum; }
  inline uint16_t ablMilliampsMax()             { return _gMilliAmpsMax; }  // used for compatibility reasons (and enabling virtual global ABL)
  inline void     setMilliampsMax(uint16_t max) { _gMilliAmpsMax = max;}
  void            initializeABL();              // setup automatic brightness limiter parameters, call once after buses are initialized
  void            applyABL();                   // apply automatic brightness limiter, global or per bus

    bool allocateHardware(uint8_t busType, const uint8_t* pins, uint8_t& driverType); // workaround to access PolyBus function
    void setExpectedRmtChannelCount(uint8_t count);

  //do not call this method from system context (network callback)
  void removeAll();
  int  add(const BusConfig &bc, bool placeholder);

  void on();
  void off();

  void updateGammaUse(bool forceTableUpdate = false);
  [[gnu::hot]] void     setPixelColor(unsigned pix, uint32_t c);
  [[gnu::hot]] uint32_t getPixelColor(unsigned pix);
  void        clearPixels(size_t n); // zero all bus encode buffers for first n physical pixels
  void        show();
  bool        canAllShow();
  void        blank();  // Set all pixels to black
  inline void setStatusPixel(uint32_t c) { for (auto &bus : busses) bus->setStatusPixel(c);}
  inline void setBrightness(uint8_t b)   { for (auto &bus : busses) bus->setBrightness(b); }    // set  8-bit brightness (legacy, not used. For UM compatibility only)
  inline void setBrightness16(uint16_t b) { for (auto &bus : busses) bus->setBrightness16(b); } // set 16-bit brightness
  // for setSegmentCCT(), cct can only be in [-1,255] range; allowWBCorrection will convert it to K
  // WARNING: setSegmentCCT() is a misleading name!!! much better would be setGlobalCCT() or just setCCT()
  void           setSegmentCCT(int16_t cct, bool allowWBCorrection = false);
  inline int16_t getSegmentCCT()         { return Bus::getCCT(); }
  inline Bus*    getBus(size_t busNr)    { return busNr < busses.size() ? busses[busNr].get() : nullptr; }
  inline size_t  getNumBusses()          { return busses.size(); }

  //semi-duplicate of strip.getLengthTotal() (though that just returns strip._length, calculated in finalizeInit())
  inline uint16_t getTotalLength(bool onlyPhysical = false) {
    unsigned len = 0;
    for (const auto &bus : busses) if (!(bus->isVirtual() && onlyPhysical)) len += bus->getLength();
    return len;
  }
  ColorOrderMap& getColorOrderMap();
  void           updateColorCal();
  void           applyPendingColorCal();
};
#endif
