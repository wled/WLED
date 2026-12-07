<p align="center">
  <img width="700" src="assets/battery_usermod_logo.png">
</p>

# Welcome to the battery usermod! 🔋

Enables battery level monitoring of your project.

<p align="left">
  <img width="700" src="assets/battery_info_screen.png">
</p>

<br>

## ⚙️ Features

- 💯 Displays current battery voltage
- 🚥 Displays battery level
- 🚫 Auto-off with configurable threshold
- 🚨 Low power indicator with many configuration possibilities

<br><br>

## 🎈 Installation

In `platformio_override.ini` (or `platformio.ini`)<br>Under: `custom_usermods =`, add the line: `Battery`<br><br>[Example: platformio_override.ini](assets/installation_platformio_override_ini.png) |

<br><br>

## 🔌 Example wiring

- (see [Useful Links](#useful-links)).

<table style="width: 100%; table-layout: fixed;">
<tr>
  <!-- Column for the first image -->
  <td style="width: 50%; vertical-align: bottom;">
    <img width="300" src="assets/battery_connection_schematic_01.png" style="display: block;">
    <p><strong>ESP8266</strong><br>
      With a 100k Ohm resistor, connect the positive<br>
      side of the battery to pin `A0`.</p>
  </td>
  <!-- Column for the second image -->
  <td style="width: 50%; vertical-align: bottom;">
    <img width="250" src="assets/battery_connection_schematic_esp32.png" style="display: block;">
    <p><strong>ESP32</strong> (+S2, S3, C3 etc...)<br>
      Use a voltage divider (two resistors of equal value).<br>
      Connect to ADC1 (GPIO32 - GPIO39). GPIO35 is Default.</p>
  </td>
</tr>
</table>

### Multi-cell packs (2S, 3S, ...)

Packs with cells in series work too. Set `min-voltage` / `max-voltage` to the **whole-pack** values (per-cell voltage × cell count) — the usermod maps the pack range onto the battery type's discharge curve. Pick the voltage divider (R1 from battery + to the tap, R2 from the tap to GND, tap to the ADC pin) so the tapped voltage stays inside the ADC's accurate range at full charge. On ESP32 that is about 2.45 V at the default attenuation; above it, readings become nonlinear and clip near 3.1 V. The steps below use 2.4 V as target:

```text
1. voltage-multiplier ≥ max-voltage / 2.4 V
2. pick R2                                      (100 kΩ is a good default)
3. R1 = R2 × (voltage-multiplier − 1)           (round up to the next standard resistor value)
4. voltage-multiplier = (R1 + R2) / R2          (recompute with the chosen R1)
5. check: max-voltage / voltage-multiplier ≤ 2.4 V
```

Example — 3S Li-Ion (18650), 7.8 – 12.6 V:

1. 12.6 V / 2.4 V = 5.25
2. R2 = 100 kΩ
3. R1 = 100 kΩ × (5.25 − 1) = 425 kΩ → round up to **470 kΩ**
4. `voltage-multiplier` = (470 kΩ + 100 kΩ) / 100 kΩ = **5.7**
5. tap at full charge: 12.6 V / 5.7 ≈ 2.21 V ✔ (empty pack: 7.8 V / 5.7 ≈ 1.37 V)

Settings: type `Li-Ion`, `min-voltage` = **7.8**, `max-voltage` = **12.6**, `voltage-multiplier` = **5.7**

On ESP8266 the ADC covers 0 – 1 V at the chip, and `voltage-multiplier` is the ratio from the battery to that chip pin. Boards like the D1 mini and NodeMCU already have a divider on A0 (typically 220 kΩ from A0 to the chip, 100 kΩ to GND - check your board's schematic). An external R2 would be loaded by that onboard divider and the simple ratio would no longer apply, so use **no R2**: put a single resistor R1 from battery + to A0, in series with the onboard divider:

```text
1. R1 ≥ max-voltage × 100 kΩ / 1.0 V − 320 kΩ    (round up to the next standard resistor value)
2. voltage-multiplier = (R1 + 320 kΩ) / 100 kΩ    (recompute with the chosen R1)
3. check: max-voltage / voltage-multiplier ≤ 1.0 V
```

Example — 3S Li-Ion on a D1 mini: R1 ≥ 12.6 V × 100 kΩ / 1.0 V − 320 kΩ = 940 kΩ → **1 MΩ**, `voltage-multiplier` = (1000 kΩ + 320 kΩ) / 100 kΩ = **13.2**, ADC at full charge: 12.6 V / 13.2 ≈ 0.95 V ✔ (empty pack: 7.8 V / 13.2 ≈ 0.59 V). The ESP8266 default multiplier of 4.2 corresponds to R1 = 100 kΩ for a single cell. The total resistance is high, so check the reading against a multimeter and adjust `calibration`.

On a bare ESP8266 module without an onboard divider, use the R1 / R2 steps above with a 1.0 V target instead of 2.4 V.

Use 1 % resistors and fine-tune with the `calibration` offset against a multimeter reading. Power the ESP through a buck converter; the divider is for measurement only.

<br><br>

## Define Your Options

| Name                                            | Unit        | Description                                                                           |
| ----------------------------------------------- | ----------- |-------------------------------------------------------------------------------------- |
| `USERMOD_BATTERY`                               |             | Define this (in `my_config.h`) to have this usermod included wled00\usermods_list.cpp |
| `USERMOD_BATTERY_MEASUREMENT_PIN`               |             | Defaults to A0 on ESP8266 and GPIO35 on ESP32                                         |
| `USERMOD_BATTERY_MEASUREMENT_INTERVAL`          | ms          | Battery check interval. defaults to 30 seconds                                        |
| `USERMOD_BATTERY_INITIAL_DELAY`                 | ms          | Delay before initial reading. defaults to 10 seconds to allow voltage stabilization   |
| `USERMOD_BATTERY_{TYPE}_MIN_VOLTAGE`            | v           | Minimum battery voltage. default is 2.6 (18650 battery standard)                      |
| `USERMOD_BATTERY_{TYPE}_MAX_VOLTAGE`            | v           | Maximum battery voltage. default is 4.2 (18650 battery standard)                      |
| `USERMOD_BATTERY_{TYPE}_TOTAL_CAPACITY`         | mAh         | The capacity of all cells in parallel summed up                                       |
| `USERMOD_BATTERY_{TYPE}_CALIBRATION`            |             | Offset / calibration number, fine tune the measured voltage by the microcontroller    |
| Auto-Off                                        | ---         | ---                                                                                   |
| `USERMOD_BATTERY_AUTO_OFF_ENABLED`              | true/false  | Enables auto-off                                                                      |
| `USERMOD_BATTERY_AUTO_OFF_THRESHOLD`            | % (0-100)   | When this threshold is reached master power turns off                                 |
| Low-Power-Indicator                             | ---         | ---                                                                                   |
| `USERMOD_BATTERY_LOW_POWER_INDICATOR_ENABLED`   | true/false  | Enables low power indication                                                          |
| `USERMOD_BATTERY_LOW_POWER_INDICATOR_PRESET`    | preset id   | When low power is detected then use this preset to indicate low power                 |
| `USERMOD_BATTERY_LOW_POWER_INDICATOR_THRESHOLD` | % (0-100)   | When this threshold is reached low power gets indicated                               |
| `USERMOD_BATTERY_LOW_POWER_INDICATOR_DURATION`  | seconds     | For this long the configured preset is played                                         |

All parameters can be configured at runtime via the Usermods settings page.

<br>

**NOTICE:** Each Battery type can be pre-configured individualy (in `my_config.h`)

| Name                    | Alias           | `my_config.h` example                    |
| ----------------------- | --------------- | ---------------------------------------- |
| Lithium Polymer         | lipo (Li-Po)    | `USERMOD_BATTERY_LIPO_MIN_VOLTAGE`       |
| Lithium Ion             | lion (Li-Ion)   | `USERMOD_BATTERY_LION_MIN_VOLTAGE`       |
| Lithium Iron Phosphate  | lifepo4 (LFP)   | `USERMOD_BATTERY_LIFEPO4_MIN_VOLTAGE`    |

The level is derived from a per-type discharge lookup table (1S cell voltages). The configured `min-voltage` / `max-voltage` range is mapped onto that table, so the defaults give the plain 1S curve and multi-cell packs or custom limits still work. The previous "Unknown" type (plain linear mapping) was removed; existing configs with that type fall back to LiPo.

<br><br>

## 🔋 Adding a Custom Battery Type

If none of the built-in battery types match your cell chemistry, you can add your own.

### Step-by-step

1. **Create a new header** in [`types/`](types/), e.g. `MyBattery.h`, using an existing type as a template — [`Lifepo4UMBattery.h`](types/Lifepo4UMBattery.h) is the simplest. Your class inherits from [`UMBattery`](UMBattery.h), sets its voltage limits in the constructor and implements `mapVoltage()` via `lutInterpolate()` with its own discharge lookup table (voltage descending → percentage, data from your cell's datasheet). Keep the table definitions in the header like the built-in types do — `Battery.cpp` is the only translation unit that includes battery-type headers; do not include the header from other `.cpp` files.

2. **Add a new enum value** to `batteryType` in [`battery_defaults.h`](battery_defaults.h) (e.g. `mybattery=4`). Keep the `uint8_t` base.

3. **Register defaults** (optional) in [`battery_defaults.h`](battery_defaults.h): `USERMOD_BATTERY_MYBATTERY_MIN_VOLTAGE` / `_MAX_VOLTAGE` guarded with `#ifndef`, following the existing types.

4. **Wire it up** in [`Battery.cpp`](Battery.cpp): add the `#include "types/MyBattery.h"`, a member object next to the built-in ones (`MyBattery myBattery;`), a `case mybattery: selected = &myBattery; break;` in `selectBattery()`, and a dropdown option in `appendConfigData()` (`addOption(td,'My Battery','4')`). Every type is a fixed member object, so switching types never allocates or frees memory (memory footprint: min. 28 bytes of RAM per type).

5. **Compile and flash** — select your new type from the Battery settings page.

<br><br>

## 🔧 Calibration

The calibration number is a value that is added to the final computed voltage after it has been scaled by the voltage multiplier. 

It fine-tunes the voltage reading so that it more closely matches the actual battery voltage, compensating for inaccuracies inherent in the voltage divider resistors or the ESP's ADC measurements.

Set calibration either in the Usermods settings page or at compile time in `my_config.h` or `platformio_override.ini`.

It can be either a positive or negative number.

<br><br>

## ⚠️ Important

Make sure you know your battery specifications! All batteries are **NOT** the same!

Example:

| Your battery specification table  |                 | Options you can define        |
| --------------------------------- | --------------- | ----------------------------- |
| Capacity                          | 3500mAh 12.5Wh  |                               |
| Minimum capacity                  | 3350mAh 11.9Wh  |                               |
| Rated voltage                     | 3.6V - 3.7V     |                               |
| **Charging end voltage**          | **4.2V ± 0.05** | `USERMOD_BATTERY_MAX_VOLTAGE` |
| **Discharge voltage**             | **2.5V**        | `USERMOD_BATTERY_MIN_VOLTAGE` |
| Max. discharge current (constant) | 10A (10000mA)   |                               |
| max. charging current             | 1.7A (1700mA)   |                               |
| ...                               | ...             | ...                           |
| ..                                | ..              | ..                            |

Specification from: [Molicel INR18650-M35A, 3500mAh 10A Lithium-ion battery, 3.6V - 3.7V](https://www.akkuteile.de/lithium-ionen-akkus/18650/molicel/molicel-inr18650-m35a-3500mah-10a-lithium-ionen-akku-3-6v-3-7v_100833)

<br><br>

## 🌐 Useful Links

- https://lazyzero.de/elektronik/esp8266/wemos_d1_mini_a0/start
- https://arduinodiy.wordpress.com/2016/12/25/monitoring-lipo-battery-voltage-with-wemos-d1-minibattery-shield-and-thingspeak/

<br><br>

## 📝 Change Log

2026-12-07 (#5948 - discharge curves)

- Battery level comes from per-type discharge lookup tables instead of linear / piecewise mapping
- Added LiFePO4 battery type
- Removed the "Unknown" battery type, existing configs fall back to LiPo
- Configured min/max voltage range is mapped onto the 1S table, multi-cell packs keep working
- Battery level is capped at 100 %, also while charging (previously up to 110 %)
- Changing the battery type takes effect immediately, no reboot needed; the voltage range is checked against the new type's limits (only technical, NOT safe max. limits for the given chemistry)
- One fixed battery object per type instead of heap allocation: changing the type or pin at runtime can no longer access a deleted object
- Readme: multi-cell wiring guide (divider sized for the ESP32 ADC's accurate range, single series resistor on ESP8266 boards with an onboard divider) and step-by-step guide for custom battery types
- Low power indication finishes and restores the previous preset also when the indicator or the pin is changed meanwhile

2026-12-07 (#5947 - cleanup and robustness)

- Code cleanup: removed dead code, template comments and unused getters/setters
- Battery type selection moved into a `createBattery()` factory, base class got a virtual destructor
- `calculateAndSetLevel()` moved into the base class, battery types only implement `mapVoltage()`
- Config reading consolidated into `readFromConfig()`, `override` added to all overridden methods
- MQTT sensor registration moved into a `registerMqttSensor()` helper
- Out-of-range voltage readings (below 50 % of min or above 110 % of max voltage) are rejected: voltage and level become `invalid` instead of poisoning the smoothing filter
- Voltage starts as invalid, so a re-created battery object (e.g. after a pin change) re-seeds the filter instead of using an uninitialized value
- Auto-off and low power indicator wait for the first valid reading instead of acting on the initial level
- The first reading after the initial delay goes through the regular validation and level calculation, so readings start one interval earlier
- Low power indication always finishes its duration, also when the level recovers or becomes invalid meanwhile
- Low power thresholds are clamped to 0-100 %, reactivation threshold stays reachable
- Auto-off and low power indicator thresholds only constrain each other when both features are enabled
- `addToConfig()` no longer reads the ADC as a side effect, `addToJsonState()` is guarded during boot
- "Next update" in the info panel no longer wraps when a reading is overdue
- Reading interval timing survives the `millis()` rollover after ~49.7 days, the interval is capped at 10 minutes so auto-off stays effective
- Home Assistant discovery: sensor type is passed to `snprintf_P()` as a C string, buffers are size-checked
- `batteryType` enum has a fixed `uint8_t` base, `batteryConfig` is seeded with `USERMOD_BATTERY_DEFAULT_TYPE`

2024-08-19

- Improved MQTT support
- Added battery percentage & battery voltage as MQTT topic

2024-05-11

- Documentation updated

2024-04-30

- Integrate factory pattern to make it easier to add other / custom battery types
- Update readme
- Improved initial reading accuracy by delaying initial measurement to allow voltage to stabilize at power-on

2023-01-04

- Basic support for LiPo rechargeable batteries (`-D USERMOD_BATTERY_USE_LIPO`)
- Improved support for ESP32 (read calibrated voltage)
- Corrected config saving (measurement pin, and battery min/max were lost)
- Various bugfixes

2022-12-25

- Added "auto-off" feature
- Added "low-power-indication" feature
- Added "calibration/offset" field to configuration page
- Added getter and setter, so that user usermods could interact with this one
- Update readme (added new options, made it markdownlint compliant)

2021-09-02

- Added "Battery voltage" to info
- Added circuit diagram to readme
- Added MQTT support, sending battery voltage
- Minor fixes

2021-08-15

- Changed `USERMOD_BATTERY_MIN_VOLTAGE` to 2.6 volt as default for 18650 batteries
- Updated readme, added specification table

2021-08-10

- Created
