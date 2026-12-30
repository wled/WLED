#include "wled.h"
#include <atomic>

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

    // settings, may be changed by the web server task at any time
    bool enabled = true;
    bool activeHigh = false;
    uint16_t pulseMs = 500;
    int8_t pins[2] = {RELAY_BLINDS_PIN_UP, RELAY_BLINDS_PIN_DOWN}; // up, down
    std::atomic<bool> settingsChanged{false}; // set after changing settings, they are applied in loop()

    // relay state, only changed from the main task
    bool pinsAllocated = false;
    bool relayActiveHigh = false;   // polarity in use
    int8_t relayPins[2] = {-1, -1}; // allocated pins: up, down
    int8_t activePin = -1;        // pin of the relay that is currently pulsed, -1 if none
    unsigned long pulseStart = 0;

    // put a relay pin into its idle state (active-low relays are released by floating the pin)
    void releasePin(int8_t pin) const {
      if (pin < 0) return;
      if (relayActiveHigh) {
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
      if (pin == activePin) return;
      endPulse();
      if (pin < 0) return; // no relay for this direction
      pinMode(pin, OUTPUT);
      digitalWrite(pin, relayActiveHigh ? HIGH : LOW);
      activePin = pin;
      pulseStart = millis();
    }

    // allocate pins and set relays to idle
    void initPins() {
      if (!enabled || pinsAllocated) return;
      relayPins[0] = pins[0];
      relayPins[1] = pins[1];
      relayActiveHigh = activeHigh;
      if (relayPins[0] < 0 && relayPins[1] < 0) return;
      if (relayPins[0] == relayPins[1] || !PinManager::allocateMultiplePins(relayPins, 2, PinOwner::UM_Unspecified, true)) {
        DEBUG_PRINTLN("RelayBlinds: pin allocation failed.");
        return;
      }
      pinsAllocated = true;
      for (int8_t pin : relayPins) releasePin(pin);
    }

    // stop any pulse and give the pins back
    void deinitPins() {
      if (!pinsAllocated) return;
      endPulse();
      for (int8_t pin : relayPins) {
        if (pin < 0) continue;
        pinMode(pin, INPUT);
        PinManager::deallocatePin(pin, PinOwner::UM_Unspecified);
      }
      pinsAllocated = false;
    }

    // switch to changed settings, ends a running pulse if pins, polarity or enabled state changed
    void applySettings() {
      settingsChanged = false; // reset first, so that another change in the meantime is not missed
      // nothing to do if the relays are in use with the same settings, e.g. if only another usermod was changed
      if (pinsAllocated && enabled && pins[0] == relayPins[0] && pins[1] == relayPins[1] && activeHigh == relayActiveHigh) return;
      deinitPins();
      initPins();
      if (pinsAllocated) userVar0 = 0; // do not run a command that was sent before the relays were available
    }

  public:
    void setup() override {
      settingsChanged = false;
      initPins();
    }

    void loop() override {
      if (settingsChanged) applySettings();
      if (!pinsAllocated) return;

      if (userVar0) {
        startPulse(userVar0 == 1 ? relayPins[1] : relayPins[0]);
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

      bool configComplete = getJsonValue(top[_enabled], enabled);
      configComplete &= getJsonValue(top[_pin][0], pins[0]);
      configComplete &= getJsonValue(top[_pin][1], pins[1]);
      configComplete &= getJsonValue(top[_pulseMs], pulseMs);
      configComplete &= getJsonValue(top[_activeHigh], activeHigh);
      pulseMs = constrain(pulseMs, MIN_PULSE_MS, MAX_PULSE_MS);

      settingsChanged = true; // apply in loop(), as this may be called from the web server task
      return configComplete;
    }
};

static RelayBlindsUsermod relay_blinds;
REGISTER_USERMOD(relay_blinds);
