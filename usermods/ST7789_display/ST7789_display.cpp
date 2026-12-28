// Credits to @mrVanboy, @gwaland and my dearest friend @westward
// Also for @spiff72 for usermod TTGO-T-Display
// 210217
#include "wled.h"
#include <TFT_eSPI.h>
#include <SPI.h>

// The display is configured at compile time, either with custom_display_setup or with build flags (see README.md)
#if !defined(ST7789_DRIVER) && !defined(ST7789_2_DRIVER)
    #error Please set custom_display_setup or define ST7789_DRIVER
#endif
#ifndef TFT_WIDTH
    #error Please define TFT_WIDTH
#endif
#ifndef TFT_HEIGHT
    #error Please define TFT_HEIGHT
#endif
#ifndef LOAD_GLCD
    #error Please define LOAD_GLCD
#endif
// Pins that are not used by the display
#ifndef TFT_MISO
    #define TFT_MISO -1
#endif
#ifndef TFT_CS
    #define TFT_CS -1
#endif
#ifndef TFT_DC
    #define TFT_DC -1
#endif
#ifndef TFT_RST
    #define TFT_RST -1
#endif
#ifndef TFT_BL
    #define TFT_BL -1
#endif
#ifndef TFT_BACKLIGHT_ON
    #define TFT_BACKLIGHT_ON HIGH
#endif

static TFT_eSPI tft = TFT_eSPI(TFT_WIDTH, TFT_HEIGHT); // Invoke custom library

// Extra char (+1) for null
#define LINE_BUFFER_SIZE          20

// How often we are redrawing screen
#define USER_LOOP_REFRESH_RATE_MS 1000


//class name. Use something descriptive and leave the ": public Usermod" part :)
class St7789DisplayUsermod : public Usermod {
  private:
    //Private class members. You can declare variables and functions only accessible to your usermod here
    unsigned long lastTime = 0;
    bool enabled = true;
    bool settingsChanged = false; // apply changed settings in loop(), as they are not saved from the main task
    bool ready = false;     // pins are allocated and the display is initialized
    uint8_t rotation = (TFT_WIDTH < TFT_HEIGHT) ? 3 : 0; // use landscape orientation on non-square displays
    uint8_t timeoutMin = 5; // turn off the display after this many minutes without a change, 0 = never

    bool displayTurnedOff = false;
    unsigned long lastRedraw = 0;
    // needRedraw marks if redraw is required to prevent often redrawing.
    bool needRedraw = true;
    // Next variables hold the previous known values to determine if redraw is required.
    String knownSsid = "";
    IPAddress knownIp;
    uint8_t knownBrightness = 0;
    uint8_t knownMode = 0;
    uint8_t knownPalette = 0;
    uint8_t knownEffectSpeed = 0;
    uint8_t knownEffectIntensity = 0;
    uint8_t knownMinute = 99;
    uint8_t knownHour = 99;

    static constexpr uint8_t CHAR_WIDTH = 12;  // Width of a char in pixels with text size set to 2
    static constexpr uint8_t MAX_COLUMNS = 19; // Maximum number of chars per line, must be less than LINE_BUFFER_SIZE
    static constexpr int16_t FULL_LAYOUT_SIZE = 240; // Minimum display width and height for the layout with clock
    unsigned long lastUpdate = 0;

    static constexpr const char* _name     = "ST7789";
    static constexpr const char* _enabled  = "enabled";
    static constexpr const char* _rotation = "rotation";
    static constexpr const char* _timeout  = "timeout-min";

    // Number of chars that fit on a line with text size set to 2
    static uint8_t getColumns() {
      return min((int)MAX_COLUMNS, tft.width() / CHAR_WIDTH);
    }

    // True if the display is large enough for the layout with clock
    static bool useFullLayout() {
      return tft.width() >= FULL_LAYOUT_SIZE && tft.height() >= FULL_LAYOUT_SIZE;
    }

    static String getSsid() {
      return apActive ? String(apSSID) : WiFi.SSID();
    }

