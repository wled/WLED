#include "wled.h"
#include "battery_defaults.h"
#include "UMBattery.h"
#include "types/LipoUMBattery.h"
#include "types/LionUMBattery.h"
#include "types/Lifepo4UMBattery.h"

/*
 * Usermod by Maximilian Mewes
 * E-mail: mewes.maximilian@gmx.de
 * Created at: 25.12.2022
 * If you have any questions, please feel free to contact me.
 */
class UsermodBattery : public Usermod {
  private:
    // --- Hardware ---
    int8_t batteryPin = USERMOD_BATTERY_MEASUREMENT_PIN;

    // --- Battery state ---
    // one fixed object per battery type: changing the type or pin at runtime only moves the pointer, so
    // loop() and the web server task (settings save, JSON info) never access a deleted object
    LipoUMBattery lipoBattery;
    LionUMBattery lionBattery;
    Lifepo4UMBattery lifepo4Battery;
    UMBattery* bat = &lipoBattery;
    batteryConfig cfg;
    float alpha = USERMOD_BATTERY_AVERAGING_ALPHA;

    // --- Timing ---
    // longer intervals would let the battery drain past the auto-off threshold between two readings
    static constexpr unsigned long MAX_READING_INTERVAL = 10UL * 60 * 1000; // 10 minutes
    static_assert(USERMOD_BATTERY_INITIAL_DELAY <= MAX_READING_INTERVAL, "USERMOD_BATTERY_INITIAL_DELAY must not exceed 10 minutes");
    static_assert(USERMOD_BATTERY_MEASUREMENT_INTERVAL <= MAX_READING_INTERVAL, "USERMOD_BATTERY_MEASUREMENT_INTERVAL must not exceed 10 minutes");
    unsigned long initialDelay = USERMOD_BATTERY_INITIAL_DELAY;
    unsigned long readingInterval = USERMOD_BATTERY_MEASUREMENT_INTERVAL;
    unsigned long nextReadTime = 0;

    // --- Auto-off ---
    bool autoOffEnabled = USERMOD_BATTERY_AUTO_OFF_ENABLED;
    uint8_t autoOffThreshold = USERMOD_BATTERY_AUTO_OFF_THRESHOLD;

    // --- Low power indicator ---
    bool lowPowerIndicatorEnabled = USERMOD_BATTERY_LOW_POWER_INDICATOR_ENABLED;
    uint8_t lowPowerIndicatorPreset = USERMOD_BATTERY_LOW_POWER_INDICATOR_PRESET;
    uint8_t lowPowerIndicatorThreshold = USERMOD_BATTERY_LOW_POWER_INDICATOR_THRESHOLD;
    uint8_t lowPowerIndicatorReactivationThreshold = min(100, lowPowerIndicatorThreshold + 10);
    uint8_t lowPowerIndicatorDuration = USERMOD_BATTERY_LOW_POWER_INDICATOR_DURATION;
    bool lowPowerIndicationDone = false;
    bool lowPowerIndicatorActive = false;
    unsigned long lowPowerActivationTime = 0;
    uint8_t lastPreset = 0;

    // --- State ---
    bool initDone = false;
    bool initializing = true;
    bool HomeAssistantDiscovery = false;

    // --- PROGMEM strings (used more than twice) ---
    static const char _name[];
    static const char _readInterval[];
    static const char _enabled[];
    static const char _threshold[];
    static const char _preset[];
    static const char _duration[];
    static const char _init[];
    static const char _haDiscovery[];

    // =============================================
    //  Private helpers
    // =============================================

    float dot2round(float x) {
      return roundf(x * 100.0f) / 100.0f;
    }

    // true once millis() has reached the given deadline; the signed difference stays correct across the millis() rollover after ~49.7 days,
    // but only for deadlines less than 2^31 ms (~24.8 days) ahead - delays are capped far below that at MAX_READING_INTERVAL
    static bool timeReached(unsigned long deadline) {
      return (long)(millis() - deadline) >= 0;
    }

