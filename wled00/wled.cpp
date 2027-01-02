#define WLED_DEFINE_GLOBAL_VARS //only in one source file, wled.cpp!
#include "wled.h"
#include "wled_ethernet.h"
#ifdef ARDUINO_ARCH_ESP32
#include "esp_efuse.h"
#include "esp_chip_info.h"
#include "esp_mac.h"
#endif
#include "ota_update.h"
#ifdef WLED_ENABLE_AOTA
  #define NO_OTA_PORT
  #include <ArduinoOTA.h>
#endif

#if defined(ARDUINO_ARCH_ESP32) && defined(WLED_DISABLE_BROWNOUT_DET)
#include "esp_private/brownout.h"
#endif

#if defined(CONFIG_IDF_TARGET_ESP32P4)
#include "WiFi.h"           // WiFi library for network connectivity
#include "ESP_HostedOTA.h"  // ESP-Hosted OTA update functionality
#endif
extern "C" void usePWMFixedNMI();

// millis()-rollover counter (millis() wraps every ~50 days) - previously
// WLED_GLOBAL. json.cpp and usermods only ever read it for uptime reporting,
// so it gets a by-value getter rather than a mutable reference: an accidental
// write from outside this file is now a build error instead of a silent bug.
static uint16_t rolloverMillis = 0;
uint16_t getRolloverMillis() { return rolloverMillis; }

/*
 * Main WLED class implementation. Mostly initialization and connection logic
 */

WLED::WLED()
{
}

// turns all LEDs off and restarts ESP
void WLED::reset()
{
  briT16 = 0;
  #ifdef WLED_ENABLE_WEBSOCKETS
  ws.closeAll(1012);
  #endif
  unsigned long dly = millis();
  while (millis() - dly < 450) {
    yield();        // enough time to send response to client
  }
  applyBri();
  DEBUG_PRINTLN("WLED RESET");
  ESP.restart();
}

