# GE G-35 Color Effects: wire protocol reference

Sources:
- Robert Quattlebaum ("darco"), *Hacking Christmas Lights*, deepdarc.com, 2010-11-27. This is the original reverse-engineering write-up, linked from the G35Arduino README.
- G35Arduino (`sowbug/G35Arduino`, BSD license), `G35String.cpp` / `G35.h`. The frame layout below was **checked against this code**: `G35String::set_color()` was traced on a host with stubbed `digitalWrite`/`delayMicroseconds`. 5,000+ frames gave 0 mismatches against `tools/g35/gen_vectors.py`.

Items marked **[verify in Sprint 02]** are not confirmed on real hardware yet.

## Electrical

| Item | Value |
|---|---|
| Wires from the first bulb | V+, DATA, GND. G35Arduino's README gives this order, left to right, looking at the first bulb pointing up |
| Supply | 5 V (G35Arduino runs strings from a 5 V rail). Measure your own adapter before reusing it |
| Data idle level | **LOW** |
| Data logic level | 5 V from the stock controller. Whether 3.3 V drive is enough is **[verify in Sprint 02]**. Plan on a 74AHCT125 buffer (see hardware.md) |
| Bulbs per stock string | 50 (G-35 sets). Other GE Color Effects sets differ, so the length is configurable |

## Bit timing (nominal)

| Element | Waveform |
|---|---|
| Start of frame | HIGH 10 µs |
| Bit `0` | LOW 10 µs, then HIGH 20 µs |
| Bit `1` | LOW 20 µs, then HIGH 10 µs |
| End of frame | LOW ≥ 30 µs (the inter-frame quiet time) |

A frame is the start pulse, 26 data bits and the quiet time: 10 + 26 × 30 + 30 = **820 µs**.

Timing tolerance is not documented. G35Arduino on a 16 MHz AVR uses `delayMicroseconds(7)` and `delayMicroseconds(17)` with `digitalWrite()` overhead to land "about" 10 and 20 µs, so the bulbs evidently accept a few µs of error. The real margins are **[verify in Sprint 02]** with the spike's timing sweep.

## Frame layout (26 bits, MSB first within each field)

| Bits | Field | Range |
|---|---|---|
| 6 | Bulb address | 0–62 unicast, 63 = broadcast |
| 8 | Intensity | 0x00–0xCC (G35Arduino clamps to `MAX_INTENSITY = 0xCC`) |
| 4 | Blue | 0–15 |
| 4 | Green | 0–15 |
| 4 | Red | 0–15 |

As a 26-bit word: `addr << 20 | intensity << 12 | blue << 8 | green << 4 | red`.

Example: bulb 0, intensity 0xCC, pure red → word `0x00CC00F` → bits `000000 11001100 0000 0000 1111`.

## Addressing and enumeration

- At power-up every bulb is unaddressed. **The first frame a bulb sees assigns its address.** Frames sent while a bulb is unaddressed are claimed by the first unaddressed bulb, counting from the controller end. Later frames pass through to the bulbs further along.
- Enumerating therefore means sending frames to addresses 0, 1, …, N-1 in order. G35Arduino's `enumerate()` sends each one at full intensity in red. Any color works, so **WLED can enumerate with the real colors of the first frame**.
- Addressed bulbs treat those same frames as normal updates. That makes an in-order full refresh harmless when the bulbs are already enumerated, for example after an ESP reboot while the string stayed powered.
- The danger case: the string loses power on its own (separate supply) and WLED then sends a *partial* update. The first bulbs claim the wrong addresses, and the mapping stays scrambled until the next power cycle. Mitigations are in architecture.md under "Power and enumeration".
- Duplicate addresses are allowed. Several bulbs can be given the same address and then move together. WLED does not use this.
- G35Arduino waits 50 ms after power-up before enumerating (`delay(50)` in its examples). Use ≥ 50 ms. The true minimum is **[verify in Sprint 02]**.

## Broadcast (address 63)

The deepdarc write-up says broadcast changes **intensity only**, and the color fields are ignored. G35Arduino's `broadcast_intensity()` matches: it sends address 63 with `COLOR_BLACK`. Use broadcast for blackout or a uniform intensity change, never for color fills.

## Color mapping: WLED 8-bit RGB to G35