    static IPAddress getIp() {
      return apActive ? IPAddress(4, 3, 2, 1) : WLEDNetwork.localIP();
    }

    // Switch the backlight, if there is one
    void setBacklight(bool on) {
      if (TFT_BL >= 0) digitalWrite(TFT_BL, on ? TFT_BACKLIGHT_ON : !TFT_BACKLIGHT_ON);
      displayTurnedOff = !on;
    }

    // Apply settings that were changed while running
    void applySettings() {
      settingsChanged = false;
      if (!ready) {
        setup(); // usermod was disabled or the pins were not available before
        return;
      }
      tft.setRotation(rotation);
      tft.fillScreen(TFT_BLACK);
      setBacklight(enabled);
      needRedraw = true;
    }

    // Shorten the SSID to the display width, a `~` char at the end indicates that it is longer than our display
    static String fitSsid(const String &ssid, uint8_t columns) {
      if (ssid.length() <= columns) return ssid;
      return ssid.substring(0, columns-1) + '~';
    }

    static void center(String &line, uint8_t width) {
      int len = line.length();
      if (len<width) for (byte i=(width-len)/2; i>0; i--) line = ' ' + line;
      for (byte i=line.length(); i<width; i++) line += ' ';
    }

    /**
     * Display the current date and time in large characters
     * on the middle rows. Based 24 or 12 hour depending on
     * the useAMPM configuration.
     */
    void showTime() {
        if (!ntpEnabled) return;
        char lineBuffer[LINE_BUFFER_SIZE];

        updateLocalTime();
        byte minuteCurrent = minute(localTime);
        byte hourCurrent   = hour(localTime);
        //byte secondCurrent = second(localTime);
        knownMinute = minuteCurrent;
        knownHour = hourCurrent;

        byte currentMonth = month(localTime);
        sprintf_P(lineBuffer, "%s %2d ", monthShortStr(currentMonth), day(localTime));
        tft.setTextColor(TFT_SILVER);
        tft.setCursor(84, 0);
        tft.setTextSize(2);
        tft.print(lineBuffer);

        byte showHour = hourCurrent;
        boolean isAM = false;
        if (useAMPM) {
            if (showHour == 0) {
                showHour = 12;
                isAM = true;
            } else if (showHour > 12) {
                showHour -= 12;
                isAM = false;
            } else {
                isAM = (showHour < 12);
            }
        }

        sprintf_P(lineBuffer, "%2d:%02d", (useAMPM ? showHour : hourCurrent), minuteCurrent);
        tft.setTextColor(TFT_WHITE);
        tft.setTextSize(4);
        tft.setCursor(60, 24);
        tft.print(lineBuffer);

        tft.setTextSize(2);
        tft.setCursor(186, 24);
        //sprintf_P(lineBuffer, PSTR("%02d"), secondCurrent);
        if (useAMPM) tft.print(isAM ? "AM" : "PM");
        //else         tft.print(lineBuffer);
    }