void WLED::loop()
{
  static uint16_t      heapTime = 0;   // timestamp for heap check
  static uint8_t       heapDanger = 0; // counter for consecutive low-heap readings
#ifdef WLED_DEBUG
  static unsigned long lastRun = 0;
  unsigned long        loopMillis = millis();
  size_t               loopDelay = loopMillis - lastRun;
  if (lastRun == 0) loopDelay=0; // startup - don't have valid data from last run.
  #if defined(ESP8266) || (SOC_CPU_CORES_NUM < 2)
    if (loopDelay > 4) DEBUG_PRINTF_P("Loop delayed more than %ums.\n", loopDelay);  // be a bit more relaxed on single-core MCUs
  #else
    if (loopDelay > 2) DEBUG_PRINTF_P("Loop delayed more than %ums.\n", loopDelay);
  #endif
  static unsigned long maxLoopMillis = 0;
  static size_t        avgLoopMillis = 0;
  static unsigned long maxUsermodMillis = 0;
  static size_t        avgUsermodMillis = 0;
  static unsigned long maxStripMillis = 0;
  static size_t        avgStripMillis = 0;
  unsigned long        stripMillis;
#endif

  handleTime();
  #ifndef WLED_DISABLE_INFRARED
  handleIR();        // 2nd call to function needed for ESP32 to return valid results -- should be good for ESP8266, too
  #endif
  handleConnection();
  #ifdef WLED_ENABLE_ADALIGHT
  handleSerial();
  #endif
  handleImprovWifiScan();
  handleNotifications();
  handleTransitions();
  #ifdef WLED_ENABLE_DMX
  handleDMXOutput();
  #endif
  #ifdef WLED_ENABLE_DMX_INPUT
  if (dmxInput) dmxInput->update();
  #endif

  #ifdef WLED_DEBUG
  unsigned long usermodMillis = millis();
  #endif
  userLoop();
  UsermodManager::loop();
  #ifdef WLED_DEBUG
  usermodMillis = millis() - usermodMillis;
  avgUsermodMillis += usermodMillis;
  if (usermodMillis > maxUsermodMillis) maxUsermodMillis = usermodMillis;
  #endif

  yield();
  handleIO();
  #ifndef WLED_DISABLE_INFRARED
  handleIR();
  #endif
  #ifndef WLED_DISABLE_ESPNOW
  handleRemote();
  #endif
  #ifndef WLED_DISABLE_ALEXA
  handleAlexa();
  #endif

  // hold the JSON lock while closing: a request saving a preset could otherwise replace the file handle in the middle
  // of close() (ESP8266: FS yields during flash writes, ESP32: requests are handled in another task).
  if (doCloseFile && requestJSONBufferLock(JSON_LOCK_FILE_CLOSE, false)) { // do not wait for lock, retry next loop if taken
    closeFile();
    releaseJSONBufferLock();
    yield();
  }

  #ifdef WLED_DEBUG
  stripMillis = millis();
  #endif
  if (!realtimeMode || realtimeOverride || (realtimeMode && useMainSegmentOnly))  // block stuff if WARLS/Adalight is enabled
  {
    if (apActive) dnsServer.processNextRequest();
    #ifdef WLED_ENABLE_AOTA
    if (WLEDNetwork.isConnected() && aOtaEnabled && !otaLock && correctPIN) ArduinoOTA.handle();
    #endif
    handleNightlight();
    yield();

    #ifndef WLED_DISABLE_HUESYNC
    handleHue();
    yield();
    #endif

    if (!presetNeedsSaving()) {
      handlePlaylist();
      yield();
    }
    handlePresets();
    yield();

    if (!offMode || strip.isOffRefreshRequired() || strip.needsUpdate())
      strip.service();
    #ifdef ESP8266
    else if (!noWifiSleep)
      delay(1); //required to make sure ESP enters modem sleep (see #1184)
    #endif
  }
  #ifdef WLED_DEBUG
  stripMillis = millis() - stripMillis;
  avgStripMillis += stripMillis;
  if (stripMillis > maxStripMillis) maxStripMillis = stripMillis;
  #endif

  static bool fsInfoPending = true;
  if (fsInfoPending) { // get FS usage once after the first frame is sent, it takes 20-30ms or more
    fsInfoPending = false;
    const unsigned long waitStart = millis();
    while (strip.isUpdating() && millis() - waitStart < 150) delay(1); // accessing FS during sendout causes glitches
    updateFSInfo();
  }

  yield();
#ifdef ESP8266
  MDNS.update();
#endif

  //millis() rolls over every 50 days
  if (lastMqttReconnectAttempt > millis()) {
    rolloverMillis++;
    lastMqttReconnectAttempt = 0;
    ntpLastSyncTime = NTP_NEVER;  // force new NTP query
    strip.restartRuntime();
  }
  if (millis() - lastMqttReconnectAttempt > 30000 || lastMqttReconnectAttempt == 0) { // lastMqttReconnectAttempt==0 forces immediate broadcast
    lastMqttReconnectAttempt = millis();
    #ifndef WLED_DISABLE_MQTT
    initMqtt();
    #endif
    yield();
    // refresh WLED nodes list
    refreshNodeList();
    if (nodeBroadcastEnabled) sendSysInfoUDP();
    yield();
  }

  // 15min PIN time-out
  if (strlen(settingsPIN)>0 && correctPIN && millis() - lastEditTime > PIN_TIMEOUT) {
    correctPIN = false;
  }

   // free memory and reconnect WiFi to clear stale allocations if heap is too low for too long, check once every 5s
  if ((uint16_t)(millis() - heapTime) > 5000) {
    #ifdef ESP8266
    uint32_t heap = getFreeHeapSize(); // ESP8266 needs ~8k of free heap for UI to work properly
    #else
    #ifdef CONFIG_IDF_TARGET_ESP32C3
    // calling getContiguousFreeHeap() during led update causes glitches on C3
    // this can (probably) be removed once RMT driver for C3 is fixed
    unsigned t0 = millis();
    while (strip.isUpdating() && (millis() - t0 < 150)) delay(1);    // be nice, but not too nice. Waits up to 150ms
    #endif
    uint32_t heap = getContiguousFreeHeap(); // ESP32 family needs ~10k of contiguous free heap for UI to work properly
    #endif
    if (heap < MIN_HEAP_SIZE - 1024) heapDanger+=5; // allow 1k of "wiggle room" for things that do not respect min heap limits
    else heapDanger = 0;
    switch (heapDanger) {
      case 15: // 15 consecutive seconds
        DEBUG_PRINTLN("Heap low, purging segments");
        strip.purgeSegments();
        strip.setTransition(0); // disable transitions
        for (unsigned i = 0; i < strip.getSegmentsNum(); i++) {
          strip.getSegments()[i].setMode(FX_MODE_STATIC); // set static mode to free effect memory
        }
        errorFlag = ERR_NORAM; // alert UI  TODO: make this a distinct error: segment reset
        break;
      case 30: // 30 consecutive seconds
        DEBUG_PRINTLN("Heap low, reset segments");
        strip.resetSegments(); // remove all but one segments from memory
        errorFlag = ERR_NORAM; // alert UI  TODO: make this a distinct error: segment reset
        break;
      case 45: // 45 consecutive seconds
        DEBUG_PRINTF_P("Heap panic! Reset strip, reset connection\n");
        strip.~WS2812FX();      // deallocate strip and all its memory
        new(&strip) WS2812FX(); // re-create strip object, respecting current memory limits
        if (!Update.isRunning()) forceReconnect = true; // in case wifi is broken, make sure UI comes back, set disableForceReconnect = true to avert
        errorFlag = ERR_NORAM; // alert UI  TODO: make this a distinct error: strip reset
        break;
      default:
        break;
    }
    heapTime = (uint16_t)millis();
  }

  //LED settings have been saved, re-init busses
  //This code block causes severe FPS drop on ESP32 with the original "if (busConfigs[0] != nullptr)" conditional. Investigate!
  if (doInitBusses) {
    doInitBusses = false;
    DEBUG_PRINTLN("Re-init busses.");
    bool aligned = strip.checkSegmentAlignment(); //see if old segments match old bus(ses)
    strip.finalizeInit(); // will create buses and also load default ledmap if present
    if (aligned) strip.makeAutoSegments();
    else strip.fixInvalidSegments();
    BusManager::setBrightness16(scaledBri16(bri<<8)); // fix re-initialised bus' brightness #4005 and #4824
    configNeedsWrite = true;
  }
  if (loadLedmap >= 0) {
    strip.deserializeMap(loadLedmap);
    loadLedmap = -1;
  }
  yield();
  if (configNeedsWrite) serializeConfigToFS();

  yield();
  handleWs();
#if defined(STATUSLED)
  handleStatusLED();
#endif

  toki.resetTick();

#if WLED_WATCHDOG_TIMEOUT > 0
  // we finished our mainloop, reset the watchdog timer
  static unsigned long lastWDTFeed = 0;
  if (!strip.isUpdating() || millis() - lastWDTFeed > (WLED_WATCHDOG_TIMEOUT*500)) {
  #ifdef ARDUINO_ARCH_ESP32
    esp_task_wdt_reset();
  #else
    ESP.wdtFeed();
  #endif
    lastWDTFeed = millis();
  }
#endif

  if (doReboot && (!doInitBusses || !configNeedsWrite)) // if busses have to be inited & saved, wait until next iteration
    reset();

// DEBUG serial logging (every 30s)
#ifdef WLED_DEBUG
  loopMillis = millis() - loopMillis;
  //if (loopMillis > 30) {
  //  DEBUG_PRINTF_P(PSTR("Loop took %lums.\n"), loopMillis);
  //  DEBUG_PRINTF_P(PSTR("Usermods took %lums.\n"), usermodMillis);
  //  DEBUG_PRINTF_P(PSTR("Strip took %lums.\n"), stripMillis);
  //}
  avgLoopMillis += loopMillis;
  if (loopMillis > maxLoopMillis) maxLoopMillis = loopMillis;
  if (millis() - debugTime > 29999) {
    DEBUG_PRINTLN("---DEBUG INFO---");
    DEBUG_PRINTF_P("Runtime: %lu\n",  millis());
    DEBUG_PRINTF_P("Unix time: %u,%03u\n", toki.getTime().sec, toki.getTime().ms);
    #if defined(ARDUINO_ARCH_ESP32)
    DEBUG_PRINTLN("=== Memory Info ===");
    // Internal DRAM (standard 8-bit accessible heap)
    size_t dram_free = heap_caps_get_free_size(MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL);
    size_t dram_largest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL);
    DEBUG_PRINTF_P("DRAM 8-bit:   Free: %7u bytes | Largest block: %7u bytes\n", dram_free, dram_largest);
    #ifdef BOARD_HAS_PSRAM
    size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t psram_largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
    DEBUG_PRINTF_P("PSRAM:        Free: %7u bytes | Largest block: %6u bytes\n", psram_free, psram_largest);
    #endif
    #if defined(CONFIG_IDF_TARGET_ESP32)
    // 32-bit DRAM aka IRAM (not byte accessible, only available on ESP32)
    size_t dram32_free = heap_caps_get_free_size(MALLOC_CAP_32BIT | MALLOC_CAP_INTERNAL) - dram_free; // returns all 32bit DRAM, subtract 8bit DRAM
    //size_t dram32_largest = heap_caps_get_largest_free_block(MALLOC_CAP_32BIT | MALLOC_CAP_INTERNAL); // returns largest DRAM block -> not useful
    DEBUG_PRINTF_P("DRAM 32-bit:  Free: %7u bytes | Largest block: N/A\n", dram32_free);
    #endif
    #if defined(WLED_HAVE_RTC_MEMORY_HEAP)
    // Fast RTC Memory (not available on ESP32)
    size_t rtcram_free = heap_caps_get_free_size(MALLOC_CAP_RTCRAM);
    size_t rtcram_largest = heap_caps_get_largest_free_block(MALLOC_CAP_RTCRAM);
    DEBUG_PRINTF_P("RTC RAM:      Free: %7u bytes | Largest block: %7u bytes\n", rtcram_free, rtcram_largest);
    #endif
    if (psramFound()) {
      DEBUG_PRINTF_P("PSRAM: %dkB/%dkB\n", ESP.getFreePsram()/1024, ESP.getPsramSize()/1024);
    #ifndef BOARD_HAS_PSRAM
      DEBUG_PRINTLN("BOARD_HAS_PSRAM not defined, not using PSRAM.");
    #endif
    }
    DEBUG_PRINTF_P("TX power: %d/%d\n", WiFi.getTxPower(), txPower);
    #else // ESP8266
    DEBUG_PRINTF_P("Free heap/contiguous: %u/%u\n", getFreeHeapSize(), getContiguousFreeHeap());
    #endif
    DEBUG_PRINTF_P("Wifi state: %d\n", WiFi.status());
    #ifndef WLED_DISABLE_ESPNOW
    DEBUG_PRINTF_P("ESP-NOW state: %u\n", statusESPNow);
    #endif

    if (WiFi.status() != lastWifiState) {
      wifiStateChangedTime = millis();
    }
    lastWifiState = WiFi.status();
    DEBUG_PRINTF_P("State time: %lu\n",        wifiStateChangedTime);
    DEBUG_PRINTF_P("NTP last sync: %lu\n",     ntpLastSyncTime);
    DEBUG_PRINTF_P("Client IP: %u.%u.%u.%u\n", WLEDNetwork.localIP()[0], WLEDNetwork.localIP()[1], WLEDNetwork.localIP()[2], WLEDNetwork.localIP()[3]);
    if (loops > 0) { // avoid division by zero
      DEBUG_PRINTF_P("Loops/sec: %u\n",         loops / 30);
      DEBUG_PRINTF_P("Loop time[ms]: %u/%lu\n", avgLoopMillis/loops,    maxLoopMillis);
      DEBUG_PRINTF_P("UM time[ms]: %u/%lu\n",   avgUsermodMillis/loops, maxUsermodMillis);
      DEBUG_PRINTF_P("Strip time[ms]:%u/%lu\n", avgStripMillis/loops,   maxStripMillis);
    }
    strip.printSize();
    server.printStatus(DEBUGOUT);
    loops = 0;
    maxLoopMillis = 0;
    maxUsermodMillis = 0;
    maxStripMillis = 0;
    avgLoopMillis = 0;
    avgUsermodMillis = 0;
    avgStripMillis = 0;
    debugTime = millis();
  }
  loops++;
  lastRun = millis();
