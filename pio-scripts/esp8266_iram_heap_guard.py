# ESP8266 only: fail the link if the IRAM heap can no longer hold the global JSON buffer.
#
# With PIO_FRAMEWORK_ARDUINO_MMU_CACHE16_IRAM48_SECHEAP_SHARED the IRAM left after the code
# (_text_end up to the end of iram1_0_seg) becomes a second heap, and WLED puts its JSON buffer
# there (WLED_ESP8266_JSON_IN_IRAM, see wled.h). More IRAM_ATTR code shrinks that heap; if it
# gets too small, the buffer silently falls back to DRAM and the 10kB heap gain is lost.
#
# wled.cpp defines the absolute symbol wled_json_iram_reserve (JSON buffer size plus heap start
# offset, alignment, allocator overhead and a small safety margin) only when the JSON buffer goes to
# IRAM. This script appends a linker ASSERT to the generated linker script that checks it; builds
# without that symbol (32K IRAM, WLED_DISABLE_JSON_IN_IRAM) get a reserve of 0 and always pass.
Import("env")
from pathlib import Path

# PROVIDE sets the reserve to 0 only if wled.cpp does not define it (ld 2.32 resolves symbols in both
# operands of ||, so a DEFINED() check alone fails the link when the symbol is missing)
ASSERTION = (
    "\n/* added by pio-scripts/esp8266_iram_heap_guard.py */\n"
    "PROVIDE(wled_json_iram_reserve = 0);\n"
    "ASSERT(ORIGIN(iram1_0_seg) + LENGTH(iram1_0_seg) - _text_end >= wled_json_iram_reserve,\n"
    "  \"ESP8266 IRAM code too large: the JSON buffer no longer fits into the IRAM heap. "
    "Move IRAM_ATTR code to flash or build with -D WLED_DISABLE_JSON_IN_IRAM (see pio-scripts/esp8266_iram_heap_guard.py)\")\n"
)

if env.get("PIOPLATFORM") == "espressif8266":
    # the framework generates local.eagle.app.v6.common.ld in $BUILD_DIR/ld/ at build time
    build_ld = Path(env.subst("$BUILD_DIR")) / "ld" / "local.eagle.app.v6.common.ld"

    def append_iram_heap_assert(target, source, env):
        text = build_ld.read_text()
        if ASSERTION not in text:
            build_ld.write_text(text + ASSERTION)

    env.Depends(str(build_ld), "$PROJECT_DIR/pio-scripts/esp8266_iram_heap_guard.py")
    env.AddPostAction(str(build_ld), env.Action(append_iram_heap_assert, cmdstr="Adding IRAM heap check for the JSON buffer to the ESP8266 linker script"))
