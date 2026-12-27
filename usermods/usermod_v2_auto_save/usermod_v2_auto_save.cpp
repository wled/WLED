#include "wled.h"

// v2 Usermod to automatically save settings 
// to configurable preset after a change to any enabled one of
//
// * brightness
// * colors (off by default)
// * effect (mode)
// * effect parameters (speed, intensity, custom sliders and checkmarks)
// * palette
// * segment (bounds, opacity and options; off by default)
//
// but it will wait for configurable number of seconds, a "settle" 
// period in case there are other changes (any enabled change will 
// extend the "settle" window).
//
// It can be configured to load auto saved preset at startup,
// during the first `loop()`.
//
// By default it will not save the state if an unmodified preset
// is selected (to not duplicate it). You can change this behaviour
// by setting autoSaveIgnorePresets=false
//
// Each monitored event can be individually enabled or disabled in
// the usermod settings.
//
// AutoSaveUsermod is standalone, but if FourLineDisplayUsermod 
// is installed, it will notify the user of the saved changes.

// format: "~ MM-DD HH:MM:SS ~"
#define PRESET_NAME_BUFFER_SIZE 25

class AutoSaveUsermod : public Usermod {

  private:

    bool firstLoop = true;
    bool initDone = false;
    bool enabled = true;

    // configurable parameters
    #ifdef AUTOSAVE_AFTER_SEC
    uint16_t autoSaveAfterSec = AUTOSAVE_AFTER_SEC;
    #else
    uint16_t autoSaveAfterSec = 15;       // 15s by default
    #endif

    #ifdef AUTOSAVE_PRESET_NUM
    uint8_t autoSavePreset = AUTOSAVE_PRESET_NUM;
    #else
    uint8_t autoSavePreset = 250;         // last possible preset
    #endif

    #ifdef USERMOD_AUTO_SAVE_ON_BOOT
    bool applyAutoSaveOnBoot = USERMOD_AUTO_SAVE_ON_BOOT; 
    #else
    bool applyAutoSaveOnBoot = false;     // do we load auto-saved preset on boot?
    #endif

    bool autoSaveIgnorePresets = true;     // ignore by default to not duplicate presets

    // events that can trigger a save, each has its own checkbox in the usermod settings
    enum Trigger : uint8_t { ON_BRIGHTNESS, ON_COLORS, ON_EFFECT, ON_EFFECT_PARAMS, ON_PALETTE, ON_SEGMENT, TRIGGER_COUNT };
    bool triggers[TRIGGER_COUNT] = {true, false, true, true, true, false};

    // If we've detected the need to auto save, this will be non zero.
    unsigned long autoSaveAfter = 0;

    uint32_t known[TRIGGER_COUNT] = {}; // last seen state of each trigger, see readState()

    #ifdef USERMOD_FOUR_LINE_DISPLAY
    FourLineDisplayUsermod* display;
    #endif

    // strings to reduce flash memory usage (used more than twice)
    static constexpr const char* _name = "Autosave";
    static constexpr const char* _autoSaveEnabled = "enabled";
    static constexpr const char* _autoSaveAfterSec = "autoSaveAfterSec";
    static constexpr const char* _autoSavePreset = "autoSavePreset";
    static constexpr const char* _autoSaveApplyOnBoot = "autoSaveApplyOnBoot";
    static constexpr const char* _autoSaveIgnorePresets = "autoSaveIgnorePresets";
    static constexpr const char* _autoSaveOnBrightness = "autoSaveOnBrightness";
    static constexpr const char* _autoSaveOnColors = "autoSaveOnColors";
    static constexpr const char* _autoSaveOnEffect = "autoSaveOnEffect";
    static constexpr const char* _autoSaveOnEffectParams = "autoSaveOnEffectParams";
    static constexpr const char* _autoSaveOnPalette = "autoSaveOnPalette";
    static constexpr const char* _autoSaveOnSegment = "autoSaveOnSegment";
    static const char* const _triggerKeys[TRIGGER_COUNT];

    // changing a single value always changes the result
    static void addToHash(uint32_t &hash, uint32_t value) {
      hash = (hash ^ value) * 16777619U; // FNV prime
    }

