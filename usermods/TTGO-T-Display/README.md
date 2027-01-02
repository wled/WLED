# TTGO T-Display ESP32 with 240x135 TFT via SPI with TFT_eSPI

This usermod is a TFT display driver for WLED, using the TFT_eSPI library, originally designed for the TTGO 240x135 T-Display ESP32 module.  It can drive any TFT display with sufficient resolution that is supported by TFT_eSPI.  The [setup section](#setup-ttgo-t-display-board) below has a ready-made build environment for the TTGO T-Display board specifically — see [Using with other boards](#using-with-other-boards) if you have different hardware.

When running, the display shows:

* Current SSID
* IP address
  * In station mode: IP address and current brightness percentage
  * In AP mode: AP SSID, IP address, and password
* Current effect
* Current palette
* Estimated current in mA (requires correct LED type in LED preferences)

The display turns off automatically after 5 minutes with no state change, and wakes on the next detected change.  The usermod can also be fully disabled via the WLED config UI, which turns off the backlight and skips all display work.  Display on/off status is shown in the WLED Info panel under **TFT Display**.

When using the T-Display environment, button pin 35 is mapped to the onboard button adjacent to the reset button (right side of the USB-C connector when oriented downward — see hardware photo).  The button can be configured via the Macros section of the WLED web UI, e.g. to cycle presets.

I have designed a 3D printed case around this board and an ["ElectroCookie"](https://amzn.to/2WCNeeA) project board, a [level shifter](https://amzn.to/3hbKu18), a [buck regulator](https://amzn.to/3mLMy0W), and a DC [power jack](https://amzn.to/3phj9NZ).  I use 12V WS2815 LED strips for my projects, and power them with 12V power supplies. The regulator supplies 5V for the ESP module and the level shifter.  If there is any interest in this case which elevates the board and display on custom extended standoffs to place the screen at the top of the enclosure (with accessible buttons), let me know, and I will post the STL files.  It is a bit tricky to get the height correct, so I also designed a one-time use 3D printed solder fixture to set the board in the right location and at the correct height for the housing.  (It is one-time use because it has to be cut off after soldering to be able to remove it).  I didn't think the effort to make it in multiple pieces was worthwhile.

Based on a rework of the ssd1306_i2c_oled_u8g2 usermod from the WLED repo.

## Hardware

![Hardware](assets/ttgo_hardware1.png)
![Enclosure](assets/ttgo-tdisplay-enclosure1a.png)
![Enclosure](assets/ttgo-tdisplay-enclosure2a.png)
![Enclosure](assets/ttgo-tdisplay-enclosure3a.png)
![Enclosure](assets/ttgo-tdisplay-enclosure4a.png)

## Github reference for TTGO-T-Display

* [TTGO T-Display](https://github.com/Xinyuan-LilyGO/TTGO-T-Display)

## Requirements

Functionality checked with:

* TTGO T-Display (ESP32, 240×135 ST7789 display)
* PlatformIO
* A group of 4 individual Neopixels from Adafruit and several full strings of 12V WS2815 LEDs.
* The hardware design shown above should be limited to shorter strings.  For larger strings, I use a different setup with a dedicated 12v power supply and power them directly from said supply (in addition to dropping the 12v to 5v with a buck regulator for the ESP module and level shifter).

## Setup (TTGO T-Display board)

The following steps are specific to the TTGO T-Display board.  For other hardware, see [Using with other boards](#using-with-other-boards).

### 1. Create `platformio_override.ini`

Create a `platformio_override.ini` file in the root of your WLED project folder (or add to your existing one) with this content:

```ini
[platformio]
default_envs = WLED_T-Display

[env:WLED_T-Display]
extends = env:esp32dev
upload_speed = 921600
build_flags = ${common.build_flags} ${esp32_idf_V5.build_flags} -D WLED_RELEASE_NAME=\"WLED_T-Display\"
  -D ARDUINO_USB_CDC_ON_BOOT=0
  -D DATA_PINS=2  ; LED data pin
  -D BTNPIN=35    ; onboard button
custom_usermods = ${env:esp32dev.custom_usermods} TTGO-T-Display
```

This:
- Sets the active build environment to `WLED_T-Display`
- Sets `DATA_PINS=2` and `BTNPIN=35` for the T-Display's LED data pin and onboard button
- Includes this usermod via `custom_usermods`

The default display setup of this usermod matches the T-Display, so `custom_display_setup` is not needed.

Once the platformio_override.ini file has been created as described above, the platformio.ini file isn't actually changed, but it is helpful to save the platformio.ini file in the VS Code application.  This should trigger the download of the library dependencies.

### 2. Build and flash

Select the `WLED_T-Display` environment in PlatformIO (it should appear in the bottom toolbar) and build.  The display will show **Loading…** on first boot, then the connection info.

## Using with other boards

The display driver itself requires only a TFT_eSPI-compatible display with at least 240×135 pixels.  To adapt it to different hardware:

### Quick setup

1. **Create a `platformio_override.ini` file** with a new environment for your board.  Use `extends` to reference one of the pre-existing board environments from `platformio.ini` to avoid copy-and-pasting the complete configuration.

2. **Add this usermod** to your environment by appending `TTGO-T-Display` to your `custom_usermods` line.

3. **Set `custom_display_setup` to point to your display setup**.  See the detailed discussion below.

### Selecting a display setup

TFT_eSPI requires a hardware configuration header.  The default for this usermod is `User_Setups/Setup25_TTGO_T_Display.h` from the TFT_eSPI library, which has the definitions for the standard TTGO T-Display board.

To use a different display, add `custom_display_setup` to your `[env:]` section in `platformio_override.ini`:

```ini
# Use a different built-in TFT_eSPI setup:
custom_display_setup = User_Setups/Setup24_ST7789.h

# Or point to a custom header anywhere on disk or in wled00/:
custom_display_setup = /absolute/path/to/MyDisplay.h
custom_display_setup = MyDisplay.h
```

The value is resolved in this order:
1. As a path, absolute or relative to the project folder (used directly if the file exists)
2. Relative to any include directory: `wled00/`, project include dir, and all TFT_eSPI include paths

A custom header must define all required TFT_eSPI `#define`s for your hardware (driver, pins, SPI frequency, etc.).  See the `User_Setups/` folder of TFT_eSPI for examples.

You do not need to set `USER_SETUP_LOADED`.

> **Note:** Display setup injection is handled by the `TFT_eSPI_compat` shim library in `lib/`.  This library also provides workarounds for some library bugs, such as a hard dependency on the SPIFFS stub so SMOOTH_FONT can be compiled on platforms without SPIFFS support.  

> **Note:** Many TFT_eSPI usage examples suggest defining the setup as `-D XX_PIN=N` settings in `build_flags`.  That approach will not work correctly with the `TFT_eSPI_compat` library; use of a display setup `.h` file is required.

## Pin conflict detection

During `setup()`, the usermod registers all TFT pins (MOSI, SCLK, CS, DC, RST, BL, and optionally MISO/TOUCH_CS) with WLED's PinManager.  If any pin is already claimed by another usermod or WLED core function, the display will be disabled at startup and a debug message printed. The Info panel then shows **Pin allocation failure**.

The display can share WLED's global SPI bus (set under **Global I2C & SPI** in the usermod settings): display pins that are the global ones are not registered again. As the display already holds its pins once it runs, the settings page cannot assign them to global SPI; set them with the `SPISCLKPIN`, `SPIMOSIPIN` and `SPIMISOPIN` build flags on a new install, or in `cfg.json`. As TFT_eSPI uses the same SPI controller as the global bus, the display needs a chip select (`TFT_CS`), and a display MISO pin, if any, must be the global one. On chips other than the classic ESP32, the display's SCLK and MOSI pins must also be the global ones. Otherwise the display is disabled with **SPI pin conflict** in the Info panel. On the classic ESP32, ESP32-S2, ESP32-S3 and ESP32-P4, a setup that defines `USE_HSPI_PORT` puts the display on a controller of its own, which can use any pins. Other chips, such as the ESP32-C3, have only one SPI controller for general use, so there the display always shares it, and a setup that defines `USE_HSPI_PORT` does not build.

## Runtime configuration

The usermod exposes these config keys in the WLED settings UI:

| Key | Default | Description |
|-----|---------|-------------|
| `enabled` | `true` | Enable or disable the display. When disabled, the backlight is turned off immediately. |
| `mirror bus` | `-1` | LED output to show on the display (0 = first output in LED settings). `-1` shows the status screen only. |
| `mirror width` | `0` | LEDs per row of the mirrored output. `0` uses the 2D matrix width, or a single row when 2D is not configured. |
| `mirror serpentine` | `false` | Odd rows run right to left, as on many wired matrices. |

Settings are persisted in `cfg.json` under the `"TFT Display"` key.

## LED mirror

When `mirror bus` is set, the display shows that LED output as a grid of squares, scaled to fill the screen, with a two-line status band underneath. Pixels are read from the output's buffer in row order, so the display matches the physical wiring of that output. If that output does not exist, for example after it was removed in LED settings, the status screen is shown instead.

To use the display as a matrix with no LEDs attached, add an LED output of type **Null (no output)** with the desired LED count (width x height), and set up the 2D matrix in LED settings with a matching size, non-serpentine and starting top left. The Null type keeps a pixel buffer like a network output but never sends anything. Its "Config" field is unused.

The mirror updates at up to 30 frames per second and only redraws LEDs that changed. In mirror mode the backlight timeout only applies while the LEDs are off.
