---
paths:
  - "wled00/*.cpp"
  - "wled00/*.h"
---

# Rules for edits to upstream WLED core files (G35 fork)

- Keep every change a small hunk inside `#ifdef WLED_ENABLE_G35` … `#endif`. Upstream envs must compile the same code as before.
- Don't reformat, re-indent or fix whitespace on lines you didn't change. Those edits cause merge conflicts on every upstream rebase.
- Find code by symbol name, never by the line numbers in the docs. Upstream `main` changes weekly.
- Prefer one hook call into G35 code over logic inlined in core files. G35 logic belongs in `wled00/src/WLEDpixelBus/` files.
- `platformio.ini` is not edited. Build changes go in `platformio_override.ini`.
- After editing these files, build `esp32dev_g35` and the upstream `esp32dev` env.