#endif        // WLED_DEBUG
}

#if WLED_WATCHDOG_TIMEOUT > 0
void WLED::enableWatchdog() {
  #ifdef ARDUINO_ARCH_ESP32
  esp_err_t watchdog = esp_task_wdt_init(WLED_WATCHDOG_TIMEOUT, true);
  DEBUG_PRINT("Watchdog enabled: ");
  if (watchdog == ESP_OK) {
    DEBUG_PRINTLN("OK");
  } else {
    DEBUG_PRINTLN(watchdog);
    return;
  }
  esp_task_wdt_add(NULL);
  #else
  ESP.wdtEnable(WLED_WATCHDOG_TIMEOUT * 1000);
  #endif
}

void WLED::disableWatchdog() {
  DEBUG_PRINTLN("Watchdog: disabled");
  #ifdef ARDUINO_ARCH_ESP32
  esp_task_wdt_delete(NULL);
  #else
  ESP.wdtDisable();
  #endif
}
#endif

#ifdef ESP8266
// Replaces WiFi.begin(ssid, pass, 0, bssid), which leads to deriving the WPA2 key at each connect, blocking for ~0.9s: the SDK stores the key along
// with the credentials but only reuses it if they match including all padding bytes, which WiFi.begin() leaves uninitialized.
// persist: store credentials and key in SDK flash settings (if changed)
// note: a factory reset only formats the file system, it does not clear these settings (same as the credentials in NVS on ESP32)
static void connectStation(const WiFiConfig& wifi, bool persist) {
  if (!wifi.clientSSID[0]) return;
  struct station_config stored;
  wifi_station_get_config_default(&stored);
  struct station_config conf = stored;
  strncpy((char*)conf.ssid, wifi.clientSSID, sizeof(conf.ssid)); // strncpy pads with zeros, no terminator needed at full length
  strncpy((char*)conf.password, wifi.clientPass, sizeof(conf.password));
  conf.bssid_set = 0;
  for (uint8_t b : wifi.bssid) if (b) conf.bssid_set = 1;
  if (conf.bssid_set) memcpy(conf.bssid, wifi.bssid, sizeof(conf.bssid));
  persist &= memcmp(&stored, &conf, sizeof(conf)) != 0;          // compare before setting thresholds: they are not stored
  conf.threshold.rssi = -127;                                    // same thresholds as in WiFi.begin(ssid, ...)
  conf.threshold.authmode = wifi.clientPass[0] ? AUTH_WPA_PSK : AUTH_OPEN;
  if (persist) wifi_station_set_config(&conf);
  else         wifi_station_set_config_current(&conf);
  WiFi.begin(); // connect using the config set above
}
#endif

