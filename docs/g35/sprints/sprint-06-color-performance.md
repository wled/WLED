# Sprint 06: Color fidelity and performance

**Goal:** G35 colors look right across the brightness range, busy effects stay responsive, and static scenes cost almost nothing. Back each claim with measured numbers.

**Size:** medium. **Hardware:** string on the DevKitC (C3 spot-check at the end).

## Read first
- `docs/g35/protocol.md`: "Color mapping" and "Throughput"
- `G35::mapColor` and `G35::FrameBuilder` in `G35Protocol.h`
- `progress.md`: the FPS and hardware findings from Sprints 02 and 04

## Tasks
1. **Measure first.** In debug builds only, add `DEBUGBUS_PRINTF_P` stats to `G35Bus`: frames sent per `show()`, bytes, and the time `show()` → TX done (from `esp_timer_get_time()` at `Write` to the first `canShow()` that returns true). Print once per second at most. Run Rainbow, Colorloop, Twinkle, Solid and Breathe at 50 bulbs and record frames/show and fps in `progress.md`.
2. **Frame budget (optional feature, off by default).** Add `FrameBuilder::setMaxFramesPerBuild(uint8_t n)` (0 = unlimited). When the budget is exceeded, send the *oldest-dirty* bulbs first, so every bulb converges and none starve. Keep per-address dirty ages in the builder. Host tests: with budget 10 and 50 changed bulbs, five builds deliver all 50 exactly once; a bulb that keeps changing can't starve the others.
   - Expose it as a compile-time default `G35_MAX_FRAMES_PER_SHOW` (0). Only add a runtime setting if the human wants one after seeing the numbers.
3. **Periodic full refresh (robustness).** Add a compile-time `G35_FULL_REFRESH_MS` (default 0 = off; suggest 10000) in `G35Bus::show()` that calls `requestFullRefresh()` on a timer. Measure its cost (one 41 ms frame) and note it.
4. **Color review (HUMAN GATE G).** Flash `esp32dev_g35_debug`. Then:
   1. Solid colors at brightness 255, 128, 32, 8 and 2. Does hue stay stable as it dims? At what brightness do bulbs turn off?
   2. White at full: bluish or warm? Compare with a WS2812 strip if you have one.
   3. A slow Fade or Breathe effect: visible stepping at the low end?
   4. Rainbow at 50 bulbs: smooth, or jerky (target ≥ 20 fps)?
   5. Report your impressions.
5. **Act on the gate:**
   - If the dimming steps are too coarse at the low end, try an intensity curve in `mapColor` (for example, a small lookup table) and **add host tests for it**.
   - If white is off, add optional per-channel 4-bit scaling constants (`G35_WB_R/G/B`, default 15/15/15) applied in `mapColor`.
   - Change one thing at a time and re-run the relevant gate step.
6. **ABL:** if the human can measure the current of one full-white bulb (string current at full white ÷ 50), record it, and use it as the default `milliAmpsPerLed` for G35. Otherwise leave it at 0 (ABL off) and say so in the user guide.
7. Builds: host tests, both G35 envs and their debug envs, and the `esp32dev` regression.

## Acceptance criteria
- [ ] Stats from task 1 are in `progress.md` (effect → frames/show, fps).
- [ ] Frame budget and periodic refresh are implemented, host-tested and off by default.
- [ ] Gate G impressions are recorded, and any mapping change is justified by them and covered by tests.
- [ ] No debug output in release builds (checked by grep, and by the reviewer).