    void turnOff() {
      bri = 0;
      stateUpdated(CALL_MODE_DIRECT_CHANGE);
    }

    // Indicate low power by activating a configured preset for a given time,
    // then switch back to the preset that was active before
    void lowPowerIndicator() {
      // finish an active indication even if the level recovered or became invalid,
      // or the indicator / pin was changed in the settings meanwhile
      if (lowPowerIndicatorActive) {
        if (millis() - lowPowerActivationTime >= (unsigned long)lowPowerIndicatorDuration * 1000) {
          lowPowerIndicationDone = true;
          lowPowerIndicatorActive = false;
          applyPreset(lastPreset);
        }
        return;
      }
      if (!lowPowerIndicatorEnabled) return;
      if (batteryPin < 0) return;  // no measurement
      const int8_t level = bat->getLevel();
      if (level < 0) return; // wait for first valid reading
      if (lowPowerIndicationDone && lowPowerIndicatorReactivationThreshold <= level) lowPowerIndicationDone = false;
      if (lowPowerIndicatorThreshold <= level) return;
      if (lowPowerIndicationDone) return;
      lowPowerIndicatorActive = true;
      lowPowerActivationTime = millis();
      lastPreset = currentPreset;
      applyPreset(lowPowerIndicatorPreset);
    }

    float readVoltage() {
      #ifdef ARDUINO_ARCH_ESP32
        // calibrated millivolt read on esp32 (150 mV ~ 2450 mV default attenuation), scaled by the divider ratio plus calibration offset
        return (analogReadMilliVolts(batteryPin) / 1000.0f) * bat->getVoltageMultiplier() + bat->getCalibration();
      #else
        // esp8266: 0 V ~ 1 V, 10 bit ADC, scaled by the divider ratio plus calibration offset
        return (analogRead(batteryPin) / 1023.0f) * bat->getVoltageMultiplier() + bat->getCalibration();
      #endif
    }

#ifndef WLED_DISABLE_MQTT
    void addMqttSensor(const String &name, const String &type, const String &topic, const String &deviceClass, const String &unitOfMeasurement = "", const bool &isDiagnostic = false) {
      StaticJsonDocument<600> doc;
      char uid[128], json_str[1024], buf[128];

      doc[F("name")] = name;
      doc[F("stat_t")] = topic;
      String nameLower = name;
      nameLower.toLowerCase();
      snprintf_P(uid, sizeof(uid), PSTR("%s_%s_%s"), escapedMac.c_str(), nameLower.c_str(), type.c_str());
      doc[F("uniq_id")] = uid;
      doc[F("dev_cla")] = deviceClass;
      doc[F("exp_aft")] = 1800;

      if (type == "binary_sensor") {
        doc[F("pl_on")]  = "on";
        doc[F("pl_off")] = "off";
      }

      if (unitOfMeasurement != "")
        doc[F("unit_of_measurement")] = unitOfMeasurement;

      if (isDiagnostic)
        doc[F("entity_category")] = "diagnostic";

      JsonObject device = doc.createNestedObject(F("device")); // attach the sensor to the same device
      device[F("name")] = serverDescription;
      device[F("ids")]  = String(F("wled-sensor-")) + mqttClientID;
      device[F("mf")]   = F(WLED_BRAND);
      device[F("mdl")]  = F(WLED_PRODUCT_NAME);
      device[F("sw")]   = versionString;

      snprintf_P(buf, sizeof(buf), PSTR("homeassistant/%s/%s/%s/config"), type.c_str(), mqttClientID, uid);
      DEBUG_PRINTLN(buf);
      size_t payload_size = serializeJson(doc, json_str);
      DEBUG_PRINTLN(json_str);

      mqtt->publish(buf, 0, true, json_str, payload_size);
    }

