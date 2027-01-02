/*
 * Usermod for detecting people entering/leaving a staircase and switching the
 * staircase on/off.
 *
 * Edit the Animated_Staircase_config.h file to compile this usermod for your
 * specific configuration.
 * 
 * See the accompanying README.md file for more info.
 */
#include "wled.h"

class Animated_Staircase : public Usermod {
  private:

    /* configuration (available in API and stored in flash) */
    bool enabled = false;                   // Enable this usermod
    unsigned long segment_delay_ms = 150;   // Time between switching each segment
    unsigned long on_time_ms       = 30000; // The time for the light to stay on
    int8_t topPIRorTriggerPin      = -1;    // disabled
    int8_t bottomPIRorTriggerPin   = -1;    // disabled
    int8_t topEchoPin              = -1;    // disabled
    int8_t bottomEchoPin           = -1;    // disabled
    bool useUSSensorTop            = false; // using PIR or UltraSound sensor?
    bool useUSSensorBottom         = false; // using PIR or UltraSound sensor?
    unsigned int topMaxDist        = 50;    // default maximum measured distance in cm, top
    unsigned int bottomMaxDist     = 50;    // default maximum measured distance in cm, bottom
    bool togglePower               = false; // toggle power on/off with staircase on/off
    bool topAPinInvert             = false; // invert output of top sensor
    bool bottomAPinInvert          = false; // invert output of bottom sensor
    bool haAutodiscovery           = false; // announce the sensors to Home Assistant via MQTT
    bool usePositionSensor         = false; // follow the person instead of lighting up the whole staircase
    int8_t positionTriggerPin      = -1;    // disabled, optional ultrasonic sensor looking along the stairs
    int8_t positionEchoPin         = -1;    // disabled
    bool positionSensorAtTop       = true;  // position sensor is mounted at the top or at the bottom of the stairs
    unsigned int stairsLength      = 300;   // distance in cm from position sensor to the far end of the stairs
    unsigned int stepsAheadUp      = 3;     // number of steps lit ahead of a person walking up
    unsigned int stepsAheadDown    = 3;     // number of steps lit ahead of a person walking down
    unsigned long invite_time_ms   = 7000;  // time for the light to stay on if nobody steps onto the stairs
    bool positionSensorMqtt        = false; // publish distance and completed walks via MQTT

    /* runtime variables */
    bool initDone = false;

    // Time between checking of the sensors
    const unsigned int scanDelay = 100;

    // Lights on or off.
    // Flipping this will start a transition.
    bool on = false;

    // Swipe direction for current transition
  #define SWIPE_UP true
  #define SWIPE_DOWN false
    bool swipe = SWIPE_UP;

    // Indicates which Sensor was seen last (to determine
    // the direction when swiping off)
  #define LOWER false
  #define UPPER true
    bool lastSensor = LOWER;

    // Time of the last transition action
    unsigned long lastTime = 0;

    // Time of the last sensor check
    unsigned long lastScanTime = 0;

    // Last time the lights were switched on or off
    unsigned long lastSwitchTime = 0;

    // segment id between onIndex and offIndex are on.
    // controll the swipe by setting/moving these indices around.
    // onIndex must be less than or equal to offIndex
    byte onIndex = 0;
    byte offIndex = 0;

    // The maximum number of configured segments.
    // Dynamically updated based on user configuration.
    byte maxSegmentId = 1;
    byte minSegmentId = 0;

    // These values are used by the API to read the
    // last sensor state, or trigger a sensor
    // through the API
    bool topSensorRead     = false;
    bool topSensorWrite    = false;
    bool bottomSensorRead  = false;
    bool bottomSensorWrite = false;
    bool topSensorState    = false;
    bool bottomSensorState = false;

    // Tracking of the person on the stairs, only used with a position sensor.
    // Steps are counted from the end where the person entered (0 = first step).
    int progress           = -1;    // furthest step reached, -1 if nobody stepped onto the stairs yet
    int lastStep           = -1;    // step seen by the previous measurement
    bool exitReached       = false; // sensor at the opposite end was triggered
    unsigned int positionCm        = 0; // last measured distance, 0 if nothing is in range
    unsigned long lastPositionTime = 0; // time of the last position measurement
    unsigned long lastSeenTime     = 0; // last time somebody was seen on the stairs

    // The stairs count as empty when nobody was seen for this long
    static constexpr unsigned long STAIRS_EMPTY_MS = 2000;

    // The sensor has lost sight of the person when nobody was seen for this long.
    // Not shorter, because ultrasonic sensors often miss a person for a moment.
    static constexpr unsigned long LOST_SIGHT_MS = 2000;

    // MQTT messages of the position sensor
    unsigned int publishedCm          = 0;       // last distance that was sent successfully
    unsigned long lastDistanceTime    = 0;       // time of the last attempt to send a distance
    const char* walkTopic             = nullptr; // topic of the last completed walk, until it is switched off again
    unsigned long lastWalkTime        = 0;       // time of the last completed walk
    static constexpr unsigned long DISTANCE_MESSAGE_MS = 500;  // minimum time between two distance messages
    static constexpr unsigned long WALK_MESSAGE_MS     = 3000; // time until a completed walk is switched off again

    // Next entity to announce to Home Assistant, nothing to do if it is not a valid index
    static constexpr uint8_t DISCOVERY_DONE = 255;
    uint8_t nextDiscoveryEntity = DISCOVERY_DONE;

