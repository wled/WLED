#include "ina2xx_v2.h"

const char UsermodINA2xx::_name[] PROGMEM = "INA2xx";

UsermodINA2xx ina2xx_v2;
REGISTER_USERMOD(ina2xx_v2);

#ifdef ARDUINO_ARCH_ESP32
	// true if the lock was taken; only then may the caller access the shared state and unlock
	#define INA2XX_RESTORE_LOCK()   (xSemaphoreTake(restoreMutex, pdMS_TO_TICKS(INA2XX_LOCK_TIMEOUT_MS)) == pdTRUE)
	#define INA2XX_RESTORE_UNLOCK() xSemaphoreGive(restoreMutex)
#else
	#define INA2XX_RESTORE_LOCK()   (true)
	#define INA2XX_RESTORE_UNLOCK() do {} while (0)
#endif

// Function to truncate decimals based on the configured decimal factor
float UsermodINA2xx::roundDecimals(float val) {
	if (_decimalFactor == 0) {
		return roundf(val);
	}

	static const float factorLUT[4] = {1.f, 10.f, 100.f, 1000.f};
	float factor = (_decimalFactor <= 3) ? factorLUT[_decimalFactor]
									: powf(10.0f, _decimalFactor);

	return roundf(val * factor) / factor;
}

// A value counts as changed when it moved by more than changeThresholdPct percent of the
// last published value. The absolute floor of 0.01 (V, A or W) keeps noise around zero
// from triggering a publish on every check.
bool UsermodINA2xx::hasSignificantChange(float oldValue, float newValue) {
	static constexpr float absoluteFloor = 0.01f;
	float diff = fabsf(oldValue - newValue);
	float threshold = fabsf(oldValue) * changeThresholdPct / 100.0f;
	if (threshold < absoluteFloor) threshold = absoluteFloor;
	bool changed = diff > threshold;
	if (changed) {
		_logUsermodInaSensor("Significant change detected: old=%.6f, new=%.6f, diff=%.6f, threshold=%.6f", oldValue, newValue, diff, threshold);
	}
	return changed;
}

// Only the base-unit readings are compared. current_mA, power_mW and the shunt voltage (mV)
// are derived from them and only scaled by 1000, so comparing them would let sensor noise
// trigger a publish on every check.
bool UsermodINA2xx::hasValueChanged() {
	bool changed = hasSignificantChange(last_sent_busVoltage, busVoltage) ||
		hasSignificantChange(last_sent_loadVoltage, loadVoltage) ||
		hasSignificantChange(last_sent_current, current) ||
		hasSignificantChange(last_sent_power, power) ||
		(last_sent_overflow != overflow);

		if (changed) {
			_logUsermodInaSensor("Values changed, need to publish");
		}
		return changed;
}

// Energy values from MQTT or the JSON API must be finite, not negative and plausible
static bool isPlausibleEnergy(double kWh) {
	return !isnan(kWh) && kWh >= 0.0 && kWh <= INA2XX_MAX_PLAUSIBLE_KWH; // inf fails the upper bound
}

bool UsermodINA2xx::isTimeValid() const {
	return localTime >= 1577836800UL && localTime <= 4102444800UL;
}

void UsermodINA2xx::applyMqttRestoreIfReady() {
	// No retained state with energy fields arrived (first boot, or it was deleted): count from the current values.
	// Only loop() sets mqttStateRestored, and once it is set the callback hands over nothing more.
	if (mqttStateRestored) {
		return;
	}
	// Already added to the counters, only the shared flags are left (lock was busy last time)
	if (mqttRestoreApplied) {
		finishMqttRestore();
		return;
	}

	// Decided under the lock: either the callback handed over a state first (applied below),
	// or the timeout wins and the callback then drops a late message.
	// While pending, the callback does not touch mqttRestoreData.
	if (!INA2XX_RESTORE_LOCK()) {
		return; // busy, retried on the next loop()
	}
	bool pending = mqttRestorePending;
	// The retained state can only arrive while enabled and connected. Otherwise stop waiting, so an
	// outage never counts as "no retained state"; the next subscribe starts the full timeout again.
	if (!enabled || !WLED_MQTT_CONNECTED) mqttRestoreWaiting = false;
	bool timedOut = !pending && mqttRestoreWaiting && !mqttSetupPending &&
		millis() - mqttRestoreWaitStart > INA2XX_RESTORE_TIMEOUT_MS;
	if (timedOut) {
		mqttStateRestored = true;
		mqttRestoreWaiting = false;
	}
	INA2XX_RESTORE_UNLOCK();

	if (timedOut) {
		mqttDataPublished = false; // publish (retained, with energy fields) on the next check, also with heartbeat 0
		_logUsermodInaSensor("No retained energy state received, counting from current values");
		return;
	}
	if (!pending) {
		return;
	}

	if (!isTimeValid()) {
		if (!mqttRestoreDeferredLogged) {
			_logUsermodInaSensor("Deferring MQTT energy restore until time sync is valid");
			mqttRestoreDeferredLogged = true;
		}
		return;
	}

	mqttRestoreDeferredLogged = false;
	// The local counters hold samples since boot. If the day or month changed since the last
	// sample, start the new window first, so no sample from the previous day or month is kept.
	rollEnergyWindows();
	long currentDay = localTime / 86400;
	long currentMonth = year(localTime) * 12 + month(localTime) - 1;

	if (mqttRestoreData.hasTotalEnergy) {
		totalEnergy_kWh += mqttRestoreData.totalEnergy;
		_logUsermodInaSensor("Applied total energy from MQTT: +%.6f kWh => %.6f kWh",
			mqttRestoreData.totalEnergy, totalEnergy_kWh);
	}

	auto restoredDailyDay = [&]() {
		if (mqttRestoreData.hasDailyResetTime) {
			return static_cast<long>(mqttRestoreData.dailyResetTime);
		}
		if (mqttRestoreData.hasDailyResetTimestamp) {
			return static_cast<long>(mqttRestoreData.dailyResetTimestamp / 86400UL);
		}
		return static_cast<long>(dailyResetTime);
	};

	auto dailyResetMatches = [&]() {
		if (mqttRestoreData.hasDailyResetTime) {
			return static_cast<long>(mqttRestoreData.dailyResetTime) == currentDay;
		}
		if (mqttRestoreData.hasDailyResetTimestamp) {
			return static_cast<long>(mqttRestoreData.dailyResetTimestamp / 86400UL) == currentDay;
		}
		if (dailyResetTime != 0) {
			return static_cast<long>(dailyResetTime) == currentDay;
		}
		return true; // no reset info available, assume same day
	};

	if (mqttRestoreData.hasDailyEnergy) {
		if (dailyResetMatches()) {
			dailyEnergy_kWh += mqttRestoreData.dailyEnergy;
			_logUsermodInaSensor("Applied daily energy from MQTT: +%.6f kWh => %.6f kWh",
				mqttRestoreData.dailyEnergy, dailyEnergy_kWh);
			if (mqttRestoreData.hasDailyResetTime) {
				dailyResetTime = mqttRestoreData.dailyResetTime;
			}
			if (mqttRestoreData.hasDailyResetTimestamp) {
				dailyResetTimestamp = mqttRestoreData.dailyResetTimestamp;
			}
		} else {
			long restoredDay = restoredDailyDay();
			if (restoredDay > currentDay) {
				dailyEnergy_kWh += mqttRestoreData.dailyEnergy;
				dailyResetTime = currentDay;
				dailyResetTimestamp = localTime - (localTime % 86400UL);
				_logUsermodInaSensor("Restored daily energy with future reset; clamping reset window to today.");
			} else {
				dailyResetTime = currentDay;
				dailyResetTimestamp = localTime - (localTime % 86400UL);
				_logUsermodInaSensor("Skipped daily MQTT restore (different day). Resetting daily window to today.");
			}
		}
	}

	auto restoredMonthlyId = [&]() {
		if (mqttRestoreData.hasMonthlyResetTime) {
			return static_cast<long>(mqttRestoreData.monthlyResetTime);
		}
		if (mqttRestoreData.hasMonthlyResetTimestamp) {
			return static_cast<long>(year(mqttRestoreData.monthlyResetTimestamp)) * 12L +
				static_cast<long>(month(mqttRestoreData.monthlyResetTimestamp)) - 1L;
		}
		return static_cast<long>(monthlyResetTime);
	};

	auto monthlyResetMatches = [&]() {
		if (mqttRestoreData.hasMonthlyResetTime) {
			return static_cast<long>(mqttRestoreData.monthlyResetTime) == currentMonth;
		}
		if (mqttRestoreData.hasMonthlyResetTimestamp) {
			long restoredMonth = year(mqttRestoreData.monthlyResetTimestamp) * 12 +
				month(mqttRestoreData.monthlyResetTimestamp) - 1;
			return restoredMonth == currentMonth;
		}
		if (monthlyResetTime != 0) {
			return static_cast<long>(monthlyResetTime) == currentMonth;
		}
		return true; // no reset info available, assume same month
	};

	if (mqttRestoreData.hasMonthlyEnergy) {
		if (monthlyResetMatches()) {
			monthlyEnergy_kWh += mqttRestoreData.monthlyEnergy;
			_logUsermodInaSensor("Applied monthly energy from MQTT: +%.6f kWh => %.6f kWh",
				mqttRestoreData.monthlyEnergy, monthlyEnergy_kWh);
			if (mqttRestoreData.hasMonthlyResetTime) {
				monthlyResetTime = mqttRestoreData.monthlyResetTime;
			}
			if (mqttRestoreData.hasMonthlyResetTimestamp) {
				monthlyResetTimestamp = mqttRestoreData.monthlyResetTimestamp;
			}
		} else {
			long restoredMonth = restoredMonthlyId();
			if (restoredMonth > currentMonth) {
				monthlyEnergy_kWh += mqttRestoreData.monthlyEnergy;
				monthlyResetTime = currentMonth;
				monthlyResetTimestamp = localTime - ((day(localTime) - 1) * 86400UL) - (localTime % 86400UL);
				_logUsermodInaSensor("Restored monthly energy with future reset; clamping reset window to current month.");
			} else {
				monthlyResetTime = currentMonth;
				monthlyResetTimestamp = localTime - ((day(localTime) - 1) * 86400UL) - (localTime % 86400UL);
				_logUsermodInaSensor("Skipped monthly MQTT restore (different month). Resetting monthly window to current month.");
			}
		}
	}

	// Never apply twice: until the flags are cleared, mqttRestorePending stays set,
	// so the callback hands over nothing new.
	mqttRestoreApplied = true;
	finishMqttRestore();
}

