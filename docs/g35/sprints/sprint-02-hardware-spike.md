# Sprint 02: Hardware spike (standalone, outside WLED)

**Goal:** prove on real strings, from both boards, that the slot-encoded waveform from `G35Protocol.h` drives G35 bulbs, and measure the margins later sprints depend on. WLED is not involved yet. This sprint is where wiring and protocol problems should show up.

**Size:** medium for Claude, plus a hands-on session for the human. **Hardware:** one G35 string, both boards, the buffer from hardware.md, a logic analyzer if available.

## Read first
- `docs/g35/hardware.md` (all of it)
- `docs/g35/protocol.md`: sections "Addressing and enumeration" and "Slot encoding"
- `wled00/src/WLEDpixelBus/G35Protocol.h` (from Sprint 01)

## Scope
In: a new standalone PlatformIO project under `tools/g35/spike/`. Using the ESP-IDF RMT driver is **allowed here, and only here**.
Out: any change under `wled00/`.

## Tasks
1. Create `tools/g35/spike/platformio.ini`:
   ```ini
   [env]
   ; copy the platform URL exactly from WLED platformio.ini [esp32_idf_V5] platform =
   platform = <same URL as WLED>
   framework = arduino
   monitor_speed = 115200
   build_flags = -D WLED_ENABLE_G35 -I ../../../wled00/src/WLEDpixelBus

   [env:devkitc]
   board = esp32dev
   build_flags = ${env.build_flags} -D G35_PIN=16 -D ARDUINO_USB_CDC_ON_BOOT=0

   [env:c3]
   board = esp32-c3-devkitm-1
   build_flags = ${env.build_flags} -D G35_PIN=4 -D ARDUINO_USB_MODE=1 -D ARDUINO_USB_CDC_ON_BOOT=1
   ```
2. Create `tools/g35/spike/src/main.cpp`:
   - An IDF 5 RMT TX channel: `rmt_new_tx_channel` with `resolution_hz = 40'000'000`, `mem_block_symbols = SOC_RMT_MEM_WORDS_PER_CHANNEL` and `clk_src = RMT_CLK_SRC_DEFAULT`. Use `rmt_new_bytes_encoder` with `bit0`/`bit1` built from `G35::slotBit0Word/slotBit1Word` (`rmt_symbol_word_t` has the same layout as `rmt_item32_t`), `msb_first = 1`, and transmit config `eot_level = 0`.
   - A slot buffer for up to 63 frames, built with `G35::appendFrameSlots`.
   - Serial commands, one letter plus arguments:
     - `n <count>`: string length (default 50)
     - `e`: enumerate (in-order frames 0..n-1, intensity 0xCC, red)
     - `t`: the G35Arduino-style test pattern (red, green, blue fills; three red at the start and three green at the end, ×8; white for 5 s; yellow, cyan, magenta; off)
     - `f <r> <g> <b> [i]`: fill with an 8-bit color through `G35::mapColor` (with optional max intensity)
     - `r <addr> <i> <r4> <g4> <b4>`: one raw frame
     - `b <i>`: broadcast intensity
     - `s <percent>`: rebuild the encoder with the slot length scaled 70–140 % (timing sweep)
     - `p`: time a full n-bulb transmission with `esp_timer_get_time()` and print µs
     - `w <ms>`: power-up delay test. Print "unplug and replug string power, then press Enter", wait for Enter plus `<ms>`, then enumerate and fill white
   - Print a help line at boot. No WiFi.
3. Build both envs: `cd tools/g35/spike && pio run -e devkitc && pio run -e c3`.
4. Add `tools/g35/spike/README.md`: what the spike is for, how to flash it (`pio run -e devkitc -t upload`), and the command list.
5. **HUMAN GATE B (DevKitC).** Wire it per hardware.md, starting **with the buffer**. Flash the `devkitc` env and open the monitor. Then:
   1. Run `e` then `t`. Does every bulb follow the pattern? Are the first three red and the last three green during the end-tickle?
   2. Run `p` with n = 50 and report the µs (expect about 41,000).
   3. Run `f 255 128 0`, `f 10 5 0` and `f 1 1 1`. Do the colors and dim levels look right?
   4. Try `r 0 255 15 15 15` against `r 1 204 15 15 15`. Is 0xFF visibly brighter than 0xCC, or does it do anything odd?
   5. Run `s` at 70, 80, 90, 110, 120, 130 and 140, each followed by `t`. Report the range that still works.
   6. Remove the buffer, drive directly from 3.3 V through 100 Ω, and repeat step 1. Does it work, and is it stable for 10 minutes?
   7. Try `w 0`, `w 20` and `w 50`. What is the shortest delay that enumerates reliably?
   8. If you have a logic analyzer, capture one `r 0 204 15 0 0` frame and compare it with `bulb0_red_max.waveform` in test-vectors.json.
6. **HUMAN GATE C (C3).** Repeat steps 1–3 and 6 with the `c3` env on GPIO4.
7. Record every answer in the "Hardware findings" table in `progress.md`. Update the **[verify in Sprint 02]** items in protocol.md with what was measured (keep the old text as "nominal").

## Acceptance criteria
- [ ] Both spike envs build.
- [ ] The human confirms that enumeration and the test pattern work on both boards (gates B and C).
- [ ] The Hardware findings table is filled in: drive level, intensity ceiling, timing margin, frame time, power-up delay.
- [ ] protocol.md is updated with the measured facts.
- [ ] If anything failed, the cause is identified or the open question is recorded. **Do not start Sprint 03 until the waveform is confirmed on hardware.**

## If it doesn't light
1. Check power first: 5 V at the string, and a common ground.
2. Check the data pin and lead order with a meter (V+, DATA, GND).
3. Use the logic analyzer. Is the line idle LOW? Is the start pulse 10 µs? Is there a 30 µs gap?
4. The C3 can be silent on serial if `ARDUINO_USB_CDC_ON_BOOT` doesn't match the board.
5. Try the timing sweep: some strings may prefer slightly longer slots.
