# Sprint 07: Power, enumeration and four strings

**Goal:** bulb addressing survives every normal power situation (boot, ESP reboot, relay on/off, OTA), and **four G35 strings run together on one ESP32-DevKitC**, as fast as a single string.

**Size:** medium to large. If the four-string work uncovers allocator problems, split it into 07a (power) and 07b (four strings). **Hardware:** four strings wired per hardware.md "Four strings on one DevKitC", the 74AHCT125 with all four gates used, and the power arrangement you plan to use outdoors. A relay module on WLED's relay pin is optional but recommended.

## Read first
- `docs/g35/architecture.md` §5 (power and enumeration) and §6 "Four strings on one ESP32"
- `docs/g35/hardware.md`: "Four strings on one DevKitC" and "Power for four strings"
- `wled00/button.cpp`: `handleOnOff()` (it calls `BusManager::on()` *before* driving the relay pin)
- `wled00/bus_manager.cpp`: `BusManager::on()` and `BusManager::off()`
- `wled00/src/WLEDpixelBus/WLEDpixelBus_RMT.cpp`: the channel and memory-block allocation at the top of `RmtBus::begin()`
- `progress.md`: the minimum power-up delay measured in Sprint 02, and the multi-string result from Sprint 04 if it was run

## Tasks
1. **Relay-on re-enumeration.** In `BusManager::on()` (guarded), for **every** bus of `TYPE_G35`, reach the `G35Bus` (through `BusDigital`; add a small accessor if needed) and call `requestFullRefresh()` plus `holdOffUntil(millis() + G35_POWERUP_MS)`. While held off, `G35Bus::show()` returns true **without transmitting**, and the data stays dirty. `canShow()` must stay true so WLED never waits. Default `G35_POWERUP_MS` = max(50, Sprint 02's measured minimum × 2).
2. **Off behavior.** When WLED turns off with a relay configured, nothing extra is needed. Without a relay, WLED sends black frames, and that is fine. Confirm that "off" doesn't leave stale frames pending in any builder.
3. **Four strings.** Configure four G35 outputs (GPIO 16/17/18/19, starts 0/50/100/150, length 50 each) in `esp32dev_g35_debug`. Then:
   - From the `WLED_DEBUG_BUS` log, confirm four distinct RMT channels, 2 memory blocks each, and no placeholder buses.
   - Confirm that the four transmissions overlap in time. Add a debug-only timestamp of each `Write()` start and of TX done (via `canShow()`). With all four strings changing every frame, the total time per frame should stay close to one string's time (~41 ms), not four times it. Record the numbers.
   - Review `G35Bus` and `FrameBuilder` for any static or shared per-string state. There must be none.
   - Sixteen outputs is not a goal, but check that a 5th G35 output (if configured) is either supported or fails cleanly.
4. **Mixed outputs on the ESP32.** Four G35 outputs plus one WS281x output (any free pin, length 10, no strip attached) must not break the G35 strings. Record which driver the WS281x output got.
5. **C3 single-channel rule.** Confirm the behavior chosen in Sprint 05. A second G35 output on a C3 must fail cleanly, with a debug message and a UI hint, and must not crash.
6. Builds: host tests, both G35 envs and their debug envs, and the regression envs `esp32dev` and `esp32c3dev`.
7. **HUMAN GATE H (power and four-string matrix).** Run each line and report pass or fail:
   1. Cold boot with all four strings on your planned power arrangement. Are all colors correct?
   2. ESP reset button with the strings powered. Do the colors come back without scrambling on every string?
   3. OTA update (Settings → Security & Updates) with the strings powered. Correct afterwards?
   4. Relay configured (Settings → LED Preferences → relay GPIO) and switching the string supply: off, then on, ×5. Correct every time, on all four strings?
   5. One string unplugged and replugged while WLED is on, with no relay. Expected to scramble or go dark until the next power cycle; describe what you see, and confirm the other three strings are unaffected.
   6. Rainbow across all four strings (200 bulbs). Does it flow smoothly from string 1 through string 4? Write down the FPS from the Info page, next to the one-string FPS from Sprint 04.
   7. Use the actual data-cable lengths you plan to install (at least the longest run). Run the test pattern for 10 minutes: any flicker or wrong colors at the far strings?
   8. Full white on all four strings for 5 minutes. Does any string dim at its far end, or the ESP brown out or reboot?
   9. C3: try adding a second G35 output. What happens?

## Acceptance criteria
- [ ] Every gate H item is recorded. Items 1–4 and 6–8 pass. Item 5's behavior is documented for the user guide.
- [ ] Four distinct RMT channels are confirmed in the debug log, and the overlap timing is recorded. The four-string full-frame time is within ~20 % of one string's.
- [ ] No static or shared per-string state in G35 code, as confirmed by the reviewer.
- [ ] The hold-off logic has host tests if it lives in `FrameBuilder`, or a reviewed state diagram in the PR notes if it lives in `G35Bus`.
- [ ] The reviewer confirms that `canShow()` can never stay false, and that `show()` never blocks.
- [ ] Builds pass.