// Clears the shared restore flags after the restore was applied. Retried from loop() while the lock is busy.
void UsermodINA2xx::finishMqttRestore() {
	if (!INA2XX_RESTORE_LOCK()) {
		return;
	}
	mqttStateRestored = true;
	mqttRestorePending = false;
	mqttRestoreWaiting = false;
	mqttRestoreData = MqttRestoreData{};
	INA2XX_RESTORE_UNLOCK();
	mqttRestoreApplied = false;
	mqttDataPublished = false; // publish (retained, with energy fields) on the next check, also with heartbeat 0
	_logUsermodInaSensor("MQTT energy restore applied");
}

// Update INA2xx settings and reinitialize sensor if necessary
bool UsermodINA2xx::updateINA2xxSettings() {
	_logUsermodInaSensor("Updating INA2xx sensor settings");

	// Validate I2C pins; if invalid, disable usermod and log message
	if (i2c_scl < 0 || i2c_sda < 0) {
		enabled = false;
		_logUsermodInaSensor("INA2xx disabled: Invalid I2C pins. Check global I2C settings.");
		return false;
	}
	_logUsermodInaSensor("Using I2C SDA: %d", i2c_sda);
	_logUsermodInaSensor("Using I2C SCL: %d", i2c_scl);

	// Reinitialize the INA2xx instance with updated settings
	if (_ina2xx != nullptr) {
		_logUsermodInaSensor("Freeing existing INA2xx instance");
		delete _ina2xx;
		_ina2xx = nullptr;
	}
	lastPublishTime = 0; // do not integrate energy across the gap

	if (!enabled) return true;

	_logUsermodInaSensor("Creating new INA2xx instance with address 0x%02X", _i2cAddress);
	_ina2xx = new INA_SENSOR_CLASS(_i2cAddress);

	if (!_ina2xx) {
		_logUsermodInaSensor("Failed to allocate memory for INA2xx sensor!");
		scheduleInitRetry();
		return false;
	}

	_logUsermodInaSensor("Initializing INA2xx sensor");
	if (!_ina2xx->init()) {
		_logUsermodInaSensor("INA2xx initialization failed!");
		delete _ina2xx;
		_ina2xx = nullptr;
		if (!i2cScanDone) {
			i2cScanDone = true;
			_logUsermodInaSensor("Scanning I2C bus to identify connected devices...");
			scanI2CDevices();
		}
		scheduleInitRetry();
		return false;
	}
	initRetryDelay = 0;

#if INA_SENSOR_TYPE == 219
	_logUsermodInaSensor("Setting correction factor to %.4f", correctionFactor);
	_ina2xx->setCorrectionFactor(correctionFactor); // setPGain() re-applies it to the new calibration value

	_logUsermodInaSensor("Setting shunt resistor to %.4f Ohms", shuntResistor);
	_ina2xx->setShuntSizeInOhms(shuntResistor);

	_logUsermodInaSensor("Setting ADC mode to %d", conversionTime);
	_ina2xx->setADCMode(conversionTime);

	_logUsermodInaSensor("Setting PGA gain to %d", pGain);
	_ina2xx->setPGain(pGain);

	_logUsermodInaSensor("Setting bus range to %d", busRange);
	_ina2xx->setBusRange(busRange);

	_logUsermodInaSensor("Setting shunt voltage offset to %.3f mV", shuntVoltOffset_mV);
	_ina2xx->setShuntVoltOffset_mV(shuntVoltOffset_mV);

#elif INA_SENSOR_TYPE == 226

	_ina2xx->setMeasureMode(CONTINUOUS);
	_ina2xx->setAverage(average); 
	_ina2xx->setConversionTime(conversionTime);
	_ina2xx->setResistorRange(shuntResistor,currentRange); // choose resistor 100 mOhm (default )and gain range up to 10 A (1.3A default)
	// setResistorRange() writes the uncorrected calibration value, so the factor must come after it
	_logUsermodInaSensor("Setting correction factor to %.4f", correctionFactor);
	_ina2xx->setCorrectionFactor(correctionFactor);

	_ina2xx->readAndClearFlags();
#endif

	_logUsermodInaSensor("INA2xx sensor configured successfully");
	return true;
}

// Sanitize the mqttClientID by replacing invalid characters.
String UsermodINA2xx::sanitizeMqttClientID(const String &clientID) {
	String sanitizedID;
	_logUsermodInaSensor("Sanitizing MQTT client ID: %s", clientID.c_str());

	for (unsigned int i = 0; i < clientID.length(); i++) {
		char c = clientID[i];

		// Handle common accented characters using simple mapping
		if (c == '\xC3' && i + 1 < clientID.length()) {
			char next = clientID[i + 1];
			if (next == '\xBC' || next == '\x9C') { // ü or Ü
				sanitizedID += (next == '\xBC' ? "u" : "U");
				i++;
				continue;
			} else if (next == '\xA4' || next == '\xC4') { // ä or Ä
				sanitizedID += (next == '\xA4' ? "a" : "A");
				i++;
				continue;
			} else if (next == '\xB6' || next == '\xD6') { // ö or Ö
				sanitizedID += (next == '\xB6' ? "o" : "O");
				i++;
				continue;
			} else if (next == '\x9F') { // ß
				sanitizedID += "s";
				i++;
				continue;
			}
		}
		// Allow valid characters [a-zA-Z0-9_-]
		if ((c >= 'a' && c <= 'z') ||
				(c >= 'A' && c <= 'Z') ||
				(c >= '0' && c <= '9') ||
				c == '-' || c == '_') {
			sanitizedID += c;
		} else { // Replace any other invalid character with an underscore
			sanitizedID += '_';
		}
	}
	_logUsermodInaSensor("Sanitized MQTT client ID: %s", sanitizedID.c_str());
	return sanitizedID;
}

