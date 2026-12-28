#include "wled.h"

/*
 * Pulses one of two relays to "push" the up / down buttons of a window blinds motor controller.
 * Triggered via userVar0 (HTTP API &U0=): 1 = down, 2 (or any other non-zero value) = up
 */

// default pins (-1 = not set), can be changed in usermod settings
#ifndef RELAY_BLINDS_PIN_UP
  #define RELAY_BLINDS_PIN_UP -1
#endif
#ifndef RELAY_BLINDS_PIN_DOWN
  #define RELAY_BLINDS_PIN_DOWN -1
#endif

class RelayBlindsUsermod : public Usermod {
  private:
    static constexpr uint16_t MIN_PULSE_MS = 50;
    static constexpr uint16_t MAX_PULSE_MS = 10000;

    static constexpr const char* _name       = "RelayBlinds";
    static constexpr const char* _enabled    = "enabled";
    static constexpr const char* _pin        = "pin";
    static constexpr const char* _pulseMs    = "pulse-ms";
    static constexpr const char* _activeHigh = "active-high";

    bool enabled = true;
    bool initDone = false;
    bool pinsAllocated = false;
    bool activeHigh = false;
    uint16_t pulseMs = 500;
    int8_t pins[2] = {RELAY_BLINDS_PIN_UP, RELAY_BLINDS_PIN_DOWN}; // up, down

    int8_t activePin = -1;        // pin of the relay that is currently pulsed, -1 if none
    unsigned long pulseStart = 0;

    // put a relay pin into its idle state (active-low relays are released by floating the pin)
    void releasePin(int8_t pin) const {
      if (pin < 0) return;
      if (activeHigh) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, LOW);
      } else {
        pinMode(pin, INPUT);
      }
    }

    // end the current pulse, if any
    void endPulse() {
      releasePin(activePin);
      activePin = -1;
    }

    // start pulsing a relay, ends a pulse on the other relay first so that both are never active at once
    void startPulse(int8_t pin) {
      if (pin < 0 || pin == activePin) return;
      endPulse();
      pinMode(pin, OUTPUT);
      digitalWrite(pin, activeHigh ? HIGH : LOW);
      activePin = pin;
      pulseStart = millis();
    }

    // allocate pins and set relays to idle
    void initPins() {
      if (!enabled || pinsAllocated) return;
      if (pins[0] < 0 && pins[1] < 0) return;
      if (pins[0] == pins[1] || !PinManager::allocateMultiplePins(pins, 2, PinOwner::UM_Unspecified, true)) {
        DEBUG_PRINTLN("RelayBlinds: pin allocation failed.");
        return;
      }
      pinsAllocated = true;
      for (int8_t pin : pins) releasePin(pin);
    }

    // stop any pulse and give the pins back
    void deinitPins() {
      if (!pinsAllocated) return;
      endPulse();
      for (int8_t pin : pins) {
        if (pin < 0) continue;
        pinMode(pin, INPUT);
        PinManager::deallocatePin(pin, PinOwner::UM_Unspecified);
      }
      pinsAllocated = false;
    }

  public:
    void setup() override {
      initPins();
      initDone = true;
    }

    void loop() override {
      if (!enabled || !pinsAllocated) return;

      if (userVar0) {
        startPulse(userVar0 == 1 ? pins[1] : pins[0]);
        userVar0 = 0;
      }

      if (activePin >= 0 && millis() - pulseStart >= pulseMs) endPulse();
    }

    // show a hint on the info page if the relays can not be used
    void addToJsonInfo(JsonObject& root) override {
      if (!enabled || pinsAllocated) return;
      JsonObject user = root["u"];
      if (user.isNull()) user = root.createNestedObject("u");
      user.createNestedArray(_name).add("pins not set or in use");
    }

    void addToConfig(JsonObject& root) override {
      JsonObject top = root.createNestedObject(_name);
      top[_enabled] = enabled;
      JsonArray pinArray = top.createNestedArray(_pin);
      for (int8_t pin : pins) pinArray.add(pin);
      top[_pulseMs] = pulseMs;
      top[_activeHigh] = activeHigh;
    }

    void appendConfigData(Print& settingsScript) override {
      settingsScript.print("addInfo('RelayBlinds:pin[]',0,'','Up');");
      settingsScript.print("addInfo('RelayBlinds:pin[]',1,'','Down');");
      settingsScript.print("addInfo('RelayBlinds:pulse-ms',1,'(50-10000)');");
    }

    bool readFromConfig(JsonObject& root) override {
      JsonObject top = root[_name];
      if (top.isNull()) return false; // use defaults

      // pins and polarity may change, so release everything with the old settings first
      if (initDone) deinitPins();

      bool configComplete = getJsonValue(top[_enabled], enabled);
      configComplete &= getJsonValue(top[_pin][0], pins[0]);
      configComplete &= getJsonValue(top[_pin][1], pins[1]);
      configComplete &= getJsonValue(top[_pulseMs], pulseMs);
      configComplete &= getJsonValue(top[_activeHigh], activeHigh);
      pulseMs = constrain(pulseMs, MIN_PULSE_MS, MAX_PULSE_MS);

      if (initDone) initPins();
      return configComplete;
    }
};

static RelayBlindsUsermod relay_blinds;
REGISTER_USERMOD(relay_blinds);
