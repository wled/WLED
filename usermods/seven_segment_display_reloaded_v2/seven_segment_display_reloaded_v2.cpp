#include "seven_segment_display_reloaded_v2.h"

#ifdef WLED_DISABLE_MQTT
#error "This user mod requires MQTT to be enabled."
#endif

  void UsermodSSDR::_overlaySevenSegmentDraw() {
    int displayMaskLen = static_cast<int>(umSSDRDisplayMask.length());
    bool colonsDone = false;
    bool lightDone = false;
    _setAllFalse();

    for (int index = 0; index < displayMaskLen; index++) {
      int timeVar = 0;
      char c = umSSDRDisplayMask[index];
      switch (c) {
        case 'h':
          timeVar = hourFormat12(localTime);
          _showElements(&umSSDRHours, timeVar, 0, !umSSDRLeadingZero);
          break;
        case 'H':
          timeVar = hour(localTime);
          _showElements(&umSSDRHours, timeVar, 0, !umSSDRLeadingZero);
          break;
        case 'k':
          timeVar = hour(localTime) + 1;
          _showElements(&umSSDRHours, timeVar, 0, !umSSDRLeadingZero);
          break;
        case 'm':
          timeVar = minute(localTime);
          _showElements(&umSSDRMinutes, timeVar, 0, 0);
          break;
        case 's':
          timeVar = second(localTime);
          _showElements(&umSSDRSeconds, timeVar, 0, 0);
          break;
        case 'd':
          timeVar = day(localTime);
          _showElements(&umSSDRDays, timeVar, 0, 0);
          break;
        case 'M':
          timeVar = month(localTime);
          _showElements(&umSSDRMonths, timeVar, 0, 0);
          break;
        case 'y':
          timeVar = year(localTime) % 100;  // Fix: Get last two digits of year
          _showElements(&umSSDRYears, timeVar, 0, 0);
          break;
        case 'Y':
          timeVar = year(localTime);
          _showElements(&umSSDRYears, timeVar, 0, 0);
          break;
        case ':':
          if (!colonsDone) { // only call _setColons once as all colons are printed when the first colon is found
            _setColons();
            colonsDone = true;
          }
          break;
        case 'L':
          if (!lightDone) { // only call _showElements once
            _showElements(&umSSDRLight, 0, 1, 0);
            lightDone = true;
          }
          break;
        default:
          _logUsermodSSDR("Unknown mask char '%c'", c);
          break;
      }
    }
    _setMaskToLeds();
  }

  void UsermodSSDR::_setColons() {
    if ( umSSDRColonblink ) {
      if ( second(localTime) % 2 == 0 ) {
        _showElements(&umSSDRColons, 0, 1, 0);
      }
    } else {
      _showElements(&umSSDRColons, 0, 1, 0);
    }
  }

  void UsermodSSDR::_showElements(String *map, int timevar, bool isColon, bool removeZero) {
    if (map && map->length() > 0) {
      uint8_t length = 1;
      for (int tmp = timevar; tmp >= 10; tmp /= 10) ++length;

      bool addZero = false;
      if (length == 1) {
        length = 2;
        addZero = true;
      }
      uint8_t timeArr[4] = {10,10,10,10};   // supports up to 4 digits (0000-9999)
      if (length > 4) length = 4;           // safety clamp

      if (addZero) {
        if (removeZero) {
          timeArr[0] = timevar;
          timeArr[1] = 10;  // blank digit
        } else {
          timeArr[0] = timevar;
          timeArr[1] = 0;
        }
      } else {
		  int count = 0;
		  while (timevar) {
			timeArr[count] = timevar % 10;
			timevar /= 10;
			count++;
		  }
      }

      int colonsLen = static_cast<int>((*map).length());
      int count = 0;
      int countSegments = 0;
      int countDigit = 0;
      bool range = false;
      int lastSeenLedNr = 0;

      for (int index = 0; index < colonsLen; index++) {
        switch ((*map)[index]) {
          case '-':
            lastSeenLedNr = _checkForNumber(count, index, map);
            count = 0;
            range = true;
            break;
          case ':':
            if (countDigit < length) {  // Prevent array out of bounds
              _setLeds(_checkForNumber(count, index, map), lastSeenLedNr, range, countSegments, timeArr[countDigit], isColon);
            }
            count = 0;
            range = false;
            countDigit++;
            countSegments = 0;
            break;
          case ';':
            if (countDigit < length) {  // Prevent array out of bounds
              _setLeds(_checkForNumber(count, index, map), lastSeenLedNr, range, countSegments, timeArr[countDigit], isColon);
            }
            count = 0;
            range = false;
            countSegments++;
            break;
          case ',':
            if (countDigit < length) {  // Prevent array out of bounds
              _setLeds(_checkForNumber(count, index, map), lastSeenLedNr, range, countSegments, timeArr[countDigit], isColon);
            }
            count = 0;
            range = false;
            break;
          default:
            count++;
            break;
        }
      }
      
      // Process final segment if any
      if (count > 0 && countDigit < length) {
        _setLeds(_checkForNumber(count, colonsLen, map), lastSeenLedNr, range, countSegments, timeArr[countDigit], isColon);
      }
    }
  }

  void UsermodSSDR::_setLeds(int lednr, int lastSeenLedNr, bool range, int countSegments, int number, bool colon) {
    if (!umSSDRMask || (lednr < 0) || (lednr >= umSSDRLength)) return;  // prevent array bounds violation
    if (range && lastSeenLedNr < 0) return;  // invalid start of range

    constexpr int MAX_SEGMENTS = sizeof(umSSDRNumbers[0]) / sizeof(umSSDRNumbers[0][0]);
    if (!(colon && umSSDRColonblink) && ((number < 0) || (countSegments < 0) || (countSegments >= MAX_SEGMENTS))) return;
    
    if ((colon && umSSDRColonblink) || (number < 10 && countSegments < MAX_SEGMENTS && umSSDRNumbers[number][countSegments])) {
      if (range) {
        for(int i = lastSeenLedNr; i <= lednr; i++) {
          umSSDRMask[i] = true;
        }
      } else {
        umSSDRMask[lednr] = true;
      }
    }
  }

  void UsermodSSDR::_setMaskToLeds() {
    if (!umSSDRMask) return;  // Safety check
    
    for(int i = 0; i < umSSDRLength; i++) {  // Changed <= to < to prevent buffer overflow
      if ((!umSSDRInverted && !umSSDRMask[i]) || (umSSDRInverted && umSSDRMask[i])) {
        strip.setPixelColor(i, 0x000000);
      }
    }
  }

  void UsermodSSDR::_setAllFalse() {
    if (!umSSDRMask) return;  // Safety check
    
    for(int i = 0; i < umSSDRLength; i++) {  // Changed <= to < to prevent buffer overflow
      umSSDRMask[i] = false;
    }
  }

  // Blank every LED that is assigned to the display and leave all other LEDs alone
  void UsermodSSDR::_blankMappedLeds() {
    if (umSSDRInverted) return; // background is lit: not drawing the digits already hides them
    String *maps[] = {&umSSDRHours, &umSSDRMinutes, &umSSDRSeconds, &umSSDRColons,
                      &umSSDRLight, &umSSDRDays, &umSSDRMonths, &umSSDRYears};
    for (String *map : maps) _blankMap(map);
  }

  void UsermodSSDR::_blankMap(String *map) {
    const int len = static_cast<int>(map->length());
    int count = 0;
    int first = 0;
    bool range = false;
    for (int index = 0; index <= len; index++) {
      const char c = (index < len) ? (*map)[index] : ';'; // the end closes the last entry
      if (c == '-') {
        first = _checkForNumber(count, index, map);
        range = true;
        count = 0;
      } else if (c == ':' || c == ';' || c == ',') {
        if (count > 0) {
          const int last = _checkForNumber(count, index, map);
          if (!range) first = last;
          if (first >= 0) {
            for (int i = first; i <= last; i++) strip.setPixelColor(i, 0x000000);
          }
        }
        range = false;
        count = 0;
      } else {
        count++;
      }
    }
  }

  // Returns -1 if the number is not a valid LED index
  int UsermodSSDR::_checkForNumber(int count, int index, String *map) {
    if (count <= 0 || map == nullptr || index < count) return 0;  // Added safety checks
    
    // Runs for every mapped LED on every frame, so avoid a String allocation here.
    int number = 0;
    for (int i = index - count; i < index; i++) {
      char c = (*map)[i];
      if (c < '0' || c > '9') break;
      number = number * 10 + (c - '0');
      if (number >= umSSDRLength) return -1; // also stops long digit strings before they overflow
    }
    return number;
  }

  // strncpy_P() that always terminates (the ESP8266 core has no strlcpy_P)
  void UsermodSSDR::_copyStr_P(char *dest, const char *src, size_t size) {
    strncpy_P(dest, src, size - 1);
    dest[size - 1] = '\0';
  }

  void UsermodSSDR::_publishMQTT_P(const char *subTopic, const char *value)
  {
    #ifndef WLED_DISABLE_MQTT
    if (!WLED_MQTT_CONNECTED) return;

    char buffer[128], nameBuffer[30], topicBuffer[30];
    _copyStr_P(nameBuffer, _str_name, sizeof(nameBuffer));
    _copyStr_P(topicBuffer, subTopic, sizeof(topicBuffer));

    int result = snprintf(buffer, sizeof(buffer), "%s/%s/%s", mqttDeviceTopic, nameBuffer, topicBuffer);
    if (result < 0 || result >= int(sizeof(buffer))) {
      _logUsermodSSDR("Buffer overflow in _publishMQTT_P");
      return;
    }

    _logUsermodSSDR("Publishing to: '%s', value: '%s'", buffer, value);
    mqtt->publish(buffer, 2, true, value);
    #endif
  }

  void UsermodSSDR::_publishMQTTint_P(const char *subTopic, int value)
  {
    char valBuffer[12];
    snprintf_P(valBuffer, sizeof(valBuffer), PSTR("%d"), value);
    _publishMQTT_P(subTopic, valBuffer);
  }

  void UsermodSSDR::_publishMQTTstr_P(const char *subTopic, const String &value)
  {
    _publishMQTT_P(subTopic, value.c_str());
  }

  bool UsermodSSDR::_handleSetting(char *topic, char *payload) {
    _logUsermodSSDR("Handling setting. Topic='%s', Payload='%s'", topic, payload);

    if (_cmpIntSetting_P(topic, payload, _str_timeEnabled, &umSSDRDisplayTime)) {
      _logUsermodSSDR("Updated timeEnabled");
      return true;
    }
    if (_cmpIntSetting_P(topic, payload, _str_ldrEnabled, &umSSDREnableLDR)) {
      _logUsermodSSDR("Updated ldrEnabled");
      return true;
    }
    if (_cmpIntSetting_P(topic, payload, _str_inverted, &umSSDRInverted)) {
      _logUsermodSSDR("Updated inverted");
      return true;
    }
    if (_cmpIntSetting_P(topic, payload, _str_colonblink, &umSSDRColonblink)) {
      _logUsermodSSDR("Updated colonblink");
      return true;
    }
    if (_cmpIntSetting_P(topic, payload, _str_leadingZero, &umSSDRLeadingZero)) {
      _logUsermodSSDR("Updated leadingZero");
      return true;
    }
    // Bounded to WLED's 0-255 brightness scale - without this, e.g. a
    // negative payload wraps to 65535 via the uint16_t cast and silently
    // pins the display at full brightness (see loop()'s spanBright).
    if (_cmpIntSetting_P(topic, payload, _str_minBrightness, &umSSDRBrightnessMin, 0, 255)) {
      _logUsermodSSDR("Updated minBrightness");
      return true;
    }
    if (_cmpIntSetting_P(topic, payload, _str_maxBrightness, &umSSDRBrightnessMax, 0, 255)) {
      _logUsermodSSDR("Updated maxBrightness");
      return true;
    }
    // Bounded to the full uint16_t range so a negative payload can't wrap
    // around instead of clamping to 0.
    if (_cmpIntSetting_P(topic, payload, _str_luxMin, &umSSDRLuxMin, 0, 65535)) {
      _logUsermodSSDR("Updated luxMin");
      return true;
    }
    if (_cmpIntSetting_P(topic, payload, _str_luxMax, &umSSDRLuxMax, 0, 65535)) {
      _logUsermodSSDR("Updated luxMax");
      return true;
    }
    if (_cmpIntSetting_P(topic, payload, _str_invertAutoBrightness, &umSSDRInvertAutoBrightness)) {
      _logUsermodSSDR("Updated invertAutoBrightness");
      return true;
    }

    if (strcmp_P(topic, _str_displayMask) == 0) {
      umSSDRDisplayMask = String(payload);

      _logUsermodSSDR("Updated displayMask to '%s'", umSSDRDisplayMask.c_str());
      _publishMQTTstr_P(_str_displayMask, umSSDRDisplayMask);
      return true;
    }
    _logUsermodSSDR("No matching setting found");
    return false;
  }

  void UsermodSSDR::_updateMQTT()
  {
    _publishMQTTint_P(_str_timeEnabled, umSSDRDisplayTime);
    if (!umSSDRDisplayTime) return; // disabled: only report that
    _publishMQTTint_P(_str_ldrEnabled, umSSDREnableLDR);
    _publishMQTTint_P(_str_minBrightness, umSSDRBrightnessMin);
    _publishMQTTint_P(_str_maxBrightness, umSSDRBrightnessMax);
    _publishMQTTint_P(_str_luxMin, umSSDRLuxMin);
    _publishMQTTint_P(_str_luxMax, umSSDRLuxMax);
    _publishMQTTint_P(_str_invertAutoBrightness, umSSDRInvertAutoBrightness);
    _publishMQTTint_P(_str_inverted, umSSDRInverted);
    _publishMQTTint_P(_str_colonblink, umSSDRColonblink);
    _publishMQTTint_P(_str_leadingZero, umSSDRLeadingZero);

    _publishMQTTstr_P(_str_hours, umSSDRHours);
    _publishMQTTstr_P(_str_minutes, umSSDRMinutes);
    _publishMQTTstr_P(_str_seconds, umSSDRSeconds);
    _publishMQTTstr_P(_str_colons, umSSDRColons);
    _publishMQTTstr_P(_str_light, umSSDRLight);
    _publishMQTTstr_P(_str_days, umSSDRDays);
    _publishMQTTstr_P(_str_months, umSSDRMonths);
    _publishMQTTstr_P(_str_years, umSSDRYears);
    _publishMQTTstr_P(_str_displayMask, umSSDRDisplayMask);
  }

  void UsermodSSDR::_addJSONObject(JsonObject& root) {
    JsonObject ssdrObj = root[FPSTR(_str_name)];
    if (ssdrObj.isNull()) {
      ssdrObj = root.createNestedObject(FPSTR(_str_name));
    }

    ssdrObj[FPSTR(_str_timeEnabled)] = umSSDRDisplayTime;
    ssdrObj[FPSTR(_str_ldrEnabled)] = umSSDREnableLDR;
    ssdrObj[FPSTR(_str_minBrightness)] = umSSDRBrightnessMin;
    ssdrObj[FPSTR(_str_maxBrightness)] = umSSDRBrightnessMax;
    ssdrObj[FPSTR(_str_luxMin)] = umSSDRLuxMin;
    ssdrObj[FPSTR(_str_luxMax)] = umSSDRLuxMax;
    ssdrObj[FPSTR(_str_invertAutoBrightness)] = umSSDRInvertAutoBrightness;
    ssdrObj[FPSTR(_str_inverted)] = umSSDRInverted;
    ssdrObj[FPSTR(_str_colonblink)] = umSSDRColonblink;
    ssdrObj[FPSTR(_str_leadingZero)] = umSSDRLeadingZero;
    ssdrObj[FPSTR(_str_displayMask)] = umSSDRDisplayMask;
    ssdrObj[FPSTR(_str_hours)] = umSSDRHours;
    ssdrObj[FPSTR(_str_minutes)] = umSSDRMinutes;
    ssdrObj[FPSTR(_str_seconds)] = umSSDRSeconds;
    ssdrObj[FPSTR(_str_colons)] = umSSDRColons;
    ssdrObj[FPSTR(_str_light)] = umSSDRLight;
    ssdrObj[FPSTR(_str_days)] = umSSDRDays;
    ssdrObj[FPSTR(_str_months)] = umSSDRMonths;
    ssdrObj[FPSTR(_str_years)] = umSSDRYears;
  }

  void UsermodSSDR::setup() {
    umSSDRLength = strip.getLengthTotal();
	  
    // Fixed memory allocation to prevent leaks
    if (umSSDRMask != nullptr) {
      free(umSSDRMask);  // Free previous allocation if exists
    }
    umSSDRMask = (bool*) calloc(umSSDRLength, sizeof(bool));  // Use calloc to initialize to 0
	  
    if (umSSDRMask == nullptr) {
      _logUsermodSSDR("Failed to allocate memory for SSDR mask");
      return;  // Early return on memory allocation failure
    }
    _setAllFalse();

    #ifdef USERMOD_SN_PHOTORESISTOR
      photoResistor = (Usermod_SN_Photoresistor*) UsermodManager::lookup(USERMOD_ID_SN_PHOTORESISTOR);
    #endif
    #ifdef USERMOD_BH1750
      bh1750 = (Usermod_BH1750*) UsermodManager::lookup(USERMOD_ID_BH1750);
    #endif
    _logUsermodSSDR("Setup done");
  }

  // Clean up any allocated memory in the destructor
  UsermodSSDR::~UsermodSSDR() {
    if (umSSDRMask != nullptr) {
      free(umSSDRMask);
      umSSDRMask = nullptr;
    }
  }

  /*
  * loop() is called continuously. Here you can check for events, read sensors, etc.
  */
  void UsermodSSDR::loop() {
    #ifndef WLED_DISABLE_MQTT
    _processMqttQueue(); // apply settings queued by onMqttMessage() (network task)
    if (_publishPending && WLED_MQTT_CONNECTED) {
      _publishPending = false; // cleared first, so a request during publishing is kept
      _updateMQTT();
    }
    #endif

    if (!umSSDRDisplayTime || strip.isUpdating() || umSSDRMask == nullptr || externalLedOutputDisabled) {
      return;
    }

    #if defined(USERMOD_SN_PHOTORESISTOR) || defined(USERMOD_BH1750)
      if(bri != 0 && umSSDREnableLDR && (millis() - umSSDRLastRefresh > umSSDRRefreshTime)) {
        float lux = -1; // Initialize lux with an invalid value
	  
        #ifdef USERMOD_SN_PHOTORESISTOR
        if (photoResistor != nullptr) {
          lux = photoResistor->getLastLDRValue();
        }
        #endif

        #ifdef USERMOD_BH1750
        if (bh1750 != nullptr) {
          lux = bh1750->getIlluminance();
        }
        #endif

        if (lux >= 0) { // Ensure we got a valid lux value
          uint16_t brightness;

          // Constrain lux values within defined range
          float constrainedLux = constrain(lux, umSSDRLuxMin, umSSDRLuxMax);

          // float linear interpolation to preserve full 0–255 resolution
          float spanLux = umSSDRLuxMax - umSSDRLuxMin;
          float spanBright = umSSDRBrightnessMax - umSSDRBrightnessMin;
          if (spanLux <= 0.0f || spanBright < 0.0f) {
            _logUsermodSSDR("Invalid lux/brightness range (lux %d..%d, bri %d..%d). Using min brightness.",
                            umSSDRLuxMin, umSSDRLuxMax, umSSDRBrightnessMin, umSSDRBrightnessMax);
            brightness = umSSDRBrightnessMin;
          } else {
            float ratio = (constrainedLux - umSSDRLuxMin) / spanLux;
            if (!umSSDRInvertAutoBrightness) {
              brightness = static_cast<uint16_t>(ratio * spanBright + umSSDRBrightnessMin);
            } else {
              brightness = static_cast<uint16_t>((1.0f - ratio) * spanBright + umSSDRBrightnessMin);
            }
          }
          _logUsermodSSDR("Lux=%.2f brightness=%d", lux, brightness);

          // Never 0: bri == 0 means "switched off by the user", which stops auto brightness
          uint8_t safeBrightness = constrain(brightness, 1, 255);
          if (bri != safeBrightness) {
            _logUsermodSSDR("Adjusting brightness based on lux value: %.2f lx, new brightness: %d", lux, safeBrightness);
            bri = safeBrightness;
            stateUpdated(1);
          }
        }
        umSSDRLastRefresh = millis();
      }
    #endif
  }

  void UsermodSSDR::handleOverlayDraw() {
    if (umSSDRMask == nullptr) {
      return;
    }
    if (!umSSDRDisplayTime) return; // usermod switched off: leave the strip to WLED
    if (externalLedOutputDisabled) {
      _blankMappedLeds();
      return;
    }
    _overlaySevenSegmentDraw();
  }

  /*
  * addToJsonInfo() can be used to add custom entries to the /json/info part of the JSON API.
  * Creating an "u" object allows you to add custom key/value pairs to the Info section of the WLED web UI.
  * Below it is shown how this could be used for e.g. a light sensor
  */
  void UsermodSSDR::addToJsonInfo(JsonObject& root) {
    JsonObject user = root[F("u")];
    if (user.isNull()) {
      user = root.createNestedObject(F("u"));
    }
	
    // Create a nested array for energy data
    JsonArray ssr_json = user.createNestedArray(F("Seven segment reloaded:"));
  
    if (!umSSDRDisplayTime) {
      ssr_json.add(F("disabled")); // Indicate that the module is disabled
    } else {
      // File needs to be UTF-8 to show an arrow that points down and right instead of an question mark
      JsonArray invert = user.createNestedArray("⤷ Time inverted");
      invert.add(umSSDRInverted);
      
      JsonArray blink = user.createNestedArray("⤷ Blinking colon");
      blink.add(umSSDRColonblink);
      
      JsonArray zero = user.createNestedArray("⤷ Show hour leading zero");
      zero.add(umSSDRLeadingZero);
      
      JsonArray ldrEnable = user.createNestedArray(F("⤷ Auto Brightness enabled"));
      ldrEnable.add(umSSDREnableLDR);
      
      JsonArray ldrInvert = user.createNestedArray(F("⤷ Auto Brightness inverted"));
      ldrInvert.add(umSSDRInvertAutoBrightness);
    }
  }

 /*
  * addToJsonState() can be used to add custom entries to the /json/state part of the JSON API (state object).
  * Values in the state object may be modified by connected clients
  */
  void UsermodSSDR::addToJsonState(JsonObject& root) {
    JsonObject user = root[F("u")];
    if (user.isNull()) {
      user = root.createNestedObject(F("u"));
    }
    _addJSONObject(user);
  }
  
 /*
  * readFromJsonState() can be used to receive data clients send to the /json/state part of the JSON API (state object).
  * Values in the state object may be modified by connected clients
  */
  void UsermodSSDR::readFromJsonState(JsonObject& root) {
    JsonObject user = root[F("u")];
    if (!user.isNull()) {
      JsonObject ssdrObj = user[FPSTR(_str_name)];
      umSSDRDisplayTime = ssdrObj[FPSTR(_str_timeEnabled)] | umSSDRDisplayTime;
      umSSDREnableLDR = ssdrObj[FPSTR(_str_ldrEnabled)] | umSSDREnableLDR;
      umSSDRBrightnessMin = ssdrObj[FPSTR(_str_minBrightness)] | umSSDRBrightnessMin;
      umSSDRBrightnessMax = ssdrObj[FPSTR(_str_maxBrightness)] | umSSDRBrightnessMax;
      umSSDRLuxMin = ssdrObj[FPSTR(_str_luxMin)] | umSSDRLuxMin;
      umSSDRLuxMax = ssdrObj[FPSTR(_str_luxMax)] | umSSDRLuxMax;
      umSSDRInvertAutoBrightness = ssdrObj[FPSTR(_str_invertAutoBrightness)] | umSSDRInvertAutoBrightness;
      umSSDRInverted = ssdrObj[FPSTR(_str_inverted)] | umSSDRInverted;
      umSSDRColonblink = ssdrObj[FPSTR(_str_colonblink)] | umSSDRColonblink;
      umSSDRLeadingZero = ssdrObj[FPSTR(_str_leadingZero)] | umSSDRLeadingZero;
      umSSDRDisplayMask = ssdrObj[FPSTR(_str_displayMask)] | umSSDRDisplayMask;
      umSSDRHours = ssdrObj[FPSTR(_str_hours)] | umSSDRHours;
      umSSDRMinutes = ssdrObj[FPSTR(_str_minutes)] | umSSDRMinutes;
      umSSDRSeconds = ssdrObj[FPSTR(_str_seconds)] | umSSDRSeconds;
      umSSDRColons = ssdrObj[FPSTR(_str_colons)] | umSSDRColons;
      umSSDRLight = ssdrObj[FPSTR(_str_light)] | umSSDRLight;
      umSSDRDays = ssdrObj[FPSTR(_str_days)] | umSSDRDays;
      umSSDRMonths = ssdrObj[FPSTR(_str_months)] | umSSDRMonths;
      umSSDRYears = ssdrObj[FPSTR(_str_years)] | umSSDRYears;
    }
  }

  void UsermodSSDR::onMqttConnect(bool sessionPresent) {
    // Also subscribe while disabled, so the display can be enabled over MQTT
    #ifndef WLED_DISABLE_MQTT
    if (WLED_MQTT_CONNECTED) {
      int written;
      char subBuffer[48], nameBuffer[30];

      // Copy PROGMEM string to local buffer
      _copyStr_P(nameBuffer, _str_name, sizeof(nameBuffer));

      _logUsermodSSDR("Connected. DeviceTopic='%s', GroupTopic='%s'", mqttDeviceTopic, mqttGroupTopic);

      if (mqttDeviceTopic[0] != 0)
      {
        _publishPending = true;
        //subscribe for sevenseg messages on the device topic
        written = snprintf(subBuffer, sizeof(subBuffer), "%s/%s/+/set", mqttDeviceTopic, nameBuffer);
        if (written < 0 || written >= int(sizeof(subBuffer))) {
          _logUsermodSSDR("subBuffer overflow – device topic too long");
          return;
        }
        _logUsermodSSDR("Subscribing to device topic: '%s'", subBuffer);
        mqtt->subscribe(subBuffer, 2);
      }

      if (mqttGroupTopic[0] != 0)
      {
        //subscribe for sevenseg messages on the group topic
        written = snprintf(subBuffer, sizeof(subBuffer), "%s/%s/+/set", mqttGroupTopic, nameBuffer);
        if (written < 0 || written >= int(sizeof(subBuffer))) {
          _logUsermodSSDR("subBuffer overflow – group topic too long");
          return;
        }
        _logUsermodSSDR("Subscribing to group topic: '%s'", subBuffer);
        mqtt->subscribe(subBuffer, 2);
      }
    }
    #endif
  }

  bool UsermodSSDR::onMqttMessage(char *topic, char *payload) {
    #ifndef WLED_DISABLE_MQTT
    char nameBuffer[30], nameSegment[34];
    _copyStr_P(nameBuffer, _str_name, sizeof(nameBuffer));
    snprintf(nameSegment, sizeof(nameSegment), "/%s/", nameBuffer);

    char *found = strstr(topic, nameSegment);
    if (found == nullptr) return false;

    topic = found + strlen(nameSegment);
    _logUsermodSSDR("onMqttMessage stripped topic='%s' payload='%s'", topic, payload);

    //We only care if the topic ends with /set
    size_t topicLen = strlen(topic);
    if (topicLen > 4 &&
        topic[topicLen - 4] == '/' &&
        topic[topicLen - 3] == 's' &&
        topic[topicLen - 2] == 'e' &&
        topic[topicLen - 1] == 't')
    {
      //Trim /set and queue it; loop() applies it via _processMqttQueue()
      topic[topicLen - 4] = '\0';
      _logUsermodSSDR("Queueing setting. Setting='%s', Value='%s'", topic, payload);
      if (!_mqttQueue.push(topic, payload)) {
        _logUsermodSSDR("MQTT queue full or out of memory, dropping setting '%s'", topic);
      }
      return true;
    }
    #endif
    return false;
  }

  // Runs in loop(): applies MQTT settings queued by onMqttMessage().
  void UsermodSSDR::_processMqttQueue() {
    char *setting;
    char *value;
    while (_mqttQueue.pop(setting, value)) {
      // While disabled, only the enable command is accepted
      if (umSSDRDisplayTime || strcmp_P(setting, _str_timeEnabled) == 0) {
        const bool wasEnabled = umSSDRDisplayTime;
        _logUsermodSSDR("Processing setting. Setting='%s', Value='%s'", setting, value);
        bool result = _handleSetting(setting, value);
        _logUsermodSSDR("Handling result: %s", result ? "success" : "failure");
        if (!wasEnabled && umSSDRDisplayTime) _publishPending = true; // report all settings again
      }
      d_free(setting);
      d_free(value);
    }
  }

  void UsermodSSDR::addToConfig(JsonObject &root) {
     _addJSONObject(root);
     _publishPending = true;
  }

  bool UsermodSSDR::readFromConfig(JsonObject &root) {
    JsonObject top = root[FPSTR(_str_name)];

    if (top.isNull()) {
      _logUsermodSSDR("No config found. (Using defaults.)");
      return false;
    }
    umSSDRDisplayTime			= (top[FPSTR(_str_timeEnabled)] | umSSDRDisplayTime);
    umSSDREnableLDR				= (top[FPSTR(_str_ldrEnabled)] | umSSDREnableLDR);
    umSSDRInverted				= (top[FPSTR(_str_inverted)] | umSSDRInverted);
    umSSDRColonblink			= (top[FPSTR(_str_colonblink)] | umSSDRColonblink);
    umSSDRLeadingZero			= (top[FPSTR(_str_leadingZero)] | umSSDRLeadingZero);
    umSSDRDisplayMask			= top[FPSTR(_str_displayMask)] | umSSDRDisplayMask;
    umSSDRHours					= top[FPSTR(_str_hours)] | umSSDRHours;
    umSSDRMinutes				= top[FPSTR(_str_minutes)] | umSSDRMinutes;
    umSSDRSeconds				= top[FPSTR(_str_seconds)] | umSSDRSeconds;
    umSSDRColons				= top[FPSTR(_str_colons)] | umSSDRColons;
    umSSDRLight					= top[FPSTR(_str_light)] | umSSDRLight;
    umSSDRDays					= top[FPSTR(_str_days)] | umSSDRDays;
    umSSDRMonths				= top[FPSTR(_str_months)] | umSSDRMonths;
    umSSDRYears					= top[FPSTR(_str_years)] | umSSDRYears;
    umSSDRBrightnessMin			= top[FPSTR(_str_minBrightness)] | umSSDRBrightnessMin;
    umSSDRBrightnessMax			= top[FPSTR(_str_maxBrightness)] | umSSDRBrightnessMax;
    umSSDRLuxMin				= top[FPSTR(_str_luxMin)] | umSSDRLuxMin;
    umSSDRLuxMax                = top[FPSTR(_str_luxMax)] | umSSDRLuxMax;
    umSSDRInvertAutoBrightness  = top[FPSTR(_str_invertAutoBrightness)] | umSSDRInvertAutoBrightness;

    _logUsermodSSDR("config (re)loaded.");

    return true;
  }
  /*
  * getId() allows you to optionally give your V2 usermod an unique ID (please define it in const.h!).
  * This could be used in the future for the system to determine whether your usermod is installed.
  */
  uint16_t UsermodSSDR::getId() {
    return USERMOD_ID_SSDR;
  }

