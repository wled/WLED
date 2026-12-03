# GE G-35 support for WLED: project docs

This fork adds a native "GE G35" LED type to WLED for ESP32 (DevKitC / WROOM-32U, up to 4 strings) and ESP32-C3 (1 string). The work is split into sprints sized for one Claude Code session each, run with the Opus model.

## Install the kit into your fork (once)

1. Fork `wled/WLED` on GitHub, clone it, and create a branch: `git checkout -b g35`.
2. Copy this kit into the repo root. It adds `CLAUDE.md`, `.claude/`, `docs/g35/`, `tools/g35/` and `platformio_override.ini`.
3. Upstream's `.gitignore` excludes `platformio_override.ini`. Track it in your fork with `git add -f platformio_override.ini`.
4. Commit: `git add CLAUDE.md .claude docs/g35 tools/g35 && git commit -m "G35: add Claude Code kit"`.
5. Start Claude Code in the repo root and run `/sprint 00`.

## Running a sprint

```
/sprint 03          # loads the brief and progress board, plans, implements, verifies, stops at human gates
/g35-build          # builds everything the current sprint needs (web UI, host tests, both firmware envs)
/g35-flash esp32dev_g35 /dev/ttyUSB0   # human present: upload and open the serial monitor
/sprint-close       # independent review, acceptance check, progress update, proposed commit message
```

Rules of thumb:
- One sprint per session. Start a fresh session (or `/clear`) between sprints. `progress.md` carries the state.
- When Claude stops at a **HUMAN GATE**, do the physical check and report what you actually saw.
- Claude asks before committing. Read the diff first: AGENTS.md makes you responsible for what is committed.

## Documents

| File | Purpose |
|---|---|
| `progress.md` | Status board, hardware findings, decisions, session log |
| `protocol.md` | G35 wire protocol, slot encoding, color mapping |
| `architecture.md` | How G35 fits into WLED's bus layers; ADRs; file plan |
| `hardware.md` | Wiring, level shifting, pins for both boards, bench procedure |
| `test-vectors.json` | Golden frames, checked against G35Arduino |
| `sprints/` | One brief per sprint |

## Sprint map

| # | Sprint | Hardware needed | Main output |
|---|---|---|---|
| 00 | Setup and baseline | Boards (boot test) | Builds green, kit committed |
| 01 | Protocol core | none | `G35Protocol.h` with host tests |
| 02 | Hardware spike | **String + both boards** | Proof the waveform drives real bulbs; measured margins |
| 03 | G35Bus and transport | none (compile only) | `G35Bus` on RmtHiDriver; `FrameBuilder` with tests |
| 04 | First light in WLED | **String + both boards** | `TYPE_G35` selectable; effects run |
| 05 | Settings UI | Browser + one board | UI hides irrelevant options, enforces limits |
| 06 | Color and performance | String | Tuned mapping, frame budget, FPS numbers |
| 07 | Power and four strings | **4 strings + DevKitC**, relay optional | Relay re-enumeration; 4 strings in parallel on one ESP32 |
| 08 | Hardening and release | Both boards | Reviewed branch, release binaries, user guide |