/**
** Function to update energy calculations based on power and duration
**/
void UsermodINA2xx::updateEnergy(float power, unsigned long durationMs) {
	double durationHours = durationMs / 3600000.0; // Milliseconds to hours
	_logUsermodInaSensor("Updating energy - Power: %.3f W, Duration: %lu ms (%.6f hours)", power, durationMs, durationHours);

	// Skip time-based resets if time seems invalid (before 2020 or unrealistic future)
	if (!isTimeValid()) { // Jan 1 2020 to Jan 1 2100
		_logUsermodInaSensor("SKIPPED: Invalid time detected (%lu), waiting for NTP sync", localTime);
		return;
	}

	double energy_kWh = 0.0;
	if (power < 0.01f) {
		_logUsermodInaSensor("Power too low (%.3f W) – skipping accumulation.", power);
	} else {
		energy_kWh = (power / 1000.0f) * durationHours; // Watts to kilowatt-hours (kWh)
		_logUsermodInaSensor("Calculated energy: %.6f kWh", energy_kWh);

		// Skip negative values or unrealistic spikes
		if (energy_kWh < 0 || energy_kWh > 10.0f) { // 10 kWh in a few seconds is unrealistic
			_logUsermodInaSensor("SKIPPED: Energy value out of range (%.6f kWh)", energy_kWh);
			energy_kWh = 0.0f;
		}
	}

	if (energy_kWh > 0.0f) {
		totalEnergy_kWh += energy_kWh; // Update total energy consumed
		_logUsermodInaSensor("Total energy updated to: %.6f kWh", totalEnergy_kWh);

		// Sanity check on accumulated total (e.g., 100,000 kWh = ~11 years at 1kW continuous)
		if (totalEnergy_kWh > 100000.0f) {
			_logUsermodInaSensor("WARNING: Total energy suspiciously high (%.6f kWh), possible corruption", totalEnergy_kWh);
		}
	}

	rollEnergyWindows();
	dailyEnergy_kWh += energy_kWh;
	_logUsermodInaSensor("Daily energy updated to: %.6f kWh", dailyEnergy_kWh);
	monthlyEnergy_kWh += energy_kWh;
	_logUsermodInaSensor("Monthly energy updated to: %.6f kWh", monthlyEnergy_kWh);
}

/**
** Start a new daily/monthly window when the day or month changed. Needs a valid localTime.
**/
void UsermodINA2xx::rollEnergyWindows() {
	// Calculate day identifier (days since epoch)
	long currentDay = localTime / 86400;
	_logUsermodInaSensor("Current day: %ld, Last reset day: %lu", currentDay, dailyResetTime);

	// --- initialize reset values if they are unset (first run) ---
	if (dailyResetTime == 0) {
		dailyResetTime = currentDay;
		// Calculate midnight timestamp for current day
		dailyResetTimestamp = localTime - (localTime % 86400UL);
		_logUsermodInaSensor("Initializing daily reset: day=%ld, ts=%lu", dailyResetTime, dailyResetTimestamp);
	}

	// Fix for missing dailyResetTimestamp when dailyResetTime was already restored
	if (dailyResetTimestamp == 0 && dailyResetTime != 0) {
		dailyResetTimestamp = localTime - (localTime % 86400UL);
		_logUsermodInaSensor("Fixing missing daily reset timestamp: ts=%lu", dailyResetTimestamp);
	}

	// Reset daily energy whenever day marker does not match current day
	if (static_cast<unsigned long>(currentDay) != dailyResetTime) {
		_logUsermodInaSensor("Resetting daily energy counter (day marker mismatch: now=%ld, last=%lu)", currentDay, dailyResetTime);
		dailyEnergy_kWh = 0;
		dailyResetTime = currentDay;
		// Set timestamp to midnight of the current day
		dailyResetTimestamp = localTime - (localTime % 86400UL);
	}

	// Calculate month identifier (year*12 + month)
	long currentMonth = year(localTime) * 12 + month(localTime) - 1; // month() is 1-12
	_logUsermodInaSensor("Current month: %ld, Last reset month: %lu", currentMonth, monthlyResetTime);

	if (monthlyResetTime == 0) {
		monthlyResetTime = currentMonth;
		// Calculate midnight timestamp for first day of current month
		// Formula: subtract (current_day - 1) days worth of seconds, then subtract time-of-day
		monthlyResetTimestamp = localTime - ((day(localTime) - 1) * 86400UL) - (localTime % 86400UL);
		_logUsermodInaSensor("Initializing monthly reset: month=%ld, ts=%lu", monthlyResetTime, monthlyResetTimestamp);
	}

	// Fix for missing monthlyResetTimestamp when monthlyResetTime was already restored
	if (monthlyResetTimestamp == 0 && monthlyResetTime != 0) {
		monthlyResetTimestamp = localTime - ((day(localTime) - 1) * 86400UL) - (localTime % 86400UL);
		_logUsermodInaSensor("Fixing missing monthly reset timestamp: ts=%lu", monthlyResetTimestamp);
	}

	// Reset monthly energy whenever month marker does not match current month
	if (static_cast<unsigned long>(currentMonth) != monthlyResetTime) {
		_logUsermodInaSensor("Resetting monthly energy counter (month marker mismatch: now=%ld, last=%lu)", currentMonth, monthlyResetTime);
		monthlyEnergy_kWh = 0;
		monthlyResetTime = currentMonth;

		// Calculate midnight timestamp for first day of current month
		// Formula: subtract (current_day - 1) days worth of seconds, then subtract time-of-day
		monthlyResetTimestamp = localTime - ((day(localTime) - 1) * 86400UL) - (localTime % 86400UL);
	}
}

#ifndef WLED_DISABLE_MQTT
/**
** Function to publish INA2xx sensor data to MQTT
**/
bool UsermodINA2xx::publishMqtt(float shuntVoltage, float busVoltage, float loadVoltage,
				float current, float current_mA, float power,
				float power_mW, bool overflow) {
	if (!WLED_MQTT_CONNECTED) {
		_logUsermodInaSensor("MQTT not connected, skipping publish");
		return false;
	}

	// Create a JSON document to hold sensor data
	StaticJsonDocument<1024> jsonDoc;

	// Populate the JSON document with sensor readings
	jsonDoc["shunt_voltage_mV"] = shuntVoltage;
	jsonDoc["bus_voltage_V"] = busVoltage;
	jsonDoc["load_voltage_V"] = loadVoltage;
	jsonDoc["current_A"] = current;
	jsonDoc["current_mA"] = current_mA;
	jsonDoc["power_W"] = power;
	jsonDoc["power_mW"] = power_mW;
	jsonDoc["overflow"] = overflow;
	jsonDoc["shunt_resistor_Ohms"] = shuntResistor;

	if (mqttStateRestored) { // only add energy_kWh fields after retained state arrives from mqtt
		// Energy calculations
		jsonDoc["daily_energy_kWh"] = dailyEnergy_kWh;
		jsonDoc["monthly_energy_kWh"] = monthlyEnergy_kWh;
		jsonDoc["total_energy_kWh"] = totalEnergy_kWh;

		jsonDoc["dailyResetTime"] = dailyResetTime;
		jsonDoc["monthlyResetTime"] = monthlyResetTime;
		jsonDoc["dailyResetTimestamp"] = dailyResetTimestamp;
		jsonDoc["monthlyResetTimestamp"] = monthlyResetTimestamp;
	} else {
		_logUsermodInaSensor("Skipping energy fields until MQTT state restored");
	}

	// Serialize the JSON document into a character buffer
	char buffer[1024];
	size_t payload_size = serializeJson(jsonDoc, buffer, sizeof(buffer));

	if (payload_size >= sizeof(buffer) - 1) {
		_logUsermodInaSensor("JSON serialization truncated – buffer too small (%u bytes)", sizeof(buffer));
	}

	// Construct the MQTT topic using the device topic
	char topic[128];
	snprintf_P(topic, sizeof(topic), "%s/sensor/ina2xx", mqttDeviceTopic);
	_logUsermodInaSensor("MQTT topic: %s", topic);

	// Publish the serialized JSON data to the specified MQTT topic.
	// Retain only once the energy fields are included: a retained message without them
	// would replace the stored totals on the broker before we have read them back.
	if (mqtt->publish(topic, 0, mqttStateRestored, buffer, payload_size) == 0) { // 0 = not queued (disconnected or low memory)
		_logUsermodInaSensor("MQTT publish failed, retrying on the next check");
		return false;
	}
	_logUsermodInaSensor("MQTT publish complete, payload size: %d bytes", payload_size);
	return true;
}

