# ST7789 TFT IPS color display for ESP32 boards

This usermod shows the status of WLED on an ST7789 SPI display. It was made for 240x240 pixel displays and also supports smaller ones, such as the 240x135 pixel display of the LILYGO TTGO T-Display board.

| | 240x240 and larger | Smaller displays |
|---|---|---|
| Network SSID and IP address (password in AP mode) | ✅ | ✅ |
| Brightness | ✅ | ✅ |
| Selected effect and palette | ✅ | ✅ |
| Estimated current in mA (requires the correct LED type in LED preferences) | ✅ | ✅ |
| Current date and time (if NTP is enabled) | ✅ | |
| WiFi signal strength | ✅ | |
| Effect speed and intensity | ✅ | |

The backlight turns off after 5 minutes without a change and turns on again with the next change.

## Hardware

240x240 display module:

![Hardware](images/ST7789_Guide.jpg)

[TTGO T-Display](https://github.com/Xinyuan-LilyGO/TTGO-T-Display):

![TTGO T-Display](images/ttgo_hardware1.png)

## Setup

Copy `platformio_override.ini.sample` to the root folder of the project and rename it to `platformio_override.ini`. It contains one environment for the TTGO T-Display and one for a generic ESP32 board with a 240x240 display module. Build the one you need, for example with `pio run -e esp32dev_tdisplay`.

The display type and its pins are set at compile time. There are two ways to do this:

* `custom_display_setup` with the path to a setup file. This can be one of the [setup files included in the TFT_eSPI library](https://github.com/Bodmer/TFT_eSPI/tree/master/User_Setups) or your own.
* `build_flags`, together with `-D USER_SETUP_LOADED=1`. Adjust the pins in the `esp32dev_st7789_240x240` example to your wiring. Leave out `TFT_CS` or `TFT_BL` if your display does not have this pin.

If a pin of the display is already in use, the display stays off and a note is shown on the Info page.

### TTGO T-Display

* The display uses GPIO 4, 5, 16, 18, 19 and 23. GPIO 16 is the default LED pin of WLED on ESP32, so the sample environment uses GPIO 2 for the LEDs instead. If WLED was installed on the board before, check the LED pin in the LED preferences.
* GPIO 35 is set up as the button. This is the button on the right side of the USB connector when the connector points downwards. It can be configured in the Time & Macros settings, for example to cycle through presets.

## Settings

These options are available in Config > Usermods:

* `enabled` - enable or disable the display
* `rotation` - orientation of the display in steps of 90°, 0 to 3. If the text is upside down, add or subtract 2
* `timeout-min` - minutes without a change until the backlight turns off, 0 to keep it on

The pins are only shown for information, they can not be changed here.

## Enclosure for the TTGO T-Display

A 3D printed case by `spiff72` for the board with a level shifter, a buck regulator and a DC power jack:

![Enclosure](images/ttgo-tdisplay-enclosure1a.png)
![Enclosure](images/ttgo-tdisplay-enclosure2a.png)
![Enclosure](images/ttgo-tdisplay-enclosure3a.png)
![Enclosure](images/ttgo-tdisplay-enclosure4a.png)

## Library used

[Bodmer/TFT_eSPI](https://github.com/Bodmer/TFT_eSPI), included through `lib/TFT_eSPI_compat`