    // strings to reduce flash memory usage (used more than twice)
    static constexpr const char* _name = "staircase";
    static constexpr const char* _enabled = "enabled";
    static constexpr const char* _segmentDelay = "segment-delay-ms";
    static constexpr const char* _onTime = "on-time-s";
    static constexpr const char* _useTopUltrasoundSensor = "useTopUltrasoundSensor";
    static constexpr const char* _topPIRorTrigger_pin = "topPIRorTrigger_pin";
    static constexpr const char* _topEcho_pin = "topEcho_pin";
    static constexpr const char* _useBottomUltrasoundSensor = "useBottomUltrasoundSensor";
    static constexpr const char* _bottomPIRorTrigger_pin = "bottomPIRorTrigger_pin";
    static constexpr const char* _bottomEcho_pin = "bottomEcho_pin";
    static constexpr const char* _topEchoCm = "top-dist-cm";
    static constexpr const char* _bottomEchoCm = "bottom-dist-cm";
    static constexpr const char* _togglePower = "toggle-on-off";
    static constexpr const char* _topPIRorTrigger_pin_invert = "topPIRorTrigger_pin_invert";
    static constexpr const char* _bottomPIRorTrigger_pin_invert = "bottomPIRorTrigger_pin_invert";
    static constexpr const char* _haAutodiscovery = "HA-autodiscovery";
    static constexpr const char* _usePositionSensor = "usePositionSensor";
    static constexpr const char* _positionTrigger_pin = "positionTrigger_pin";
    static constexpr const char* _positionEcho_pin = "positionEcho_pin";
    static constexpr const char* _positionSensorAtTop = "position-sensor-at-top";
    static constexpr const char* _stairsLength = "stairs-length-cm";
    static constexpr const char* _stepsAheadUp = "steps-ahead-up";
    static constexpr const char* _stepsAheadDown = "steps-ahead-down";
    static constexpr const char* _inviteTime = "invite-time-s";
    static constexpr const char* _positionSensorMqtt = "position-sensor-mqtt";

    // True if the light should follow the person on the stairs
    bool hasPositionSensor() const { return usePositionSensor && positionTriggerPin >= 0 && positionEchoPin >= 0; }

    // True if the last measurement has seen somebody on the stairs
    bool isPersonVisible() const { return positionCm > 0 && positionCm < stairsLength; }

    void publishMqtt(bool bottom, const char* state) {
#ifndef WLED_DISABLE_MQTT
      //Check if MQTT Connected, otherwise it will crash the 8266
      if (WLED_MQTT_CONNECTED){
        char subuf[64];
        sprintf_P(subuf, "%s/motion/%d", mqttDeviceTopic, (int)bottom);
        mqtt->publish(subuf, 0, false, state);
      }
#endif
    }

    // True if messages of the position sensor should be published
    bool hasPositionMqtt() const { return enabled && positionSensorMqtt && hasPositionSensor(); }

    // Publishes a message of the position sensor, topic is appended to the device topic.
    // Returns false if the message could not be sent.
    bool publishPositionMqtt(const char* topic, const char* payload) {
#ifndef WLED_DISABLE_MQTT
      if (!WLED_MQTT_CONNECTED) return false;
      char subuf[MQTT_MAX_TOPIC_LEN + 20];
      snprintf_P(subuf, sizeof(subuf), "%s%s", mqttDeviceTopic, topic);
      return mqtt->publish(subuf, 0, false, payload) != 0;
#else
      return false;
#endif
    }

    // Publishes the distance if it has changed, 0 if nobody is on the stairs or the messages were switched off
    void publishDistance() {
      if ((millis() - lastDistanceTime) < DISTANCE_MESSAGE_MS) return;
      unsigned int distance = 0;
      if (on && hasPositionMqtt() && (millis() - lastSeenTime) <= STAIRS_EMPTY_MS) {
        if (!isPersonVisible()) return; // just a lost echo
        distance = positionCm;
      }
      if (distance == publishedCm) return;
      lastDistanceTime = millis();
      char payload[12];
      snprintf_P(payload, sizeof(payload), "%u", distance);
      if (publishPositionMqtt("/distance/0", payload)) publishedCm = distance; // otherwise try again later
    }

    // Publishes that somebody walked all the way up or down
    void publishWalk() {
      if (!hasPositionMqtt()) return;
      if (walkTopic && !publishPositionMqtt(walkTopic, "off")) return; // not connected, previous walk is still waiting
      walkTopic = swipe == SWIPE_UP ? "/motion/WentUp" : "/motion/WentDown";
      lastWalkTime = millis();
      if (!publishPositionMqtt(walkTopic, "on")) walkTopic = nullptr; // too late after a reconnect, so don't try again
    }

    // Publishes the messages of the position sensor that are due.
    // Also resets the last messages after the position sensor was switched off.
    void updatePositionMqtt() {
      publishDistance();
      if (walkTopic && (millis() - lastWalkTime) > WALK_MESSAGE_MS && publishPositionMqtt(walkTopic, "off")) walkTopic = nullptr;
    }

