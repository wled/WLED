# FSEQ Player + FPP Connect usermods for WLED

This package contains two WLED usermods:

- **FSEQ** – local `.fseq` playback from the SD card as a WLED effect
- **FPP Connect** – FPP-compatible discovery, status, upload, and sync control

Together they let WLED play FSEQ files locally, expose a small SD card manager UI, and behave like a lightweight FPP-controlled receiver.

---

## What the current code does

### Local FSEQ playback

The **FSEQ Player** effect is added to WLED and plays `.fseq` files directly from the SD card.

Effect controls:

- **File number** → selects the file by its number, see [File numbers](#file-numbers) (`custom3` / `c3`)
- **Loop** → repeats playback continuously
- **Send Sync Multicast** → sends FPP sync packets to multicast while the local effect is playing
- **Send Sync Broadcast** → sends FPP sync packets to broadcast while the local effect is playing

Effect definition in code:

```cpp
"FSEQ Player@,,,,File number,Loop,Send Sync Multicast,Send Sync Broadcast;;;c3=0,o1=1,o2=0,o3=0"
```

When the selected file changes, the player loads the new sequence for the current segment and starts from the beginning.

---

## File numbers

The **File number** slider of the effect has the positions **0 to 31**. The number at the start of the file name decides which file is played:

| Slider | File |
|------:|------|
| 0 | `00_Snow.fseq` |
| 1 | `01_Christmas.fseq` |
| 2 | *(no file, stays dark)* |
| 3 | `03_Finale.fseq` |

### What you should do

**Give every file a number.** Start the name with two digits from `00` to `31`, followed by `_`, `-` or a space:

- correct: `02_Song.fseq`, `02-Song.fseq`, `02 Song.fseq`
- not a number: `2_Song.fseq` (one digit), `32_Song.fseq` (too high), `24K Song.fseq` (no separator)

Then a file keeps its number on every device, no matter which other files are added or deleted.

You can number the files before you copy them, or later in the SD manager (WLED **Info** page → **FSEQ UI** → **Rename**).

### Rules

- **A gap stays empty.** If you delete `02_Song.fseq`, position 2 is dark until another file gets this number. No other file moves.
- **Each number can be used once.** If two files have the same number, the first one in alphabetical order is used. The SD manager shows a warning for the other one, and it does not assign a number that is already in use.
- **Files without a number** follow in alphabetical order after the highest number. Their position **can change** when files are added, deleted or renamed.
- **More than 32 files** are possible, but only 32 can be selected with the slider. FPP can play all of them.

### Presets

A preset stores the **number**, not the file name. If you change the number of a file, adjust the presets that use it.

### FPP and xLights

FPP and xLights use the file name, but they do not need to know the number:

- If FPP asks for `Song.fseq`, the device also finds `02_Song.fseq`. A file with exactly the requested name always comes first.
- If you upload `Song.fseq` again, it replaces `02_Song.fseq` and **keeps the number**.
- If you upload a file that already has a number in its name, it is stored exactly under this name. The same sequence with another number is not deleted.

So do not use two files that differ only in the number, for example `01_Song.fseq` and `02_Song.fseq` for different sequences.

### Updating from an older version

Before, the slider position was the place in the alphabetical list, not the number in the name. If your first file is `01_...`, it was at position 0 and is now at position 1. Check your presets once.

---

## Multi-segment behavior

Local playback is **segment-aware**.

Each segment can run its own FSEQ file with its own:

- file number
- loop state
- playback position

That means you can save presets where multiple segments each play different local FSEQ files.

### While FPP is active

When FPP override is active, local segment playback is temporarily suppressed so realtime/FPP playback can take over.

The override is considered active for about **3 seconds** after the last valid FPP control activity.

---

## FPP integration

The second usermod registers itself as **`FPP Connect`** and provides FPP-compatible discovery and control behavior.

### UDP listeners

The code listens on **UDP port `32320`** using both:

- normal UDP/broadcast listener
- multicast listener on **`239.70.80.80:32320`**

### Discovery / ping behavior

After Wi-Fi connects, the usermod sends a short discovery burst and then continues periodic announcements.

Current behavior:

- sends discovery to the **subnet broadcast** address
- sends an initial burst of **5** announcements
- burst interval: **1 second**
- regular ping/discovery interval: **30 seconds**

### Supported incoming UDP packet types

The code reacts to:

- **START** packets
- **SYNC** packets
- **PING** packets
- **BLANK** packets
- **STOP** packets

### Realtime playback behavior

Incoming FPP sync control uses the realtime FSEQ player.

Highlights from the current implementation:

- a **START** packet can start playback from a given filename/time
- a **SYNC** packet can also start playback if the current file is not already active
- sync updates use a **soft drift correction** / slew-based approach instead of constant hard jumps
- a **STOP** or **BLANK** packet stops realtime FPP playback
- if the requested file is missing or not playable, the device leaves FPP playback and local effects keep running
- the WLED setting **Use main segment only** (Config → Sync Interfaces → Realtime) is respected

### Local effect as sync source

The local **FSEQ Player** effect can also send outgoing FPP sync packets while it is playing.

Current behavior:

- sends **START** when playback begins or settings change
- sends periodic **SYNC** updates every **500 ms** while enabled
- sends **START** again each time a looped sequence restarts
- sends **STOP** when playback ends, the segment switches to another effect, or sync sending is disabled
- can send to **multicast**, **broadcast**, or both depending on the effect checkboxes
- sends the file name; receivers with this usermod find the sequence even if it has another number there

---

## FPP-compatible HTTP endpoints

The code currently registers these endpoints:

| Endpoint | Method | Purpose |
|---|---|---|
| `/api/system/info` | GET | FPP-style device info |
| `/api/system/status` | GET | FPP-style playback/status info |
| `/api/fppd/multiSyncSystems` | GET | multi-sync system info |
| `/fpp` | POST | file upload endpoint used by FPP |
| `/fseqfilelist` | GET | simple JSON list of `.fseq` files |

The status/info responses identify the device as a WLED-based remote-style FPP target.

---

## XLZ upload and auto-unpack support

The code includes **XLZ** support using `unzipLIB`.

### What happens with `.xlz` files

When a file is uploaded through the **FPP upload endpoint** (`POST /fpp`):

- `.fseq` uploads are stored directly
- `.xlz` uploads are stored first and unpacked later

### Deferred unpack behavior

For `.xlz` uploads received through `/fpp`:

- unpacking is **deferred**
- it starts after **10 seconds of upload inactivity**
- unpacking only runs when **no playback is active**
- the extracted file is written as `.fseq`
- the original `.xlz` archive is removed after successful extraction
- an existing `.fseq` with the same name is kept until the new one is complete, so the SD card needs room for both
- an existing file keeps its [number](#fpp-and-xlights)

### Boot-time XLZ scan

On boot, the code also checks the SD card root once after a short delay.

Current behavior:

- waits about **2 seconds** after startup
- scans the SD root for pending `.xlz` files
- unpacks them only when no playback is currently active

### XLZ extraction details

The extractor currently:

- scans the **SD root only**
- extracts **the first FSEQ file** found in the archive (recognized by its content) and ignores everything else
- normalizes names and rejects simple path traversal entries like `../...`
- checks available SD space before extracting
- needs about **50 KB of free RAM while unpacking** (PSRAM is used if available); if there is not enough memory, the archive stays on the SD card and is tried again after the next `.xlz` upload or reboot

### Important note about the web UI upload

The built-in **web UI upload endpoint** (`/api/sd/upload`) uploads files **as-is**.

So if you upload an `.xlz` file through the browser UI:

- it is stored on the SD card
- it is **not immediately auto-unpacked by that endpoint**

Automatic deferred XLZ handling is implemented in the **FPP upload path** (`/fpp`).

---

## Web UI

The FSEQ usermod adds an entry in the WLED **Info** page that opens:

```text
/fsequi
```

This page is an SD manager for the usermod.

### What the page can do

- **List** all sequences with their number, duration, frame rate, number of LEDs and size
- **Warn** about files that cannot be played (for example compressed files) and numbers that are used twice
- **Test** plays a file on the selected segments, **Stop** restores what was shown before
- **Rename** changes the number or the name of a file
- **Delete** removes a file
- **Upload** several files at once, also by drag and drop
- show the storage usage and other files on the SD card

A file that is playing cannot be renamed, deleted or replaced. Stop it first.

### Protection

Uploading, renaming and deleting files (`/fpp`, `/api/sd/upload`, `/api/sd/rename`, `/api/sd/delete`) follows the same rules as the WLED file editor:

- if a **settings PIN** is configured, it must be unlocked in WLED first. FPP Connect cannot send the PIN, so open the WLED settings and enter it before uploading; otherwise the upload is refused with status 401
- requests triggered by other websites are blocked

New files are first written to the folder `/.fseq-tmp` and replace an existing file only after the upload is complete. This folder belongs to the usermod, do not store your own files there. If the power fails while a file is being replaced, the previous version is restored at the next start.

### Web UI API endpoints

These endpoints are registered by `WebUIManager`:

| Endpoint | Method | Purpose |
|---|---|---|
| `/fsequi` | GET | HTML UI |
| `/api/sd/list` | GET | all files in the SD root with details of the sequences, storage usage |
| `/api/fseq/list` | GET | files that can be selected with the slider, with their number (`index`) |
| `/api/sd/upload` | POST | browser upload to SD |
| `/api/sd/rename` | POST | rename a sequence (`path` = current file, `name` = new file name) |
| `/api/sd/delete` | POST | delete a file from SD (`path`) |

---

## How to use local playback

1. Copy one or more `.fseq` files to the **root** of the SD card. When copying `.fseq` files to the SD card manually, export them **uncompressed** (FPP Connect does this automatically). The compression options inside the FSEQ format (zstd, zlib) are not supported.
2. In WLED, select the **FSEQ Player** effect.
3. Choose the file with the **File number** slider, see [File numbers](#file-numbers).
4. Enable **Loop** if needed.
5. Optionally enable **Send Sync Multicast** and/or **Send Sync Broadcast**.
6. Save the setup as a preset if you want to reuse it or start it on boot.

---

## Presets and boot preset

Because playback is driven by the WLED effect engine, normal WLED presets can store the local setup, including:

- selected effect
- file number (`c3`)
- loop state
- sync send checkboxes
- segment configuration

To auto-start a local sequence after boot:

1. configure the effect
2. save it as a preset
3. assign that preset as the WLED **Boot preset**

---

## Requirements

Based on the code in this package, the usermod expects:

- a working **SD card backend** in WLED
- the standard **`sd_card` usermod** or equivalent SD setup already handling card initialization
- optionally one of these build flags to select the SD interface (default is SPI, same as in `sd_card`):
  - `-D WLED_USE_SD_SPI`, or
  - `-D WLED_USE_SD_MMC`
- `unzipLIB` for XLZ extraction

This package uses `sd_adapter_compat.h` so it can talk to the available SD backend without directly depending on a specific SD object name in every source file.

---

## Practical notes / limitations

- Only the **SD root directory** is scanned for `.fseq` and `.xlz` files.
- The slider can select **32** files. Up to **128** files are found if FPP asks for them without their number.
- FPP realtime playback temporarily overrides local segmented playback.
- Browser upload and FPP upload behave differently for `.xlz` files.
- Sequence rendering maps FSEQ data as **RGB triplets** across LEDs. Extra channel data is ignored once the target segment/strip is full; missing data is cleared to black.

---

## Summary

This codebase currently provides:

- local SD-card-based FSEQ playback as a WLED effect
- per-segment local playback
- optional outgoing FPP sync from the local effect
- incoming FPP discovery, ping, blank, start, stop, and sync handling
- FPP-style info/status HTTP endpoints
- a small SD management web UI
- deferred `.xlz` extraction for FPP uploads plus boot-time pending archive processing

---

## Credits

- Based on the FSEQ usermod by [Andrejchrcek](https://github.com/wled/WLED/pull/4570)
- Some parts, for example the unpacking of `.xlz` files, are based on [ESPixelStick](https://github.com/forkineye/ESPixelStick) by Shelby Merrick