    void publishMqtt(const char* topic, const char* state) {
      if (WLED_MQTT_CONNECTED) {
        char buf[128];
        snprintf_P(buf, 127, PSTR("%s/%s"), mqttDeviceTopic, topic);
        mqtt->publish(buf, 0, false, state);
      }
    }
#endif

  public:
    // =============================================
    //  Factory & Lifecycle
    // =============================================

    // point bat at the object for the given type and restart its measurement (the filter re-seeds on
    // the next reading, level is unknown until then); the object is reset before it becomes visible
    void selectBattery(batteryType type) {
      UMBattery* selected;
      switch (type) {
        case lion:    selected = &lionBattery;    break;
        case lifepo4: selected = &lifepo4Battery; break;
        case lipo:
        default:      selected = &lipoBattery;    break;  // also migrates the removed "Unknown" type (0)
      }
      selected->setVoltage(-1.0f);
      selected->invalidateLevel();
      bat = selected;
    }

    void setup() override {
      // plug in the right battery type
      selectBattery(cfg.type);
      // update the chosen battery type with configured values
      bat->update(cfg);

      #ifdef ARDUINO_ARCH_ESP32
        bool success = false;
        DEBUG_PRINTLN(F("Allocating battery pin..."));
        if (batteryPin >= 0 && digitalPinToAnalogChannel(batteryPin) >= 0)
          if (PinManager::allocatePin(batteryPin, false, PinOwner::UM_Battery)) {
            DEBUG_PRINTLN(F("Battery pin allocation succeeded."));
            success = true;
          }

        if (!success) {
          DEBUG_PRINTLN(F("Battery pin allocation failed."));
          batteryPin = -1;  // allocation failed
        } else {
          pinMode(batteryPin, INPUT);
        }
      #else // ESP8266 boards have only one analog input pin A0
        pinMode(batteryPin, INPUT);
      #endif

      // First voltage reading is delayed to allow voltage stabilization after powering up
      nextReadTime = millis() + initialDelay;

      initDone = true;
    }

    void loop() override {
      if (strip.isUpdating()) return;

      lowPowerIndicator();

      // first reading once the initial delay (set in setup()) has elapsed, then every readingInterval;
      // the first reading uses the same validation as all others and seeds the filter via the invalid initial voltage
      if (!timeReached(nextReadTime)) return;
      nextReadTime = millis() + readingInterval;

      // nothing to read without a (successfully allocated) pin
      #ifdef ARDUINO_ARCH_ESP32
        if (batteryPin < 0 || !PinManager::isPinAllocated(batteryPin, PinOwner::UM_Battery)) return;
      #else
        if (batteryPin < 0) return;
      #endif

      initializing = false;
      float rawValue = readVoltage();
      float prevVoltage = bat->getVoltage();

      if (!bat->isValidVoltage(rawValue)) {
        // out-of-range reading: invalidate voltage and level, keep it out of the filter
        bat->setVoltage(-1.0f);
        bat->invalidateLevel();
      } else {
        // filter with exponential smoothing because ADC in esp32 is fluctuating too much for a good single readout
        // (re)seed the filter with the raw value if the previous reading was invalid
        float filteredVoltage = prevVoltage < 0.0f ? rawValue : prevVoltage + alpha * (rawValue - prevVoltage);
        bat->setVoltage(filteredVoltage);
        // translate battery voltage into percentage
        bat->calculateAndSetLevel(filteredVoltage);
      }

      // Auto off -- Master power off (only on a valid level)
      if (autoOffEnabled && bat->getLevel() >= 0 && autoOffThreshold >= bat->getLevel())
        turnOff();

#ifndef WLED_DISABLE_MQTT
      if (bat->getLevel() >= 0) publishMqtt("battery", String(bat->getLevel()).c_str());
      if (bat->getVoltage() >= 0) publishMqtt("voltage", String(bat->getVoltage()).c_str());
#endif
    }

    uint16_t getId() override {
      return USERMOD_ID_BATTERY;
    }