/**
** Function to create Home Assistant sensor configuration
**/
bool UsermodINA2xx::mqttCreateHassSensor(const String &name, const String &topic,
						const String &deviceClass, const String &unitOfMeasurement,
						const String &jsonKey, const String &SensorType) {
	String sanitizedName = name;
	sanitizedName.replace(' ', '-');
	_logUsermodInaSensor("Creating HA sensor: %s", sanitizedName.c_str());

	String sanitizedMqttClientID = sanitizeMqttClientID(mqttClientID);
	sanitizedMqttClientID += "-" + String(escapedMac.c_str());

	// Create a JSON document for the sensor configuration
	StaticJsonDocument<1024> doc;

	// Populate the JSON document with sensor configuration details
	doc[F("name")] = name;
	doc[F("stat_t")] = topic;

	String uid = escapedMac.c_str();
	uid += "_" + sanitizedName;
	doc[F("uniq_id")] = uid;
	_logUsermodInaSensor("Sensor unique ID: %s", uid.c_str());
	// Energy keys are only published after the retained MQTT state is restored (see
	// publishMqtt). Until then they are missing from the payload; default('') makes HA
	// ignore the empty state and keep the last value instead of logging a template error.
	bool isEnergyKey = (jsonKey == "daily_energy_kWh" || jsonKey == "monthly_energy_kWh" || jsonKey == "total_energy_kWh");
	if (isEnergyKey)
		doc[F("val_tpl")] = String("{{ value_json.") + jsonKey + String(" | default('') }}");
	else
		doc[F("val_tpl")] = String("{{ value_json.") + jsonKey + String(" }}");
	if (unitOfMeasurement != "")
		doc[F("unit_of_meas")] = unitOfMeasurement;
	if (deviceClass != "")
		doc[F("dev_cla")] = deviceClass;
	if (SensorType != "binary_sensor")
		doc[F("exp_aft")] = 1800;

	// --- set appropriate state_class and last_reset for energy/measurement sensors ---
	if (jsonKey == "total_energy_kWh") {
		// total energy never resets -> total_increasing
		doc[F("stat_cla")] = "total_increasing";
	} else if (jsonKey == "daily_energy_kWh" || jsonKey == "monthly_energy_kWh") {
		// daily/monthly energy resets -> use "total" with last_reset_value_template
		doc[F("stat_cla")] = "total";

		// Provide last_reset for daily/monthly
		// The reset timestamps hold local wall-clock time (WLED's localTime), not a UTC epoch.
		// timestamp_local would shift them by the UTC offset, so rebuild the date in HA's
		// time zone instead. Assumes HA and WLED use the same time zone.
		// Plain literals: ArduinoJson stores them by pointer instead of copying into doc.
		// Missing or 0 renders '', which HA skips quietly ("none" renders "None",
		// which HA logs as an invalid last_reset).
		if (jsonKey == "daily_energy_kWh") {
			doc[F("last_reset_value_template")] = INA2XX_LAST_RESET_TPL("dailyResetTimestamp");
		} else if (jsonKey == "monthly_energy_kWh") {
			doc[F("last_reset_value_template")] = INA2XX_LAST_RESET_TPL("monthlyResetTimestamp");
		}
	}
	else if (jsonKey == "current_A" || jsonKey == "current_mA" ||
			jsonKey == "power_W" || jsonKey == "power_mW" ||
			jsonKey == "bus_voltage_V" || jsonKey == "load_voltage_V" ||
			jsonKey == "shunt_voltage_mV") {
		doc[F("stat_cla")] = "measurement";
	}

	// Device details nested object
	JsonObject device = doc.createNestedObject(F("device"));
	device[F("name")] = serverDescription;
	device[F("ids")] = serverDescription;
	device[F("mf")] = F(WLED_BRAND);
	device[F("mdl")] = F(WLED_PRODUCT_NAME);
	device[F("sw")] = versionString;
	#ifdef ESP32
		device[F("hw")] = F("esp32");
	#else
		device[F("hw")] = F("esp8266");
	#endif
	JsonArray connections = device.createNestedArray(F("cns"));
	JsonArray macPair = connections.createNestedArray();
	macPair.add(F("mac"));
	macPair.add(WiFi.macAddress());

	// Serialize the JSON document into a temporary string
	char buffer[1024];
	size_t payload_size = serializeJson(doc, buffer, sizeof(buffer));

	if (payload_size >= sizeof(buffer) - 1) {
		_logUsermodInaSensor("HA config JSON truncated – buffer too small (%u bytes)", sizeof(buffer));
	}

	char topic_S[128];
	int length = snprintf_P(topic_S, sizeof(topic_S), "homeassistant/%s/%s/%s/config", SensorType.c_str(), sanitizedMqttClientID.c_str(), sanitizedName.c_str());
	if (length < 0 || static_cast<size_t>(length) >= sizeof(topic_S)) {
		_logUsermodInaSensor("HA topic truncated - potential buffer overflow");
	}

	// Debug output for the Home Assistant topic and configuration
	_logUsermodInaSensor("Topic: %s", topic_S);
	_logUsermodInaSensor("Buffer: %s", buffer);

	// Publish the sensor configuration to Home Assistant
	if (mqtt->publish(topic_S, 0, true, buffer, payload_size) == 0) {
		_logUsermodInaSensor("Home Assistant sensor %s not sent, retrying on the next check", sanitizedName.c_str());
		return false;
	}
	_logUsermodInaSensor("Home Assistant sensor %s created", sanitizedName.c_str());
	return true;
}

bool UsermodINA2xx::mqttRemoveHassSensor(const String &name, const String &SensorType) {
	String sanitizedName = name;
	sanitizedName.replace(' ', '-');
	_logUsermodInaSensor("Removing HA sensor: %s", sanitizedName.c_str());

	String sanitizedMqttClientID = sanitizeMqttClientID(mqttClientID);
	sanitizedMqttClientID += "-" + String(escapedMac.c_str());

	char sensorTopic[128];
	int length = snprintf_P(sensorTopic, sizeof(sensorTopic), "homeassistant/%s/%s/%s/config", SensorType.c_str(), sanitizedMqttClientID.c_str(), sanitizedName.c_str());
	if (length < 0 || static_cast<size_t>(length) >= sizeof(sensorTopic)) {
		_logUsermodInaSensor("HA sensor topic truncated - potential buffer overflow");
	}

	// Publish an empty message with retain to delete the sensor from Home Assistant
	if (mqtt->publish(sensorTopic, 0, true, "") == 0) {
		_logUsermodInaSensor("Removal of %s not sent, retrying on the next check", sensorTopic);
		return false;
	}
	_logUsermodInaSensor("Published empty message to remove sensor: %s", sensorTopic);
	return true;
}

/**
** Function to publish sensor data to MQTT
**/
bool UsermodINA2xx::onMqttMessage(char* topic, char* payload) {
	if (!WLED_MQTT_CONNECTED || !enabled) return false;

	// Check if the message is for the correct topic
	if (strstr(topic, "/sensor/ina2xx") != nullptr) {
		_logUsermodInaSensor("MQTT message received on INA2xx topic");
		StaticJsonDocument<512> jsonDoc;

		// Parse the JSON payload
		DeserializationError error = deserializeJson(jsonDoc, payload);
		if (error) {
			_logUsermodInaSensor("JSON Parse Error: %s", error.c_str());
			return false;
		}

		// Update the energy values
		// Only capture the first message: the callback runs on the AsyncTCP task, so
		// applying here would race loop() and add the restored values twice, and
		// re-capturing would let our own echo wipe a restore still waiting for NTP.
		// Messages without total_energy_kWh are our own pre-restore publishes; they must
		// not end the restore, or the totals restart from zero.
		// The restore flags are only checked under the lock below.
		if (jsonDoc.containsKey("total_energy_kWh")) {
			MqttRestoreData data; // filled here, handed over to loop() under the lock below

			if (jsonDoc.containsKey("daily_energy_kWh")) {
				double restored = jsonDoc["daily_energy_kWh"];
				if (isPlausibleEnergy(restored)) {
					data.hasDailyEnergy = true;
					data.dailyEnergy = restored;
				}
			}
			if (jsonDoc.containsKey("monthly_energy_kWh")) {
				double restored = jsonDoc["monthly_energy_kWh"];
				if (isPlausibleEnergy(restored)) {
					data.hasMonthlyEnergy = true;
					data.monthlyEnergy = restored;
				}
			}
			if (jsonDoc.containsKey("total_energy_kWh")) {
				double restored = jsonDoc["total_energy_kWh"];
				if (isPlausibleEnergy(restored)) {
					data.hasTotalEnergy = true;
					data.totalEnergy = restored;
				}
			}
			if (jsonDoc.containsKey("dailyResetTime")) {
				uint32_t restored = jsonDoc["dailyResetTime"].as<uint32_t>();
				if (restored > 0 && restored < 1000000) { // reasonable day count since epoch
					data.hasDailyResetTime = true;
					data.dailyResetTime = restored;
				}
			}
			if (jsonDoc.containsKey("monthlyResetTime")) {
				uint32_t restored = jsonDoc["monthlyResetTime"].as<uint32_t>();
				if (restored > 0 && restored < 100000) { // reasonable month count
					data.hasMonthlyResetTime = true;
					data.monthlyResetTime = restored;
				}
			}
			if (jsonDoc.containsKey("dailyResetTimestamp")) {
				uint32_t restored = jsonDoc["dailyResetTimestamp"].as<uint32_t>();
				if (restored >= 1577836800UL && restored <= 4102444800UL) {
					data.hasDailyResetTimestamp = true;
					data.dailyResetTimestamp = restored;
				}
			}
			if (jsonDoc.containsKey("monthlyResetTimestamp")) {
				uint32_t restored = jsonDoc["monthlyResetTimestamp"].as<uint32_t>();
				if (restored >= 1577836800UL && restored <= 4102444800UL) {
					data.hasMonthlyResetTimestamp = true;
					data.monthlyResetTimestamp = restored;
				}
			}

			if (data.hasTotalEnergy) {
				if (INA2XX_RESTORE_LOCK()) {
					if (!mqttStateRestored && !mqttRestorePending) {
						mqttRestoreData = data;
						mqttRestorePending = true; // applied from loop()
					}
					INA2XX_RESTORE_UNLOCK();
				} else {
					// Not handed over: re-subscribe from loop(), the broker then sends the retained state again
					mqttSetupPending = true;
					_logUsermodInaSensor("Restore lock busy, requesting the retained state again");
				}
			} else {
				_logUsermodInaSensor("Ignoring retained state with invalid total_energy_kWh");
			}
		}
		return true;
	}
	return false;
}