    // Layout with clock for displays with at least 240x240 pixels
    void drawFullLayout() {
        char buff[LINE_BUFFER_SIZE];
        const uint8_t columns = getColumns();

        showTime();

        tft.setTextSize(2);

        // Wifi name
        tft.setTextColor(TFT_GREEN);
        tft.setCursor(0, 60);
        String line = fitSsid(knownSsid, columns);
        center(line, columns);
        tft.print(line.c_str());

        // Print AP IP and password in AP mode or knownIP if AP not active.
        if (apActive)
        {
            tft.setCursor(0, 84);
            tft.print("AP IP: ");
            tft.print(knownIp);
            tft.setCursor(0,108);
            tft.print("AP Pass:");
            tft.print(apPass);
        }
        else
        {
            tft.setCursor(0, 84);
            line = knownIp.toString();
            center(line, columns);
            tft.print(line.c_str());
            // percent brightness
            tft.setCursor(0, 120);
            tft.setTextColor(TFT_WHITE);
            tft.print("Bri: ");
            tft.print((((int)bri*100)/255));
            tft.print("%");
            // signal quality
            tft.setCursor(124,120);
            tft.print("Sig: ");
            if (getSignalQuality(WiFi.RSSI()) < 10) {
                tft.setTextColor(TFT_RED);
            } else if (getSignalQuality(WiFi.RSSI()) < 25) {
                tft.setTextColor(TFT_ORANGE);
            } else {
                tft.setTextColor(TFT_GREEN);
            }
            tft.print(getSignalQuality(WiFi.RSSI()));
            tft.setTextColor(TFT_WHITE);
            tft.print("%");
        }

        // mode name
        tft.setTextColor(TFT_CYAN);
        tft.setCursor(0, 144);
        char lineBuffer[LINE_BUFFER_SIZE];
        extractModeName(knownMode, JSON_mode_names, lineBuffer, columns);
        tft.print(lineBuffer);

        // palette name
        tft.setTextColor(TFT_YELLOW);
        tft.setCursor(0, 168);
        extractModeName(knownPalette, JSON_palette_names, lineBuffer, columns);
        tft.print(lineBuffer);

        tft.setCursor(0, 192);
        tft.setTextColor(TFT_SILVER);
        snprintf_P(buff, sizeof(buff), "FX  Spd:%3d Int:%3d", knownEffectSpeed, knownEffectIntensity);
        tft.print(buff);

        // Fifth row with estimated mA usage
        tft.setTextColor(TFT_SILVER);
        tft.setCursor(0, 216);
        // Print estimated milliamp usage (must specify the LED type in LED prefs for this to be a reasonable estimate).
        tft.print("Current: ");
        tft.setTextColor(TFT_ORANGE);
        tft.print(BusManager::currentMilliamps());
        tft.print("mA");
    }

    // Layout for smaller displays, e.g. 240x135 pixels on the TTGO T-Display
    void drawCompactLayout() {
        char lineBuffer[LINE_BUFFER_SIZE];
        const uint8_t columns = getColumns();

        tft.setTextSize(2);
        tft.setTextColor(TFT_WHITE);

        // First row with Wifi name
        tft.setCursor(1, 1);
        tft.print(fitSsid(knownSsid, columns));

        // Second row with IP
        tft.setCursor(1, 24);
        tft.print(knownIp);

        // Third row with AP password in AP mode or brightness if AP not active.
        tft.setCursor(1, 46);
        if (apActive) {
            tft.print("Pass:");
            tft.print(apPass);
        } else {
            tft.print("Bri: ");
            tft.print((((int)bri*100)/255));
            tft.print("%");
        }

        // Fourth row with mode name
        tft.setCursor(1, 68);
        extractModeName(knownMode, JSON_mode_names, lineBuffer, columns);
        tft.print(lineBuffer);

        // Fifth row with palette name
        tft.setCursor(1, 90);
        extractModeName(knownPalette, JSON_palette_names, lineBuffer, columns);
        tft.print(lineBuffer);

        // Sixth row with estimated mA usage
        tft.setCursor(1, 112);
        // Print estimated milliamp usage (must specify the LED type in LED prefs for this to be a reasonable estimate).
        tft.print(BusManager::currentMilliamps());
        tft.print("mA");
    }

  public:
    //Functions called by WLED

    /*
     * setup() is called once at boot. WiFi is not yet connected at this point.
     * You can use it to initialize variables, sensors or similar.
     */
    void setup() override
    {
        settingsChanged = false;
        if (!enabled || ready) return;

        // The display uses the pins set at compile time, not the global SPI pins from the usermod settings
        PinManagerPinType spiPins[] = { { TFT_MOSI, true }, { TFT_MISO, false}, { TFT_SCLK, true } };
        if (!PinManager::allocateMultiplePins(spiPins, 3, PinOwner::HW_SPI)) return;
        PinManagerPinType displayPins[] = { { TFT_CS, true}, { TFT_DC, true}, { TFT_RST, true }, { TFT_BL, true } };
        if (!PinManager::allocateMultiplePins(displayPins, sizeof(displayPins)/sizeof(PinManagerPinType), PinOwner::UM_ST7789Display)) {
            PinManager::deallocateMultiplePins(spiPins, 3, PinOwner::HW_SPI);
            return;
        }

        tft.init();
        tft.setRotation(rotation);
        tft.setTextWrap(false);
        tft.fillScreen(TFT_BLACK);
        tft.setTextColor(TFT_RED);
        tft.setTextDatum(MC_DATUM);
        tft.setTextSize(2);
        tft.drawString("Loading...", tft.width()/2, tft.height()/2);
        if (TFT_BL >= 0) 
        {
            pinMode(TFT_BL, OUTPUT); // Set backlight pin to output mode
        }
        setBacklight(true); // Turn backlight on.
        needRedraw = true;
        ready = true;
    }