    // =============================================
    //  JSON Info & State
    // =============================================

    void addToJsonInfo(JsonObject& root) override {
      JsonObject user = root["u"];
      if (user.isNull()) user = root.createNestedObject("u");

      if (batteryPin < 0) {
        JsonArray infoVoltage = user.createNestedArray(F("Battery voltage"));
        infoVoltage.add(F("n/a"));
        infoVoltage.add(F(" invalid GPIO"));
        return;  // no GPIO - nothing to report
      }

      // info modal display names
      JsonArray infoPercentage = user.createNestedArray(F("Battery level"));
      JsonArray infoVoltage = user.createNestedArray(F("Battery voltage"));
      JsonArray infoNextUpdate = user.createNestedArray(F("Next update"));

      long remaining = (long)(nextReadTime - millis());
      infoNextUpdate.add(remaining > 0 ? remaining / 1000 : 0);
      infoNextUpdate.add(F(" sec"));

      if (initializing) {
        infoPercentage.add(FPSTR(_init));
        infoVoltage.add(FPSTR(_init));
        return;
      }

      if (bat->getLevel() < 0) {
        infoPercentage.add(F("invalid"));
      } else {
        infoPercentage.add(bat->getLevel());
      }
      infoPercentage.add(F(" %"));

      if (bat->getVoltage() < 0) {
        infoVoltage.add(F("invalid"));
      } else {
        infoVoltage.add(dot2round(bat->getVoltage()));
      }
      infoVoltage.add(F(" V"));
    }

    void addToJsonState(JsonObject& root) override {
      if (!initDone) return;  // prevent crash on boot applyPreset()
      JsonObject battery = root.createNestedObject(FPSTR(_name));
      addBatteryToJsonObject(battery, true);
      DEBUG_PRINTLN(F("Battery state exposed in JSON API."));
    }

    void addBatteryToJsonObject(JsonObject& battery, bool forJsonState) {
      if (forJsonState) {
        battery[F("type")] = cfg.type;
      } else {
        battery[F("type")] = (String)cfg.type;  // has to be a String otherwise it won't get converted to a Dropdown
      }
      battery[F("min-voltage")] = bat->getMinVoltage();
      battery[F("max-voltage")] = bat->getMaxVoltage();
      battery[F("calibration")] = bat->getCalibration();
      battery[F("voltage-multiplier")] = bat->getVoltageMultiplier();
      battery[FPSTR(_readInterval)] = readingInterval;
      battery[FPSTR(_haDiscovery)] = HomeAssistantDiscovery;

      JsonObject ao = battery.createNestedObject(F("auto-off"));  // auto off section
      ao[FPSTR(_enabled)] = autoOffEnabled;
      ao[FPSTR(_threshold)] = autoOffThreshold;

      JsonObject lp = battery.createNestedObject(F("indicator")); // low power section
      lp[FPSTR(_enabled)] = lowPowerIndicatorEnabled;
      lp[FPSTR(_preset)] = lowPowerIndicatorPreset; // dropdown trickery (String)lowPowerIndicatorPreset;
      lp[FPSTR(_threshold)] = lowPowerIndicatorThreshold;
      lp[FPSTR(_duration)] = lowPowerIndicatorDuration;
    }

    // =============================================
    //  Configuration
    // =============================================

    void addToConfig(JsonObject& root) override {
      JsonObject battery = root.createNestedObject(FPSTR(_name));

      #ifdef ARDUINO_ARCH_ESP32
        battery[F("pin")] = batteryPin;
      #endif

      addBatteryToJsonObject(battery, false);

      // NOTE: do not read the ADC here. addToConfig() is a pure serialization
      // method (also used by OTA/preset paths); loop() handles voltage updates.
      DEBUG_PRINTLN(F("Battery config saved."));
    }