void WLED::setup()
{
  #if defined(ARDUINO_ARCH_ESP32) && defined(WLED_DISABLE_BROWNOUT_DET)
  esp_brownout_disable(); // disable brownout detection during setup
  #endif

  #ifdef ARDUINO_ARCH_ESP32
  gpio_pulldown_en((gpio_num_t)hardwareRX); delay(1); // suppress noise in case RX pin is floating (at low noise energy) - see issue #3128
  // note: can not use pinMode(): it routes GPIO through the GPIO matrix and detaches UART0 RX
  #endif

  #ifdef WLED_BOOTUPDELAY
  delay(WLED_BOOTUPDELAY); // delay to let voltage stabilize, helps with boot issues on some setups
  #endif
  Serial.begin(115200);
  #if !ARDUINO_USB_CDC_ON_BOOT
  Serial.setTimeout(50);  // this causes troubles on new MCUs that have a "virtual" USB Serial (HWCDC)
  #else
  #endif
  #if defined(WLED_DEBUG) && defined(ARDUINO_ARCH_ESP32) && ARDUINO_USB_CDC_ON_BOOT
  delay(2500);  // allow CDC USB serial to initialise
  #endif
  #if !defined(WLED_DEBUG) && defined(ARDUINO_ARCH_ESP32) && !defined(WLED_DEBUG_HOST) && ARDUINO_USB_CDC_ON_BOOT
  Serial.setDebugOutput(false); // switch off kernel messages when using USBCDC
  #endif
  DEBUG_PRINTLN();
  DEBUG_PRINTF_P("---WLED %s %u INIT---\n", versionString, VERSION);
  DEBUG_PRINTLN();
#ifdef ARDUINO_ARCH_ESP32
  DEBUG_PRINTF_P("esp-idf %s\n", ESP.getSdkVersion());
  DEBUG_PRINTF_P("arduino-esp32 v%d.%d.%d\n", int(ESP_ARDUINO_VERSION_MAJOR), int(ESP_ARDUINO_VERSION_MINOR), int(ESP_ARDUINO_VERSION_PATCH));
  DEBUG_PRINTF_P("\nCPU:   %s v%d.%d, %d core(s), %d MHz.\n", ESP.getChipModel(), (int)ESP.getChipRevision() / 100, (int)ESP.getChipRevision()% 100 , ESP.getChipCores(), ESP.getCpuFreqMHz());
  DEBUG_PRINTF_P("FLASH: %d MB, Mode %d ", (ESP.getFlashChipSize()/1024)/1024, (int)ESP.getFlashChipMode());
  #ifdef WLED_DEBUG
  switch (ESP.getFlashChipMode()) {
    // missing: Octal modes
    case FM_QIO:  DEBUG_PRINT("(QIO)"); break;
    case FM_QOUT: DEBUG_PRINT("(QOUT)");break;
    case FM_DIO:  DEBUG_PRINT("(DIO)"); break;
    case FM_DOUT: DEBUG_PRINT("(DOUT)");break;
    #if defined(CONFIG_IDF_TARGET_ESP32S3) && CONFIG_ESPTOOLPY_FLASHMODE_OPI
    case FM_FAST_READ: DEBUG_PRINT("(OPI)"); break;
    #else
    case FM_FAST_READ: DEBUG_PRINT("(fast_read)"); break;
    #endif
    case FM_SLOW_READ: DEBUG_PRINT("(slow_read)"); break;
    default: break;
  }
  #endif
  DEBUG_PRINTF_P(", speed %u MHz.\n", ESP.getFlashChipSpeed()/1000000);

#else
  DEBUG_PRINTF_P("esp8266 @ %u MHz.\nCore: %s\n", ESP.getCpuFreqMHz(), ESP.getCoreVersion());
  DEBUG_PRINTF_P("FLASH: %u MB\n", (ESP.getFlashChipSize()/1024)/1024);
#endif
  DEBUG_PRINTF_P("\nheap %u\n", getFreeHeapSize());

#if defined(BOARD_HAS_PSRAM)
  // if JSON buffer allocation fails requestJsonBufferLock() will always return false preventing crashes
  if (psramFound() && ESP.getPsramSize()) {
    pDoc = new PSRAMDynamicJsonDocument(2 * JSON_BUFFER_SIZE);
    DEBUG_PRINTF_P("JSON buffer size: %ubytes\n", (2 * JSON_BUFFER_SIZE));
    DEBUG_PRINTF_P("PSRAM: %dkB/%dkB\n", ESP.getFreePsram()/1024, ESP.getPsramSize()/1024);
  } else {
    pDoc = new DynamicJsonDocument(JSON_BUFFER_SIZE);  // Use onboard RAM instead as a fallback
  }
#endif

#if defined(ARDUINO_ARCH_ESP32)
  DEBUG_PRINTF_P("TX power: %d/%d\n", WiFi.getTxPower(), txPower);
#endif

#ifdef ESP8266
  usePWMFixedNMI(); // link the NMI fix
#endif

#if defined(WLED_DEBUG) && !defined(WLED_DEBUG_HOST)
  PinManager::allocatePin(hardwareTX, true, PinOwner::DebugOut); // TX (GPIO1 on ESP32) reserved for debug output
#endif
#ifdef WLED_ENABLE_DMX //reserve GPIO2 as hardcoded DMX pin
  PinManager::allocatePin(2, true, PinOwner::DMX);
#endif

  DEBUG_PRINTF_P("heap %u\n", getFreeHeapSize());

  bool fsinit = false;
  DEBUGFS_PRINTLN("Mount FS");
#ifdef ARDUINO_ARCH_ESP32
  fsinit = WLED_FS.begin(true);
#else
  fsinit = WLED_FS.begin();
#endif
  if (!fsinit) {
    DEBUGFS_PRINTLN("FS failed!");
    errorFlag = ERR_FS_BEGIN;
  }

  handleBootLoop(); // check for bootloop and take action (requires WLED_FS)
  initPresetsFile();

  // generate module IDs must be done before AP setup
  escapedMac = WiFi.macAddress();
  escapedMac.replace(":", "");
  escapedMac.toLowerCase();
#ifdef ARDUINO_ARCH_ESP32
  // WiFi.macAddress() may return all zeros if the WiFi netif is not yet created
  // (e.g. on ESP32-C5 where WiFi.mode() hasn't been called yet). Fall back to
  // reading the base MAC directly from eFuse.
  if (escapedMac == "000000000000") {
    uint8_t mac[6] = {0};
    #if defined(CONFIG_IDF_TARGET_ESP32P4)  // P4 does not have on-chip WIFI, use ethernet MAC
      // ToDo: decide if we prefer to use the WiFi "hosted" MAC, availeable with esp_wifi_remote_get_mac() 
      esp_read_mac(mac, ESP_MAC_ETH);
    #else
      esp_read_mac(mac, ESP_MAC_WIFI_STA);
    #endif
    char buf[13];
    formatHexBytes(mac, 6, buf);
    escapedMac = buf;
  }
#endif

  WLED_SET_AP_SSID(); // otherwise it is empty on first boot until config is saved
  multiWiFi.push_back(WiFiConfig(CLIENT_SSID,CLIENT_PASS)); // initialise vector with default WiFi

  if(!verifyConfig()) {
    if(!restoreConfig()) {
      resetConfig();
    }
  }
  DEBUG_PRINTLN("Reading config");
  bool needsCfgSave = deserializeConfigFromFS();
  DEBUG_PRINTF_P("heap %u\n", getFreeHeapSize());

#if defined(STATUSLED) && STATUSLED>=0
  if (!PinManager::isPinAllocated(STATUSLED)) {
    // NOTE: Special case: The status LED should *NOT* be allocated.
    //       See comments in handleStatusLed().
    pinMode(STATUSLED, OUTPUT);
  }
#endif

  DEBUG_PRINTLN("Initializing strip");
  beginStrip();
  DEBUG_PRINTF_P("heap %u\n", getFreeHeapSize());

  DEBUG_PRINTLN("Usermods setup");
  userSetup();
  UsermodManager::setup();
  DEBUG_PRINTF_P("heap %u\n", getFreeHeapSize());

  if (needsCfgSave) serializeConfigToFS(); // usermods required new parameters; need to wait for strip to be initialised #4752

  if (bootPreset > 0) {
    handlePresets();  // handle boot preset
    handlePlaylist(); // handle playlist if preset queued one
    handlePresets();  // handle presets again to give a chance for anything queued by the boot preset or playlist
  }
  
  if (strcmp(multiWiFi[0].clientSSID, DEFAULT_CLIENT_SSID) == 0 && !configBackupExists())
    showWelcomePage = true;

  // fill in unique mdns default, must be done before setting the hostname
  if (strcmp(cmDNS, DEFAULT_MDNS_NAME) == 0) sprintf_P(cmDNS, "wled-%*s", 6, escapedMac.c_str() + 6);

  #ifndef ESP8266
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.persistent(true); // storing credentials in NVM fixes boot-up pause as connection is much faster, is disabled after first connection
  // ESP32 DNS name must be set before the first connection to the DHCP server; otherwise, the default ESP name (such as "esp32s3-267D0C") will be used.
  char hostname[64] = {'\0'};
  getWLEDhostname(hostname, sizeof(hostname), true);   // create DNS name based on mDNS name if set, or fall back to standard WLED server name
  WiFi.setHostname(hostname);
  #else
  WiFi.persistent(false); // credentials are stored in connectStation()
  #endif
  WiFi.onEvent(WiFiEvent);
  #ifdef ESP8266
  // WiFi.mode() always waits 100ms after changing the mode but returns immediately if it is already active
  if (wifi_fpm_get_sleep_type() != NONE_SLEEP_T) { wifi_fpm_do_wakeup(); wifi_fpm_close(); } // WiFi is asleep after boot-up
  wifi_set_opmode_current(STATION_MODE);
  for (unsigned i = 0; i < 100 && wifi_get_opmode() != STATION_MODE; i++) delay(1);
  if (WiFi.getAutoConnect()) WiFi.setAutoConnect(false); // SDK must not connect to the stored WiFi by itself
  #endif
  WiFi.mode(WIFI_STA); // enable scanning

#if defined(ARDUINO_ARCH_ESP32) && (ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 4, 2))
  // WiFi.setBandMode(WIFI_BAND_MODE_AUTO) can also be used without SOC_WIFI_SUPPORT_5G
  if (!WiFi.setBandMode(WIFI_BAND_MODE_AUTO)) {   // WIFI_BAND_MODE_AUTO = 5GHz+2.4GHz; WIFI_BAND_MODE_5G_ONLY, WIFI_BAND_MODE_2G_ONLY
    DEBUG_PRINTLN("setup(): Wifi band configuration failed!\n");
  }
#endif

  findWiFi(true);      // start scanning for available WiFi-s

  // all GPIOs are allocated at this point
  serialCanRX = !PinManager::isPinAllocated(hardwareRX); // Serial RX pin (GPIO 3 on ESP32 and ESP8266)
  serialCanTX = !PinManager::isPinAllocated(hardwareTX) || PinManager::getPinOwner(hardwareTX) == PinOwner::DebugOut; // Serial TX pin (GPIO 1 on ESP32 and ESP8266)

  #ifdef WLED_ENABLE_ADALIGHT
  //Serial RX (Adalight, Improv, Serial JSON) only possible if GPIO3 unused
  //Serial TX (Debug, Improv, Serial JSON) only possible if GPIO1 unused
  if (serialCanRX && serialCanTX) {
    Serial.println("Ada");
  }
  #endif

#ifndef WLED_DISABLE_MQTT
  if (mqttDeviceTopic[0] == 0) sprintf_P(mqttDeviceTopic, "wled/%*s", 6, escapedMac.c_str() + 6);
  if (mqttClientID[0] == 0)    sprintf_P(mqttClientID, "WLED-%*s", 6, escapedMac.c_str() + 6);
#endif

#ifdef WLED_ENABLE_AOTA
  if (aOtaEnabled) {
    ArduinoOTA.onStart([]() {
      #ifdef ESP8266
      wifi_set_sleep_type(NONE_SLEEP_T);
      #endif
      #if WLED_WATCHDOG_TIMEOUT > 0
      WLED::instance().disableWatchdog();
      #endif
      DEBUG_PRINTLN("Start ArduinoOTA");
    });
    ArduinoOTA.onError([](ota_error_t error) {
      #if WLED_WATCHDOG_TIMEOUT > 0
      // reenable watchdog on failed update
      WLED::instance().enableWatchdog();
      #endif
    });
    if (strlen(cmDNS) > 0)
      ArduinoOTA.setHostname(cmDNS);
  }
#endif
#ifdef WLED_ENABLE_DMX
  initDMXOutput();
#endif
#ifdef WLED_ENABLE_DMX_INPUT
  if (dmxInputReceivePin >= 0 && dmxInputTransmitPin >= 0 && dmxInputEnablePin >= 0) {
    if (!dmxInput) dmxInput = new (std::nothrow) DMXInput();
    if (dmxInput) dmxInput->init(dmxInputReceivePin, dmxInputTransmitPin, dmxInputEnablePin, dmxInputPort);
  }
#endif

#ifdef WLED_ENABLE_ADALIGHT
  if (serialCanRX && Serial.available() > 0 && Serial.peek() == 'I') handleImprovPacket();
#endif

  // HTTP server page init
  DEBUG_PRINTLN("initServer");
  initServer();
  DEBUG_PRINTF_P("heap %u\n", getFreeHeapSize());

#ifndef WLED_DISABLE_INFRARED
  // init IR
  DEBUG_PRINTLN("initIR");
  initIR();
  DEBUG_PRINTF_P("heap %u\n", getFreeHeapSize());
#endif

  #if WLED_WATCHDOG_TIMEOUT > 0
  enableWatchdog();
  #endif

  #if defined(ARDUINO_ARCH_ESP32) && defined(WLED_DISABLE_BROWNOUT_DET)
  esp_brownout_init(); // re-enable brownout detector
  #endif
  markOTAvalid();
}