/**
** Subscribe to MQTT topic for controlling the usermod
**/
// Runs in the AsyncTCP task: only hand the (re)connect to loop(), which owns the publish state.
void UsermodINA2xx::onMqttConnect(bool sessionPresent) {
	if (!enabled) return;
	mqttSetupPending = true;
}

/**
** Handle an MQTT (re)connect in loop(): publish again and subscribe to the retained state
**/
void UsermodINA2xx::handleMqttConnect() {
	if (!WLED_MQTT_CONNECTED) return; // onMqttConnect() runs again on the next connect
	if (mqttDeviceTopic[0] != 0) {
		char subuf[64];
		snprintf_P(subuf, sizeof(subuf), PSTR("%s/sensor/ina2xx"), mqttDeviceTopic);
		if (mqtt->subscribe(subuf, 0) == 0) { // 0 = not sent
			mqttSetupPending = true; // retried on the next loop()
			return;
		}
		_logUsermodInaSensor("Subscribed to MQTT topic: %s", subuf);
		// Start the restore timeout only after a successful subscribe. If the retained state
		// already arrived, mqttRestorePending is set and the timeout is ignored.
		if (!INA2XX_RESTORE_LOCK()) {
			mqttSetupPending = true; // busy, retried on the next loop(); subscribing again is harmless
			return;
		}
		if (!mqttStateRestored) {
			mqttRestoreWaitStart = millis();
			mqttRestoreWaiting = true;
		}
		INA2XX_RESTORE_UNLOCK();
	}
	mqttDataPublished = false; // publish fresh data on the next check after (re)connect
	// Queued QoS-0 messages are dropped on disconnect, so re-send the discovery
	// configs (or their removal) after every (re)connect; both are retained.
	haDiscoverySent = !haDiscovery;
}
#endif

// Destructor to clean up INA2xx object
UsermodINA2xx::~UsermodINA2xx() {
	if (_ina2xx) {
		_logUsermodInaSensor("Cleaning up INA2xx sensor object");
		delete _ina2xx;
		_ina2xx = nullptr;
	}
}

// Setup function called once on boot or restart
void UsermodINA2xx::setup() {
	_logUsermodInaSensor("Setting up INA2xx sensor usermod");
#ifdef ARDUINO_ARCH_ESP32
	restoreMutex = xSemaphoreCreateMutexStatic(&restoreMutexBuffer); // before MQTT can connect; never fails
#endif
	initDone = updateINA2xxSettings();  // Configure INA2xx settings
	reinitPending = false; // readFromConfig() before setup() already set it; this init covers it
#if INA_SENSOR_TYPE == 226
	if (initDone && _ina2xx) {
		waitForFirstConversion(); // first data can be zero without this in continuous mode
	}
#endif
	if (initDone) {
		_logUsermodInaSensor("INA2xx setup complete and successful");
	} else {
		_logUsermodInaSensor("INA2xx setup failed");
	}
}

// Log every device that ACKs on the I2C bus; helps when the INA2xx is not found
void UsermodINA2xx::scanI2CDevices() {
	_logUsermodInaSensor("Scanning I2C bus (SDA: %d, SCL: %d)", i2c_sda, i2c_scl);
	int devicesFound = 0;
	for (uint8_t address = 1; address < 127; address++) {
		Wire.beginTransmission(address);
		if (Wire.endTransmission() == 0) {
			devicesFound++;
			_logUsermodInaSensor("Found I2C device at address: 0x%02X%s", address,
				(address == 0x40 || address == 0x41 || address == 0x44 || address == 0x45) ? " (could be INA219/INA226)" : "");
		}
	}
	if (devicesFound == 0) {
		_logUsermodInaSensor("No I2C devices found! Check wiring, pull-up resistors and the I2C pin configuration.");
	} else {
		_logUsermodInaSensor("I2C scan complete. Found %d device(s)", devicesFound);
	}
}

// Try the sensor again later, backing off from 30 s to 5 min
void UsermodINA2xx::scheduleInitRetry() {
	initDone = false;
	lastInitAttempt = millis();
	initRetryDelay = initRetryDelay == 0 ? INA2XX_INIT_RETRY_MIN_MS
		: (initRetryDelay >= INA2XX_INIT_RETRY_MAX_MS / 2 ? INA2XX_INIT_RETRY_MAX_MS : initRetryDelay * 2);
	lastPublishTime = 0; // do not integrate energy across the gap
	_logUsermodInaSensor("Retrying INA2xx init in %lu s", (unsigned long)(initRetryDelay / 1000));
}

#if INA_SENSOR_TYPE == 226
// Like INA226_WE::waitUntilConversionCompleted(), but with a deadline, so a sensor that
// stops answering cannot block setup() forever. One conversion covers bus and shunt
// voltage, each taking (conversion time x averages).
void UsermodINA2xx::waitForFirstConversion() {
	static const uint16_t convTimeUs[8] = {140, 204, 332, 588, 1100, 2116, 4156, 8244};
	static const uint16_t averages[8]   = {1, 4, 16, 64, 128, 256, 512, 1024};
	uint32_t conversionMs = 2UL * convTimeUs[conversionTime & 0x07] * averages[(average >> 9) & 0x07] / 1000UL;
	uint32_t deadlineMs = 2 * conversionMs + 100; // margin for clock tolerance and I2C time
	unsigned long start = millis();
	_ina2xx->readAndClearFlags(); // clears the conversion ready flag
	while (!_ina2xx->convAlert) {
		if (millis() - start > deadlineMs) {
			_logUsermodInaSensor("No conversion within %lu ms, continuing without waiting", (unsigned long)deadlineMs);
			return;
		}
		delay(1);
		_ina2xx->readAndClearFlags();
	}
}

// Returns true if the last transfer failed; the readings of that cycle are then discarded
bool UsermodINA2xx::checkForI2cErrors(){
  byte errorCode = _ina2xx->getI2cErrorCode();
  if(errorCode){
	    _logUsermodInaSensor("I2C error: %u", errorCode);
    switch(errorCode){
      case 1:
		_logUsermodInaSensor("Data too long to fit in transmit buffer");
        break;
      case 2:
		_logUsermodInaSensor("Received NACK on transmit of address");
        break;
      case 3: 
		_logUsermodInaSensor("Received NACK on transmit of data");
        break;
      case 4:
		_logUsermodInaSensor("Other error");
        break;
      case 5:
		_logUsermodInaSensor("Timeout");
        break;
      default: 
		_logUsermodInaSensor("Can't identify the error");
    }
		_logUsermodInaSensor("Discarding this reading and re-initializing the INA2xx");
		scheduleInitRetry();
		return true;
  }
  return false;
}
#endif

// True if the last register read failed. Only the INA226 driver reports I2C errors; it
// overwrites the code on every transfer, so this must be checked after each read.
bool UsermodINA2xx::readFailed() {
#if INA_SENSOR_TYPE == 226
	return checkForI2cErrors();
#else
	return false;
#endif
}

