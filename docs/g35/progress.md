# G35 progress board

Claude reads this file at the start of every session and updates it at the end of every sprint (`/sprint-close`). Keep entries short and factual. Write "verified" only for things that were actually run or observed.

## Status

| # | Sprint | Status | Closed | Commit |
|---|---|---|---|---|
| 00 | Setup and baseline builds | not started | | |
| 01 | Protocol core and host tests | not started | | |
| 02 | Hardware spike (standalone) | not started | | |
| 03 | G35Bus and RMT slot transport | not started | | |
| 04 | First light: TYPE_G35 in WLED | not started | | |
| 05 | Settings UI | not started | | |
| 06 | Color fidelity and performance | not started | | |
| 07 | Power, enumeration, four strings | not started | | |
| 08 | Hardening and release | not started | | |

Status values: `not started` · `in progress` · `blocked: <reason>` · `waiting on human gate` · `done`

## Current focus

Next: **Sprint 00**. Install the kit, then get baseline builds and the hardware hookup working.

## Baseline (filled in by Sprint 00)

| Env | Flash used | RAM used | Notes |
|---|---|---|---|
| esp32dev_g35 | | | |
| esp32c3_g35 | | | |

## Hardware findings

These are facts observed on the real strings. Later sprints rely on them.

| Date | Board / pin / drive | Finding |
|---|---|---|
| | | Direct 3.3 V drive works? |
| | | Intensity above 0xCC: any visible effect or problems? |
| | | Timing margin (spike sweep): min/max slot length that still works |
| | | Measured full-frame time for 50 bulbs |
| | | Minimum power-up delay before enumeration |

## Decisions log

| Date | Decision | Why | ADR |
|---|---|---|---|
| 2026-12-02 | Slot encoding through the existing RmtHiDriver | No ISR changes; shares RMT allocation | ADR-1 |
| 2026-12-02 | TYPE_G35 = 39, a digital type under BusDigital | Reuses brightness, ABL, segments and config | ADR-2, ADR-3 |
| 2026-12-02 | Target: up to 4 strings on one ESP32-DevKitC (one RMT channel each, sent in parallel); C3 = 1 string | Michael's planned installs use up to 4 strings per controller | architecture §6 |

## Open questions

- Multi-string on a C3 would need a new SPI-based G35 driver (ADR-1 option E). Out of scope unless a C3 multi-string controller is wanted later.

## Session log

<!-- Newest first. Template:
### YYYY-MM-DD: Sprint NN: <short title>
- Did: …
- Verified: <commands run and their results; human-gate observations in the human's words>
- Not verified / assumptions: …
- Next: …
-->