void WLED::beginStrip()
{
  // Initialize NeoPixel Strip and button
  strip.setTransition(0); // temporarily prevent transitions to reduce segment copies
  strip.finalizeInit(); // busses created during deserializeConfig() if config existed
  strip.makeAutoSegments();
  strip.setBrightness(0);
  doInitBusses = false;

  // init offMode and relay
  offMode = false;   // init to on state to allow proper relay init
  handleOnOff(true); // init relay and force off
  if (rlyPin < 0) {
    // ensure LEDs are off if no relay is used
    BusManager::blank();
    BusManager::show();
  }

  // Note on how bootup behaviour works:
  // if turnOnAtBoot is false: strip is set to black. It will fade in to startup brightness and orange when turned on
  //   if a bootup preset is set, it will fade to that preset if it has "on:true" set (to default brightness) or to that preset's brightness if set
  // if turnOnAtBoot is true: the LEDs will fade in to orange and default brightness
  //   if a bootup preset is set, it will start at the default brightness except if "fade" transition is used, then it will still fade from black
  // there is no way to have LEDs off at boot and upon turn-on have them immediatel jump to a target brightness but users can use a playlist to do that

  bri = 0; // start off black by default (on a fresh install this is overruled by briS as turnOnAtBoot is true)
  if (turnOnAtBoot) {
    bri = briS; // load startup brightness (set in UI), 0 is not allowed in UI
  }
  else briLast = briS; // go to startup brightness (set in UI) when turning on (can be overruled by a preset)
  colorUpdated(CALL_MODE_INIT); // set bootup brightness immediately, do not send notification (brightness is also set for preset if used, useful for swipe etc.)

  if (bootPreset > 0) {
    applyPreset(bootPreset, CALL_MODE_INIT);
  }
  else {
    // set color to warm welcoming orange (aka DEFAULT_COLOR) if no preset loaded (will fade to this color once turned on)
    colPri[0] = R(DEFAULT_COLOR);
    colPri[1] = G(DEFAULT_COLOR);
    colPri[2] = B(DEFAULT_COLOR);
    colPri[3] = W(DEFAULT_COLOR);
  }

  strip.setTransition(transitionDelayDefault);  // restore default transition time
  colorUpdated(CALL_MODE_INIT); // apply color & initiate transition, do not send notification
}