const char UsermodSSDR::_str_name[]        PROGMEM = "UsermodSSDR";
const char UsermodSSDR::_str_timeEnabled[] PROGMEM = "enabled";
const char UsermodSSDR::_str_inverted[]    PROGMEM = "inverted";
const char UsermodSSDR::_str_colonblink[]  PROGMEM = "Colon-blinking";
const char UsermodSSDR::_str_leadingZero[] PROGMEM = "Leading-Zero";
const char UsermodSSDR::_str_displayMask[] PROGMEM = "Display-Mask";
const char UsermodSSDR::_str_hours[]       PROGMEM = "LED-Numbers-Hours";
const char UsermodSSDR::_str_minutes[]     PROGMEM = "LED-Numbers-Minutes";
const char UsermodSSDR::_str_seconds[]     PROGMEM = "LED-Numbers-Seconds";
const char UsermodSSDR::_str_colons[]      PROGMEM = "LED-Numbers-Colons";
const char UsermodSSDR::_str_light[]  	   PROGMEM = "LED-Numbers-Light";
const char UsermodSSDR::_str_days[]        PROGMEM = "LED-Numbers-Day";
const char UsermodSSDR::_str_months[]      PROGMEM = "LED-Numbers-Month";
const char UsermodSSDR::_str_years[]       PROGMEM = "LED-Numbers-Year";
const char UsermodSSDR::_str_ldrEnabled[]  PROGMEM = "enable-auto-brightness";
const char UsermodSSDR::_str_minBrightness[]  PROGMEM = "auto-brightness-min";
const char UsermodSSDR::_str_maxBrightness[]  PROGMEM = "auto-brightness-max";
const char UsermodSSDR::_str_luxMin[]  PROGMEM = "lux-min";
const char UsermodSSDR::_str_luxMax[]  PROGMEM = "lux-max";
const char UsermodSSDR::_str_invertAutoBrightness[]  PROGMEM = "invert-auto-brightness";

static UsermodSSDR seven_segment_display_reloaded;
REGISTER_USERMOD(seven_segment_display_reloaded);