    // Announces the next sensor to Home Assistant, or removes it there if it is not used (anymore).
    // Only one per call to keep the load low, a message that could not be sent is tried again.
    // See https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery
    void updateHomeAssistantDiscovery() {
#ifndef WLED_DISABLE_MQTT
      static const struct { const char* id; const char* name; const char* topic; } entities[] = {
        { "top_motion",    "Top motion",    "/motion/0" },
        { "bottom_motion", "Bottom motion", "/motion/1" },
        { "went_up",       "Went up",       "/motion/WentUp" }, // this and the following ones need a position sensor
        { "went_down",     "Went down",     "/motion/WentDown" },
        { "distance",      "Distance",      "/distance/0" },
      };
      static constexpr uint8_t ENTITY_COUNT   = sizeof(entities) / sizeof(entities[0]);
      static constexpr uint8_t FIRST_POSITION = 2;
      if (nextDiscoveryEntity >= ENTITY_COUNT || !WLED_MQTT_CONNECTED) return;

      const auto& entity = entities[nextDiscoveryEntity];
      const bool isDistance = nextDiscoveryEntity == ENTITY_COUNT - 1;
      const bool isUsed = haAutodiscovery && (nextDiscoveryEntity < FIRST_POSITION || (positionSensorMqtt && hasPositionSensor()));

      char uid[48], topic[96], payload[640];
      snprintf_P(uid, sizeof(uid), "%s_staircase_%s", escapedMac.c_str(), entity.id);
      snprintf_P(topic, sizeof(topic), "homeassistant/%s/%s/config", isDistance ? "sensor" : "binary_sensor", uid);
      payload[0] = '\0'; // an empty message removes the entity
      if (isUsed) {
        char stateTopic[MQTT_MAX_TOPIC_LEN + 20], statusTopic[MQTT_MAX_TOPIC_LEN + 8], deviceId[56];
        snprintf_P(stateTopic, sizeof(stateTopic), "%s%s", mqttDeviceTopic, entity.topic);
        snprintf_P(statusTopic, sizeof(statusTopic), "%s/status", mqttDeviceTopic);
        snprintf_P(deviceId, sizeof(deviceId), "wled-sensor-%s", mqttClientID); // same device as the sensors of other usermods

        // casts avoid copies of strings that outlive the document
        StaticJsonDocument<JSON_OBJECT_SIZE(9) + JSON_OBJECT_SIZE(5)> doc;
        doc["name"]    = entity.name;
        doc["uniq_id"] = (const char*)uid;
        doc["stat_t"]  = (const char*)stateTopic;
        doc["avty_t"]  = (const char*)statusTopic;
        if (isDistance) {
          doc["dev_cla"]      = "distance";
          doc["stat_cla"]     = "measurement";
          doc["unit_of_meas"] = "cm";
        } else {
          doc["dev_cla"] = "motion";
          doc["pl_on"]   = "on";
          doc["pl_off"]  = "off";
        }
        JsonObject device = doc.createNestedObject("dev");
        device["ids"]  = (const char*)deviceId;
        device["name"] = (const char*)serverDescription;
        device["mf"]   = WLED_BRAND;
        device["mdl"]  = WLED_PRODUCT_NAME;
        device["sw"]   = versionString;
        serializeJson(doc, payload, sizeof(payload));
      }
      if (mqtt->publish(topic, 0, true, payload) != 0) nextDiscoveryEntity++; // retained, Home Assistant may start later
#endif
    }

    // Id of the first step. This is not the main segment, which can be any step and changes with the preset.
    static byte getFirstActiveSegmentId() {
      const int lastSegmentId = strip.getLastActiveSegmentId();
      for (int i = 0; i < lastSegmentId; i++) {
        if (strip.getSegment(i).isActive()) return i;
      }
      return lastSegmentId;
    }

    // Number of steps, gaps in the segment ids don't count
    int countSteps() const {
      int steps = 0;
      for (int i = minSegmentId; i < maxSegmentId; i++) {
        if (strip.getSegment(i).isActive()) steps++;
      }
      return steps;
    }

    // Returns the index where an on-swipe has to stop to light up this number of steps, starting where the person entered
    int getSwipeLimit(int steps) const {
      int index = swipe == SWIPE_UP ? minSegmentId : maxSegmentId;
      const int lastIndex = swipe == SWIPE_UP ? maxSegmentId : minSegmentId;
      while (steps > 0 && index != lastIndex) {
        const int segmentId = swipe == SWIPE_UP ? index++ : --index;
        if (strip.getSegment(segmentId).isActive()) steps--; // skip gaps
      }
      return index;
    }

    void updateSegments() {
      for (int i = minSegmentId; i < maxSegmentId; i++) {
        Segment &seg = strip.getSegment(i);
        if (!seg.isActive()) continue; // skip gaps
        if (i >= onIndex && i < offIndex) {
          seg.setOption(SEG_OPTION_ON, true);
          // We may need to copy mode and colors from segment 0 to make sure
          // changes are propagated even when the config is changed during a wipe
          // seg.setMode(mainsegment.mode);
          // seg.setColor(0, mainsegment.colors[0]);
        } else {
          seg.setOption(SEG_OPTION_ON, false);
        }
        // Always mark segments as "transitional", we are animating the staircase
        //seg.setOption(SEG_OPTION_TRANSITIONAL, true); // not needed anymore as setOption() does it
      }
      strip.trigger();  // force strip refresh
      stateChanged = true;  // inform external devices/UI of change
      colorUpdated(CALL_MODE_DIRECT_CHANGE);
    }