    void appendConfigData() override {
      oappend(F("td=addDropdown('Battery','type');"));              // 34 Bytes
      oappend(F("addOption(td,'LiPo','1');"));                      // 26 Bytes
      oappend(F("addOption(td,'LiOn','2');"));                      // 26 Bytes
      oappend(F("addOption(td,'LiFePO4','3');"));                   // 29 Bytes
      oappend(F("addInfo('Battery:min-voltage',1,'v');"));          // 38 Bytes
      oappend(F("addInfo('Battery:max-voltage',1,'v');"));          // 38 Bytes
      oappend(F("addInfo('Battery:interval',1,'ms');"));            // 36 Bytes
      oappend(F("addInfo('Battery:HA-discovery',1,'');"));          // 38 Bytes
      oappend(F("addInfo('Battery:auto-off:threshold',1,'%');"));   // 45 Bytes
      oappend(F("addInfo('Battery:indicator:threshold',1,'%');"));  // 46 Bytes
      oappend(F("addInfo('Battery:indicator:duration',1,'s');"));   // 45 Bytes
    }

    // Called BEFORE setup() on boot and on settings save
    bool readFromConfig(JsonObject& root) override {
      #ifdef ARDUINO_ARCH_ESP32
        int8_t newBatteryPin = batteryPin;
      #endif

      JsonObject battery = root[FPSTR(_name)];
      if (battery.isNull()) {
        DEBUG_PRINT(FPSTR(_name));
        DEBUG_PRINTLN(F(": No config found. (Using defaults.)"));
        return false;
      }

      #ifdef ARDUINO_ARCH_ESP32
        newBatteryPin = battery[F("pin")] | newBatteryPin;
      #endif

      // a changed battery type takes effect right away: switch the object first, so the
      // configured voltage range is validated against the new type's limits, not the old one's
      const batteryType previousType = cfg.type;
      getJsonValue(battery[F("type")], cfg.type);
      if (initDone && cfg.type != previousType) selectBattery(cfg.type);

      // read directly into bat (handles zero values correctly, unlike bat->update)
      bat->setMinVoltage(battery[F("min-voltage")] | bat->getMinVoltage());
      bat->setMaxVoltage(battery[F("max-voltage")] | bat->getMaxVoltage());
      bat->setCalibration(battery[F("calibration")] | bat->getCalibration());
      bat->setVoltageMultiplier(battery[F("voltage-multiplier")] | bat->getVoltageMultiplier());

      // read into cfg struct for bat->update()
      getJsonValue(battery[F("min-voltage")], cfg.minVoltage);
      getJsonValue(battery[F("max-voltage")], cfg.maxVoltage);
      getJsonValue(battery[F("calibration")], cfg.calibration);
      getJsonValue(battery[F("voltage-multiplier")], cfg.voltageMultiplier);

      setReadingInterval(battery[FPSTR(_readInterval)] | readingInterval);
      HomeAssistantDiscovery = battery[FPSTR(_haDiscovery)] | HomeAssistantDiscovery;

      JsonObject ao = battery[F("auto-off")];
      JsonObject lp = battery[F("indicator")];
      autoOffEnabled = ao[FPSTR(_enabled)] | autoOffEnabled;
      lowPowerIndicatorEnabled = lp[FPSTR(_enabled)] | lowPowerIndicatorEnabled;
      lowPowerIndicatorPreset = lp[FPSTR(_preset)] | lowPowerIndicatorPreset;
      // the two thresholds constrain each other: load the raw indicator threshold first,
      // then run both setters so neither clamps against a stale value
      lowPowerIndicatorThreshold = constrain((int)(lp[FPSTR(_threshold)] | lowPowerIndicatorThreshold), 1, 100);
      setAutoOffThreshold(ao[FPSTR(_threshold)] | autoOffThreshold);
      setLowPowerIndicatorThreshold(lowPowerIndicatorThreshold);
      updateReactivationThreshold();
      lowPowerIndicatorDuration = lp[FPSTR(_duration)] | lowPowerIndicatorDuration;

      if (initDone)
        bat->update(cfg);

      #ifdef ARDUINO_ARCH_ESP32
        if (!initDone) {
          // first run: reading from cfg.json
          batteryPin = newBatteryPin;
          DEBUG_PRINTLN(F(" config loaded."));
        } else {
          DEBUG_PRINTLN(F(" config (re)loaded."));
          // changing parameters from settings page
          if (newBatteryPin != batteryPin) {
            PinManager::deallocatePin(batteryPin, PinOwner::UM_Battery);
            batteryPin = newBatteryPin;
            setup();
          }
        }
      #endif

      bool configComplete = !battery[FPSTR(_readInterval)].isNull()
          && !battery[F("type")].isNull()
          && !battery[F("auto-off")].isNull()
          && !battery[F("indicator")].isNull();
      return configComplete;
    }

