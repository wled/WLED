# RelayBlinds usermod

This simple usermod toggles two relay pins momentarily (defaults to 500ms) when `userVar0` is set.  
e.g. can be used to "push" the buttons of a window blinds motor controller.

| HTTP API call | Action |
|---|---|
| `/win&U0=1` | Pulse the "down" relay |
| `/win&U0=2` | Pulse the "up" relay |

Only one relay is active at a time. A command for the other direction ends a pulse that is still running.

## Installation

Add `RelayBlinds` to `custom_usermods` in your `platformio_override.ini`, for example:

```ini
[env:esp32dev_blinds]
extends = env:esp32dev
custom_usermods = ${env:esp32dev.custom_usermods} RelayBlinds
```

You may upload `index.htm` to `[WLED-IP]/edit` to replace the default lighting UI with a simple Up/Down button one.  
A simple `presets.json` file is available. This makes the relay actions controllable via two presets to facilitate control e.g. the default UI or Alexa.

## Settings

These options are available in Config > Usermods:

* `enabled` - enable or disable the usermod
* `pin` - GPIOs of the up and down relays, `-1` if unused (default). Set these to match your wiring before use, or set your own defaults at compile time with `-D RELAY_BLINDS_PIN_UP=x` and `-D RELAY_BLINDS_PIN_DOWN=y`. The previous v1 version of this usermod used 4 (up) and 5 (down)
* `pulse-ms` - how long the relay is active, 50 to 10000 ms
* `active-high` - off (default): the pin is pulled low to activate the relay and left floating otherwise. On: the pin is driven high to activate the relay and low otherwise

If the pins are not set or already in use, a note is shown on the Info page.