    // brightness, and one hash over all active segments for each of the other triggers
    static void readState(uint32_t (&state)[TRIGGER_COUNT]) {
      // freeze is left out because WLED also sets it while receiving realtime data
      constexpr uint16_t ignoredOptions = (1U << SEG_OPTION_SELECTED) | (1U << SEG_OPTION_FREEZE) | (1U << SEG_OPTION_RESET);
      memset(state, 0, sizeof(state));
      state[ON_BRIGHTNESS] = bri;
      for (size_t i = 0; i < strip.getSegmentsNum(); i++) {
        const Segment &seg = strip.getSegment(i);
        if (!seg.isActive()) continue;
        for (uint32_t color : seg.colors) addToHash(state[ON_COLORS], color);
        addToHash(state[ON_COLORS], seg.cct);
        addToHash(state[ON_EFFECT], seg.mode);
        addToHash(state[ON_EFFECT_PARAMS], seg.speed | seg.intensity << 8 | seg.custom1 << 16 | (uint32_t)seg.custom2 << 24);
        addToHash(state[ON_EFFECT_PARAMS], seg.custom3 | seg.check1 << 5 | seg.check2 << 6 | seg.check3 << 7);
        addToHash(state[ON_PALETTE], seg.palette);
        addToHash(state[ON_SEGMENT], seg.start | (uint32_t)seg.stop << 16);
        addToHash(state[ON_SEGMENT], seg.startY | (uint32_t)seg.stopY << 16);
        addToHash(state[ON_SEGMENT], seg.offset | seg.grouping << 16 | (uint32_t)seg.spacing << 24);
        addToHash(state[ON_SEGMENT], seg.opacity | seg.blendMode << 8 | (uint32_t)(seg.options & ~ignoredOptions) << 16);
      }
    }

    void inline saveSettings() {
      char presetNameBuffer[PRESET_NAME_BUFFER_SIZE];
      updateLocalTime();
      sprintf_P(presetNameBuffer, 
        "~ %02d-%02d %02d:%02d:%02d ~",
        month(localTime), day(localTime),
        hour(localTime), minute(localTime), second(localTime));
      cacheInvalidate++;  // force reload of presets
      savePreset(autoSavePreset, presetNameBuffer);
    }

    void inline displayOverlay() {
      #ifdef USERMOD_FOUR_LINE_DISPLAY
      if (display != nullptr) {
        display->wakeDisplay();
        display->overlay("Settings", "Auto Saved", 1500);
      }
      #endif
    }

    void enable(bool enable) {
      enabled = enable;
    }

  public:

    // gets called once at boot. Do all initialization that doesn't depend on
    // network here
    void setup() {
      #ifdef USERMOD_FOUR_LINE_DISPLAY    
      // This Usermod has enhanced functionality if
      // FourLineDisplayUsermod is available.
      display = (FourLineDisplayUsermod*) UsermodManager::lookup(USERMOD_ID_FOUR_LINE_DISP);
      #endif
      initDone = true;
      if (enabled && applyAutoSaveOnBoot) applyPreset(autoSavePreset);
      readState(known);
    }

    // gets called every time WiFi is (re-)connected. Initialize own network
    // interfaces here
    void connected() {}

    /*
     * Da loop.
     */
    void loop() {
      static unsigned long lastRun = 0;
      unsigned long now = millis();
      if (!autoSaveAfterSec || !enabled || (strip.isUpdating() && now - lastRun < 240)) return;  // setting 0 as autosave seconds disables autosave
      lastRun = now;
      const bool ignoreChanges = autoSaveIgnorePresets && currentPreset > 0;

      // Always update known, so that a change ignored now does not cause a save later
      uint32_t state[TRIGGER_COUNT];
      readState(state);
      for (size_t i = 0; i < TRIGGER_COUNT; i++) {
        if (known[i] == state[i]) continue;
        known[i] = state[i];
        if (triggers[i] && !ignoreChanges) autoSaveAfter = now + autoSaveAfterSec*1000;
      }
      if (ignoreChanges) return;

      if (autoSaveAfter && now > autoSaveAfter) {
        autoSaveAfter = 0;
        // Time to auto save. You may have some flickery?
        saveSettings();
        displayOverlay();
      }
    }

    /*
     * addToJsonInfo() can be used to add custom entries to the /json/info part of the JSON API.
     * Creating an "u" object allows you to add custom key/value pairs to the Info section of the WLED web UI.
     * Below it is shown how this could be used for e.g. a light sensor
     */
    void addToJsonInfo(JsonObject& root) {
      JsonObject user = root["u"];
      if (user.isNull()) {
        user = root.createNestedObject("u");
      }

      JsonArray infoArr = user.createNestedArray(_name);  // name

      String uiDomString = "<button class=\"btn btn-xs\" onclick=\"requestJson({";
      uiDomString += FPSTR(_name);
      uiDomString += ":{";
      uiDomString += FPSTR(_autoSaveEnabled);
      uiDomString += enabled ? ":false}});\">" : ":true}});\">";
      uiDomString += "<i class=\"icons ";
      uiDomString += enabled ? "on" : "off";
      uiDomString += "\">&#xe08f;</i></button>";
      infoArr.add(uiDomString);
    }