    // =============================================
    //  MQTT
    // =============================================

#ifndef WLED_DISABLE_MQTT
    void onMqttConnect(bool sessionPresent) override {
      // Home Assistant Autodiscovery
      if (!HomeAssistantDiscovery) return;

      registerMqttSensor("battery", F("Battery"), "sensor", "battery", "%");
      registerMqttSensor("voltage", F("Voltage"), "sensor", "voltage", "V");
    }

    void registerMqttSensor(const char* subtopic, const String &name, const char* type, const char* deviceClass, const char* unit = "", bool diagnostic = true) {
      char topic[128];
      snprintf_P(topic, 127, PSTR("%s/%s"), mqttDeviceTopic, subtopic);
      this->addMqttSensor(name, type, topic, deviceClass, unit, diagnostic);
    }
#endif

    // =============================================
    //  Validated setters
    // =============================================

    // repetition between 3000 ms (3 s) and MAX_READING_INTERVAL (10 min)
    void setReadingInterval(unsigned long newReadingInterval) {
      readingInterval = constrain(newReadingInterval, 3000UL, (unsigned long)MAX_READING_INTERVAL);
    }

    // auto-off threshold in percent (0-100); cannot be above the indicator threshold while the indicator is enabled
    void setAutoOffThreshold(int8_t threshold) {
      autoOffThreshold = min((int8_t)100, max((int8_t)0, threshold));
      autoOffThreshold = lowPowerIndicatorEnabled && autoOffEnabled ? min(lowPowerIndicatorThreshold - 1, (int)autoOffThreshold) : autoOffThreshold;
    }

    // low-power-indicator threshold in percent (0-100); cannot be below the auto-off threshold while auto-off is enabled
    void setLowPowerIndicatorThreshold(int8_t threshold) {
      lowPowerIndicatorThreshold = threshold;
      lowPowerIndicatorThreshold = autoOffEnabled && lowPowerIndicatorEnabled ? max(autoOffThreshold + 1, (int)lowPowerIndicatorThreshold) : max(5, (int)lowPowerIndicatorThreshold);
      lowPowerIndicatorThreshold = min(100, (int)lowPowerIndicatorThreshold);
    }

    // reactivation 10% above the indicator threshold, capped so it stays reachable
    void updateReactivationThreshold() {
      lowPowerIndicatorReactivationThreshold = min(100, lowPowerIndicatorThreshold + 10);
    }
};

// strings to reduce flash memory usage (used more than twice)
const char UsermodBattery::_name[]          PROGMEM = "Battery";
const char UsermodBattery::_readInterval[]  PROGMEM = "interval";
const char UsermodBattery::_enabled[]       PROGMEM = "enabled";
const char UsermodBattery::_threshold[]     PROGMEM = "threshold";
const char UsermodBattery::_preset[]        PROGMEM = "preset";
const char UsermodBattery::_duration[]      PROGMEM = "duration";
const char UsermodBattery::_init[]          PROGMEM = "init";
const char UsermodBattery::_haDiscovery[]   PROGMEM = "HA-discovery";


static UsermodBattery battery;
REGISTER_USERMOD(battery);
