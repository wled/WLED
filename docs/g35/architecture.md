# G35 support: architecture and decisions

Verified against upstream WLED `main` at 0d48575 (2026-12-02, version 17.0.0-devV5, Arduino-ESP32 3.3.x on ESP-IDF 5.5). Line numbers drift, so find code by symbol name.

## 1. How a pixel reaches the wire today (upstream)

```
FX effects → Segment → WS2812FX::show()          (FX_fcn.cpp)
  → BusManager::show()                            (bus_manager.cpp)  waits on canAllShow() before the next frame
    → BusDigital::show()                          (bus_manager.cpp)  brightness/ABL bookkeeping
      → WLEDpixelBus::PixelBus::show()            (src/WLEDpixelBus/) one subclass per driver
        → RmtBus::show() → RmtHiDriver::Write()   (WLEDpixelBus_RMT.cpp, RmtHiDriver.cpp)
          ISR: RmtFillBuffer() expands each source bit into one RMT item using bit0/bit1 template words
```

Facts this design depends on:

- `RmtHiDriver` **owns the RMT peripheral**. `RmtBus::begin()` resets the peripheral registers globally on the first bus (`rmt_ll_reset_register(0)`). `RmtHiDriver::Install()` takes `ETS_RMT_INTR_SOURCE` with a high-level, non-shared interrupt (Xtensa) or a level-3 interrupt (RISC-V). The IDF RMT driver cannot coexist with this.
- The templates are **raw 32-bit `rmt_item32_t` words**, levels included (`RmtHiDriver::Install(channel, rmtBit0, rmtBit1, reset, blocks)`). The reset fill and the end marker use `bit0.level1` as their level.
- RMT channel distribution: `FX_fcn.cpp` counts the digital buses that get `BUSDRV_RMT` and calls `BusManager::setExpectedRmtChannelCount()`. `RmtBus::begin()` then hands out channels and memory blocks through static counters in `RmtBus`.
- `PixelBusAllocator::allocateHardware()` (bus_wrapper.h) chooses RMT → parallel → BitBang. `PixelBusAllocator::create()` → `WLEDpixelBus::createBus()` (WLEDpixelBus.cpp) constructs the driver object, then calls `setNumPixels`, `setFraming`, `setInverted` and `setEncoder` on it.
- `WLED_MAX_RMT_CHANNELS` (const.h) is 8 on ESP32 and **1 on ESP32-C3**.
- The settings UI gets its LED type list as JSON from `BusManager::printLEDTypesJSON()` → `LEDTypesToJson()`. That list is built from each Bus class's `getLEDTypes()`. JS helpers such as `isDig()` in `settings_leds.htm` classify types by their type string (`"D"`, `"2P"`, `"A…"`, `"N"`, `"H"`).

## 2. Target design

```
BusDigital (unchanged class; TYPE_G35 is a one-pin digital type)
  └─ _busPtr = G35Bus : WLEDpixelBus::RmtBus            (new, WLEDpixelBus_G35.{h,cpp})
        ├─ base _encodeBuffer = desired 8-bit RGB per bulb   (reused PixelBus machinery: setPixelColor, getPixelColor, ABL scaling)
        ├─ G35::FrameBuilder (pure, host-tested)             (G35Protocol.h)
        │     color map → 26-bit words → diff against last-sent → pack 82-slot frames into _slotBuf
        └─ RmtHiDriver::Write(_channel, _slotBuf, n)         (unchanged driver; slot templates 0x00C800C8 / 0x80C880C8)
```

## 3. Decisions (ADRs)

