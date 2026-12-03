# Sprint 08: Hardening, documentation and release

**Goal:** a reviewed, clean `g35` branch; release binaries for both boards; a user guide; and a written record of what was and wasn't tested.

**Size:** medium. **Hardware:** both boards, for a final smoke test.

## Tasks
1. **Full-branch review.** Run the `g35-reviewer` subagent on `git diff main...g35`, then fix or explicitly accept each finding (with the human). Check:
   - AI markers on every non-trivial block, and a brief comment on every non-trivial function (AGENTS.md).
   - Every hunk in an upstream file is guarded by `WLED_ENABLE_G35`. There are no stray reformatting changes (`git diff -w` vs `git diff`).
   - No dead code. Debug output goes through the macros only. There are no `Serial.print`.
   - `platformio.ini` is untouched.
2. **Build matrix.** Run each build and record pass/fail in `progress.md`:
   - `esp32dev_g35`, `esp32dev_g35_debug`, `esp32c3_g35`, `esp32c3_g35_debug`
   - upstream regression: `esp32dev`, `esp32c3dev`, `nodemcuv2` (checks that ESP8266 doesn't see G35)
   - `npm test`, `make -C tools/g35/host-test`
3. **Sizes.** Compare flash and RAM against the Sprint 00 baseline, and record the delta.
4. **User guide** at `docs/g35/USER_GUIDE.md`, written for a WLED user rather than a developer. Cover:
   - what's supported
   - wiring (link hardware.md)
   - flashing the release `.bin` (WLED web installer won't have it, so use esptool or the WLED OTA page)
   - LED Preferences settings
   - the limits: 63 bulbs per output, ~24 fps for full-string effects, 1 output on C3, and that the string must not lose power separately
   - troubleshooting
5. **Release files.** Collect `build_output/release/WLED_*_ESP32_G35.bin` and `WLED_*_ESP32-C3_G35.bin`. Have the human tag the branch (for example `v17.0.0-dev-g35.1`) and optionally attach the files to a GitHub release on the fork.
6. **Upstream-readiness note** (optional; ask the human whether they want to propose this upstream). Upstream requires the following, and the agent must **not** post anything to upstream itself (AGENTS.md):
   - a PR using `.github/PULL_REQUEST_TEMPLATE.md`
   - an AI-assistance disclosure
   - a summary in the human's own words
   - maintainer approval for any `platformio.ini` change
   Draft `docs/temp/g35-upstream-pr.md` locally. The `docs/temp/` folder is gitignored upstream.
7. **Rebase checklist.** Append to `progress.md`:
   - how to merge upstream `main` into `g35`
   - which files usually conflict (the RmtBus hook, `bus_wrapper.h`, `settings_leds.htm`)
   - the commands to re-verify: host tests, the build matrix, a gate D smoke test
   - the TYPE_G35 collision grep
8. **HUMAN GATE I (smoke test).** Flash both release binaries fresh: erase first with `pio run -e <env> -t erase`, then upload. Configure from scratch using only USER_GUIDE.md. Report any step that was unclear.

## Acceptance criteria
- [ ] The reviewer has no open blocking findings.
- [ ] The full build matrix passes and is recorded.
- [ ] USER_GUIDE.md exists, and the human completed gate I using only it.
- [ ] Release `.bin` files exist for both boards.
- [ ] `progress.md` shows all sprints done, and includes the rebase checklist and a "tested vs. not tested" summary.