    /*
     * connected() is called every time the WiFi is (re)connected
     * Use it to initialize network interfaces
     */
    void connected() override {
      //Serial.println("Connected to WiFi!");
    }

    /*
     * loop() is called continuously. Here you can check for events, read sensors, etc.
     *
     * Tips:
     * 1. You can use "if (WLED_CONNECTED)" to check for a successful network connection.
     *    Additionally, "if (WLED_MQTT_CONNECTED)" is available to check for a connection to an MQTT broker.
     *
     * 2. Try to avoid using the delay() function. NEVER use delays longer than 10 milliseconds.
     *    Instead, use a timer check as shown here.
     */
    void loop() override {
        if (settingsChanged) applySettings();
        if (!ready || !enabled) return;

        // Check if we time interval for redrawing passes.
        if (millis() - lastUpdate < USER_LOOP_REFRESH_RATE_MS)
        {
            return;
        }
        lastUpdate = millis();

        // Turn off display after the configured time with no change.
        if (!displayTurnedOff && timeoutMin > 0 && millis() - lastRedraw > timeoutMin*60*1000UL)
        {
            setBacklight(false); // Turn backlight off.
        }

        const Segment &mainseg = strip.getMainSegment();
        // Check if values which are shown on display changed from the last time.
        if ((getSsid() != knownSsid) ||
            (knownIp != getIp()) ||
            (knownBrightness != bri) ||
            (knownEffectSpeed != mainseg.speed) ||
            (knownEffectIntensity != mainseg.intensity) ||
            (knownMode != mainseg.mode) ||
            (knownPalette != mainseg.palette))
        {
            needRedraw = true;
        }

        // The clock has to be updated every minute, but this does not keep the display turned on.
        bool clockChanged = false;
        if (!displayTurnedOff && ntpEnabled && useFullLayout())
        {
            updateLocalTime();
            clockChanged = minute(localTime) != knownMinute;
        }

        if (!needRedraw && !clockChanged)
        {
            return;
        }

        if (needRedraw)
        {
            if (displayTurnedOff) setBacklight(true); // Turn backlight on.
            lastRedraw = millis();
        }
        needRedraw = false;

        // Update last known values.
        knownSsid = getSsid();
        knownIp = getIp();
        knownBrightness = bri;
        knownMode = mainseg.mode;
        knownPalette = mainseg.palette;
        knownEffectSpeed = mainseg.speed;
        knownEffectIntensity = mainseg.intensity;

        tft.fillScreen(TFT_BLACK);

        if (useFullLayout()) drawFullLayout();
        else                 drawCompactLayout();
    }

    /*
     * addToJsonInfo() can be used to add custom entries to the /json/info part of the JSON API.
     * Creating an "u" object allows you to add custom key/value pairs to the Info section of the WLED web UI.
     * Below it is shown how this could be used for e.g. a light sensor
     */
    void addToJsonInfo(JsonObject& root) override
    {
      JsonObject user = root["u"];
      if (user.isNull()) user = root.createNestedObject("u");

      JsonArray lightArr = user.createNestedArray(_name); //name
      if (!enabled)    lightArr.add("disabled");
      else if (!ready) lightArr.add("pins already in use");
      else             lightArr.add(displayTurnedOff ? "off" : "on");
    }


