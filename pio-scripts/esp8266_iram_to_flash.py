# ESP8266 only: relocate IRAM_ATTR core code to flash where WLED never runs it
# from an ISR, to free IRAM (the 32 KB IRAM of the *_compat builds is nearly full).
#
# The section patterns are injected into the irom0 flash segment of the linker
# script.  .irom0.text comes before the IRAM .text1 output section, and GNU ld
# assigns each input section to the first matching output section, so the
# injection alone is sufficient.  Matching is by object file, so the patterns
# do not depend on the core's line numbers (IRAM_ATTR section names contain them).
#
# This moves code, not data: instructions are fetched from flash through the
# cache, so NON32XFER_HANDLER is not needed.  The relocated functions must not
# run while the flash cache is disabled, i.e. never from an ISR:
# - core_esp8266_si2c.cpp: Wire.begin() registers Twi::onTimer, which links the
#   I2C slave handlers (onTimer, onTwipEvent, reply, releaseBus).  WLED only uses
#   I2C master mode, where these never run.
# - Schedule.cpp: schedule_function() and schedule_recurrent_function_us() are in
#   IRAM so that ISRs can call them.  WLED calls them only from task context
#   (mDNS, SNTP, WiFi).  Do not call them from an ISR, and do not use
#   attachScheduledInterrupt(), which calls schedule_function() from its ISR.
Import("env")
from pathlib import Path

INJECTION = (
    "\n    /* IRAM_ATTR core code not called from ISRs in WLED, relocated to flash */\n"
    "    *libFrameworkArduino.a:core_esp8266_si2c.cpp.o(.iram.text .iram.text.*)\n"
    "    *libFrameworkArduino.a:Schedule.cpp.o(.iram.text .iram.text.*)\n"
    "    "
)

if env.get("PIOPLATFORM") == "espressif8266":
    # The ESP8266 framework preprocesses eagle.app.v6.common.ld.h into
    # local.eagle.app.v6.common.ld in $BUILD_DIR/ld/ at build time.  Patch the
    # generated file after preprocessing and before linking.
    build_ld = Path(env.subst("$BUILD_DIR")) / "ld" / "local.eagle.app.v6.common.ld"
    MARKER = "_irom0_text_end = ABSOLUTE(.);"

    def patch_esp8266_ld(target, source, env):
        original = build_ld.read_text()
        marker_pos = original.find(MARKER)
        if marker_pos < 0:
            raise RuntimeError(
                f"esp8266_iram_to_flash: marker not found in linker script: {build_ld}"
            )
        build_ld.write_text(original[:marker_pos] + INJECTION + original[marker_pos:])

    env.Depends(str(build_ld), "$PROJECT_DIR/pio-scripts/esp8266_iram_to_flash.py")
    env.AddPostAction(str(build_ld), env.Action(patch_esp8266_ld, cmdstr="Patching ESP8266 linker script to move IRAM core code to flash"))