    /*
    * Detects if an object is within ultrasound range.
    * signalPin: The pin where the pulse is sent
    * echoPin:   The pin where the echo is received
    * maxTimeUs: Detection timeout in microseconds. If an echo is
    *            received within this time, an object is detected.
    * Returns the echo time in microseconds, or 0 if nothing was detected.
    *
    * The speed of sound is 343 meters per second at 20 degrees Celsius.
    * Since the sound has to travel back and forth, the detection
    * distance for the sensor in cm is (0.0343 * maxTimeUs) / 2.
    *
    * For practical reasons, here are some useful distances:
    *
    * Distance =	maxtime
    *     5 cm =  292 uS
    *    10 cm =  583 uS
    *    20 cm = 1166 uS
    *    30 cm = 1749 uS
    *    50 cm = 2915 uS
    *   100 cm = 5831 uS
    */
    unsigned long ultrasoundRead(int8_t signalPin, int8_t echoPin, unsigned int maxTimeUs) {
      if (signalPin<0 || echoPin<0) return 0;
      digitalWrite(signalPin, LOW);
      delayMicroseconds(2);
      digitalWrite(signalPin, HIGH);
      delayMicroseconds(10);
      digitalWrite(signalPin, LOW);
      return pulseIn(echoPin, HIGH, maxTimeUs);
    }

    bool readPIRPin(int8_t pin, bool invert) {
      if (pin < 0) return false;
        bool v = digitalRead(pin);
      return invert ? !v : v;
    }

    bool checkSensors() {
      bool sensorChanged = false;

      if ((millis() - lastScanTime) > scanDelay) {
        lastScanTime = millis();

        bottomSensorRead = bottomSensorWrite ||
          (!useUSSensorBottom ?
            (bottomPIRorTriggerPin<0 ? false : readPIRPin(bottomPIRorTriggerPin, bottomAPinInvert)) :
            ultrasoundRead(bottomPIRorTriggerPin, bottomEchoPin, bottomMaxDist*59)  // cm to us
          );
        topSensorRead = topSensorWrite ||
          (!useUSSensorTop ?
            (topPIRorTriggerPin<0 ? false : readPIRPin(topPIRorTriggerPin, topAPinInvert)) :
            ultrasoundRead(topPIRorTriggerPin, topEchoPin, topMaxDist*59)   // cm to us
          );
     
        if (bottomSensorRead != bottomSensorState) {
          bottomSensorState = bottomSensorRead; // change previous state
          sensorChanged = true;
          publishMqtt(true, bottomSensorState ? "on" : "off");
          DEBUG_PRINTLN("Bottom sensor changed.");
        }

        if (topSensorRead != topSensorState) {
          topSensorState = topSensorRead; // change previous state
          sensorChanged = true;
          publishMqtt(false, topSensorState ? "on" : "off");
          DEBUG_PRINTLN("Top sensor changed.");
        }

        // Values read, reset the flags for next API call
        topSensorWrite = false;
        bottomSensorWrite = false;

        if (on && (swipe == SWIPE_UP ? topSensorRead : bottomSensorRead)) exitReached = true;

        if (topSensorRead != bottomSensorRead) {
          lastSwitchTime = millis();

          if (on) {
            lastSensor = topSensorRead;
          } else {
            if (togglePower && onIndex == offIndex && offMode) toggleOnOff(); // toggle power on if off
            // If the bottom sensor triggered, we need to swipe up, ON
            swipe = bottomSensorRead;

            DEBUG_PRINT("ON -> Swipe ");
            DEBUG_PRINTLN(swipe ? "up." : "down.");

            if (onIndex == offIndex) {
              // Position the indices for a correct on-swipe
              if (swipe == SWIPE_UP) {
                onIndex = minSegmentId;
              } else {
                onIndex = maxSegmentId;
              }
              offIndex = onIndex;
            }
            // Start tracking from the first step
            progress = lastStep = -1;
            exitReached = false;
            on = true;
          }
        }
      }
      return sensorChanged;
    }

    /*
    * Measures the position of the person and updates the progress on the stairs.
    * Progress never goes back during a walk, so nobody who is out of sight ends up in the dark.
    * A single wrong echo is ignored, two consecutive measurements have to agree.
    */
    void updateProgress() {
      if (!on || !hasPositionSensor() || (millis() - lastPositionTime) < scanDelay) return;
      lastPositionTime = millis();

      bool wasVisible = isPersonVisible();
      // 58us per cm, the sensor needs about 500us before it starts the echo pulse
      positionCm = ultrasoundRead(positionTriggerPin, positionEchoPin, stairsLength*58 + 500) / 58;
      if (!isPersonVisible()) return;
      if (wasVisible) lastSeenTime = millis();

      int steps = countSteps();
      int step = positionCm * steps / stairsLength; // counted from the sensor
      if (positionSensorAtTop == (swipe == SWIPE_UP)) step = steps - 1 - step; // person walks towards the sensor

      if (MIN(step, lastStep) > progress) {
        progress = MIN(step, lastStep);
        lastSeenTime = lastSwitchTime = millis(); // person is moving, keep the light on
      } else if (lastStep >= 0 && MAX(step, lastStep) < progress - 1) {
        // Somebody is following and hides the first person from the sensor, or the person turned around: light up everything
        progress = steps - 1;
      }
      lastStep = step;
    }