// Loop function called continuously
void UsermodINA2xx::loop() {
	applyMqttRestoreIfReady();

	// Settings changed in the web UI: re-create the sensor here, not in the web task
	if (reinitPending) {
		reinitPending = false;
		bool prevInitDone = initDone;
		initDone = updateINA2xxSettings();
		if (prevInitDone != initDone) {
			_logUsermodInaSensor("Sensor initialization %s", initDone ? "succeeded" : "failed");
		}
	}
#ifndef WLED_DISABLE_MQTT
	// MQTT (re)connected, or enabled while MQTT was already connected. Cleared before handling,
	// so a connect that sets it again meanwhile is handled on the next loop().
	// (No exchange(): the ESP8266 toolchain has no atomic read-modify-write.)
	if (mqttSetupPending) {
		mqttSetupPending = false;
		if (enabled) handleMqttConnect();
	}
#endif

	// Sensor missing at boot or dropped off the bus: retry instead of staying disabled
	if (enabled && !initDone && initRetryDelay != 0 && millis() - lastInitAttempt >= initRetryDelay) {
		_logUsermodInaSensor("Retrying INA2xx init");
		initDone = updateINA2xxSettings();
		if (initDone) {
			_logUsermodInaSensor("INA2xx sensor is back");
			lastCheck = millis() - checkInterval; // read right away
		}
	}

	// Check if the usermod is enabled and the check interval has elapsed
	if (!enabled || !initDone || !_ina2xx || millis() - lastCheck < checkInterval) {
		return;
	}

	lastCheck = millis();
	_logUsermodInaSensor("Reading sensor data at %lu ms", lastCheck);

	// Fetch sensor data; a failed read discards the whole cycle (not published, no energy)
	float rawShunt_mV = _ina2xx->getShuntVoltage_mV();
	if (readFailed()) return;
	float rawBus_V = _ina2xx->getBusVoltage_V();
	if (readFailed()) return;
	float rawCurrent_mA = _ina2xx->getCurrent_mA();
	if (readFailed()) return;
	float rawPower_mW = _ina2xx->getBusPower();
	if (readFailed()) return;

	shuntVoltage = roundDecimals(rawShunt_mV);
	busVoltage = roundDecimals(rawBus_V);
	current_mA = roundDecimals(rawCurrent_mA);
	current = roundDecimals(rawCurrent_mA / 1000.0); // Convert from mA to A

	power_mW = roundDecimals(rawPower_mW);
	power = roundDecimals(rawPower_mW / 1000.0); // Convert from mW to W
	float rawPower_W = rawPower_mW / 1000.0f; // unrounded, for the energy integration

	loadVoltage = roundDecimals(busVoltage + (shuntVoltage / 1000));

#if INA_SENSOR_TYPE == 219
	overflow = _ina2xx->getOverflow() != 0;
#elif INA_SENSOR_TYPE == 226
	_ina2xx->readAndClearFlags(); // the overflow flag is only refreshed by this call
	overflow     = _ina2xx->overflow;
	if (checkForI2cErrors()) return;
#endif

	_logUsermodInaSensor("Sensor readings - Shunt: %.3f mV, Bus: %.3f V, Load: %.3f V", shuntVoltage, busVoltage, loadVoltage);
	_logUsermodInaSensor("Sensor readings - Current: %.3f A (%.3f mA), Power: %.3f W (%.3f mW)", current, current_mA, power, power_mW);
	_logUsermodInaSensor("Overflow status: %s", overflow ? "TRUE" : "FALSE");

	// Update energy consumption
	if (lastPublishTime != 0) {
		// Handle millis() overflow when calculating duration
		unsigned long duration = (lastCheck >= lastPublishTime)
				? (lastCheck - lastPublishTime)
				: (0xFFFFFFFFUL - lastPublishTime + lastCheck + 1);
		// Negative power adds no energy, but updateEnergy() must still run for the day/month rollover
		if (rawPower_W < 0.0f) {
			_logUsermodInaSensor("Negative power %.3f W, counting it as 0", rawPower_W);
		}
		updateEnergy(rawPower_W > 0.0f ? rawPower_W : 0.0f, duration);
	} else {
		_logUsermodInaSensor("First reading - establishing baseline for energy calculation");
	}
	// No baseline before the time is synced: the first interval after the sync must not
	// include time from before it (updateEnergy() skips everything until then)
	lastPublishTime = isTimeValid() ? lastCheck : 0;

#ifndef WLED_DISABLE_MQTT
	// Publish sensor data via MQTT if connected and enabled
	if (WLED_MQTT_CONNECTED) {
		if (mqttPublish) {
			bool valueChanged = hasValueChanged();
			uint32_t heartbeatSeconds = heartbeatInterval;
			bool heartbeatDue = !mqttDataPublished ||
				(heartbeatSeconds > 0 && lastCheck - lastMqttPublish >= heartbeatSeconds * 1000UL);
			bool publishAlways = mqttPublishAlways;
			if (publishAlways || valueChanged || heartbeatDue) {
				_logUsermodInaSensor("Publishing MQTT data (always=%d, changed=%d, heartbeat=%d)", publishAlways, valueChanged, heartbeatDue);
				if (!publishMqtt(shuntVoltage, busVoltage, loadVoltage, current, current_mA, power, power_mW, overflow)) {
					return; // nothing marked as sent, so the next check publishes again
				}
				lastMqttPublish = lastCheck;
				mqttDataPublished = true;

				last_sent_busVoltage = busVoltage;
				last_sent_loadVoltage = loadVoltage;
				last_sent_current = current;
				last_sent_power = power;
				last_sent_overflow = overflow;

				mqttPublishSent = true;
			} else {
				_logUsermodInaSensor("No significant change in values, skipping MQTT publish");
			}
		} else if (mqttPublishSent) {
			_logUsermodInaSensor("MQTT publishing disabled, removing previous retained message");
			char sensorTopic[128];
			snprintf_P(sensorTopic, 127, "%s/sensor/ina2xx", mqttDeviceTopic);

			// Publishing an empty retained message to delete the sensor from Home Assistant
			if (mqtt->publish(sensorTopic, 0, true, "") != 0) {
				mqttPublishSent = false;
				mqttDataPublished = false;
			}
		}
	}

	// Publish Home Assistant discovery data if enabled
	if (haDiscovery && !haDiscoverySent) {
		if (WLED_MQTT_CONNECTED) {
			_logUsermodInaSensor("Setting up Home Assistant discovery");
			char topic[128];
			snprintf_P(topic, 127, "%s/sensor/ina2xx", mqttDeviceTopic); // Common topic for all INA2xx data

			// Not short-circuited: every sensor is sent each attempt; retained configs make repeats harmless
			bool ok = true;
			ok &= mqttCreateHassSensor(F("Current"), topic, F("current"), F("A"), F("current_A"), F("sensor"));
			ok &= mqttCreateHassSensor(F("Voltage"), topic, F("voltage"), F("V"), F("bus_voltage_V"), F("sensor"));
			ok &= mqttCreateHassSensor(F("Power"), topic, F("power"), F("W"), F("power_W"), F("sensor"));
			ok &= mqttCreateHassSensor(F("Shunt Voltage"), topic, F("voltage"), F("mV"), F("shunt_voltage_mV"), F("sensor"));
			ok &= mqttCreateHassSensor(F("Shunt Resistor"), topic, F(""), F("Ω"), F("shunt_resistor_Ohms"), F("sensor"));
			ok &= mqttCreateHassSensor(F("Overflow"), topic, F(""), F(""), F("overflow"), F("sensor"));
			ok &= mqttCreateHassSensor(F("Daily Energy"), topic, F("energy"), F("kWh"), F("daily_energy_kWh"), F("sensor"));
			ok &= mqttCreateHassSensor(F("Monthly Energy"), topic, F("energy"), F("kWh"), F("monthly_energy_kWh"), F("sensor"));
			ok &= mqttCreateHassSensor(F("Total Energy"), topic, F("energy"), F("kWh"), F("total_energy_kWh"), F("sensor"));

			haDiscoverySent = ok; // retried on the next check if any message was not sent
			_logUsermodInaSensor("Home Assistant discovery %s", ok ? "complete" : "incomplete, retrying");
		}
	} else if (!haDiscovery && haDiscoverySent) {
		if (WLED_MQTT_CONNECTED) {
			_logUsermodInaSensor("Removing Home Assistant discovery sensors");
			// Remove previously created sensors
			bool ok = true;
			ok &= mqttRemoveHassSensor(F("Current"), F("sensor"));
			ok &= mqttRemoveHassSensor(F("Voltage"), F("sensor"));
			ok &= mqttRemoveHassSensor(F("Power"), F("sensor"));
			ok &= mqttRemoveHassSensor(F("Shunt Voltage"), F("sensor"));
			ok &= mqttRemoveHassSensor(F("Shunt Resistor"), F("sensor"));
			ok &= mqttRemoveHassSensor(F("Overflow"), F("sensor"));
			ok &= mqttRemoveHassSensor(F("Daily Energy"), F("sensor"));
			ok &= mqttRemoveHassSensor(F("Monthly Energy"), F("sensor"));
			ok &= mqttRemoveHassSensor(F("Total Energy"), F("sensor"));

			haDiscoverySent = !ok; // retried on the next check if any message was not sent
			_logUsermodInaSensor("Home Assistant discovery removal %s", ok ? "complete" : "incomplete, retrying");
		}
	}
#endif
}

