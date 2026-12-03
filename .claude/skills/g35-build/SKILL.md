---
name: g35-build
description: Build and test everything the G35 fork needs (web UI, host tests, G35 firmware envs, upstream regression env) and report a pass/fail table. Use before closing a sprint or when the user types /g35-build.
argument-hint: "[quick|full]"
---

# G35 build and test

Mode: `$ARGUMENTS`. Empty means `full`.

Run the steps in order. Run them one at a time, because parallel PlatformIO builds collide in `.pio/`. Use a 10-minute timeout for each firmware build. Keep going after a failure so the table is complete, but show the first compiler error, trimmed to the relevant lines.

| Step | Command | quick | full |
|---|---|---|---|
| 1 | `npm run build` (run `npm ci` first if `node_modules/` is missing) | if `wled00/data/` changed | yes |
| 2 | `npm test` | if `wled00/data/` changed | yes |
| 3 | `make -C tools/g35/host-test`, if that directory exists | yes | yes |
| 4 | `pio run -e esp32dev_g35` | yes | yes |
| 5 | `pio run -e esp32c3_g35` | no | yes |
| 6 | `pio run -e esp32dev` (upstream regression; from Sprint 03 on) | no | yes |
| 7 | `pio run -e esp32c3dev` (upstream regression; from Sprint 04 on) | no | yes |

Use `git diff --name-only HEAD` to tell whether `wled00/data/` changed.

Report a table with Step, Result (pass/fail/skipped) and Notes. For each firmware env that passed, the Notes column holds its RAM and Flash lines. Then list any failures, with a one-line diagnosis each.

From Sprint 03 on, after step 6, also check that the upstream build has no G35 code: `grep -a -c G35Bus .pio/build/esp32dev/firmware.elf` should print `0`. The ELF keeps symbol names, so a G35 class that leaked into the upstream build shows up as a non-zero count.