    // True if somebody is on the stairs, but the sensor can't see the person anymore.
    // Needs progress and therefore two measurements, a single wrong echo must not light up everything.
    bool isPersonLost() const { return progress >= 0 && (millis() - lastSeenTime) > LOST_SIGHT_MS; }

    // Number of steps to light up, counted from the end where the person entered
    int stepsToLight() const {
      // Somebody at the opposite end or out of sight needs light as well
      if (!hasPositionSensor() || exitReached || isPersonLost()) return maxSegmentId - minSegmentId; // everything
      return MAX(progress, 0) + 1 + (int)(swipe == SWIPE_UP ? stepsAheadUp : stepsAheadDown);
    }

    // True if the opposite end was reached and everybody has left the stairs
    bool isWalkCompleted() const {
      return hasPositionSensor() && exitReached && !isPersonVisible() && (millis() - lastSeenTime) > STAIRS_EMPTY_MS;
    }

    // Time in ms to keep the light on after the last movement
    unsigned long currentOnTime() const {
      if (!hasPositionSensor()) return on_time_ms;
      if (isWalkCompleted()) return 0;
      if (progress < 0) return MIN(invite_time_ms, on_time_ms); // nobody stepped onto the stairs
      return on_time_ms;
    }

    void autoPowerOff() {
      if ((millis() - lastSwitchTime) > currentOnTime()) {
        // if sensors are still on, do nothing
        if (bottomSensorState || topSensorState) return;

        if (isWalkCompleted() && progress >= 0) publishWalk();

        // Swipe OFF in the direction of the last sensor detection
        swipe = lastSensor;
        on = false;

        DEBUG_PRINT("OFF -> Swipe ");
        DEBUG_PRINTLN(swipe ? "up." : "down.");
      }
    }

    void updateSwipe() {
      if ((millis() - lastTime) > segment_delay_ms) {
        lastTime = millis();

        byte oldOn  = onIndex;
        byte oldOff = offIndex;
        if (on) {
          // Turn on all segments, or only those around the person if there is a position sensor.
          // Segments that are already on stay on.
          int firstIndex = minSegmentId;
          int lastIndex  = maxSegmentId;
          if (swipe == SWIPE_UP) lastIndex = MIN(lastIndex, MAX(offIndex, getSwipeLimit(stepsToLight())));
          else                   firstIndex = MAX(firstIndex, MIN(onIndex, getSwipeLimit(stepsToLight())));
          onIndex  = MAX(firstIndex, onIndex - 1);
          offIndex = MIN(lastIndex, offIndex + 1);
        } else {
          if (swipe == SWIPE_UP) {
            onIndex = MIN(offIndex, onIndex + 1);
          } else {
            offIndex = MAX(onIndex, offIndex - 1);
          }
        }
        if (oldOn != onIndex || oldOff != offIndex) {
          updateSegments(); // reduce the number of updates to necessary ones
          if (togglePower && onIndex == offIndex && !offMode && !on) toggleOnOff();  // toggle power off for all segments off
        }
      }
    }

    // send sensor values to JSON API
    void writeSensorsToJson(JsonObject& staircase) {
      staircase["top-sensor"]    = topSensorRead;
      staircase["bottom-sensor"] = bottomSensorRead;
    }

    // allow overrides from JSON API
    void readSensorsFromJson(JsonObject& staircase) {
      bottomSensorWrite = bottomSensorState || (staircase["bottom-sensor"].as<bool>());
      topSensorWrite    = topSensorState    || (staircase["top-sensor"].as<bool>());
    }

    void enable(bool enable) {
      if (enable) {
        DEBUG_PRINTLN("Animated Staircase enabled.");
        DEBUG_PRINT("Delay between steps: ");
        DEBUG_PRINT(segment_delay_ms);
        DEBUG_PRINT(" milliseconds.\nStairs switch off after: ");
        DEBUG_PRINT(on_time_ms / 1000);
        DEBUG_PRINTLN(" seconds.");

        if (!useUSSensorBottom)
          pinMode(bottomPIRorTriggerPin, INPUT_PULLUP);
        else {
          pinMode(bottomPIRorTriggerPin, OUTPUT);
          pinMode(bottomEchoPin, INPUT);
        }

        if (!useUSSensorTop)
          pinMode(topPIRorTriggerPin, INPUT_PULLUP);
        else {
          pinMode(topPIRorTriggerPin, OUTPUT);
          pinMode(topEchoPin, INPUT);
        }

        if (hasPositionSensor()) {
          pinMode(positionTriggerPin, OUTPUT);
          pinMode(positionEchoPin, INPUT);
        }
        onIndex  = minSegmentId = getFirstActiveSegmentId();
        offIndex = maxSegmentId = strip.getLastActiveSegmentId() + 1;

        // shorten the strip transition time to be equal or shorter than segment delay
        transitionDelay = segment_delay_ms;
        strip.setTransition(segment_delay_ms);
        strip.trigger();
      } else {
        if (togglePower && !on && offMode) toggleOnOff(); // toggle power on if off
        // Restore segment options
        for (int i = 0; i <= strip.getLastActiveSegmentId(); i++) {
          Segment &seg = strip.getSegment(i);
          if (!seg.isActive()) continue; // skip vector gaps
          seg.setOption(SEG_OPTION_ON, true);
        }
        strip.trigger();  // force strip update
        stateChanged = true;  // inform external devices/UI of change
        colorUpdated(CALL_MODE_DIRECT_CHANGE);
        DEBUG_PRINTLN("Animated Staircase disabled.");
      }
      enabled = enable;
    }