WLED delivers 8-bit RGB, already brightness-scaled, gamma-corrected and ABL-limited. G35 has 4 bits per channel plus a per-bulb 8-bit intensity. To keep hue and dimming resolution, put the brightness into intensity and the hue into the 4-bit channels:

```
m = max(r, g, b)
if m == 0: intensity = 0, r4 = g4 = b4 = 0
else:
  intensity = max(1, (m * 0xCC + 127) / 255)       # integer division
  r4 = (r * 15 + m/2) / m   (same for g4, b4)       # brightest channel is always 15
```

| WLED RGB | intensity | r4 g4 b4 |
|---|---|---|
| (255, 0, 0) | 204 | 15 0 0 |
| (255, 128, 0) | 204 | 15 8 0 |
| (128, 64, 32) | 102 | 15 8 4 |
| (40, 200, 90) | 160 | 3 15 7 |
| (10, 5, 0) | 8 | 15 8 0 |
| (1, 1, 1) | 1 | 15 15 15 |
| (0, 0, 0) | 0 | 0 0 0 |

The naive mapping `r >> 4` would turn every channel below 16 into 0, so dim colors would vanish. Whether the intensity response looks linear to the eye, and whether white needs balancing, is **[tune in Sprint 06]**.

## Slot encoding (how WLED sends it)

Every duration above is a multiple of **10 µs**. Treat the line as a sequence of 10 µs slots (`1` = HIGH):

| Element | Slots |
|---|---|
| Start | `1` |
| Bit `0` | `011` |
| Bit `1` | `001` |
| End gap (minimum) | `000` |

A frame is 1 + 26 × 3 + 3 = **82 slots** (820 µs). Frames are packed back to back at slot granularity, MSB first. The tail of the last byte is padded with `0`, which only lengthens the final quiet time.

WLED's `RmtHiDriver` turns each source bit into one RMT item, using two 32-bit templates. With the 40 MHz RMT clock WLED uses (25 ns ticks), a slot is 400 ticks, split 200 + 200 so both halves have the same level:

| Template | level0 | duration0 | level1 | duration1 | `rmt_item32_t.val` |
|---|---|---|---|---|---|
| bit0 (slot LOW) | 0 | 200 | 0 | 200 | `0x00C800C8` |
| bit1 (slot HIGH) | 1 | 200 | 1 | 200 | `0x80C880C8` |

The `rmt_item32_t` layout is: duration0 in bits 14:0, level0 in bit 15, duration1 in bits 30:16, level1 in bit 31.

The driver's reset fill and end marker take their level from `bit0.level1`, which is LOW. That matches the G35 idle level, so the line idles low before and after every transmission.

Costs: 82 bits, about 10.25 bytes, per bulb. A full 50-bulb refresh is 513 bytes and takes 41 ms. Each source byte becomes 80 µs of output, against 10 µs per byte for WS2812, so the RMT refill interrupt fires about 8× less often than for an 800 kHz strip.

## Throughput

| Bulbs changed per frame | Wire time | Max update rate |
|---|---|---|
| 50 (every bulb, e.g. a rainbow effect) | 41.0 ms | ~24 fps |
| 25 | 20.5 ms | ~48 fps |
| 1 | 0.82 ms | — |

Sending only changed bulbs (a diff) is the main performance lever. See Sprint 06.

## Alternative representation (fallback only)

The same frame can be written as 27 HIGH-then-LOW RMT symbols: symbol k = high half of bit k-1 + low half of bit k. Symbol 0 starts with the 10 µs start pulse, and symbol 26 ends with the quiet time. `test-vectors.json` includes this as `rmt_symbols_ticks`. Only use it if the slot encoding fails on hardware. It would need a raw-symbol mode in `RmtHiDriver`'s ISR (architecture.md, ADR-1, option B).

## Test vectors

`docs/g35/test-vectors.json` covers 12 frames (edge addresses, broadcast, max/min fields, alternating bits). For each it gives the 26-bit word, the bit string, the waveform, the 82-slot string, the packed slot bytes and the 27-symbol form. It also has a three-frame packed example and the slot templates. Regenerate with `tools/g35/gen_vectors.py`. Add `--cpp-header` to emit `g35_vectors.h` for the host tests.
