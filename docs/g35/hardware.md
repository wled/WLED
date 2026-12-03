# Hardware: wiring, pins, power and test rig

Read this before you cut a string. Safety first: G35 strings run on low-voltage DC, but the plug-in adapter is mains-powered. Work with it unplugged.

## Parts

| Part | Notes |
|---|---|
| GE Color Effects G-35 string(s) | Cut off the stock controller box; keep the adapter |
| ESP32-DevKitC with ESP32-WROOM-32U | **The 32U has no PCB antenna. Fit a 2.4 GHz U.FL antenna before powering on**, or WiFi will barely work |
| ESP32-C3 board | Check whether it has native USB (SuperMini-style) or a USB-UART chip; this decides `ARDUINO_USB_CDC_ON_BOOT` (see platformio_override.ini) |
| 74AHCT125 (or 74HCT125) quad buffer | Powered from 5 V; its TTL-level inputs accept 3.3 V. **One chip has exactly four gates, one per string**, so a single chip covers the 4-string controller |
| 100–330 Ω resistors (one per string) | In series on each DATA line, close to the buffer output |
| 5 V supply | See "Power for four strings" below. Allow ~0.5 A for the ESP with WiFi peaks |
| Logic analyzer (strongly recommended) | Any 8-channel 24 MHz USB analyzer with sigrok/PulseView is plenty for 10 µs slots; makes Sprints 02–04 far easier |

## String leads

G35Arduino's README describes the three leads from the first bulb, looking at it pointing upward, left to right: **V+, DATA, GND**. Confirm with a meter before connecting anything: V+ to GND should read about 5 V with the adapter plugged in and the controller removed.

## Wiring

```
5 V supply + ──────────────┬──────────────┬───────────── String V+
                           │              │
                     74AHCT125 VCC   ESP32 5V/VIN pin (see USB note)
                           │
ESP32 GPIO ── 1A   1Y ── 100–330 Ω ─────────────────────── String DATA
              1OE ── GND (enable)
5 V supply − ──────────────┴──────── ESP32 GND ─────────── String GND
```

- **Common ground** between ESP, buffer and string is mandatory.
- Tie unused buffer inputs to GND and their OE pins to VCC.
- Keep DATA from controller to first bulb short (< 1 m) for the first tests.
- **USB plus external 5 V at the same time:** some dev boards back-feed between USB VBUS and the 5 V pin. Check your board's schematic; if unsure, unplug the external 5 V to the ESP (keep the common ground) while USB is connected.
- Powering ESP and string from the same supply makes them power-cycle together, which keeps bulb enumeration correct (architecture.md §5).

## Pins

### ESP32-DevKitC (WROOM-32U)
| Use | Pins |
|---|---|
| **Recommended for G35 DATA** | **GPIO16** (WLED's default LED pin on ESP32), or 4, 13, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33 |
| Avoid | 6–11 (flash), 34–39 (input only), 0/2/5/12/15 (strapping), 1/3 (UART0 console) |

### Four strings on one DevKitC (target build)

WLED gives the classic ESP32 up to 8 RMT channels. Each G35 string uses one, and all of them transmit at the same time, so four strings refresh as fast as one (≈ 41 ms for a full 50-bulb redraw).

| String | GPIO | Buffer gate | WLED output | Start / length |
|---|---|---|---|---|
| 1 | 16 | 1A → 1Y | LED output 1 | 0 / 50 |
| 2 | 17 | 2A → 2Y | LED output 2 | 50 / 50 |
| 3 | 18 | 3A → 3Y | LED output 3 | 100 / 50 |
| 4 | 19 | 4A → 4Y | LED output 4 | 150 / 50 |

(16 and 17 are free on the WROOM-32U because it has no PSRAM. On a WROVER board pick others from the recommended list.)

- All four OE pins go to GND. Each Y output gets its own series resistor and its own DATA wire.
- **Each data line runs to its own string. Don't splice strings end-to-end onto one data line:** one line can address at most 63 bulbs.
- Run a ground wire alongside every DATA wire to its string. G35's 10 µs signal is far more tolerant of long runs than WS2812, but still test your real cable lengths (Sprint 07).

### Power for four strings

| Option | Notes |
|---|---|
| **One 5 V supply for the ESP and all strings (recommended)** | Everything power-cycles together, so enumeration always works. Size the supply for the sum of the strings' adapter ratings plus 0.5 A for the ESP, and run separate V+/GND feeds to each string |
| Keep each string's own adapter | Fine, but tie all grounds together and switch every adapter from one outlet strip or relay, so the strings and the ESP power up together. A string that loses power alone will scramble its addressing until the next power cycle (architecture.md §5) |

Don't feed four strings' current through the ESP board or the buffer. Only DATA and a ground reference go through the controller.

### ESP32-C3
| Use | Pins |
|---|---|
| **Recommended for G35 DATA** | **GPIO4**, or 5, 6, 7, 10 |
| Avoid | 2, 8, 9 (strapping), 11–17 (flash), 18/19 (USB D−/D+ on native-USB boards), 20/21 (UART0 on boards with a USB-UART chip) |

WLED's default LED pin on the C3 is GPIO2, which is a strapping pin. Change it to GPIO4 in LED Preferences, so that a string holding the data line low can never affect boot.

WLED allows **one RMT channel** on the C3, so one G35 string per C3. Other digital LED outputs on the same C3 must use the parallel-SPI driver. Use the DevKitC for multi-string controllers. Getting more than one G35 string out of a C3 would need a new SPI-based driver (architecture.md ADR-1, option E), which is out of scope.

## 3.3 V vs buffered drive

Sprint 02 tests both. Record in `progress.md`:
1. Direct 3.3 V GPIO → DATA (via 100 Ω): works? any flicker over 10 minutes?
2. Through 74AHCT125: works? (expected yes)
Even if direct drive works on the bench, use the buffer for outdoor installs (cable length, noise, temperature).

## Bench test procedure (used by Sprints 02, 04, 06, 07)

1. String powered, controller flashed, serial monitor open.
2. Logic analyzer on DATA (after the buffer), sample at ≥ 2 MHz, trigger on rising edge.
3. Compare one captured frame with `docs/g35/test-vectors.json` (`waveform` field): start pulse 10 µs, bits 10/20 µs, ≥ 30 µs low gap.
4. Visual checks: first three bulbs red / last three green (end-tickle), full white for 5 s (power check: watch for dimming at the far end), primaries and secondaries.
5. Note anything odd in `progress.md` → "Hardware findings" with board, pin, supply and drive method.