  public:
    void setup() {
      // standardize invalid pin numbers to -1
      if (topPIRorTriggerPin    < 0) topPIRorTriggerPin    = -1;
      if (topEchoPin            < 0) topEchoPin            = -1;
      if (bottomPIRorTriggerPin < 0) bottomPIRorTriggerPin = -1;
      if (bottomEchoPin         < 0) bottomEchoPin         = -1;
      if (positionTriggerPin    < 0) positionTriggerPin    = -1;
      if (positionEchoPin       < 0) positionEchoPin       = -1;
      // allocate pins
      PinManagerPinType pins[6] = {
        { topPIRorTriggerPin, useUSSensorTop },
        { topEchoPin, false },
        { bottomPIRorTriggerPin, useUSSensorBottom },
        { bottomEchoPin, false },
        { usePositionSensor ? positionTriggerPin : (int8_t)-1, true }, // keep the pins free while the sensor is not used
        { usePositionSensor ? positionEchoPin : (int8_t)-1, false },
      };
      // The position sensor can't share a pin with another sensor, the pin manager does not check for pins used twice in one request
      const int8_t otherPins[] = {
        topPIRorTriggerPin, useUSSensorTop ? topEchoPin : (int8_t)-1,
        bottomPIRorTriggerPin, useUSSensorBottom ? bottomEchoPin : (int8_t)-1,
      };
      bool isPinShared = pins[4].pin >= 0 && pins[4].pin == pins[5].pin;
      for (int8_t pin : otherPins) {
        if (pin >= 0 && (pin == pins[4].pin || pin == pins[5].pin)) isPinShared = true;
      }
      // NOTE: this *WILL* return TRUE if all the pins are set to -1.
      //       this is *BY DESIGN*.
      bool isAllocated = !isPinShared && PinManager::allocateMultiplePins(pins, 6, PinOwner::UM_AnimatedStaircase);
      if (!isAllocated && usePositionSensor) {
        // The staircase also works without the position sensor, so try again with the other pins only
        positionTriggerPin = positionEchoPin = -1;
        isAllocated = PinManager::allocateMultiplePins(pins, 4, PinOwner::UM_AnimatedStaircase);
      }
      if (!isAllocated) {
        topPIRorTriggerPin = -1;
        topEchoPin = -1;
        bottomPIRorTriggerPin = -1;
        bottomEchoPin = -1;
        positionTriggerPin = -1;
        positionEchoPin = -1;
        enabled = false;
      }
      enable(enabled);
      initDone = true;
    }

    void loop() {
      if (strip.isUpdating()) return;
      updatePositionMqtt(); // also needed when disabled, to reset the last messages
      updateHomeAssistantDiscovery();
      if (!enabled) return;
      minSegmentId = getFirstActiveSegmentId();
      maxSegmentId = strip.getLastActiveSegmentId() + 1;
      checkSensors();
      updateProgress();
      if (on) autoPowerOff();
      updateSwipe();
    }

    uint16_t getId() { return USERMOD_ID_ANIMATED_STAIRCASE; }

#ifndef WLED_DISABLE_MQTT
    /**
     * handling of MQTT message
     * topic only contains stripped topic (part after /wled/MAC)
     * topic should look like: /swipe with amessage of [up|down]
     */
    bool onMqttMessage(char* topic, char* payload) {
      if (strlen(topic) == 6 && strncmp_P(topic, "/swipe", 6) == 0) {
        String action = payload;
        if (action == "up") {
          bottomSensorWrite = true;
          return true;
        } else if (action == "down") {
          topSensorWrite = true;
          return true;
        } else if (action == "on") {
          enable(true);
          return true;
        } else if (action == "off") {
          enable(false);
          return true;
        }
      }
      return false;
    }

    /**
     * subscribe to MQTT topic for controlling usermod
     */
    void onMqttConnect(bool sessionPresent) {
      //(re)subscribe to required topics
      char subuf[64];
      if (mqttDeviceTopic[0] != 0) {
        strcpy(subuf, mqttDeviceTopic);
        strcat_P(subuf, "/swipe");
        mqtt->subscribe(subuf, 0);
      }
      if (haAutodiscovery) nextDiscoveryEntity = 0; // sent by loop()
    }
#endif

    void addToJsonState(JsonObject& root) {
      JsonObject staircase = root[_name];
      if (staircase.isNull()) {
        staircase = root.createNestedObject(_name);
      }
      writeSensorsToJson(staircase);
      DEBUG_PRINTLN("Staircase sensor state exposed in API.");
    }

    /*
    * Reads configuration settings from the json API.
    * See void addToJsonState(JsonObject& root)
    */
    void readFromJsonState(JsonObject& root) {
      if (!initDone) return;  // prevent crash on boot applyPreset()
      bool en = enabled;
      JsonObject staircase = root[_name];
      if (!staircase.isNull()) {
        if (staircase[_enabled].is<bool>()) {
          en = staircase[_enabled].as<bool>();
        } else {
          String str = staircase[_enabled]; // checkbox -> off or on
          en = (bool)(str!="off"); // off is guaranteed to be present
        }
        if (en != enabled) enable(en);
        readSensorsFromJson(staircase);
        DEBUG_PRINTLN("Staircase sensor state read from API.");
      }
    }

