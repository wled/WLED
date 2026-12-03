# tools/g35

Developer tools for the G35 fork. Nothing here is part of the firmware build.

| Path | Purpose | Created in |
|---|---|---|
| `gen_vectors.py` | Generates `docs/g35/test-vectors.json` and, with `--cpp-header`, `host-test/g35_vectors.h` | kit |
| `crosscheck/` | Re-verifies `gen_vectors.py` against G35Arduino's own encoder: clones G35Arduino, traces its pin output on the host, compares bits. Run `python3 tools/g35/crosscheck/crosscheck.py` | kit |
| `host-test/` | Host unit tests for `wled00/src/WLEDpixelBus/G35Protocol.h` (`make -C tools/g35/host-test`) | Sprint 01 |
| `spike/` | Standalone PlatformIO hardware spike for both boards (uses the IDF RMT driver; not WLED) | Sprint 02 |

Run `crosscheck.py` whenever you change `gen_vectors.py`. It needs `git`, `g++` and network access to GitHub.
