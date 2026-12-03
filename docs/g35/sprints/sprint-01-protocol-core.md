# Sprint 01: Protocol core and host tests

**Goal:** a pure, header-only G35 protocol library that matches the golden vectors bit for bit, plus a host test harness.

**Size:** medium. **Hardware:** none.

## Read first
- `docs/g35/protocol.md` (all of it)
- `docs/g35/test-vectors.json`: skim the top-level keys and one frame
- `tools/g35/gen_vectors.py`: it is the reference implementation, so mirror its logic

## Scope
In: `wled00/src/WLEDpixelBus/G35Protocol.h`, `tools/g35/host-test/`.
Out: anything that firmware includes. Nothing in WLED includes the header yet. `FrameBuilder` (diff and enumeration) comes in Sprint 03.

## Tasks
1. Generate the C++ vectors: `python3 tools/g35/gen_vectors.py --cpp-header > tools/g35/host-test/g35_vectors.h`.
2. Create `wled00/src/WLEDpixelBus/G35Protocol.h`. Wrap the body in `#ifdef WLED_ENABLE_G35` (ADR-6); the host Makefile passes `-DWLED_ENABLE_G35`. Allowed includes are `<cstdint>`, `<cstddef>` and `<cstring>`. Put everything in `namespace G35`. Proposed API (adjust names if you find a better fit, and record why):
   ```cpp
   constexpr uint8_t  MAX_BULBS = 63, BROADCAST_ADDR = 63, MAX_INTENSITY = 0xCC;
   constexpr uint8_t  SLOTS_PER_FRAME = 82;
   constexpr uint16_t SLOT_US = 10;
   constexpr uint32_t packFrame(uint8_t addr, uint8_t intensity, uint8_t r4, uint8_t g4, uint8_t b4); // masks each field
   constexpr size_t   slotBytesFor(size_t frames);                    // ceil(frames*82/8)
   size_t appendFrameSlots(uint8_t* buf, size_t bitPos, uint32_t word); // MSB-first; buf pre-zeroed; returns new bitPos
   struct Color12 { uint8_t intensity, r4, g4, b4; };
   Color12 mapColor(uint8_t r, uint8_t g, uint8_t b, uint8_t maxIntensity = MAX_INTENSITY);
   constexpr uint32_t rmtItem(uint8_t level0, uint16_t dur0, uint8_t level1, uint16_t dur1);
   constexpr uint32_t slotBit0Word(uint16_t ticksPerSlot);           // 0x00C800C8 for 400
   constexpr uint32_t slotBit1Word(uint16_t ticksPerSlot);           // 0x80C880C8 for 400
   ```
   `appendFrameSlots` only ever sets bits. Zero bits are already present because the buffer is pre-zeroed, and that is what makes the low gap and padding come for free. Make it fast enough to run 63 frames per `show()` on a 160 MHz core: a 3-bit pattern per data bit is fine, no per-slot function calls.
3. Create `tools/g35/host-test/test_g35_protocol.cpp`. Use a tiny self-made `CHECK(cond)` macro with a failure counter (no external test framework), and return non-zero on failure. Tests:
   - For every `g35_vectors::FRAMES[i]`: `packFrame(...) == word`; `appendFrameSlots` at bitPos 0 produces `slotBytes`.
   - Packed example: three frames back to back equal `PACKED_FIRST_THREE`.
   - Offset invariance: a frame written at bitPos k (k = 1..7) equals the bitPos-0 result shifted by k.
   - Field masking: addr 64 behaves as 0, intensity is passed through raw (no clamping in `packFrame`), r4 = 16 behaves as 0.
   - `mapColor`: every row of the table in protocol.md, plus monotonic intensity for grey ramps 1..255 and `maxIntensity` respected.
   - `slotBit0Word(400) == SLOT_BIT0_WORD`, `slotBit1Word(400) == SLOT_BIT1_WORD`.
4. Create `tools/g35/host-test/Makefile`. The default target builds with `g++ -std=c++17 -O2 -Wall -Wextra -Werror -DWLED_ENABLE_G35 -I../../../wled00/src/WLEDpixelBus` and runs the test binary. Add a `clean` target. Add the test binary to `.gitignore` *inside* `tools/g35/host-test/` (a local `.gitignore`, so upstream's file stays untouched).
5. Add the AI markers and a header comment citing the protocol sources.

## Acceptance criteria
- [ ] `make -C tools/g35/host-test` builds with `-Werror` and reports 0 failures.
- [ ] `G35Protocol.h` has no Arduino, IDF or WLED includes.
- [ ] Every row of the `mapColor` table in protocol.md is covered by a test.
- [ ] Nothing under `wled00/` other than the new header is changed.
- [ ] `progress.md` is updated.

## Human gate
None. Ask the human to skim the API before closing: the names will be used for the rest of the project.

## Gotchas
- C++17 `constexpr` functions can't use loops on older compilers in some modes. The Xtensa and RISC-V toolchains used by WLED are GCC ≥ 12, so C++17 loops in `constexpr` are fine.
- Don't use `std::array` or `<algorithm>`. The header also has to fit WLED's embedded style.