    // Adds a script to the settings page that hides settings which are not used
    void appendConfigData() {
      //oappend(F("dd=addDropdown('staircase','selectfield');"));
      //oappend(F("addOption(dd,'1st value',0);"));
      //oappend(F("addOption(dd,'2nd value',1);"));
      //oappend(F("addInfo('staircase:selectfield',1,'additional info');"));  // 0 is field type, 1 is actual field
      oappend("{let get=(n,i)=>d.getElementsByName('staircase:'+n)[i];" // 0 is field type, 1 is actual field
        // box: moves settings (everything from the label to the line break) into a div
        "let box=(...names)=>{let b=cE('div');for(let n of names){let next=get(n,0).previousSibling,e;"
          "if(!b.parentNode)next.before(b);"
          "do{e=next;next=e.nextSibling;b.append(e)}while(e.nodeName!='BR')}return b};"
        // show: shows a box depending on a checkbox, now and whenever the checkbox changes
        "let show=(c,b,test)=>{let update=()=>b.hidden=!test(c.checked);c.addEventListener('change',update);update()};"
        "let pos=get('usePositionSensor',1);"
        "if(pos){" // missing until the settings are saved for the first time
          "show(pos,box('positionTrigger_pin','positionEcho_pin','position-sensor-at-top','stairs-length-cm','steps-ahead-up','steps-ahead-down','invite-time-s','position-sensor-mqtt'),on=>on);"
          "for(let [use,...names] of [['useTopUltrasoundSensor','topEcho_pin','top-dist-cm'],['useBottomUltrasoundSensor','bottomEcho_pin','bottom-dist-cm']]){"
            "let us=get(use,1);"
            "show(us,box(...names),on=>on);"
            "show(pos,box(use),on=>!on||us.checked)" // usually PIR sensors with a position sensor, but never hide an active option
          "}"
        "}}");
    }


    /*
    * Writes the configuration to internal flash memory.
    */
    void addToConfig(JsonObject& root) {
      JsonObject staircase = root[_name];
      if (staircase.isNull()) {
        staircase = root.createNestedObject(_name);
      }
      // The settings page shows the settings in this order
      staircase[_enabled]                       = enabled;
      staircase[_segmentDelay]                  = segment_delay_ms;
      staircase[_onTime]                        = on_time_ms / 1000;
      staircase[_togglePower]                   = togglePower;

      staircase[_topPIRorTrigger_pin]           = topPIRorTriggerPin;
      staircase[_topPIRorTrigger_pin_invert]    = topAPinInvert;
      staircase[_useTopUltrasoundSensor]        = useUSSensorTop;
      staircase[_topEcho_pin]                   = useUSSensorTop ? topEchoPin : -1;
      staircase[_topEchoCm]                     = topMaxDist;

      staircase[_bottomPIRorTrigger_pin]        = bottomPIRorTriggerPin;
      staircase[_bottomPIRorTrigger_pin_invert] = bottomAPinInvert;
      staircase[_useBottomUltrasoundSensor]     = useUSSensorBottom;
      staircase[_bottomEcho_pin]                = useUSSensorBottom ? bottomEchoPin : -1;
      staircase[_bottomEchoCm]                  = bottomMaxDist;

      staircase[_usePositionSensor]             = usePositionSensor;
      staircase[_positionTrigger_pin]           = positionTriggerPin;
      staircase[_positionEcho_pin]              = positionEchoPin;
      staircase[_positionSensorAtTop]           = positionSensorAtTop;
      staircase[_stairsLength]                  = stairsLength;
      staircase[_stepsAheadUp]                  = stepsAheadUp;
      staircase[_stepsAheadDown]                = stepsAheadDown;
      staircase[_inviteTime]                    = invite_time_ms / 1000;
      staircase[_positionSensorMqtt]            = positionSensorMqtt;

      staircase[_haAutodiscovery]               = haAutodiscovery;
      DEBUG_PRINTLN("Staircase config saved.");
    }

