# Sprint 03: G35Bus and RMT slot transport

**Goal:** a `G35Bus` PixelBus that sends slot-encoded frames through WLED's existing `RmtHiDriver` and shares RMT channel allocation with `RmtBus`, with no ISR changes. All protocol logic, including diffing and enumeration, sits in a host-tested `G35::FrameBuilder`.

**Size:** large. If context gets tight, split at the line between tasks 3 and 4. **Hardware:** none. This is a compile-only sprint. First light is Sprint 04.

## Prerequisite
Sprint 02 is done, and the waveform is confirmed on hardware (see `progress.md` → Hardware findings). Use the measured slot length if the sweep showed that nominal timing is marginal.

## Read first
- `docs/g35/architecture.md` §1–§3 (ADR-1, ADR-2, ADR-5)
- `wled00/src/WLEDpixelBus/WLEDpixelBus_RMT.h` (whole file, ~50 lines)
- `wled00/src/WLEDpixelBus/WLEDpixelBus_RMT.cpp`: `RmtBus::begin`, `show`, `canShow` and `end`
- `wled00/src/WLEDpixelBus/RmtHIDriver.h`, the API only (~45 lines). Do **not** modify `RmtHiDriver.cpp`.
- `wled00/src/WLEDpixelBus/WLEDpixelBus.h`: the `PixelBus` class (members, `setPixelColor`, `getPixelColor`, `allocateEncodeBuffer`)

## Scope
In: `G35Protocol.h` (adds `FrameBuilder`), host tests, a minimal hook in `WLEDpixelBus_RMT.{h,cpp}`, the new `WLEDpixelBus_G35.{h,cpp}`.
Out: type registration, UI and `createBus()`. Those are Sprint 04.

## Tasks
1. **FrameBuilder (pure, in `G35Protocol.h`).** Proposed shape:
   ```cpp
   class FrameBuilder {
   public:
     void     reset(uint8_t count);                 // count <= MAX_BULBS; marks a full refresh pending
     void     requestFullRefresh();
     bool     fullRefreshPending() const;
     // rgb: count*3 bytes (R,G,B per bulb, address order). Writes packed slots into out (cleared by build).
     // Full refresh: all addresses 0..count-1 in order. Otherwise only changed bulbs, ascending.
     // Returns bytes to send (0 = nothing changed). outCap must be >= slotBytesFor(count).
     size_t   build(const uint8_t* rgb, uint8_t* out, size_t outCap, uint8_t maxIntensity = MAX_INTENSITY);
     uint8_t  lastFrameCount() const;              // frames packed by the last build()
   private:
     uint32_t _last[MAX_BULBS];                     // last word sent per address
     uint8_t  _count = 0; bool _full = true;
   };
   ```
   Host tests: the first build gives `count` frames in address order (decode the slots back to words in the test); an identical second build gives 0 bytes; changing pixel 17 gives exactly one frame with addr 17; changing pixels 3 and 40 gives two frames in order; `requestFullRefresh()` gives everything again; count = 63 fits `slotBytesFor(63)`; all-black after a color sends intensity-0 frames; two `FrameBuilder` instances fed different data stay independent (the four-string target).
2. **The RmtBus hook (minimal and behavior-neutral).** In `RmtBus`:
   - Add `protected: virtual void makeTemplates(uint32_t& bit0, uint32_t& bit1, uint32_t& resetTicks) const;`. The default implementation must contain exactly the current template code from `begin()`.
   - Have `begin()` call it in place of the inline code.
   - Change `private:` to `protected:` only for the members `G35Bus` really needs (`_channel`, `_initialized`).
   - The diff to existing behavior must be zero: same templates, same order of operations. Put a short note in the code: "virtual hook used by G35Bus".
3. **G35Bus** (`WLEDpixelBus_G35.{h,cpp}`, all inside `#if defined(ARDUINO_ARCH_ESP32) && defined(WLED_ENABLE_G35)`):
   - `class G35Bus : public RmtBus`. The constructor takes `(int8_t pin, uint8_t ledType)` and passes a dummy `LedTiming` to `RmtBus`.
   - `makeTemplates()` returns `G35::slotBit0Word(ticks)` and `slotBit1Word(ticks)`, with ticks = 400 at 40 MHz (or the value Sprint 02 measured), and resetTicks for ≥ 50 µs low.
   - `begin()`: if `_numPixels > G35::MAX_BULBS`, fail with false (the clamp itself comes in Sprint 04). Call `RmtBus::begin()`, which allocates the channel and the RGB encode buffer, then allocate `_slotBuf` with `heap_caps_malloc(slotBytesFor(n), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)`. The ISR reads it, so it must be internal RAM. Then call `_builder.reset(n)`.
   - `show()`: if `!_initialized || !canShow()`, return false. Otherwise `len = _builder.build(_pixelData, _slotBuf, cap)`. If len is 0, return true without transmitting. Else `RmtHiDriver::Write(_channel, _slotBuf, len)`.
   - `canShow()` is inherited unchanged (it polls `WaitForTxDone(…, 0)`).
   - `end()`: free `_slotBuf`, then `RmtBus::end()`.
   - `requestFullRefresh()` is public; Sprint 07 uses it.
   - Assumption to state in code: the encoder is fixed R,G,B, 3 bytes per pixel, in `_pixelData` order. Sprint 04 makes `createBus()` set it.
   - `getTypeStr()` under `WLED_DEBUG_BUS` returns `"G35"`.
4. **Builds.** `make -C tools/g35/host-test`, `pio run -e esp32dev_g35`, `pio run -e esp32c3_g35`, and the regression build `pio run -e esp32dev`. The upstream env must not compile any G35 code. Check this by grepping `.pio/build/esp32dev` for `G35Bus` symbols, or with `nm`.
5. Run the `g35-reviewer` subagent on the diff, with focus on: ISR-safety of the buffers (internal RAM, not modified during TX), behavior neutrality of the RmtBus hook, and the guards.

## Acceptance criteria
- [ ] Host tests pass, including the new FrameBuilder tests.
- [ ] `esp32dev_g35`, `esp32c3_g35` and `esp32dev` build. There are no G35 symbols in the `esp32dev` build.
- [ ] `RmtHiDriver.cpp` is unchanged (`git diff --stat`).
- [ ] The RmtBus diff is small, guarded or obviously neutral, and the reviewer agrees.
- [ ] `progress.md` is updated with what was verified (compile only) and what wasn't (runtime).

## Human gate
None. Ask the human to read the RmtBus diff: it is the only change to existing upstream behavior so far.

## Gotchas
- The target is up to **four `G35Bus` instances at once** on the ESP32. No static members or file-scope state in `G35Bus` or `FrameBuilder`.
- `RmtBus`'s static allocation counters assume every RMT bus calls `RmtBus::begin()` once. `G35Bus` must go through it, not around it.
- `_pixelData` already holds brightness-scaled 8-bit colors (`BusDigital` scales before `setPixelColor`), and ABL may scale it again (`scaleEncodeBuffer`). `FrameBuilder` must read it at `show()` time, not cache it earlier.