### ADR-1: Transport = slot encoding through the existing RmtHiDriver
| Option | Verdict |
|---|---|
| **A. Slot encoding through `RmtHiDriver`** with templates 10 µs LOW / 10 µs HIGH | **Chosen.** No ISR change. Shares RMT channel and memory-block allocation with WS281x buses. Interrupt load is about 8× lower than WS2812. Costs 82 bits per bulb |
| B. Raw-symbol mode added to `RmtFillBuffer` (27 symbols per frame) | Fallback only. It changes high-priority ISR code, assembly-bridged on Xtensa |
| C. ESP-IDF `rmt_tx` + copy encoder inside WLED | Rejected: conflicts with RmtHiDriver's peripheral reset and interrupt ownership |
| D. Bit-bang (as in G35Arduino) | Rejected: interrupts off ~0.8 ms per bulb; WiFi and AsyncTCP starve |
| E. SPI MOSI at 100 kHz | Deferred: conflicts with C3 parallel-SPI and 2-pin buses. Would be an option if the C3's single RMT channel becomes the bottleneck |

### ADR-2: Integration = digital LED type under `BusDigital`, not a separate `Bus` class
`BusDigital` already handles brightness, ABL, reverse, skip, color-order maps, `getPixelColor`, config and pin ownership. A `BusG35 : Bus` class, like `BusHub75Matrix`, would duplicate all of that and would need a new UI type class. Hook points:
- `WLEDpixelBus::createBus()`: for `BusDriver::RMT` with `ledType == TYPE_G35`, construct `G35Bus` instead of `RmtBus`.
- `PixelBusAllocator::allocateHardware()`: `TYPE_G35` **must** get RMT. Return false instead of falling back to parallel or BitBang.
- `resolveChannelLayout()` / `legacyHasFixedChannelMap()`: G35 gets a fixed R,G,B layout, and the color order is ignored.
- `getLedTiming()`: return a harmless entry for G35. G35Bus never uses the timing fields.

### ADR-3: Type ID = 39 (`TYPE_DIGITAL_MAX`)
IDs 37–39 are unused upstream. 39 is the least likely to be taken by upstream's next chip, since upstream allocates upward. The ID is stored in `cfg.json` (`hw.led.ins[].type`). If upstream ever assigns 39, renumber and add a migration in `cfg.cpp`.

### ADR-4: Color mapping = max-channel → intensity, hue → 4-bit channels
See protocol.md. It keeps dim colors visible and uses the per-bulb 8-bit intensity for dimming. White balance and gamma get tuned in Sprint 06.

### ADR-5: Diff updates plus in-order full refreshes
- `FrameBuilder` keeps the last word sent to each address. A normal `show()` packs only the bulbs that changed, in ascending address order.
- A **full in-order refresh** (all addresses 0..N-1) happens on the first show after `begin()`, after `requestFullRefresh()` (relay-on, see §5), and optionally on a slow timer (Sprint 06). Because of that in-order rule, the first transmission after power-up is always a valid enumeration.
- `show()` builds into `_slotBuf` only when `canShow()` is true, so the buffer is never modified during a transmission. `RmtHiDriver::Write` holds the pointer until the transmission is done.

### ADR-6: Compile guard
All new code and every hunk in upstream files sits behind `#ifdef WLED_ENABLE_G35` (plus `ARDUINO_ARCH_ESP32` where needed). Upstream envs and ESP8266 build exactly as before. The override envs define the flag.

## 4. Files

