#include "wled.h"

#ifndef ARDUINO_ARCH_ESP32
#error "This usermod only supports ESP32 boards."
#endif

#ifdef WLED_DISABLE_MQTT
#error "This usermod requires MQTT to be enabled."
#endif

class ACS712 : public Usermod {
 private:
  bool initPin = false;
  float current = 0;
  float lastCurrent = 0;
  bool hasLastCurrent = false;
  double sumCurrent = 0;
  unsigned long lastTime = 0;
  String currentTopic = "";

  bool enabled = false;
  int8_t pin = -1;
  uint8_t currentRatio = 100;
  float deviderRatio = 1.5;
  int16_t offset = 0;

  static const char _name[];
  static const char _enabled[];
  static const char _pin[];
  static const char _current[];
  static const char _ratio[];
  static const char _offset[];

  void _mqttInitialize() {
  	currentTopic = String(mqttDeviceTopic) + "/" + FPSTR(_name) + "/" + FPSTR(_current);

    String ha = String("homeassistant/sensor/") + mqttClientID + "/" + FPSTR(_name) + "/" + FPSTR(_current) + "/config";
    StaticJsonDocument<512> json;

    json[F("name")] = serverDescription + String(" Current");
    json[F("state_topic")] = currentTopic;
    json[F("device_class")] = FPSTR(_current);
    json[F("unique_id")] = String(mqttClientID) + "_" + FPSTR(_name) + "_" + FPSTR(_current);
    json[F("unit_of_measurement")] = F("mA");

    if (json.overflowed()) return;

    String jsonSer;
    serializeJson(json, jsonSer);
    mqtt->publish(ha.c_str(), 0, true, jsonSer.c_str());
  }

 public:
  void setup() override {}

  void loop() override {
    if (!enabled || strip.isUpdating() || pin == -1 || (millis() - lastTime < 5000)) return;

    if (!initPin) {
      if (PinManager::allocatePin(pin, false, PinOwner::UM_Unspecified) && digitalPinToAnalogChannel(pin) >= 0) {
        pinMode(pin, INPUT);
        initPin = true;
      } else {
        pin = -1;
        return;
      }
    }

    sumCurrent = 0;
    for (int i = 0; i < 100; i++) {
      current = analogReadMilliVolts(pin);

      current *= deviderRatio; // bring devided voltage back to 5000 mV
      current -= 2500.0f; // ACS712 zero-current output is Vcc/2
      current *= 1000.0f / currentRatio;
      current += offset;

      sumCurrent += current;
    }

    current = sumCurrent / 100.0f;

    if (WLED_MQTT_CONNECTED && hasLastCurrent) {
      mqtt->publish(currentTopic.c_str(), 0, true, String((current + lastCurrent) / 2.0f).c_str());
    }

    lastCurrent = current;
    hasLastCurrent = true;
    lastTime = millis();
  }

  void onMqttConnect(bool sessionPresent) override {
    if (mqttDeviceTopic[0] != 0) {
      _mqttInitialize();
    }
  }

  void addToJsonInfo(JsonObject& root) override {
    JsonObject user = root["u"];
    if (user.isNull()) {
      user = root.createNestedObject("u");
    }
    JsonArray acs = user.createNestedArray(FPSTR(_name));
    acs.add(lastCurrent);
    acs.add(F(" mA"));
  }

  void addToConfig(JsonObject& root) override {
    JsonObject top = root.createNestedObject(FPSTR(_name));
    top[FPSTR(_enabled)] = enabled;
    top[FPSTR(_pin)] = pin;
    top[FPSTR(_current)] = currentRatio;
    top[FPSTR(_ratio)] = deviderRatio;
    top[FPSTR(_offset)] = offset;
  }

  bool readFromConfig(JsonObject& root) override {
    int8_t newPin = pin;

    JsonObject top = root[FPSTR(_name)];
    bool configComplete = !top.isNull();
    configComplete &= getJsonValue(top[FPSTR(_enabled)], enabled, enabled);
    configComplete &= getJsonValue(top["pin"], newPin, newPin);
    configComplete &= getJsonValue(top[FPSTR(_current)], currentRatio, currentRatio);
    configComplete &= getJsonValue(top[FPSTR(_ratio)], deviderRatio, deviderRatio);
    configComplete &= getJsonValue(top[FPSTR(_offset)], offset, offset);

    if (currentRatio == 0) currentRatio = 100;
    if (deviderRatio == 0) deviderRatio = 1.5;

    if (newPin != pin) {
      if (initPin) {
        PinManager::deallocatePin(pin, PinOwner::UM_Unspecified);
        initPin = false;
      }
      pin = newPin;
      hasLastCurrent = false;
    }

    return configComplete;
  }

  void appendConfigData() override {
    oappend(F("dd=addDropdown('"));
    oappend(String(FPSTR(_name)).c_str());
    oappend(F("','"));
    oappend(String(FPSTR(_current)).c_str());
    oappend(F("');"));
    oappend(F("addOption(dd,'5A',185);"));
    oappend(F("addOption(dd,'20A',100);"));
    oappend(F("addOption(dd,'30A',66);"));
    oappend(F("addInfo('"));
    oappend(String(FPSTR(_name)).c_str());
    oappend(F(":"));
    oappend(String(FPSTR(_ratio)).c_str());
    oappend(F("',1,'<i>(3.33 * 1.5 = 5V)</i>');"));
    oappend(F("addInfo('"));
    oappend(String(FPSTR(_name)).c_str());
    oappend(F(":"));
    oappend(String(FPSTR(_offset)).c_str());
    oappend(F("',1,'<i>(use to calibrate 0mA)</i>');"));
  }
};

const char ACS712::_name[] PROGMEM = "ACS712";
const char ACS712::_enabled[] PROGMEM = "enabled";
const char ACS712::_pin[] PROGMEM = "pin";
const char ACS712::_current[] PROGMEM = "current";
const char ACS712::_ratio[] PROGMEM = "ratio";
const char ACS712::_offset[] PROGMEM = "offset";

static ACS712 acs712;
REGISTER_USERMOD(acs712);
