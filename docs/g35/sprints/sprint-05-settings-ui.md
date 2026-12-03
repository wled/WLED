# Sprint 05: Settings UI for G35

**Goal:** LED Preferences treats GE G35 properly. It hides options that don't apply, enforces the 63-bulb limit, explains the C3 single-RMT constraint and shows a short wiring hint. The UI learns these traits from generic capability fields in the type JSON, so no type ID is hard-coded in JS.

**Size:** medium. **Hardware:** one board (any) with a string attached, plus a desktop browser and a phone browser.

## Read first
- `docs/web.instructions.md` (upstream UI rules: tabs, `common.js` helpers)
- `wled00/bus_manager.cpp`: `LEDTypesToJson()` and `BusManager::printLEDTypesJSON()`
- `wled00/data/settings_leds.htm`: grep for `function isDig`, `canCst`, `isHub75`, `"co"+n`, `LC`, `maxRMT`, `driver`. Read only the matching ranges, since the file is ~1.4k lines.
- `tools/cdata-test.js`: what `npm test` checks

## Design
Emit generic, optional capability fields from C++ for each type that needs them. Only G35 uses them now, but they are named so upstream could reuse them:

| Field | Meaning | G35 value |
|---|---|---|
| `ml` | max LEDs per output | 63 |
| `fo` | fixed channel order (hide color order) | 1 |
| `nc` | no per-bus timing or channel customization | 1 |
| `dr` | allowed drivers: `"R"` = RMT only | `"R"` |
| `hn` | short hint text shown under the type | `"GE G35: max 63 bulbs. Bulb 1 = first after controller."` |

The JS reads them with defaults (`gT(t).ml ?? 0`, and so on).

## Tasks
1. In `LEDTypesToJson()`, append the fields for G35 only, guarded with `WLED_ENABLE_G35`. Watch the `char str[256]` buffer; print the extra fields with separate `dest.print` calls.
2. In `settings_leds.htm`:
   - Length field: `max` = `ml` when set, and validation shows the limit.
   - Hide the color-order selector when `fo`. Hide "customize" (`canCst`) when `nc`.
   - Driver selector: when `dr === "R"`, force RMT and hide the selector.
   - On C3 (`maxRMT == 1`), if a G35 output exists, a second output can't take RMT. Show a warning when the G35 output isn't the first RMT user, or reorder the allocation in `allocateHardware` so G35 is always served first (decide, then record in the ADR table in `architecture.md`).
   - Show the `hn` hint text under the type select.
   - Leave the ABL field visible. Default milliamps-per-LED for G35 is 0 (ABL off) until a measured value exists (see Sprint 06).
3. `npm run build && npm test`, then both G35 env builds and the `esp32dev` regression build.
4. **HUMAN GATE F (UI).** On one board, open LED Preferences in a desktop browser and on a phone:
   1. Choose GE G35. Color order, customize and driver are hidden, and the hint is shown.
   2. Type 70 as the length. It is refused or capped at 63, with a clear message.
   3. Switch to WS281x and back. The normal fields come back for WS281x.
   4. Save, reboot, reopen. Are the values kept?
   5. On the C3: add a WS281x output after the G35 output. Is the warning or behavior what was chosen in task 2?
   6. Report anything confusing.

## Acceptance criteria
- [ ] `npm test` passes. The generated `html_*.h` files are not committed (they're gitignored).
- [ ] No type IDs in JS; behavior is driven by the capability fields only.
- [ ] Gate F is confirmed, and the C3 decision is recorded in `architecture.md`.
- [ ] Builds pass (G35 envs and the upstream regression).
- [ ] UI hunks follow upstream style (tabs, existing helpers), as confirmed by the reviewer.