    /*
     * addToJsonState() can be used to add custom entries to the /json/state part of the JSON API (state object).
     * Values in the state object may be modified by connected clients
     */
    //void addToJsonState(JsonObject& root) {
    //}

    /*
     * readFromJsonState() can be used to receive data clients send to the /json/state part of the JSON API (state object).
     * Values in the state object may be modified by connected clients
     */
    void readFromJsonState(JsonObject& root) {
      if (!initDone) return;  // prevent crash on boot applyPreset()
      bool en = enabled;
      JsonObject um = root[_name];
      if (!um.isNull()) {
        if (um[_autoSaveEnabled].is<bool>()) {
          en = um[_autoSaveEnabled].as<bool>();
        } else {
          String str = um[_autoSaveEnabled]; // checkbox -> off or on
          en = (bool)(str!="off"); // off is guaranteed to be present
        }
        if (en != enabled) enable(en);
      }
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
    void addToConfig(JsonObject& root) {
      // we add JSON object: {"Autosave": {"autoSaveAfterSec": 10, "autoSavePreset": 99}}
      JsonObject top = root.createNestedObject(_name); // usermodname
      top[_autoSaveEnabled]       = enabled;
      top[_autoSaveAfterSec]      = autoSaveAfterSec;  // usermodparam
      top[_autoSavePreset]        = autoSavePreset;    // usermodparam
      top[_autoSaveApplyOnBoot]   = applyAutoSaveOnBoot;
      top[_autoSaveIgnorePresets] = autoSaveIgnorePresets;
      for (size_t i = 0; i < TRIGGER_COUNT; i++) top[_triggerKeys[i]] = triggers[i];
      DEBUG_PRINTLN("Autosave config saved.");
    }

    /*
     * readFromConfig() can be used to read back the custom settings you added with addToConfig().
     * This is called by WLED when settings are loaded (currently this only happens once immediately after boot)
     * 
     * readFromConfig() is called BEFORE setup(). This means you can use your persistent values in setup() (e.g. pin assignments, buffer sizes),
     * but also that if you want to write persistent values to a dynamic buffer, you'd need to allocate it here instead of in setup.
     * If you don't know what that is, don't fret. It most likely doesn't affect your use case :)
     * 
     * The function should return true if configuration was successfully loaded or false if there was no configuration.
     */
    bool readFromConfig(JsonObject& root) {
      // we look for JSON object: {"Autosave": {"enabled": true, "autoSaveAfterSec": 10, "autoSavePreset": 250, ...}}
      JsonObject top = root[_name];
      if (top.isNull()) {
        DEBUG_PRINT(FPSTR(_name));
        DEBUG_PRINTLN(": No config found. (Using defaults.)");
        return false;
      }

      enabled               = top[_autoSaveEnabled] | enabled;
      autoSaveAfterSec      = top[_autoSaveAfterSec] | autoSaveAfterSec;
      autoSaveAfterSec      = (uint16_t) min(3600,max(10,(int)autoSaveAfterSec)); // bounds checking
      autoSavePreset        = top[_autoSavePreset] | autoSavePreset;
      autoSavePreset        = (uint8_t) min(250,max(100,(int)autoSavePreset)); // bounds checking
      applyAutoSaveOnBoot   = top[_autoSaveApplyOnBoot] | applyAutoSaveOnBoot;
      autoSaveIgnorePresets = top[_autoSaveIgnorePresets] | autoSaveIgnorePresets;
      for (size_t i = 0; i < TRIGGER_COUNT; i++) triggers[i] = top[_triggerKeys[i]] | triggers[i];
      DEBUG_PRINT(FPSTR(_name));
      DEBUG_PRINTLN(" config (re)loaded.");

      // use "return !top["newestParameter"].isNull();" when updating Usermod with new features
      return !top[_autoSaveOnSegment].isNull();
  }

    /*
     * getId() allows you to optionally give your V2 usermod an unique ID (please define it in const.h!).
     * This could be used in the future for the system to determine whether your usermod is installed.
     */
    uint16_t getId() {
      return USERMOD_ID_AUTO_SAVE;
    }
};

// same order as Trigger
const char* const AutoSaveUsermod::_triggerKeys[] = {
  _autoSaveOnBrightness, _autoSaveOnColors, _autoSaveOnEffect, _autoSaveOnEffectParams, _autoSaveOnPalette, _autoSaveOnSegment
};

static AutoSaveUsermod autosave;
REGISTER_USERMOD(autosave);
