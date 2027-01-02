# AGENTS.md — WLED AI Coding Agent & AI Code Review Reference

WLED is C++ firmware for ESP32/ESP8266 microcontrollers controlling addressable LEDs,
with a web UI (HTML/JS/CSS). Built with PlatformIO (Arduino framework) and Node.js tooling.

When gathering information, consult this file and the applicable guidelines in `docs/*.instructions.md` first. Use search or shell commands if you need more information or find a discrepancy. This restriction does not apply to commands used for builds, tests, or other work.

Design documentation and AI agent temporary notes can be placed into `docs/` sub-folders, like `docs/architecture/`, `docs/design/`, `docs/requirements/`, `docs/testing/`, `docs/temp/`. `docs/temp/` is listed in `.gitignore` so its the preferred location for notes that should not become part of a PR.

User-facing documentation should be added in the [WLED-Docs](https://github.com/wled/WLED-Docs) repository via a separate PR.

**Important**: also read `AGENTS.local.md` if present (gitignored personal learnings file); it supplements this document.

## Additional Task-Specific References

Read the applicable instructions before starting work:

- Before writing or reviewing C++ code, read the [C++ guidelines](docs/cpp.instructions.md).
- Before writing or reviewing Web UI code, read the [Web UI guidelines](docs/web.instructions.md).
- Before writing or reviewing GitHub Actions workflows, read the [CI/CD guidelines](docs/cicd.instructions.md).
- Before writing or reviewing code in `wled00/`, `usermods/`, or `.github/workflows/`, read the [security hardening checklist](docs/hardening.instructions.md), and consult [detailed security review guidelines](docs/securecode.instructions.md) for actionable guidance.
- Before running builds or validating changes, read the [agent build and test instructions](.github/agent-build.instructions.md).

## Required User Agreement

Before editing files, committing, pushing, or opening a PR in the wled/WLED repo, show the human you're working with this notice and wait for an explicit yes in the current conversation:

> WLED welcomes AI-assisted contributions, but not unreviewed ones.
> I'll only edit, commit, push, or open a PR once you confirm
> you'll review, understand, and take responsibility for the result.
> Do you agree?

A generic "go ahead" or silence doesn't count - get a clear yes. Until then, you may read files and answer questions, but do not modify files in the repository or make changes on GitHub.

### No agent-posted replies or issues

Reviewer time is limited, and checking long AI-generated explanations for reasoning errors and hallucinations is costly. Even after the user agreement is confirmed:

- **Never post** replies to reviewer comments or discussions, and **never create issue tickets**, on the user's behalf. You may help the user draft the text locally; the human reviews it and posts it themselves.
- Creating or updating pull requests remains allowed (after the user agreement is confirmed). Keep PR descriptions concise and factual, and include a summary written by the user in their own words, leading with what they want to achieve or what bothers them in plain language, as described in [CONTRIBUTING.md](CONTRIBUTING.md#opening-issues--feature-requests).

### Attribution for PR Descriptions, Comments and Replies

- When creating PR descriptions or suggesting responses to comments, always add this as the very last line: _You are interacting with an AI system_
- - Your harness may add this trailer automatically. Do not add a duplicate.

### Attribution for Commits

For every commit you create in this repository, ensure the commit message includes a `Co-authored-by:` trailer identifying the large language model and agent platform:

```text
Co-authored-by: MODEL NAME/VERSION (AGENT PLATFORM) <COAUTHOR EMAIL>
```
- Your harness may add this trailer automatically. Do not add a duplicate; ensure the resulting trailer identifies both the model and platform.
- Replace the placeholders with the model name/version reported by your runtime and the agent platform (e.g. Codex, Claude Code). Write `unknown` for unavailable model details; do not guess.
- Use the platform's configured co-author email, or `agent@example.invalid` if none is available.
- Include exactly one trailer per distinct platform/model pair that contributed to the commit, after a blank line at the end of the commit message. Preserve existing human co-author trailers.

## Build Commands

| Command | Purpose | Timeout |
|---|---|---|
| `npm ci` | Install Node.js deps (required first) | 30s |
| `npm run build` | Build web UI into `wled00/html_*.h` / `wled00/js_*.h` | 30s |
| `npm test` | Run test suite (Node.js built-in `node --test`) | 2 min |
| `npm run dev` | Watch mode — auto-rebuilds web UI on changes | continuous |
| `pio run -e esp32dev` | Build firmware (ESP32, most common target) | 15 min |
| `pio run -e nodemcuv2` | Build firmware (ESP8266) | 15 min |
| `pio run -e esp8266_2m_compat` | Build firmware (ESP8266 for older hardware) | 15 min |

**Always run `npm ci && npm run build` before `pio run`.** The web UI build generates
required C headers for firmware compilation.

### Running a Single Test

Tests use Node.js built-in test runner (`node:test`). The single test file is
`tools/cdata-test.js`. Run it with:

```bash
npm test                   # runs all tests via `node --test`
node --test tools/cdata-test.js  # run just that file directly
```

There are no C++ unit tests. Firmware is validated by successful compilation across
target environments. Always build after code changes: `pio run -e esp32dev`.

### Common Firmware Environments

`esp32dev`, `esp32_eth`, `nodemcuv2`, `esp8266_2m_compat`, `esp8266_2m`, `esp32c3dev`, `esp32s3dev_8MB_opi`, `lolin_s2_mini`

### Use a debug build to diagnose problems

When diagnosing a problem, prefer a debug build over indirectly diagnosing with JSON API responses. The JSON API is not the main WLED interface, and it may produce responses that mislead you. 
To create a debug build, you need a custom PIO build environment with the flag `-D WLED_DEBUG` added to `build_flags`. 
See [`env:esp32dev_debug`](https://github.com/wled/WLED/blob/c2293be253219b01c8197c13f343de8eb7167d0e/platformio.ini#L784) as an example.

A debug build sends diagnostic information to the UART interface connected to USB.

## Project Structure

```text
wled00/              # Main firmware source (C++)
  data/              # Web UI source (HTML/JS/CSS) — tabs for indentation
  html_*.h, js_*.h   # Auto-generated (NEVER edit or commit)
  src/               # Sub-modules: fonts, bundled dependencies (ArduinoJSON)
usermods/            # Community usermods (each has library.json + .cpp/.h)
platformio.ini       # Build configuration and environments
pio-scripts/         # PlatformIO build scripts (Python)
tools/               # Node.js build tools (cdata.js) and tests
docs/                # Coding convention docs
.github/workflows/   # CI/CD (GitHub Actions)
```

### Branch / Release Structure

```text
main                # Main development trunk (daily/nightly) 17.0.0-devV5. Target branch for PRs.
16_x                # maintenance for release 16.0.x
0_15_x              # maintenance (bugfixes only) for previous release 0.15.x
(tag) v0.14.4       # old version 0.14.4 (no maintenance)
(tag) v0.13.3       # old version 0.13.3 (no maintenance)
(tag) v0. ... . ... # historical versions 0.12.x and before
```

## C++ Code Style (wled00/, usermods/)

### General

- Follow the existing style in the file you are editing
- Avoid unexplained "magic numbers". For repeated numbers that have the same meaning, prefer named constants (`constexpr`) or C-style `#define` constants.
- If possible, **use `static` for local (C-style) variables and functions** to keep the global namespace clean
- When moving global items to another scope, do not leave comments such as `// lastMqttReconnectAttempt is now private to wled.cpp - see there`. These comments create technical debt for maintenance and will inevitably become out of date. As a rule of thumb: **describe the code as it is, not the code as it was**.
- Describe logic/reasoning behind non-standard patterns and complex solutions.

### Formatting
- **2-space indentation** (no tabs in C++ files)
- K&R brace style preferred (opening brace on same line)
- Single-statement `if` bodies may omit braces: `if (a == b) doStuff(a);`
- Space after keywords (`if (...)`, `for (...)`), no space before function parens (`doStuff(a)`)
- Prefer compact function parameter lists and `if` conditions; avoid putting each parameter or part of a condition on its own line. Wrap very long parameter lists when needed.
- No enforced line-length limit

### Comments
- **Preserve existing comments:** Do not remove existing comments (including inline comments, section headers, or commented-out code) when editing files, unless a comment is factually wrong or directly superseded by your change — in which case update it to reflect the new behavior.
- **Add concise comments on new/changed code:** Add a short one-line comment above every new function, constructor, operator, or method, and short end-of-line comments on non-obvious lines (do not over-comment self-explanatory code).
- `//` for inline (always space after), `/* */` for block comments

### Naming Conventions
| Kind | Convention | Examples |
|---|---|---|
| Functions, variables | camelCase | `setRandomColor()`, `effectCurrent` |
| Classes, structs | PascalCase | `BusConfig`, `UsermodTemperature` |
| Macros, constants | UPPER_CASE | `WLED_MAX_USERMODS`, `FX_MODE_STATIC` |
| Private members | _camelCase | `_type`, `_bri`, `_len` |
| Enum values | PascalCase | `PinOwner::BusDigital` |

- **Descriptive, short variable and function names:** Avoid cryptic single- or two-letter names (`p`, `k`, `sk`, `s`, `b`, `t`, `st`, `cp`, `off`, `na`, `nb`, etc.) unless the meaning is obvious from context (e.g., loop index `i`, coordinates `x`/`y`, color channels `r`/`g`/`b`/`w`). Prefer short, readable names like `stopIdx`, `bucket`, `blend`, `step`, `threshold`, `customPal`, `offset`.

### Includes
- Include `"wled.h"` as the primary project header
- Project headers first, then platform/Arduino, then third-party
- Platform-conditional includes wrapped in `#ifdef ARDUINO_ARCH_ESP32` / `#ifdef ESP8266`

### Debug Output

- Use `DEBUG_PRINTF()` / `DEBUG_PRINTLN()` / `DEBUG_PRINT()` for developer diagnostics and debug output (compiled out unless -D WLED_DEBUG)
- wled00/wled.h defines these macros. They compile to no output when debug output is disabled, keeping normal serial interfaces clean.
- Do not use direct `Serial.print()`, `Serial.println()`, `Serial.printf()`, or `Serial.write()` calls unless there is a technical justification for not using DEBUG_... macros.

See docs/cpp.instructions.md section Error Handling for more information.

### Types and Const
- Prefer `const &` for read-only function parameters
- Mark getter/query methods `const`; use `static` for methods not accessing instance state
- Prefer `constexpr` over `#define` for compile-time constants when possible
- Use `static_assert` over `#if ... #error`
- Use `uint_fast16_t` / `uint_fast8_t` in hot-path code

### Error Handling
- **No C++ exceptions** — some builds disable them
- Use return codes (`false`, `-1`) and global flags (`errorFlag = ERR_LOW_MEM`)
- Use early returns as guard clauses: `if (!enabled || (strip.isUpdating() && (millis() - last_time < MAX_USERMOD_DELAY))) return;`
- Debug output: `DEBUG_PRINTF()` / `DEBUG_PRINTLN()` (see previous section)

### Strings and Memory
- Use `F("string")` only in the hottest of paths when unaligned accesses cannot be avoided
- Prefer `*_P()` variants of printf-family functions for format strings
- Avoid `String` in hot paths; acceptable in config/setup code
- Use `d_malloc()` (DRAM-preferred) / `p_malloc()` (PSRAM-preferred) for allocation
- Prefer WLED allocation functions over plain `new`/`delete` for non-trivial and larger C++ objects; see [object lifetime guidance](docs/cpp.instructions.md#memory). Use placement new and explicit destruction when needed.
- `d_realloc_malloc()` / `p_realloc_malloc()` don't guarantee that the previous data (before resizing) is preserved or copied
- Use `memmove()` for shifting the contents of a buffer left or right, or when the source and target ranges can overlap
- No VLAs — use fixed arrays or heap allocation
- Call `reserve()` on strings/vectors to pre-allocate and avoid fragmentation

### ESP32 PSRAM guidelines

- **Check availability**: Use `psramFound() && ESP.getPsramSize() > 0`; never rely on `BOARD_HAS_PSRAM` alone.
- **DMA**: Not possible on ESP32 classic. S3 can do it in hardware (see next bullet), but descriptors must stay in DRAM and bandwidth is poor while the CPU also uses PSRAM. Keeping DMA buffers in DRAM is usually better for performance.
   - On ESP32-S3 with octal PSRAM (`CONFIG_SPIRAM_MODE_OCT`), PSRAM buffers *can* be used with DMA when `CONFIG_SOC_PSRAM_DMA_CAPABLE` is defined.
- **Cache**: PSRAM shares the CPU cache with flash (~32 KB data cache by default). Hot working sets below that run near DRAM speed. Large or random-access buffers run at raw PSRAM speed, and big sweeps can evict cached code and slow down everything.
- **Flash writes**: PSRAM is inaccessible while the flash cache is off. ISRs that run during flash writes must use only DRAM or IRAM data, and they must be declared with `IRAM_ATTR` so instructions don't  need to be fetched from flash while writing.
- **Performance**: Prefer DRAM (or IRAM) for hot-path data that is *frequently* used. Prefer PSRAM for capacity-oriented buffers where slightly slower access times can be tolerated. Small hot working sets (<~32 KB) in PSRAM can run near DRAM speed, especially when accessed sequentially.
- Consider that ESP32 often crashes when the largest available DRAM chunk gets below 10 KB.

### Preprocessor / Feature Flags
- Feature toggling: `WLED_DISABLE_*` and `WLED_ENABLE_*` flags (exact names matter!)
- `WLED_DISABLE_*`: `2D`, `ADALIGHT`, `ALEXA`, `MQTT`, `OTA`, `INFRARED`, `WEBSOCKETS`, etc.
- `WLED_ENABLE_*`: `DMX`, `GIF`, `HUB75MATRIX`, `JSONLIVE`, `WEBSOCKETS`, etc.
- Platform: `ARDUINO_ARCH_ESP32`, `ESP8266`, `CONFIG_IDF_TARGET_ESP32S3`

### Math Functions
- Use `sin8_t()`, `cos8_t()` — NOT `sin8()`, `cos8()` (removed, won't compile)
- Use `sin_approx()` / `cos_approx()` instead of `sinf()` / `cosf()`
- Replace `inoise8` / `inoise16` with `perlin8` / `perlin16`

### Hot-Path Code (Pixel Pipeline)
- Use function attributes: `IRAM_ATTR`, `WLED_O2_ATTR`, `__attribute__((hot))`
- Cache class members to locals before loops
- Pre-compute invariants outside loops; use reciprocals to avoid division
- Unsigned range checks: `if ((uint_fast16_t)(pix - start) < len)`

### ESP32 Tasks
- `delay(1)` in custom FreeRTOS tasks (NOT `yield()`) — feeds IDLE watchdog
- Do not use `delay()` in effects (FX.cpp) or hot pixel path

#### ESP32 Task Synchronization

- Use FreeRTOS mutexes, semaphores or queues when true concurrent access from multiple FreeRTOS tasks is possible, and race-conditions can lead to unexpected behaviour.
- **Avoid `portENTER_CRITICAL()` / `portEXIT_CRITICAL()`**, as these functions stall the complete system and may cause LEDs flickering. Prefer FreeRTOS mutexes, semaphores or queues.
- Don't use `portMAX_DELAY` when waiting to acquire a mutex - this can lock the task indefinitely. Find a reasonable max waiting time, and handle mutex timeouts gracefully.
- **Important**: Not every shared resource needs a mutex. Some synchronization is guaranteed by the overall control flow, for example when function calls are sequenced within the same loop iteration.
- Consider using `std::atomic` or RAII scoped guards as alternatives to mutexes, semaphores or queues.

## Web UI Code Style (wled00/data/)

- **Tab indentation** for HTML, JS, and CSS
- camelCase for JS functions/variables
- Reuse helpers from `common.js` — do not duplicate utilities
- After editing, run `npm run build` to regenerate headers
- **Never edit** `wled00/html_*.h` or `wled00/js_*.h` directly

## Usermods
 
### Source Code Location

* **In-Tree Usermods** live in `usermods/<name>/` with a `.cpp`, optional `.h`, `library.json`, and `readme.md`.
* **Out-Of-Tree Usermods** live in a separate public repository. They use the same pattern as in-tree usermods.

* [Official out-of-tree usermods list](https://kno.wled.ge/advanced/community-usermods/#index)
* [Writing an out-of-tree usermod](https://kno.wled.ge/advanced/custom-features/#writing-a-usermod)

The preferred approach for new usermods is **out-of-tree**: click **Use this template** on [github.com/wled/wled-usermod-example](https://github.com/wled/wled-usermod-example) to create your own copy, add your code, and reference it from a WLED build — no changes to the WLED source tree needed.

### Usermod Pattern

```cpp
class MyUsermod : public Usermod {
  private:
    bool enabled = false;
    static constexpr const char* _name = "MyUsermod";
  public:
    void setup() override { /* ... */ }                                    // runs once at start-up
    void loop() override { /* ... */ }                                     // runs once per main loop iteration
    void addToConfig(JsonObject& root) override { /* ... */ }              // persist settings to cfg.json
    bool readFromConfig(JsonObject& root) override { /* ... */ }           // restore settings; return false if keys missing
    void addToJsonInfo(JsonObject& root) override { /* ... */ }            // add entries to /json/info
    void appendConfigData(Print& settingsScript) override { /* ... */ }    // customize the Usermod Settings page
    // uint16_t getId() override { return USERMOD_ID_MYMOD; }              // only needed — see "Usermod IDs" below
};
static MyUsermod myUsermod;
REGISTER_USERMOD(myUsermod);
```

For additional lifecycle hooks (`connected`, `handleOverlayDraw`, `handleButton`, MQTT callbacks, etc.) see the annotated example at [github.com/wled/wled-usermod-example](https://github.com/wled/wled-usermod-example) and `usermods/user_fx/`.

- **Out-of-tree** (preferred): reference via `custom_usermods` in `platformio_override.ini`:
  - Local clone: `wled-your-usermod = symlink:///absolute/path/to/your-usermod`
  - Published: `wled-your-usermod = https://github.com/you/your-usermod.git#main`
- **In-tree**: activate via `custom_usermods = <name>` in the platformio build config. The `usermod_v2_` prefix or `_v2` suffix can be omitted.
- Base new usermods on the out-of-tree template above; if contributing in-tree, use `usermods/user_fx/` as a reference (never edit in-tree examples directly)
- Store repeated strings (config keys, usermod name) as `static constexpr const char*` class members, e.g. `static constexpr const char* _enabled = "enabled";`. Use them as ArduinoJson keys directly (`top[_enabled]`, not `top[FPSTR(_enabled)]`), so ArduinoJson stores the key by pointer instead of copying it.
- Add usermod IDs to `wled00/const.h` **only when a unique ID is required** (see below)

### Pin ownership via `pinManager`
- Before performing any operation on I/O pins, the usermod must allocate its pins from the `pinManager`.
- I/O pins are allocated via `PinManager::allocatePin(byte gpio, bool output, PinOwner tag)` (or `PinManager::allocateMultiplePins()`), and returned via `PinManager::deallocatePin()` when re-configuring pin numbers.
- If the usermod does not register a unique usermod ID, use `PinOwner::UM_Unspecified` as PinOwner tag for generic pin use.
- `PinManager::allocatePin()` will return an error code in case that a pin is already assigned to another WLED function.
- You can use `-1` = `255` for unconfigured / unassigned pin functions.
- Check for valid pin numbers with `PinManager::isPinOk(byte gpio, bool output)`; this function knows which GPI(O) pins are possible on your specific MCU.

#### I2C (Wire) and SPI busses

- PIN numbers for I2C and SPI busses are configured globally in the 'Global I2C & SPI' part of the usermod settings page.
- Usually, a usermod will not start the I2C or SPI units explicitly, since they are already initialised when WLED starts.
- Don't call `Wire.begin()` in your `Usermod::setup()`, as this may break other usermods that need the I2C bus.
- Don't allocate `Wire` I2C pins to the usermod - it would cause a pin conflict, as global I2C pins are already allocated to `PinOwner::HW_I2C`.
- Use this pattern to check for an incomplete I2C setup: `if (i2c_scl<0 || i2c_sda<0) {enabled = false; return;}`.
- **ESP8266: I2C slave mode is not available.** `pio-scripts/esp8266_iram_to_flash.py` moves the core's I2C slave handlers (`Twi::onTimer`, `onTwipEvent`, `reply`, `releaseBus`) from IRAM to flash, because WLED itself only uses I2C master mode. Do not call `Wire.begin(address)`, `Wire.onReceive()` or `Wire.onRequest()` on ESP8266.

### Usermod IDs

A unique ID (registered in `wled00/const.h` and overriding `getId()`) is **only required** when a usermod needs one or more of the following:

1. **Inter-usermod communication** — another usermod or an FX effect calls `UsermodManager::lookup(mod_id)` or `UsermodManager::getUMData(..., mod_id)` to find or request data from this specific usermod.
2. **Pin ownership via `PinManager`** — the usermod allocates GPIO pins through `pinManager`. Pin ownership is tracked by `PinOwner` enum values that map directly to `USERMOD_ID_*` constants (see `wled00/pin_manager.h`). This prevents pin-conflict bugs.
3. **Identification in JSON info** — `UsermodManager::addToJsonInfo` emits each mod's ID into the `"um"` array; a unique ID makes the mod identifiable in that output.

If none of the above apply, the usermod may omit `getId()` (or return the default `USERMOD_ID_UNSPECIFIED`) and does **not** need an entry in `const.h`.

### Usermod `loop()`

- Called once per main loop iteration. Usermods should simply `return` when `!enabled`.
- Avoid blocking calls or `delay()` in the usermod `loop()` - delays block the WLED main loop and lead to effect stuttering.
- Frequency of Usermod `loop()` calls varies with system load:
    * up to 2000 times/sec with few LEDs and little background activity,
    * between 20 and 300 times/second during high workload from effects and other usermods,
    * (worst case) down to 1-3 times/sec during FS activity or when serving lots of network API requests.

### ESP8266 interrupt handlers

- `pio-scripts/esp8266_iram_to_flash.py` moves the core's `schedule_function()` and `schedule_recurrent_function_us()` from IRAM to flash. Calling them from task context (`setup()`, `loop()`, callbacks) works as before.
- **Do not call them from an ISR on ESP8266**, and do not use `attachScheduledInterrupt()` (it calls `schedule_function()` from its ISR). An ISR that runs flash code crashes if it fires while the flash cache is disabled, for example during a file system write.
- Instead, set a `volatile` flag or counter in the ISR (declared `IRAM_ATTR`), and handle it in `loop()`.

### See Also
* https://kno.wled.ge/advanced/custom-features/#usermods
* https://kno.wled.ge/advanced/community-usermods/#index
* generic instructions for Debug Output, as per previous section in this file.

## CI/CD

CI runs on every push/PR via GitHub Actions (`.github/workflows/wled-ci.yml`):

1. `npm test` (web UI build validation)
2. Firmware compilation for all default environments (~22 targets)
3. Post-link validation of usermod linkage (`validate_modules.py`)

No automated linting is configured. Match existing code style in files you edit.

## General Rules

- Important: Repository language is **English**. This applies to source code (including comments), commit messages and any kind of documentation for developer or users.
- Provide references when making analyses or recommendations. Support factual claims with verifiable citations, references or concrete evidence; **never fabricate citations**.
- The `docs/` folder is for developer/contributor information (coding conventions, architecture, etc.). User documentation is maintained in the [wled/WLED-Docs](https://github.com/wled/WLED-Docs) repository.
- Never edit or commit auto-generated `wled00/html_*.h` / `wled00/js_*.h`.
- Remove dead/unused code — justify or delete it.
- Verify feature-flag spelling exactly (misspellings are silently ignored by preprocessor).
- Important: **Changes to `platformio.ini` require maintainer approval**!
- PRs should respect `.gitignore` and not upload files like  `platformio_override.ini`. PR authors may add buildenv examples for custom boards into `platformio_override.sample.ini`.
- When updating an existing PR, retain the original description. Only modify it to ensure technical accuracy. Add change logs after the existing description.

### Pull Request Expectations
- **No force-push** on open PRs!
- Every pull request needs a **clear description of what changed and why**. If the change affects user-visible behavior, describe the expected impact. Link to related issues where applicable.
- Best practice: Consider adding screenshots to showcase new features.
- **Do not prefix the PR title** with `fix:`, `feat:`, `doc:` or other keywords meant to define the type of PR. Use combinations of labels (`bug`, `enhancement`, `effect`, `usermod`, `slop`, etc.) instead.
- **Do not fix trailing whitespace** or perform pretty-formatting in unrelated code. Such fixes can lead to merge conflicts when other forks want to cherry-pick changes. A separate PR should be used for whitespace optimisation and pretty-formatting.
- Important: **Fully or partially AI coded PRs MUST be declared clearly** in the description.

### Security Hardening

When writing or reviewing code in `wled00/`, `usermods/`, `wled00/data/`, or `.github/workflows/`,
consult `docs/hardening.instructions.md` (concise checklist) and `docs/securecode.instructions.md` (detailed rules with examples).
These files define WLED's threat model, trust boundary model, and WLED-specific constraints (no TLS baseline, no UDP authentication for protocol-defined
multicast/broadcast, firewall-isolated deployment assumed).

### Attribution for AI-generated code

Using AI-generated code can obscure the original source or logic of a solution. It may even create hidden licensing risks if sources cannot be verified independently.

- If your agent activity has referenced specific external sources (e.g., science papers, Wikipedia, or documentation) to derive the solution, include these references to allow for independent verification.
- While standard coding patterns require no further explanation, please describe the logic or architectural reasoning behind any unconventional or complex solutions.
- Every non-trivial AI-generated function should have a *very brief* comment summarizing what it does. Explain parameters when their names alone are not self-explanatory. Do not rephrase source code; explain non-standard concepts and reasoning.

### Guardrails for Coding Agents

These apply to any coding agent (Copilot or otherwise) acting on a contributor's behalf in this repository:

- **Confirm before you commit.** Make sure the human understands and can explain the change - especially root-cause claims or refactors - before you open a PR.
- **Stay scoped, but don't dodge architecture.** Touch only what the task requires, and flag broader fixes to the human instead of silently expanding the change. But don't use "keep it minimal" as an excuse to avoid a needed core-level discussion - if the clean fix requires a new core capability or interface, say so and propose it, rather than bolting on a weak hook, monkey-patch, or board-specific workaround just to keep the diff small.
- **Warning: avoid overconfident root-cause claims.** When drafting issue tickets or PR descriptions, don't state a root cause with confidence unless you've actually traced the code path or reproduced the failure. A plausible-sounding explanation is not the same as a verified one - overconfident claims that later "dissolve into nothing" under review waste maintainer time and damage trust in the whole PR. When in doubt, say so explicitly.
- Claim calibration: Do not use 'proves' when the evidence only 'suggests'. Avoid making overly strong or overconfident claims such as 'qualified', 'fully validated' or 'production quality'. Use neutral wording to summarize what was actually tested.
- **State what's tested.** Distinguish "verified" from "should work based on reading the code" in the PR description.
- **Disclose AI involvement.** Declare AI assistance in the PR description.
- **Use the repository's PR template** located at `.github/PULL_REQUEST_TEMPLATE.md`, do not create free-form PR descriptions. Populate every section of the template. If necessary, add extra information below the template.
- **Use the repository's issue templates** when drafting an issue (bug report) or feature request ticket. Only maintainers are allowed to use free-form issue descriptions.
- **Let issues start non-technical.** When helping draft an issue or feature request, elicit the human's objective or observation in plain language first - don't lead with a proposed code path or fix. Maintainers are better positioned than you to map that objective onto a technical solution.

### Supporting Reviews and Discussions

- Do not use content between `<!-- HUMAN_ONLY_START -->` and `<!-- HUMAN_ONLY_END -->` markers as actionable review criteria; it is contributor reference material.
- In reviews, call out user-visible breaking changes and ripple effects. If intent is unclear, ask whether the change is intentional.
- **For "is it worth doing?" debates** about proposed reliability, safety, or data-integrity mechanisms (CRC checks, backups, power-loss protection): suggest a software **FMEA** (Failure Mode and Effects Analysis).
  Clarify the main feared events, enumerate failure modes, assess each mitigation's effectiveness per failure mode, note common-cause failures, and rate credibility for the typical WLED use case.