void WLED::initAP(bool resetAP)
{
  if (apBehavior == AP_BEHAVIOR_BUTTON_ONLY && !resetAP)
    return;

  if (resetAP) {
    WLED_SET_AP_SSID();
    strcpy_P(apPass, WLED_AP_PASS);
  }
  DEBUG_PRINT("Opening access point ");
  DEBUG_PRINTLN(apSSID);

  #ifdef ARDUINO_ARCH_ESP32
  // reset band mode to "auto" before starting AP
  #if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 4, 2)
  if (!WiFi.setBandMode(WIFI_BAND_MODE_AUTO)) {
    DEBUG_PRINTLN("initAP(): Wifi band configuration failed!\n");
  }
  #endif
  #endif

  WiFi.softAPConfig(IPAddress(4, 3, 2, 1), IPAddress(4, 3, 2, 1), IPAddress(255, 255, 255, 0));
  WiFi.softAP(apSSID, apPass, apChannel, apHide);
  #ifdef ARDUINO_ARCH_ESP32
  DEBUG_PRINT("access point maxTxPower set to "); DEBUG_PRINTLN(txPower);
  WiFi.setTxPower(wifi_power_t(txPower));
  #endif

  if (!apActive) // start captive portal if AP active
  {
    DEBUG_PRINTLN("Init AP interfaces");
    server.begin();
    if (udpPort > 0 && udpPort != ntpLocalPort) {
      udpConnected = notifierUdp.begin(udpPort);
    }
    if (udpRgbPort > 0 && udpRgbPort != ntpLocalPort && udpRgbPort != udpPort) {
      udpRgbConnected = rgbUdp.begin(udpRgbPort);
    }
    if (udpPort2 > 0 && udpPort2 != ntpLocalPort && udpPort2 != udpPort && udpPort2 != udpRgbPort) {
      udp2Connected = notifier2Udp.begin(udpPort2);
    }
    e131.begin(false, e131Port, e131Universe, E131_MAX_UNIVERSE_COUNT);
    ddp.begin(false, DDP_DEFAULT_PORT);

    dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
    dnsServer.start(53, "*", WiFi.softAPIP());
  }
  apActive = true;
}

void WLED::initConnection()
{
  DEBUG_PRINTF_P("initConnection() called @ %lus.\n", millis()/1000);
  #ifdef WLED_ENABLE_WEBSOCKETS
  ws.onEvent(wsEvent);
  #endif

#ifndef WLED_DISABLE_ESPNOW
  if (statusESPNow == ESP_NOW_STATE_ON) {
    DEBUG_PRINTLN("ESP-NOW stopping.");
    wled::espNow.stop();
    statusESPNow = ESP_NOW_STATE_UNINIT;
  }
#endif

 #ifdef ARDUINO_ARCH_ESP32
  // Stop mDNS before the netif is destroyed below (WIFI_MODE_NULL). Otherwise mDNS can
  // use a stale netif and crash (#5945). initInterfaces() restarts it after reconnecting.
  DEBUG_PRINTLN("Stopping mDNS and arduinoOTA before Wi-Fi teardown.");
  #ifdef WLED_ENABLE_AOTA
  ArduinoOTA.end();
  #endif
  MDNS.end(); 
#endif

  DEBUG_PRINTLN("WiFi disconnect.");
  const bool isFirstConnect = (lastReconnectAttempt == 0);
  const bool resetWiFi = !isFirstConnect || apActive || !WLED_WIFI_CONFIGURED; // setup() just enabled station mode, turning WiFi off and on again only delays first connect
  if (resetWiFi) {
    WiFi.disconnect(true, false); // close old connections. Keep stored credentials on ESP8266 (see connectStation())
    delay(5);              // wait for hardware to be ready
  }
#ifdef ESP8266
  WiFi.setPhyMode(force802_3g ? WIFI_PHY_MODE_11G : WIFI_PHY_MODE_11N);
#endif

  char hostname[64] = {'\0'};
  getWLEDhostname(hostname, sizeof(hostname), true); // create DNS name based on mDNS name if set, or fall back to standard WLED server name

#ifdef ARDUINO_ARCH_ESP32
  // Reset mode to NULL to force a full STA mode transition, so that WiFi.mode(WIFI_STA) below actually applies the hostname (and TX power, etc.).
  // This is required on reconnects when mode is already WIFI_STA.
  if (resetWiFi) {
    DEBUG_PRINTLN("WiFi mode_null: driver teardown / re-init.");
    WiFi.mode(WIFI_MODE_NULL);
    apActive = false;           // the AP is physically torn down by WIFI_MODE_NULL
    delay(5);                   // give the WiFi stack time to complete the mode transition
    WiFi.setHostname(hostname);
  }
#endif

  if (multiWiFi.empty()) {                       // guard: handle empty WiFi list safely
    WiFi.config(IPAddress((uint32_t)0), IPAddress((uint32_t)0), IPAddress((uint32_t)0));  
  } else {
    if (selectedWiFi >= multiWiFi.size()) selectedWiFi = 0; // guard: ensure valid index
	if (uint32_t(multiWiFi[selectedWiFi].staticIP) != 0U && uint32_t(multiWiFi[selectedWiFi].staticGW) != 0U) {  // explicit cast to uint32_t ensures we check the IPv4 adress, not IPv6
      WiFi.config(multiWiFi[selectedWiFi].staticIP, multiWiFi[selectedWiFi].staticGW, multiWiFi[selectedWiFi].staticSN, dnsAddress);
    } else {
      WiFi.config(IPAddress((uint32_t)0), IPAddress((uint32_t)0), IPAddress((uint32_t)0));
    }
  }

  lastReconnectAttempt = millis();

  if (!WLED_WIFI_CONFIGURED) {
    DEBUG_PRINTLN("No connection configured.");
    if (!apActive) initAP();        // instantly go to ap mode
  } else if (!apActive) {
    if (apBehavior == AP_BEHAVIOR_ALWAYS) {
      DEBUG_PRINTLN("Access point ALWAYS enabled.");
      initAP();
    } else {
      DEBUG_PRINTLN("Access point disabled (init).");
      if (WiFi.getMode() & WIFI_AP) WiFi.softAPdisconnect(true); // on ESP32 this call starts the AP if it is off, just to stop it again (takes ~26ms)
      WiFi.mode(WIFI_STA);
      #if defined(SOC_WIFI_SUPPORT_5G) && (ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 4, 2))
      if (!WiFi.setBandMode((wifi_band_mode_t)wifiBandMode)) {
        DEBUG_PRINTLN("initConnection(): WiFi band configuration failed!");
      }
      #endif
    }
  }

  if (WLED_WIFI_CONFIGURED) {
    showWelcomePage = false;
    
    DEBUG_PRINTF_P("Connecting to %s...\n", multiWiFi[selectedWiFi].clientSSID);
#ifdef ESP8266
    const bool persist = isFirstConnect || forceReconnect; // not on retries: would write to flash each time with multiple WiFis
#endif

#ifdef WLED_ENABLE_WPA_ENTERPRISE
    if (multiWiFi[selectedWiFi].encryptionType == WIFI_ENCRYPTION_TYPE_PSK) {
      DEBUG_PRINTLN("Using PSK");
#ifdef ESP8266
      wifi_station_set_wpa2_enterprise_auth(0);
      wifi_station_clear_enterprise_ca_cert();
      wifi_station_clear_enterprise_cert_key();
      wifi_station_clear_enterprise_identity();
      wifi_station_clear_enterprise_username();
      wifi_station_clear_enterprise_password();
#endif
      uint8_t *bssid = nullptr;
      // check if user BSSID is non zero for current WiFi config
      for (int i = 0; i < sizeof(multiWiFi[selectedWiFi].bssid); i++) {
        if (multiWiFi[selectedWiFi].bssid[i] != 0) {
          bssid = multiWiFi[selectedWiFi].bssid; // BSSID set, assign pointer and continue
          break;
        }
      }
#ifdef ESP8266
      connectStation(multiWiFi[selectedWiFi], persist);
#else
      WiFi.begin(multiWiFi[selectedWiFi].clientSSID, multiWiFi[selectedWiFi].clientPass, 0, bssid); // no harm if called multiple times
#endif
    } else { // WIFI_ENCRYPTION_TYPE_ENTERPRISE
      DEBUG_PRINTF_P("Using WPA2_AUTH_PEAP (Anon: %s, Ident: %s)\n", multiWiFi[selectedWiFi].enterpriseAnonIdentity, multiWiFi[selectedWiFi].enterpriseIdentity);
#ifdef ESP8266
      struct station_config sta_conf;
      os_memset(&sta_conf, 0, sizeof(sta_conf));
      os_memcpy(sta_conf.ssid, multiWiFi[selectedWiFi].clientSSID, 32);
      os_memcpy(sta_conf.password, multiWiFi[selectedWiFi].clientPass, 64);
      wifi_station_set_config(&sta_conf);
      wifi_station_set_wpa2_enterprise_auth(1);
      wifi_station_set_enterprise_identity((u8*)(void*)multiWiFi[selectedWiFi].enterpriseAnonIdentity, os_strlen(multiWiFi[selectedWiFi].enterpriseAnonIdentity));
      wifi_station_set_enterprise_username((u8*)(void*)multiWiFi[selectedWiFi].enterpriseIdentity, os_strlen(multiWiFi[selectedWiFi].enterpriseIdentity));
      wifi_station_set_enterprise_password((u8*)(void*)multiWiFi[selectedWiFi].clientPass, os_strlen(multiWiFi[selectedWiFi].clientPass));
      wifi_station_connect();
#else
      WiFi.begin(multiWiFi[selectedWiFi].clientSSID, WPA2_AUTH_PEAP, multiWiFi[selectedWiFi].enterpriseAnonIdentity, multiWiFi[selectedWiFi].enterpriseIdentity, multiWiFi[selectedWiFi].clientPass);
#endif
    }
#else // WLED_ENABLE_WPA_ENTERPRISE
    uint8_t *bssid = nullptr;
    // check if user BSSID is non zero for current WiFi config
    for (int i = 0; i < sizeof(multiWiFi[selectedWiFi].bssid); i++) {
      if (multiWiFi[selectedWiFi].bssid[i] != 0) {
        bssid = multiWiFi[selectedWiFi].bssid; // BSSID set, assign pointer and continue
        break;
      }
    }
#ifdef ESP8266
    connectStation(multiWiFi[selectedWiFi], persist);
#else
    WiFi.begin(multiWiFi[selectedWiFi].clientSSID, multiWiFi[selectedWiFi].clientPass, 0, bssid); // no harm if called multiple times
#endif
#endif // WLED_ENABLE_WPA_ENTERPRISE

#ifdef ARDUINO_ARCH_ESP32
    DEBUG_PRINT("WiFi maxTxPower set to "); DEBUG_PRINT(txPower);
    DEBUG_PRINT("; WiFi sleep "); DEBUG_PRINTLN(noWifiSleep ? "disabled.":"enabled.");
    WiFi.setTxPower(wifi_power_t(txPower));
    WiFi.setSleep(!noWifiSleep);
#else // ESP8266 accepts a hostname set after WiFi interface initialization
    DEBUG_PRINT("WiFi sleep "); DEBUG_PRINTLN(noWifiSleep ? "disabled.":"enabled.");
    wifi_set_sleep_type((noWifiSleep) ? NONE_SLEEP_T : MODEM_SLEEP_T);
    WiFi.hostname(hostname);
#endif
  }

#ifndef WLED_DISABLE_ESPNOW
  if (enableESPNow) {
    wled::espNow.onDataSent(espNowSentCB);     // see udp.cpp
    wled::espNow.onDataRcvd(espNowReceiveCB);  // see udp.cpp
    bool espNowOK;
    if (apActive) {
      DEBUG_PRINTLN("ESP-NOW initing in AP mode.");
      #ifdef ESP32
      wled::espNow.setWiFiBandwidth(WIFI_IF_AP, WIFI_BW_HT20); // Only needed for ESP32 in case you need coexistence with ESP8266 in the same network
      #endif //ESP32
      espNowOK = wled::espNow.begin(apChannel, WIFI_IF_AP);  // Same channel must be used for both AP and ESP-NOW note: could also pass channel 0, which means "use current WiFi channel" (both on ESP8266 and ESP32)
    } else {
      DEBUG_PRINTLN("ESP-NOW initing in STA mode.");
      espNowOK = wled::espNow.begin(); // Use no parameters to start ESP-NOW on same channel as WiFi, in STA mode
    }
    statusESPNow = espNowOK ? ESP_NOW_STATE_ON : ESP_NOW_STATE_ERROR;
  }
#endif
}

