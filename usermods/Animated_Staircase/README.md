# Usermod Animated Staircase

This usermod makes your staircase look cool by illuminating it with an animation. It uses
PIR or ultrasonic sensors at the top and bottom of your stairs to:

- Light up the steps in the direction you're walking.
- Switch off the steps after you, in the direction of the last detected movement.
- Always switch on when one of the sensors detects movement, even if an effect
  is still running. It can gracefully handle multiple people on the stairs.

The Animated Staircase can be controlled by the WLED API. Change settings such as
speed, on/off time and distance by sending an HTTP request, see below.

## WLED integration

To include this usermod in your WLED setup, you have to be able to [compile WLED from source](https://kno.wled.ge/advanced/compiling-wled/).

Before compiling, you have to make the following modifications:

Edit your environment in `platformio_override.ini`

1. Open `platformio_override.ini`
2. add `Animated_Staircase` to the `custom_usermods` line for your environment

You can configure usermod using the Usermods settings page.
Please enter GPIO pins for PIR or ultrasonic sensors (trigger and echo).
If you use PIR sensor enter -1 for echo pin.
Maximum distance for ultrasonic sensor is configured in centimeters (see below).

### Settings

| Setting                         | Description                                                                                      | Default | Range      |
|---------------------------------|--------------------------------------------------------------------------------------------------|---------|------------|
| `enabled`                       | Enable or disable the usermod                                                                    | false   |            |
| `segment-delay-ms`              | Delay between switching two consecutive steps, in milliseconds                                   | 150     | 10–10000   |
| `on-time-s`                     | Time the stairs stay lit after the last sensor activity, in seconds                              | 30      | 10–900     |
| `useTopUltrasoundSensor`        | Top sensor is an HC-SR04 ultrasonic sensor instead of a PIR                                      | false   |            |
| `topPIRorTrigger_pin`           | GPIO of the top PIR sensor, or trigger pin of the top ultrasonic sensor                          | -1      |            |
| `topPIRorTrigger_pin_invert`    | Invert the top PIR signal (for active-low sensors)                                               | false   |            |
| `topEcho_pin`                   | Echo GPIO of the top ultrasonic sensor                                                           | -1      |            |
| `useBottomUltrasoundSensor`     | Bottom sensor is an HC-SR04 ultrasonic sensor instead of a PIR                                   | false   |            |
| `bottomPIRorTrigger_pin`        | GPIO of the bottom PIR sensor, or trigger pin of the bottom ultrasonic sensor                    | -1      |            |
| `bottomPIRorTrigger_pin_invert` | Invert the bottom PIR signal (for active-low sensors)                                            | false   |            |
| `bottomEcho_pin`                | Echo GPIO of the bottom ultrasonic sensor                                                        | -1      |            |
| `top-dist-cm`                   | Maximum detection distance of the top ultrasonic sensor, in centimeters                          | 50      | 30–150     |
| `bottom-dist-cm`                | Maximum detection distance of the bottom ultrasonic sensor, in centimeters                       | 50      | 30–150     |
| `toggle-on-off`                 | Switch WLED power on when the stairs light up and off when they are dark                         | false   |            |
| `enabled-sentinel`              | Keep the first and last step dimly lit while the stairs are off (see below)                      | false   |            |
| `sentinel-dim-opacity`          | Opacity of the dimmed first and last step                                                        | 128     | 0–255      |

Values outside the range are clamped when the settings are saved.

### Sentinel lights

With `enabled-sentinel` the first and the last active segment stay on at `sentinel-dim-opacity`
while the stairs are off, so the start and the end of the stairs remain visible in the dark.
When a swipe reaches them, they light up at full opacity and dim again after the off swipe.
The opacity they had before is restored when the sentinel option or the usermod is disabled.

If `toggle-on-off` is also enabled, switching WLED off at the end of the off swipe wins:
the whole strip goes dark, including the sentinel steps.

## Hardware installation

1. Attach the LED strip to each step of the stairs.
2. Connect the ESP8266 pin D4 or ESP32 pin D2 to the first LED data pin at the bottom step.
3. Connect the data-out pin at the end of each strip per step to the data-in pin on the next step, creating one large virtual LED strip.
4. Mount sensors of choice at the bottom and top of the stairs and connect them to the ESP.
5. To make sure all LEDs get enough power and have your staircase lighted evenly, power each
   step from one side, using at least AWG14 or 2.5mm^2 cable. Don't connect them serial as you
   do for the datacable!

You _may_ need to use 10k pull-down resistors on the selected PIR pins, depending on the sensor.

## WLED configuration

1. In the WLED UI, configure a segment for each step. The lowest step of the stairs is the lowest segment id.
   The usermod animates all active segments, from the first to the last one.
2. Save your segments into a preset.
3. Ideally, add the preset in the config > LED setup menu to the "apply preset **n** at boot" setting.

## Changing behavior through API

The Staircase settings can be changed through the WLED JSON api.

**NOTE:** We are using [curl](https://curl.se/) to send HTTP POSTs to the WLED API.
If you're using Windows and want to use the curl commands, replace the `\` with a `^`
or remove them and put everything on one line.

| Setting          | Description                                                   | Default |
|------------------|---------------------------------------------------------------|---------|
| enabled          | Enable or disable the usermod                                 | true    |
| bottom-sensor    | Manually trigger a down to up animation via API               | false   |
| top-sensor       | Manually trigger an up to down animation via API              | false   |


To read the current settings, open a browser to `http://xxx.xxx.xxx.xxx/json/state` (use your WLED 
device IP address). The device will respond with a json object containing all WLED settings. 
The staircase settings and sensor states are inside the WLED "state" element:

```json
{
    "state": {
        "staircase": {
            "enabled": true,
            "bottom-sensor": false,
            "top-sensor": false
        }
    }
}
```

### Enable/disable the usermod

By disabling the usermod you will be able to keep the LED's on, independent from the sensor
activity. This enables you to play with the lights without the usermod switching them on or off.

To disable the usermod:

```bash
curl -X POST -H "Content-Type: application/json" \
     -d '{"staircase":{"enabled":false}}' \
     xxx.xxx.xxx.xxx/json/state
```

To enable the usermod again, use `"enabled":true`.

Alternatively you can use _Usermod_ Settings page where you can change other parameters as well.

### Changing animation parameters and detection range of the ultrasonic HC-SR04 sensor

Using _Usermod_ Settings page you can define different usermod parameters, including sensor pins, delay between segment activation etc.

When an ultrasonic sensor is enabled you can enter maximum detection distance in centimeters separately for top and bottom sensors.

**Please note:** using an HC-SR04 sensor, particularly when detecting echos at longer
distances creates delays in the WLED software, _might_ introduce timing hiccups in your animation or
a less responsive web interface. It is therefore advised to keep the detection distance as short as possible.

### Animation triggering through the API

In addition to activation by one of the stair sensors, you can also trigger the animation manually
via the API. To simulate triggering the bottom sensor, use:

```bash
curl -X POST -H "Content-Type: application/json" \
     -d '{"staircase":{"bottom-sensor":true}}' \
     xxx.xxx.xxx.xxx/json/state
```

Likewise, to trigger the top sensor:

```bash
curl -X POST -H "Content-Type: application/json" \
     -d '{"staircase":{"top-sensor":true}}' \
     xxx.xxx.xxx.xxx/json/state
```

### MQTT

You can publish a message with either `up` or `down` on topic `<device topic>/swipe` to trigger animation.
You can also use `on` or `off` for enabling or disabling the usermod.

Sensor changes are published as `on` or `off` on `<device topic>/motion/1` (bottom sensor)
and `<device topic>/motion/0` (top sensor).

Have fun with this usermod

`www.rolfje.com`

Modifications @blazoncek

## Change log

2021-04

- Adaptation for runtime configuration.

2026-12

- Sentinel option: keep the first and last step dimly lit while the stairs are off.
- Restore segment state when the usermod is disabled.
