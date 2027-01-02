# Powerline RGB bus (`TYPE_POWERLINE_RGB`)

Output driver for 2-wire 24 V LED strings that receive their data on the supply wire. Status: **experimental**. Checked on an ESP32 driving
two 300-LED RGB strings through a power stage, with the line captured on an oscilloscope (packets, sync, enable timing). Only
RGB strings were tested. The signal format comes from oscilloscope captures of a working controller, see
<https://github.com/ItsRebaseTime/23-Volts-of-Gray> (`docs/protocol.md`).

## What the firmware produces
The ESP32 pin carries logic-level symbols; an external power stage turns them into the ~10 V / ~23 V swing on the supply
wire. A draft power stage is in the same repository (`docs/hardware/`).

| Symbol | High | Low |
|---|---|---|
| bit 0 | 4.0 µs | 4.0 µs |
| bit 1 | 4.0 µs | 6.5 µs |
| marker | 2.0 µs | 11.5 µs |

One packet per LED: marker, then 35 bits LSB first (`1 1`, 9-bit address 1..N, R, G, B). The first start bit of the
first packet of a frame is stretched (70 µs). A frame of 300 LEDs takes about 101 ms.
Bit timings come from the type's timing table and are scaled by the bus speed factor. The marker and sync timings scale
with `t0h` (limited to 5x); their nominal values are in `WLEDpixelBus_Powerline.h`.

## Implementation
- `WLEDpixelBus_Powerline.h`: packet layout (pure integer code, no hardware dependency).
- `RmtHiDriver.cpp`: powerline mode of the high-priority RMT driver. The ISR expands 3 source bytes (R, G, B) per LED
  into 36 RMT items while refilling the channel memory, so no per-frame item buffer is needed.
- `WLEDpixelBus_RMT.cpp`: builds the marker and sync items and installs the driver in powerline mode.
- `bus_wrapper.h`: `resolveBusConfigLayout()` resets any customized wire layout (channel map, 16 bit, prefix/suffix, inversion) and limits the length to 511 LEDs; wire order R, G, B; the type is RMT only (no I2S/bit-bang fallback, the stream needs a third symbol). Leave the color order setting at its default (GRB): with that setting a red pixel is sent as bytes R=255, G=0, B=0 (checked on the wire; the RGB setting swaps red and green).
- `ledtypes.jsonc`: entry for the settings UI.

## Power enable
Use the existing relay pin (LED settings): it is switched on before the first frame. Set the relay delay to at least
50 ms (the original controller waits 50 ms between power enable and the first data edge). WLED switches the relay off
a short time after the strip is turned off.

## Limits and open points
- ESP32 targets with the RMT high-priority driver only. At most 511 LEDs per output (9-bit address); the known strings use 300. The settings page limits the length field to 511 (`"mxl"` in `ledtypes.jsonc`), and the firmware also caps length plus skipped LEDs at 511 in `resolveBusConfigLayout()`. On targets without RMT the bus factory refuses the type.
- WLED starts the next frame only when all buses are idle, so a 300 LED powerline output (about 101 ms per frame) also limits the frame rate of other outputs on the same controller.
- An unexplained extra packet (address field 31, bytes `AA 5A A9`) that the original sends in every other frame is not sent.
- The LEDs need continuous refreshing: they do not hold their color. With only changed LEDs sent (frames with a subset of addresses, with and without the stretched sync) the LEDs dimmed and blinked unless a full frame followed within roughly 100 ms, so partial updates do not raise the frame rate.
- Bus speed factor (`bsf`), tested on one 2x300 RGB string, 24 V, 300 LEDs per output, with the sync pulse kept at 70 µs: 100 is clean (10 fps), 92 is clean (11 fps), 85 shows red/green glitches (12 fps), 70 leaves the LEDs dark (14 fps). The tolerance margin is small and was only checked on one string by eye, so the default stays 100. With the sync scaled by `bsf` as implemented here, only 70 was tried (LEDs did not update); the shorter sync at 85 and 92 is untested.