void WLED::initInterfaces()
{
  DEBUG_PRINTLN("Init STA interfaces");

#ifndef WLED_DISABLE_HUESYNC
  IPAddress ipAddress = WLEDNetwork.localIP();
  if (hueIP[0] == 0) {
    hueIP[0] = ipAddress[0];
    hueIP[1] = ipAddress[1];
    hueIP[2] = ipAddress[2];
  }
#endif

#ifndef WLED_DISABLE_ALEXA
  // init Alexa hue emulation
  if (alexaEnabled)
    alexaInit();
#endif

#ifdef WLED_ENABLE_AOTA
  if (aOtaEnabled) ArduinoOTA.begin();
#endif

  // Set up mDNS responder:
  if (strlen(cmDNS) > 0) {
    // "end" must be called before "begin" is called a 2nd time
    // see https://github.com/esp8266/Arduino/issues/7213
    MDNS.end();
    MDNS.begin(cmDNS);

    DEBUG_PRINTLN("mDNS started");
    MDNS.addService("http", "tcp", 80);
    MDNS.addService("wled", "tcp", 80);
    MDNS.addServiceTxt("wled", "tcp", "mac", escapedMac.c_str());
  }
  server.begin();

  if (udpPort > 0 && udpPort != ntpLocalPort) {
    udpConnected = notifierUdp.begin(udpPort);
    if (udpConnected && udpRgbPort != udpPort)
      udpRgbConnected = rgbUdp.begin(udpRgbPort);
    if (udpConnected && udpPort2 != udpPort && udpPort2 != udpRgbPort)
      udp2Connected = notifier2Udp.begin(udpPort2);
  }
  if (ntpEnabled)
    ntpConnected = ntpUdp.begin(ntpLocalPort);

  e131.begin(e131Multicast, e131Port, e131Universe, E131_MAX_UNIVERSE_COUNT);
  ddp.begin(false, DDP_DEFAULT_PORT);
  reconnectHue();
  interfacesInited = true;
  wasConnected = true;
}

