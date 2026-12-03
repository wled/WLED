---
paths:
  - "wled00/src/WLEDpixelBus/**"
---

# Rules for WLEDpixelBus code (G35 fork)

- **`RmtHiDriver.cpp` is off-limits** unless the current sprint brief explicitly allows it. G35 uses the existing driver with slot templates (`architecture.md` ADR-1).
- Do not include `driver/rmt_tx.h`, `driver/rmt.h` or any other ESP-IDF RMT driver header. WLED drives RMT through `hal/rmt_ll.h` and its own ISR.
- Any buffer handed to `RmtHiDriver::Write()` must come from `heap_caps_malloc(..., MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)`. It must not be touched until `RmtHiDriver::WaitForTxDone(ch, 0) == ESP_OK`.
- Hooks added to `RmtBus` must be behavior-neutral for every existing LED type: same templates, same order of operations. State this in a code comment.
- `G35Protocol.h` stays pure: only `<cstdint>`, `<cstddef>` and `<cstring>`, no `Arduino.h`, no logging. Every function in it needs host tests in `tools/g35/host-test/`.
- G35-only code goes inside `#if defined(ARDUINO_ARCH_ESP32) && defined(WLED_ENABLE_G35)` (the pure header uses only `WLED_ENABLE_G35`).
- Hot paths (`show()`, slot packing): no heap allocation, no `String`, no `delay()`, no logging outside `WLED_DEBUG_BUS`.
