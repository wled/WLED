---
name: g35-flash
description: Upload a G35 firmware env to a connected board and capture its boot log. Only when the user types /g35-flash with the board attached.
argument-hint: <env> [serial-port]
disable-model-invocation: true
---

# Flash $0

1. If no port was given (`$1` is empty), run `pio device list` and pick the port that looks like the board. If there are several, ask the user which one.
2. Remind the user, in one line, to unplug the string's 5 V from the ESP while USB is connected if their board might back-feed (see docs/g35/hardware.md).
3. Upload: `pio run -e $0 -t upload --upload-port <port>`. The user approves this command.
4. Capture about 20 seconds of boot log without blocking the session: `timeout 20 pio device monitor -e $0 --port <port>`. The C3 with native USB re-enumerates after reset, so if the port vanishes, wait 2 seconds and retry once.
5. Summarize the log: firmware version and release name, any reset reason, crash or backtrace (`esp32_exception_decoder` is enabled in the envs), WiFi/AP status, and any `G35`/bus debug lines.
6. Tell the user what to check physically next, from the current sprint's human gate. If they want a live monitor, give them the command to run in their own terminal: `pio device monitor -e $0 --port <port>`.