/**
** Add energy consumption data to a JSON object for reporting
**/
void UsermodINA2xx::addToJsonInfo(JsonObject &root) {
	JsonObject user = root[F("u")];
	if (user.isNull()) {
		user = root.createNestedObject(F("u"));
	}

	JsonArray energy_json = user.createNestedArray(F("INA2xx:"));

	if (!enabled || !initDone) {
		energy_json.add(F("disabled"));
		if (!alreadyLoggedDisabled) {
			_logUsermodInaSensor("Adding disabled status to JSON info");
			alreadyLoggedDisabled = true;
		}
		return;
	}
	alreadyLoggedDisabled = false;

	// File needs to be UTF-8 to show an arrow that points down and right instead of an question mark
	// Create a nested array for daily energy
	JsonArray dailyEnergy_json = user.createNestedArray(F("⤷ Daily Energy"));
	dailyEnergy_json.add(dailyEnergy_kWh);
	dailyEnergy_json.add(F(" kWh"));

	// Create a nested array for monthly energy
	JsonArray monthlyEnergy_json = user.createNestedArray(F("⤷ Monthly Energy"));
	monthlyEnergy_json.add(monthlyEnergy_kWh);
	monthlyEnergy_json.add(F(" kWh"));

	// Create a nested array for total energy
	JsonArray totalEnergy_json = user.createNestedArray(F("⤷ Total Energy"));
	totalEnergy_json.add(totalEnergy_kWh);
	totalEnergy_json.add(F(" kWh"));

	_logUsermodInaSensor("Added energy data to JSON info: daily=%.6f, monthly=%.6f, total=%.6f kWh", dailyEnergy_kWh, monthlyEnergy_kWh, totalEnergy_kWh);
}

/**
** Add the current state of energy consumption to a JSON object
**/
void UsermodINA2xx::addToJsonState(JsonObject& root) {
	if (!enabled) return;
	if (!initDone) {
		_logUsermodInaSensor("Not adding to JSON state - initialization not complete");
		return;
	}

	JsonObject usermod = root[FPSTR(_name)];
	if (usermod.isNull()) {
		usermod = root.createNestedObject(FPSTR(_name));
	}

	usermod["enabled"] = enabled.load();
	usermod["shuntVoltage_mV"] = shuntVoltage;
	usermod["busVoltage_V"] = busVoltage;
	usermod["loadVoltage_V"] = loadVoltage;
	usermod["current_A"] = current;
	usermod["current_mA"] = current_mA;
	usermod["power_W"] = power;
	usermod["power_mW"] = power_mW;
	usermod["overflow"] = overflow;
	usermod["totalEnergy_kWh"] = totalEnergy_kWh;
	usermod["dailyEnergy_kWh"] = dailyEnergy_kWh;
	usermod["monthlyEnergy_kWh"] = monthlyEnergy_kWh;
	usermod["dailyResetTime"] = dailyResetTime;
	usermod["monthlyResetTime"] = monthlyResetTime;
	usermod["dailyResetTimestamp"]   = dailyResetTimestamp;
	usermod["monthlyResetTimestamp"] = monthlyResetTimestamp;

	_logUsermodInaSensor("Added sensor readings to JSON state: V=%.3fV, I=%.3fA, P=%.3fW", loadVoltage, current, power);
}

/**
** Read energy consumption data from a JSON object
**/
void UsermodINA2xx::readFromJsonState(JsonObject& root) {
	if (!enabled) return;
	if (!initDone) { // Prevent crashes on boot if initialization is not done
		_logUsermodInaSensor("Not reading from JSON state - initialization not complete");
		return;
	}

	JsonObject usermod = root[FPSTR(_name)];
	if (!usermod.isNull()) {
		// Read values from JSON or retain existing values if not present.
		// "enabled" can only turn sampling off here; enabling needs the sensor init, which the usermod settings do.
		if (usermod.containsKey("enabled") && !(usermod["enabled"] | true)) {
			enabled = false;
			lastPublishTime = 0; // do not integrate energy across the disabled period
			_logUsermodInaSensor("Disabled via JSON state; enable it again in the usermod settings");
			return;
		}
		if (usermod.containsKey("totalEnergy_kWh")) {
			double v = usermod["totalEnergy_kWh"] | totalEnergy_kWh;
			if (!isPlausibleEnergy(v)) {
				_logUsermodInaSensor("Rejected invalid total energy from JSON");
			} else if (v != totalEnergy_kWh) {
				totalEnergy_kWh = v;
				_logUsermodInaSensor("Total energy updated from JSON: %.6f kWh", totalEnergy_kWh);
			}
		}

		if (usermod.containsKey("dailyEnergy_kWh")) {
			double v = usermod["dailyEnergy_kWh"] | dailyEnergy_kWh;
			if (!isPlausibleEnergy(v)) {
				_logUsermodInaSensor("Rejected invalid daily energy from JSON");
			} else if (v != dailyEnergy_kWh) {
				dailyEnergy_kWh = v;
				_logUsermodInaSensor("Daily energy updated from JSON: %.6f kWh", dailyEnergy_kWh);
			}
		}

		if (usermod.containsKey("monthlyEnergy_kWh")) {
			double v = usermod["monthlyEnergy_kWh"] | monthlyEnergy_kWh;
			if (!isPlausibleEnergy(v)) {
				_logUsermodInaSensor("Rejected invalid monthly energy from JSON");
			} else if (v != monthlyEnergy_kWh) {
				monthlyEnergy_kWh = v;
				_logUsermodInaSensor("Monthly energy updated from JSON: %.6f kWh", monthlyEnergy_kWh);
			}
		}

		if (usermod.containsKey("dailyResetTime")) {
			unsigned long prevDailyReset = dailyResetTime;
			dailyResetTime = usermod["dailyResetTime"] | dailyResetTime;
			if (dailyResetTime != prevDailyReset) {
				_logUsermodInaSensor("Daily reset time updated from JSON: %lu", dailyResetTime);
			}
		}

		if (usermod.containsKey("monthlyResetTime")) {
			unsigned long prevMonthlyReset = monthlyResetTime;
			monthlyResetTime = usermod["monthlyResetTime"] | monthlyResetTime;
			if (monthlyResetTime != prevMonthlyReset) {
				_logUsermodInaSensor("Monthly reset time updated from JSON: %lu", monthlyResetTime);
			}
		}
		if (usermod.containsKey("dailyResetTimestamp")) {
			unsigned long prevDailyRT = dailyResetTimestamp;
			dailyResetTimestamp = usermod["dailyResetTimestamp"] | dailyResetTimestamp;
			if (dailyResetTimestamp != prevDailyRT) {
				_logUsermodInaSensor("Daily reset timestamp updated from JSON: %lu", dailyResetTimestamp);
			}
		}
		if (usermod.containsKey("monthlyResetTimestamp")) {
			unsigned long prevMonthlyRT = monthlyResetTimestamp;
			monthlyResetTimestamp = usermod["monthlyResetTimestamp"] | monthlyResetTimestamp;
			if (monthlyResetTimestamp != prevMonthlyRT) {
				_logUsermodInaSensor("Monthly reset timestamp updated from JSON: %lu", monthlyResetTimestamp);
			}
		}
	} else {
		_logUsermodInaSensor("No usermod data found in JSON state");
	}
}

/**
** Append configuration options to the Usermod menu.
**/
void UsermodINA2xx::addToConfig(JsonObject& root) {
	JsonObject top = root.createNestedObject(F("INA2xx"));
	top["Enabled"] = enabled.load();
	top["i2c_address"] = static_cast<uint8_t>(_i2cAddress);
	top["check_interval"] = checkInterval / 1000;
	top["conversion_time"] = conversionTime;
	top["decimals"] = _decimalFactor;
	top["shunt_resistor"] = shuntResistor;
	top["correction_factor"] = correctionFactor;
#if INA_SENSOR_TYPE == 219
	top["pga_gain"]        = pGain;
	top["bus_range"]       = busRange;
	top["shunt_offset"]    = shuntVoltOffset_mV;
#elif INA_SENSOR_TYPE == 226
	top["average"]    = average;
	top["currentRange"]    = currentRange;  
#endif

#ifndef WLED_DISABLE_MQTT
	// Store MQTT settings if MQTT is not disabled
	top["mqtt_publish"] = mqttPublish.load();
	top["mqtt_publish_always"] = mqttPublishAlways.load();
	top["change_threshold"] = changeThresholdPct.load();
	top["heartbeat_interval"] = heartbeatInterval.load();
	top["ha_discovery"] = haDiscovery.load();
#endif
}

