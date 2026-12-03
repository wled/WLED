# Sprint 00: Setup and baseline builds

**Goal:** the kit is installed and committed, both G35 build envs compile unchanged upstream code, baseline sizes are recorded, and both boards boot WLED.

**Size:** small (about 30–60 minutes of agent time, mostly build waiting). **Hardware:** both boards, USB cables. No string needed yet.

## Read first
- `CLAUDE.md`, `docs/g35/README.md`, `docs/g35/hardware.md` (parts list and pins only)
- `platformio_override.ini`

## Scope
In: toolchain check, web UI build, both env builds, recording sizes, boot test, committing the kit.
Out: any change under `wled00/`.

## Tasks
1. Check the toolchain: `git --version`, `node --version` (must be ≥ 20, per `package.json` engines), `pio --version`, `python3 --version`, `g++ --version`. If anything is missing, stop and tell the human what to install.
2. Confirm branch `g35` and a clean tree (`git status`).
3. Confirm the override is active: `pio project config --json-output` must list `esp32dev_g35`, `esp32dev_g35_debug`, `esp32c3_g35` and `esp32c3_g35_debug`, and their build_flags must include `-D WLED_ENABLE_G35`.
4. `npm ci && npm run build && npm test`. All must pass.
5. `pio run -e esp32dev_g35`, then `pio run -e esp32c3_g35`. Copy the "RAM:" and "Flash:" summary lines into the Baseline table in `progress.md`.
6. Check that `build_output/release/` contains `WLED_*_ESP32_G35.bin` and `WLED_*_ESP32-C3_G35.bin`.
7. **HUMAN GATE A (boot test):**
   - Fit the U.FL antenna on the WROOM-32U board.
   - Run `/g35-flash esp32dev_g35 <port>`, connect to the `WLED-AP` WiFi network (password `wled1234`) and open `http://4.3.2.1`.
   - Repeat with `/g35-flash esp32c3_g35 <port>`. If the C3 shows no serial output, switch `ARDUINO_USB_CDC_ON_BOOT` in `platformio_override.ini` (1 for native-USB boards, 0 for boards with a USB-UART chip) and re-flash.
   - Report: did both boards boot, did the AP appear, and does the serial monitor show the boot log?
8. Ask the human to commit the kit (see `docs/g35/README.md` install steps), or propose the commit for their approval.

## Acceptance criteria
- [ ] `npm test` passes.
- [ ] `esp32dev_g35` and `esp32c3_g35` build. Sizes are recorded in `progress.md`.
- [ ] `pio project config` shows `WLED_ENABLE_G35` in both G35 envs.
- [ ] The human confirms both boards boot WLED (gate A).
- [ ] The kit is committed on branch `g35`, with `platformio_override.ini` force-added.
- [ ] The `progress.md` status for 00 is `done`, and the session log has an entry.

## Gotchas
- The first PlatformIO build downloads the tasmota platform and toolchains (hundreds of MB). Allow 10+ minutes.
- If the C3 board needs a different flash mode or board definition, change only `platformio_override.ini`, and note it in the progress log.