void WLED::handleConnection()
{
  static bool scanDone = true;
  static byte stacO = 0;
  const unsigned long now = millis();
  #ifdef WLED_DEBUG
  const unsigned long nowS = now/1000;
  #endif
  const bool wifiConfigured = WLED_WIFI_CONFIGURED;

  // ignore connection handling if WiFi is configured and scan still running
  // or within first 2s if WiFi is not configured or AP is always active
  if ((wifiConfigured && multiWiFi.size() > 1 && WiFi.scanComplete() < 0) || (now < 2000 && (!wifiConfigured || apBehavior == AP_BEHAVIOR_ALWAYS)))
    return;

  if (lastReconnectAttempt == 0 || forceReconnect) {
    DEBUG_PRINTF_P("Initial connect or forced reconnect (@ %lus).\n", nowS);
    selectedWiFi = findWiFi(); // find strongest WiFi
    initConnection();
    interfacesInited = false;
    forceReconnect = false;
    wasConnected = false;
    return;
  }

  byte stac = 0;
  if (apActive) {
#ifdef ESP8266
    stac = wifi_softap_get_station_num();
#else
    wifi_sta_list_t stationList;
    esp_wifi_ap_get_sta_list(&stationList);
    stac = stationList.num;
#endif
    if (stac != stacO) {
      stacO = stac;
      DEBUG_PRINTF_P("Connected AP clients: %d\n", (int)stac);
      if (!WLEDNetwork.isConnected() && wifiConfigured) {        // trying to connect, but not connected
        if (stac)
          WiFi.disconnect();        // disable search so that AP can work
        else
          initConnection();         // restart search
      }
    }
  }

  if (!WLEDNetwork.isConnected()) {
    if (interfacesInited) {
      if (scanDone && multiWiFi.size() > 1) {
        DEBUG_PRINTLN("WiFi scan initiated on disconnect.");
        findWiFi(true); // reinit scan
        scanDone = false;
        return;         // try to connect in next iteration
      }
      DEBUG_PRINTLN("Disconnected!");
      selectedWiFi = findWiFi();
      initConnection();
      interfacesInited = false;
      scanDone = true;
      return;
    }
    //send improv failed 6 seconds after second init attempt (24 sec. after provisioning)
    if (improvActive == IMPROV_PROVISIONING_RETRY && now - lastReconnectAttempt > 6000) {
      sendImprovErrorResponse(ImprovError::UnableToConnect);
      improvActive = IMPROV_PROVISIONING;
    }
    if (now - lastReconnectAttempt > ((stac) ? 300000 : 18000) && wifiConfigured) {
      if (improvActive == IMPROV_PROVISIONING) improvActive = IMPROV_PROVISIONING_RETRY;
      DEBUG_PRINTF_P("Last reconnect (%lus) too old (@ %lus).\n", lastReconnectAttempt/1000, nowS);
      if (++selectedWiFi >= multiWiFi.size()) selectedWiFi = 0; // we couldn't connect, try with another network from the list
      initConnection();
    }
    if (!apActive && now - lastReconnectAttempt > 12000 && (!wasConnected || apBehavior == AP_BEHAVIOR_NO_CONN)) {
      if (!(apBehavior == AP_BEHAVIOR_TEMPORARY && now > WLED_AP_TIMEOUT)) {
        DEBUG_PRINTF_P("Not connected AP (@ %lus).\n", nowS);
        initAP();  // start AP only within first 5min
      }
    }
    if (apActive && apBehavior == AP_BEHAVIOR_TEMPORARY && now > WLED_AP_TIMEOUT && stac == 0) { // disconnect AP after 5min if no clients connected
      // if AP was enabled more than 10min after boot or if client was connected more than 10min after boot do not disconnect AP mode
      if (now < 2*WLED_AP_TIMEOUT) {
        dnsServer.stop();
        WiFi.softAPdisconnect(true);
        apActive = false;
        DEBUG_PRINTF_P("Temporary AP disabled (@ %lus).\n", nowS);
      }
    }
  } else if (!interfacesInited) { //newly connected
    DEBUG_PRINTLN();
    DEBUG_PRINT("Connected! IP address: ");
    DEBUG_PRINTLN(WLEDNetwork.localIP());

    #ifdef ARDUINO_ARCH_ESP32
    esp_wifi_set_storage(WIFI_STORAGE_RAM); // disable further updates of NVM credentials to prevent wear on flash (same as WiFi.persistent(false) but updates immediately, arduino wifi deficiency workaround)
    #endif

    DEBUG_PRINT("Channel: "); DEBUG_PRINT(WiFi.channel());
    #if defined(ARDUINO_ARCH_ESP32) && SOC_WIFI_SUPPORT_5G
      auto wifiBand = WiFi.getBand();
      DEBUG_PRINT(wifiBand == WIFI_BAND_2G ? " (2.4GHz)" : (wifiBand == WIFI_BAND_5G ? "  (5GHz)": " (other)"));
    #else
      DEBUG_PRINT(" (2.4GHz)");
    #endif
    DEBUG_PRINTLN();

  #if defined(CONFIG_IDF_TARGET_ESP32P4)
    // directly after connection, attempt to update the ESP-Hosted Wi-Fi co-processor firmware
    if (!apActive && !improvActive) {
      // This function will:
      // - Check if ESP-Hosted is initialized
      // - Verify if an update is available
      // - Download and install the firmware update if needed
      if (updateEspHostedSlave()) {
        // Restart the host ESP32 after successful update
        // This is currently required to properly activate the new firmware on the ESP-Hosted co-processor
        // ESP.restart();
        doReboot = true; // schedule reboot
      }
    }
  #endif

    if (improvActive) {
      if (improvError == ImprovError::UnableToConnect) sendImprovErrorResponse(ImprovError::None);
      sendImprovStateResponse(ImprovState::Provisioned);
      if (improvActive >= IMPROV_PROVISIONING) sendImprovIPRPCResult(ImprovRPCType::Command_Wifi);
    }
    initInterfaces();
    userConnected();
    UsermodManager::connected();
    lastMqttReconnectAttempt = 0; // force immediate update

    // shut down AP
    if (apBehavior != AP_BEHAVIOR_ALWAYS && apActive) {
      dnsServer.stop();
      WiFi.softAPdisconnect(true);
      apActive = false;
      DEBUG_PRINTLN("Access point disabled (connected).");
    }
  }
}

// If status LED pin is allocated for other uses, does nothing
// else blink at 1Hz when WLEDNetwork.isConnected() is false (no WiFi, ?? no Ethernet ??)
// else blink at 2Hz when MQTT is enabled but not connected
// else turn the status LED off
#if defined(STATUSLED)
void WLED::handleStatusLED()
{
  uint32_t c = 0;

  #if STATUSLED>=0
  if (PinManager::isPinAllocated(STATUSLED)) {
    return; //lower priority if something else uses the same pin
  }
  #endif

  if (WLEDNetwork.isConnected()) {
    c = RGBW32(0,255,0,0);
    ledStatusType = 2;
  } else if (WLED_MQTT_CONNECTED) {
    c = RGBW32(0,128,0,0);
    ledStatusType = 4;
  } else if (apActive) {
    c = RGBW32(0,0,255,0);
    ledStatusType = 1;
  }
  if (ledStatusType) {
    if (millis() - ledStatusLastMillis >= (1000/ledStatusType)) {
      ledStatusLastMillis = millis();
      ledStatusState = !ledStatusState;
      #if STATUSLED>=0
      digitalWrite(STATUSLED, ledStatusState);
      #else
      BusManager::setStatusPixel(ledStatusState ? c : 0);
      #endif
    }
  } else {
    #if STATUSLED>=0
      #ifdef STATUSLEDINVERTED
      digitalWrite(STATUSLED, HIGH);
      #else
      digitalWrite(STATUSLED, LOW);
      #endif
    #else
      BusManager::setStatusPixel(0);
    #endif
  }
}
#endif