    /*
    * Reads the configuration to internal flash memory before setup() is called.
    * 
    * The function should return true if configuration was successfully loaded or false if there was no configuration.
    */
    bool readFromConfig(JsonObject& root) {
      bool oldUseUSSensorTop = useUSSensorTop;
      bool oldUseUSSensorBottom = useUSSensorBottom;
      bool oldTopAPinInvert = topAPinInvert;
      bool oldBottomAPinInvert = bottomAPinInvert;
      int8_t oldTopAPin = topPIRorTriggerPin;
      int8_t oldTopBPin = topEchoPin;
      int8_t oldBottomAPin = bottomPIRorTriggerPin;
      int8_t oldBottomBPin = bottomEchoPin;
      bool oldHaAutodiscovery = haAutodiscovery;
      bool oldUsePositionSensor = usePositionSensor;
      int8_t oldPositionAPin = positionTriggerPin;
      int8_t oldPositionBPin = positionEchoPin;
     
      JsonObject top = root[_name];
      if (top.isNull()) {
        DEBUG_PRINT(FPSTR(_name));
        DEBUG_PRINTLN(": No config found. (Using defaults.)");
        return false;
      }

      enabled   = top[_enabled] | enabled;

      segment_delay_ms = top[_segmentDelay] | segment_delay_ms;
      segment_delay_ms = (unsigned long) min((unsigned long)10000,max((unsigned long)10,(unsigned long)segment_delay_ms));  // max delay 10s

      on_time_ms = top[_onTime] | on_time_ms/1000;
      on_time_ms = min(900,max(10,(int)on_time_ms)) * 1000; // min 10s, max 15min

      useUSSensorTop     = top[_useTopUltrasoundSensor] | useUSSensorTop;
      topPIRorTriggerPin = top[_topPIRorTrigger_pin] | topPIRorTriggerPin;
      topEchoPin         = top[_topEcho_pin] | topEchoPin;
      topAPinInvert      = top[_topPIRorTrigger_pin_invert] | topAPinInvert;
     
      useUSSensorBottom     = top[_useBottomUltrasoundSensor] | useUSSensorBottom;
      bottomPIRorTriggerPin = top[_bottomPIRorTrigger_pin] | bottomPIRorTriggerPin;
      bottomEchoPin         = top[_bottomEcho_pin] | bottomEchoPin;
      bottomAPinInvert      = top[_bottomPIRorTrigger_pin_invert] | bottomAPinInvert;

      topMaxDist    = top[_topEchoCm] | topMaxDist;
      topMaxDist    = min(150,max(30,(int)topMaxDist));     // max distance ~1.5m (a lag of 9ms may be expected)
      bottomMaxDist = top[_bottomEchoCm] | bottomMaxDist;
      bottomMaxDist = min(150,max(30,(int)bottomMaxDist));  // max distance ~1.5m (a lag of 9ms may be expected)

      togglePower = top[_togglePower] | togglePower;  // staircase toggles power on/off

      haAutodiscovery = top[_haAutodiscovery] | haAutodiscovery;

      usePositionSensor   = top[_usePositionSensor] | usePositionSensor;
      positionTriggerPin  = top[_positionTrigger_pin] | positionTriggerPin;
      positionEchoPin     = top[_positionEcho_pin] | positionEchoPin;
      positionSensorAtTop = top[_positionSensorAtTop] | positionSensorAtTop;
      stairsLength = top[_stairsLength] | stairsLength;
      stairsLength = min(400,max(50,(int)stairsLength));    // sensor range is 4m (a lag of 24ms may be expected)
      stepsAheadUp   = top[_stepsAheadUp] | stepsAheadUp;
      stepsAheadUp   = min(50,max(0,(int)stepsAheadUp));
      stepsAheadDown = top[_stepsAheadDown] | stepsAheadDown;
      stepsAheadDown = min(50,max(0,(int)stepsAheadDown));
      invite_time_ms = top[_inviteTime] | invite_time_ms/1000;
      invite_time_ms = min(900,max(1,(int)invite_time_ms)) * 1000; // min 1s, max 15min
      positionSensorMqtt = top[_positionSensorMqtt] | positionSensorMqtt;

      DEBUG_PRINT(FPSTR(_name));
      if (!initDone) {
        // first run: reading from cfg.json
        DEBUG_PRINTLN(" config loaded.");
      } else {
        // changing parameters from settings page
        DEBUG_PRINTLN(" config (re)loaded.");
        bool changed = false;
        if ((oldUseUSSensorTop != useUSSensorTop) ||
            (oldUseUSSensorBottom != useUSSensorBottom) ||
            (oldTopAPin != topPIRorTriggerPin) ||
            (oldTopBPin != topEchoPin) ||
            (oldBottomAPin != bottomPIRorTriggerPin) ||
            (oldBottomBPin != bottomEchoPin) ||
            (oldUsePositionSensor != usePositionSensor) ||
            (oldPositionAPin != positionTriggerPin) ||
            (oldPositionBPin != positionEchoPin)) {
          changed = true;
          PinManager::deallocatePin(oldTopAPin, PinOwner::UM_AnimatedStaircase);
          PinManager::deallocatePin(oldTopBPin, PinOwner::UM_AnimatedStaircase);
          PinManager::deallocatePin(oldBottomAPin, PinOwner::UM_AnimatedStaircase);
          PinManager::deallocatePin(oldBottomBPin, PinOwner::UM_AnimatedStaircase);
          if (oldUsePositionSensor) { // not allocated otherwise
            PinManager::deallocatePin(oldPositionAPin, PinOwner::UM_AnimatedStaircase);
            PinManager::deallocatePin(oldPositionBPin, PinOwner::UM_AnimatedStaircase);
          }
        }
        if (changed) setup();
        if (haAutodiscovery || oldHaAutodiscovery) nextDiscoveryEntity = 0; // add or remove entities
      }
      // use "return !top["newestParameter"].isNull();" when updating Usermod with new features
      return !top[_haAutodiscovery].isNull();
    }

    /*
    * Shows the delay between steps and power-off time in the "info"
    * tab of the web-UI.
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
      uiDomString += FPSTR(_enabled);
      uiDomString += enabled ? ":false}});\">" : ":true}});\">";
      uiDomString += "<i class=\"icons ";
      uiDomString += enabled ? "on" : "off";
      uiDomString += "\">&#xe08f;</i></button>";
      if (hasPositionSensor()) {
        // helps to find the right stairs length
        uiDomString += " ";
        uiDomString += positionCm;
        uiDomString += " cm";
      }
      infoArr.add(uiDomString);
    }
};


static Animated_Staircase animated_staircase;
REGISTER_USERMOD(animated_staircase);