/**
** Append configuration UI data for the usermod menu.
**/
void UsermodINA2xx::appendConfigData() {
	// Append the dropdown for I2C address selection
	oappend("dd=addDropdown('INA2xx','i2c_address');");
	oappend("addOption(dd,'0x40 - Default',0x40, true);");
	oappend("addOption(dd,'0x41 - A0 soldered',0x41);");
	oappend("addOption(dd,'0x44 - A1 soldered',0x44);");
	oappend("addOption(dd,'0x45 - A0 and A1 soldered',0x45);");

	// Append the dropdown for decimal precision (0 to 3)
	oappend("df=addDropdown('INA2xx','decimals');");
	for (int i = 0; i <= 3; i++) {
		oappend(String("addOption(df,'" + String(i) + "'," + String(i) + (i == _decimalFactor ? ", true);" : ");")).c_str());
	}

#if INA_SENSOR_TYPE == 219
	// Append the dropdown for ADC mode (resolution + samples)
	oappend("ct=addDropdown('INA2xx','conversion_time');");
	oappend("addOption(ct,'9-Bit (84 µs)',0);");
	oappend("addOption(ct,'10-Bit (148 µs)',1);");
	oappend("addOption(ct,'11-Bit (276 µs)',2);");
	oappend("addOption(ct,'12-Bit (532 µs) (default)',3, true);");
	oappend("addOption(ct,'2 samples (1.06 ms)',9);");
	oappend("addOption(ct,'4 samples (2.13 ms)',10);");
	oappend("addOption(ct,'8 samples (4.26 ms)',11);");
	oappend("addOption(ct,'16 samples (8.51 ms)',12);");
	oappend("addOption(ct,'32 samples (17.02 ms)',13);");
	oappend("addOption(ct,'64 samples (34.05 ms)',14);");
	oappend("addOption(ct,'128 samples (68.10 ms)',15);");
	
	oappend("pg=addDropdown('INA2xx','pga_gain');");
	oappend("addOption(pg,'40mV',0);");
	oappend("addOption(pg,'80mV',2048);");
	oappend("addOption(pg,'160mV',4096);");
	oappend("addOption(pg,'320mV (default)',6144, true);");

	oappend("br=addDropdown('INA2xx','bus_range');");
	oappend("addOption(br,'16V',0);");
	oappend("addOption(br,'32V (default)',8192, true);");
#elif INA_SENSOR_TYPE == 226
	oappend("ct=addDropdown('INA2xx','conversion_time');");
	oappend("addOption(ct,'140 µs',0);");
	oappend("addOption(ct,'204 µs',1);");
	oappend("addOption(ct,'332 µs',2);");
	oappend("addOption(ct,'588 µs',3);");
	oappend("addOption(ct,'1.1 ms (default)',4, true);");
	oappend("addOption(ct,'2.116 ms',5);");
	oappend("addOption(ct,'4.156 ms',6);");
	oappend("addOption(ct,'8.244 ms',7);");

	oappend("dda=addDropdown('INA2xx','average');");
	oappend("addOption(dda,'1 (default)',0, true);");
	oappend("addOption(dda,'4',512);");
	oappend("addOption(dda,'16',1024);");
	oappend("addOption(dda,'64',1536);");
	oappend("addOption(dda,'128',2048);");
	oappend("addOption(dda,'256',2560);");
	oappend("addOption(dda,'512',3072);");
	oappend("addOption(dda,'1024',3584);");

	oappend("df = addDropdown('INA2xx','currentRange');");
	for (int i = 1; i <= 100; i++) {
		float amp = i * 0.1f;               // 0.1, 0.2, …, 10.0
		String strVal = String(amp, 1);    // “0.1”, “0.2”, …, “1.3”, …, “10.0”

		// Make “1.3” the default
		bool selected = (fabs(amp - 1.3f) < 0.001f);

		// Build the label: e.g. “1.3A (default)” or “3.7A”
		String label = strVal + "A";
		if (selected) label += " (default)";

		// addOption(df,'3.7A',3.7);
		String line = String("addOption(df,'")
			+ label
			+ "',"
			+ strVal
			+ (selected ? ", true);" : ");");
		oappend(line.c_str());
	}
#endif

#ifndef WLED_DISABLE_MQTT
	oappend("addInfo('INA2xx:change_threshold',1,'% (publish when V, A or W change by more than this)');");
	oappend("addInfo('INA2xx:heartbeat_interval',1,'s (publish at least this often, 0 = off)');");
#endif
}

/**
** Read settings from the Usermod menu configuration
**/
bool UsermodINA2xx::readFromConfig(JsonObject& root) {
	JsonObject top = root[FPSTR(_name)];

	bool configComplete = !top.isNull();

	_logUsermodInaSensor("Checking if configuration has changed:");
	// Settings shared with loop() and the MQTT callbacks are read into locals, validated and then stored once
	bool wasEnabled = enabled;
	bool newEnabled = wasEnabled;
	float prevShuntResistor = shuntResistor;
	UPDATE_CONFIG(top, "Enabled", newEnabled, "%u");
	UPDATE_CONFIG(top, "i2c_address",       _i2cAddress,       "0x%02X");
	UPDATE_CONFIG(top, "conversion_time",    conversionTime,    "%u");
	UPDATE_CONFIG(top, "decimals",           _decimalFactor,    "%u");
	UPDATE_CONFIG(top, "shunt_resistor",     shuntResistor,     "%.6f Ohms");
	if (!(shuntResistor > 0.0f) || isinf(shuntResistor)) { // also catches NaN; 0 would divide by zero
		_logUsermodInaSensor("Invalid shunt_resistor; keeping %.6f Ohms", prevShuntResistor);
		shuntResistor = prevShuntResistor;
	}
	UPDATE_CONFIG(top, "correction_factor",  correctionFactor,  "%.3f");
#if INA_SENSOR_TYPE == 219
	UPDATE_CONFIG(top, "pga_gain",           pGain,             "%d");
	UPDATE_CONFIG(top, "bus_range",          busRange,          "%d");
	UPDATE_CONFIG(top, "shunt_offset",       shuntVoltOffset_mV,"%.3f mV");
#elif INA_SENSOR_TYPE == 226
	UPDATE_CONFIG(top, "average", average, "%d");
	UPDATE_CONFIG(top, "currentRange", currentRange, "%.1f");
#endif

#ifndef WLED_DISABLE_MQTT
	bool newPublish = mqttPublish;
	bool newPublishAlways = mqttPublishAlways;
	float newThreshold = changeThresholdPct;
	uint16_t newHeartbeat = heartbeatInterval;
	bool newHaDiscovery = haDiscovery;
	UPDATE_CONFIG(top, "mqtt_publish",         newPublish,       "%u");
	UPDATE_CONFIG(top, "mqtt_publish_always",  newPublishAlways, "%u");
	UPDATE_CONFIG(top, "change_threshold",     newThreshold,     "%.2f %%");
	UPDATE_CONFIG(top, "heartbeat_interval",   newHeartbeat,     "%u s");
	UPDATE_CONFIG(top, "ha_discovery",         newHaDiscovery,   "%u");
	if (!(newThreshold >= 0.0f && newThreshold <= 100.0f)) { // also catches NaN
		_logUsermodInaSensor("Invalid change_threshold; using default %.2f %%", (float)INA2XX_CHANGE_THRESHOLD);
		newThreshold = INA2XX_CHANGE_THRESHOLD;
	}
	if (newHeartbeat > 3600) newHeartbeat = 3600;

	mqttPublish = newPublish;
	mqttPublishAlways = newPublishAlways;
	changeThresholdPct = newThreshold;
	heartbeatInterval = newHeartbeat;
	// loop() then re-sends or removes the discovery configs (it owns haDiscoverySent)
	if (haDiscovery != newHaDiscovery) {
		haDiscovery = newHaDiscovery;
		mqttSetupPending = true;
	}
#endif

	uint16_t tempInterval = 0;
	if (getJsonValue(top[F("check_interval")], tempInterval)) {
		if (1 <= tempInterval && tempInterval <= 600) {
			uint32_t newInterval = static_cast<uint32_t>(tempInterval) * 1000UL;
			if (newInterval != checkInterval) {
				_logUsermodInaSensor("Check interval updated to: %u ms", newInterval);
				checkInterval = newInterval;
			}
		} else {
			_logUsermodInaSensor("Invalid check_interval value %u; using default %u seconds", tempInterval, INA2XX_CHECK_INTERVAL);
			checkInterval = static_cast<uint32_t>(_checkInterval) * 1000UL;
		}
	} else {
		configComplete = false;
	}

	// This runs in the web server task when settings are saved; loop() may be using _ina2xx
	// right now, so the sensor is re-created there. At boot, setup() does the first init.
	enabled = newEnabled;
	reinitPending = true;
	if (!wasEnabled && newEnabled) mqttSetupPending = true;

	return configComplete;
}

/**
** Get the unique identifier for this usermod.
**/
uint16_t UsermodINA2xx::getId() {
	return USERMOD_ID_INA2XX;
}