    /*
     * addToJsonState() can be used to add custom entries to the /json/state part of the JSON API (state object).
     * Values in the state object may be modified by connected clients
     */
    void addToJsonState(JsonObject& root) override
    {
      //root["user0"] = userVar0;
    }


    /*
     * readFromJsonState() can be used to receive data clients send to the /json/state part of the JSON API (state object).
     * Values in the state object may be modified by connected clients
     */
    void readFromJsonState(JsonObject& root) override
    {
      //userVar0 = root["user0"] | userVar0; //if "user0" key exists in JSON, update, else keep old value
      //if (root["bri"] == 255) Serial.println(F("Don't burn down your garage!"));
    }


    /*
     * addToConfig() can be used to add custom persistent settings to the cfg.json file in the "um" (usermod) object.
     * It will be called by WLED when settings are actually saved (for example, LED settings are saved)
     * If you want to force saving the current state, use serializeConfig() in your loop().
     *
     * CAUTION: serializeConfig() will initiate a filesystem write operation.
     * It might cause the LEDs to stutter and will cause flash wear if called too often.
     * Use it sparingly and always in the loop, never in network callbacks!
     *
     * addToConfig() will also not yet add your setting to one of the settings pages automatically.
     * To make that work you still have to add the setting to the HTML, xml.cpp and set.cpp manually.
     *
     * I highly recommend checking out the basics of ArduinoJson serialization and deserialization in order to use custom settings!
     */
    void addToConfig(JsonObject& root) override
    {
      JsonObject top = root.createNestedObject(_name);
      top[_enabled] = enabled;
      top[_rotation] = rotation;
      top[_timeout] = timeoutMin;
      // the pins are set at compile time, they are only included to mark them as used on the settings pages
      JsonArray pins = top.createNestedArray("pin");
      pins.add(TFT_CS);
      pins.add(TFT_DC);
      pins.add(TFT_RST);
      pins.add(TFT_BL);
      //top["great"] = userVar0; //save this var persistently whenever settings are saved
    }


    void appendConfigData(Print& settingsScript) override {
      settingsScript.print("addInfo('ST7789:rotation',1,'(0-3)');");
      settingsScript.print("addInfo('ST7789:timeout-min',1,'min. (0 = always on)');");
      settingsScript.print("addInfo('ST7789:pin[]',0,'(set at compile time)','SPI CS');");
      settingsScript.print("addInfo('ST7789:pin[]',1,'(set at compile time)','SPI DC');");
      settingsScript.print("addInfo('ST7789:pin[]',2,'(set at compile time)','SPI RST');");
      settingsScript.print("addInfo('ST7789:pin[]',3,'(set at compile time)','SPI BL');");
    }

    /*
     * readFromConfig() can be used to read back the custom settings you added with addToConfig().
     * This is called by WLED when settings are loaded (currently this only happens once immediately after boot)
     *
     * readFromConfig() is called BEFORE setup(). This means you can use your persistent values in setup() (e.g. pin assignments, buffer sizes),
     * but also that if you want to write persistent values to a dynamic buffer, you'd need to allocate it here instead of in setup.
     * If you don't know what that is, don't fret. It most likely doesn't affect your use case :)
     */
    bool readFromConfig(JsonObject& root) override
    {
      JsonObject top = root[_name];
      if (top.isNull()) return false; // use defaults

      bool configComplete = getJsonValue(top[_enabled], enabled);
      configComplete &= getJsonValue(top[_rotation], rotation);
      configComplete &= getJsonValue(top[_timeout], timeoutMin);
      rotation &= 0x03;

      settingsChanged = true;
      return configComplete;
    }


    /*
     * getId() allows you to optionally give your V2 usermod an unique ID (please define it in const.h!).
     * This could be used in the future for the system to determine whether your usermod is installed.
     */
    uint16_t getId() override
    {
      return USERMOD_ID_ST7789_DISPLAY;
    }

   //More methods can be added in the future, this example will then be extended.
   //Your usermod will remain compatible as it does not need to implement all methods from the Usermod base class!
};

static St7789DisplayUsermod st7789_display;
REGISTER_USERMOD(st7789_display);
