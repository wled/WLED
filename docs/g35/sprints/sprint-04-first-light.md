# Sprint 04: First light, TYPE_G35 in WLED

**Goal:** "GE G35" becomes a selectable LED type. WLED builds a `G35Bus` for it, and effects, brightness, on/off and segments drive a real string on both boards.

**Size:** medium. **Hardware:** a string on each board in turn (wiring from Sprint 02).

## Read first
- `docs/g35/architecture.md` §2–§4 (ADR-2, ADR-3)
- `wled00/const.h`: the `TYPE_*` block (grep `TYPE_DIGITAL_MAX`)
- `wled00/bus_config.h`: the `busType*` helpers and `adjustBounds()`
- `wled00/bus_wrapper.h`: `legacyHasFixedChannelMap`, `resolveChannelLayout`, `PixelBusAllocator::allocateHardware` and `create`
- `wled00/src/WLEDpixelBus/WLEDpixelBus.cpp`: `getLedTiming`/`getTimingIndex`, and `createBus` (the RMT case and the post-construction block)
- `wled00/bus_manager.cpp`: `BusDigital::BusDigital` (lines ~141–215) and `BusDigital::getLEDTypes`

## Scope
In: registering the type, hardware allocation, constructing the bus, the length clamp, the type list. Every hunk guarded (ADR-6).
Out: UI polish (the type just shows up as a normal digital type for now) and relay handling.

## Tasks
1. `const.h`: `#define TYPE_G35 39  // GE Color Effects G-35 (fork: WLED_ENABLE_G35)`. A plain define is harmless. A compile-time check can't catch upstream giving 39 to a different type name, so add a "rebase check" line to `progress.md`: after every upstream merge, run `grep -nw 39 wled00/const.h` and confirm only `TYPE_G35` and `TYPE_DIGITAL_MAX` use it.
2. `bus_config.h`: `constexpr bool busTypeIsG35(uint8_t t)`, which returns false unless `WLED_ENABLE_G35`. In `adjustBounds()`, clamp `count` to `G35::MAX_BULBS` (63) for G35. Check that `busTypeHasRGB` is true and `busTypeHasWhite`/`busTypeHasCCT` are false for 39 with no changes.
3. `bus_wrapper.h`:
   - `legacyHasFixedChannelMap(TYPE_G35)` returns true, and `resolveChannelLayout` gives 3 channels mapped `CH_R, CH_G, CH_B`, so `_pixelData` is R,G,B in address order and the color order is ignored.
   - `allocateHardware`: for G35, take an RMT channel if one is free, else return false with a `DEBUG_PRINTF_P` explaining that G35 needs RMT. Never fall back to parallel or BitBang.
4. `WLEDpixelBus.cpp`:
   - `getLedTiming(TYPE_G35)` returns the default timing (any harmless entry; G35Bus ignores it).
   - In `createBus()`, in the `BusDriver::RMT` case, construct `G35Bus` when `ledType == TYPE_G35`.
   - Include `WLEDpixelBus_G35.h` guarded.
5. `bus_manager.cpp`: add `{TYPE_G35, "D", PSTR("GE G35")}` to `BusDigital::getLEDTypes()`, guarded.
6. Builds: host tests, `esp32dev_g35`, `esp32c3_g35`, `esp32dev` (regression) and `esp32c3dev` (regression).
7. **HUMAN GATE D (first light, DevKitC).** Flash `esp32dev_g35`, join its AP or your WiFi, then open **Config → LED Preferences** and set:
   - LED output 1: type **GE G35**, GPIO **16**, length **50**. Save; it reboots.
   - Check: solid red, green, blue and white from the color wheel.
   - Brightness: does the slider dim smoothly (low end visible)?
   - Effects: Rainbow, Colorloop, Chase, Twinkle.
   - On/off button.
   - The Info page: what FPS does it show during Rainbow?
   - A two-segment setup (0–24 red, 25–49 blue).
   - Reboot the ESP with the string still powered: do the colors come back right?
   - **Early multi-string check (if you have a second string wired):** add LED output 2 as GE G35 on GPIO17, start 50, length 50. Save and reboot. Does Rainbow flow across both strings, and does each string still enumerate correctly? Full 4-string testing is in Sprint 07; this is only an early check of channel allocation.
   - Report what worked and what didn't.
8. **HUMAN GATE E (C3).** Same as gate D on `esp32c3_g35`, GPIO4. Also add a second digital output (WS281x type, any free pin, length 10, no strip attached) and confirm the G35 still works. That second output should land on the parallel-SPI driver.

## Acceptance criteria
- [ ] All five builds pass. Upstream envs contain no G35 symbols.
- [ ] Gates D and E are confirmed by the human. The FPS figure is recorded in `progress.md`.
- [ ] Config round-trip: after a reboot, LED Preferences still shows GE G35 / pin / 50.
- [ ] On C3, a G35 bus plus a WS281x bus doesn't break the G35. If the WS281x gets the RMT channel first, G35 fails with a clear debug message and the order dependency is noted in Open questions for Sprint 05/07.
- [ ] The reviewer found no blocking issues.

## Gotchas
- LED Preferences will still show color order, the timing customization and the driver selector for G35. That is expected; Sprint 05 hides them.
- `BusConfig::adjustBounds` runs on load, so a stored length > 63 gets silently clamped. That's fine, but log it with `DEBUG_PRINTF_P`.
- With `skip` > 0, the skipped pixels are real bulbs at addresses 0..skip-1 that stay black. That is correct, so leave it.