| File | Change | Sprint |
|---|---|---|
| `wled00/src/WLEDpixelBus/G35Protocol.h` | new: constants, `packFrame`, `appendFrameSlots`, `mapColor`, `slotBit0Word/1Word`, `FrameBuilder` | 01, 03 |
| `tools/g35/host-test/` | new: Makefile, tests, generated `g35_vectors.h` | 01, 03 |
| `tools/g35/spike/` | new: standalone PlatformIO hardware spike (IDF RMT allowed here) | 02 |
| `wled00/src/WLEDpixelBus/WLEDpixelBus_RMT.{h,cpp}` | small: protected template hook and protected `_channel` for subclasses | 03 |
| `wled00/src/WLEDpixelBus/WLEDpixelBus_G35.{h,cpp}` | new: `G35Bus : RmtBus` | 03 |
| `wled00/src/WLEDpixelBus/WLEDpixelBus.cpp` | `createBus()` G35 branch, `getLedTiming()` entry | 04 |
| `wled00/const.h` | `TYPE_G35 39` | 04 |
| `wled00/bus_config.h` | `busTypeIsG35()`; length clamp to 63 | 04 |
| `wled00/bus_wrapper.h` | `allocateHardware` RMT-only for G35; fixed RGB layout | 04 |
| `wled00/bus_manager.cpp` | `BusDigital::getLEDTypes()` entry; `BusManager::on()` full-refresh hook | 04, 07 |
| `wled00/bus_manager.cpp` `LEDTypesToJson()` + `wled00/data/settings_leds.htm` | generic capability fields (max length, RMT-only, fixed order) and UI handling | 05 |

## 5. Power and enumeration

| Situation | Behaviour |
|---|---|
| ESP and string share one supply (recommended) | Both power up together. WLED's first show is a full in-order refresh, which enumerates the bulbs |
| ESP reboots (OTA, crash), string stays powered | Bulbs keep their addresses. The first in-order refresh is a normal update, so nothing breaks |
| String switched by WLED's relay pin | `handleOnOff()` calls `BusManager::on()` **before** driving the relay. The G35 hook calls `requestFullRefresh()` and holds frames until ≥ 50 ms after relay-on (Sprint 07) |
| String loses power on its own (separate PSU, loose plug) | Undetectable. If a partial update arrives first, the mapping scrambles until the next power cycle. Document this. The slow periodic full refresh limits the damage only if it happens to come first |

## 6. Performance budget

- Full redraw of 50 bulbs: 41 ms on the wire. WLED's frame loop waits for `canAllShow()`, so effects that change every bulb run at about 24 fps. That is fine for holiday lighting.
- Static scenes and slow effects send almost nothing, thanks to the diff.
- Sprint 06 adds an optional **frame budget** (max frames per `show()`, oldest-dirty-first) to cap the wait.

### Four strings on one ESP32 (target)
- **Parallel transmission.** `BusManager::show()` calls each bus's `show()` in turn. `RmtHiDriver::Write()` only starts the hardware and returns, so all four RMT channels send at once. A full redraw of 4 × 50 bulbs still takes ~41 ms, not 164 ms.
- **RMT memory.** The ESP32 has 8 memory blocks of 64 items. With four RMT buses, `RmtBus::begin()` gives each channel 2 blocks. At 8 items (80 µs) per source byte, each channel needs a refill only every ~0.6 ms.
- **RAM per string:** about 1 KB (RGB buffer 150 B, slot buffer 513 B, last-sent words 252 B). That's ~4 KB for four strings, all internal DRAM.
- **CPU.** Packing slots is a few µs per bulb on a 240 MHz core. Full redraws of all four strings cost well under 1 ms of CPU per frame (measure in Sprint 06).
- `G35Bus` and `FrameBuilder` keep all state per instance. Never use static or global per-string state: the RMT channel and block counters in `RmtBus` are the only shared statics, and they belong to upstream.

## 7. Risks

| Risk | Mitigation |
|---|---|
| Upstream refactors `WLEDpixelBus` or `RmtHiDriver` (active development in 2026) | Small guarded hunks; logic kept in pure files; rebase often; host tests catch protocol regressions |
| 3.3 V drive marginal | 74AHCT125 buffer (hardware.md); Sprint 02 tests both |
| C3: one RMT channel | One G35 bus per C3; the UI explains it; other digital buses use parallel SPI |
| Long frames make the main loop wait | Diff updates; Sprint 06 frame budget |
| Type ID collision with upstream | ADR-3 |
| Multi-string bugs found late (channel allocation, shared state) | A second-string check in Sprint 04's first-light gate; the full 4-string matrix in Sprint 07 |
