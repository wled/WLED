# Usermod Animated Staircase

This usermod makes your staircase look cool by illuminating it with an animation. It uses
PIR or ultrasonic sensors at the top and bottom of your stairs to:

- Light up the steps in the direction you're walking.
- Switch off the steps after you, in the direction of the last detected movement.
- Always switch on when one of the sensors detects movement, even if an effect
  is still running. It can gracefully handle multiple people on the stairs.
- Optionally follow the person and only light the steps already walked plus a few steps ahead,
  see [Following the person](#following-the-person-with-a-position-sensor).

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
Maximum distance for ultrasonic sensor can be configured as the time needed for an echo (see below).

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
        },
}
```

### Enable/disable the usermod

By disabling the usermod you will be able to keep the LED's on, independent from the sensor
activity. This enables you to play with the lights without the usermod switching them on or off.

To disable the usermod:

```bash
curl -X POST -H "Content-Type: application/json" \
     -d {"staircase":{"enabled":false}} \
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

### Following the person with a position sensor

By default the whole staircase lights up when somebody enters it. With an additional ultrasonic sensor
(e.g. HC-SR04) looking along the stairs, the light follows the person instead. The sensors at the top and
bottom are still needed to start the animation.

Mount the position sensor at the top or bottom of the stairs, in line with the stairs, so that it can see a person on
every step. Then change these settings on the _Usermod_ Settings page:

| Setting                | Description                                                                   | Default |
|------------------------|-------------------------------------------------------------------------------|---------|
| usePositionSensor      | Follow the person, disable to light up the whole staircase                    | false   |
| positionTrigger_pin    | Trigger pin of the position sensor                                            | -1      |
| positionEcho_pin       | Echo pin of the position sensor                                               | -1      |
| position-sensor-at-top | Enable if the sensor is at the end with the last segment, disable otherwise   | true    |
| stairs-length-cm       | Distance from the sensor to a person on the furthest step (50 - 400)          | 300     |
| steps-ahead-up         | Number of steps to light up ahead of a person walking up                      | 3       |
| steps-ahead-down       | Number of steps to light up ahead of a person walking down                    | 3       |
| invite-time-s          | Time after which the light goes off again if nobody steps onto the stairs     | 7       |
| position-sensor-mqtt   | Publish the distance and completed walks, see [MQTT](#mqtt)                   | false   |

The page only shows settings that are in use. The other settings of the position sensor appear once `usePositionSensor` is
enabled, and the options for ultrasonic sensors at the top and bottom are then hidden unless they are enabled.

To find the right `stairs-length-cm`, set it to 400, stand on the furthest step and read the measured distance on the
_Info_ page. The distance is only measured while the staircase is lit. Use a value slightly above it, but
below the distance to the wall or floor behind the stairs, otherwise the staircase never counts as empty.

- The light goes off shortly after the person has left the stairs at the other end, without waiting for the on time.
- Somebody counts as being on the stairs after two measurements, because a single one may be a wrong echo.
- The whole staircase usually lights up if the sensor then loses sight of the person for more than two seconds, if somebody
  turns around, or if several people walk at the same time and the sensor cannot see the one in front. This depends on what
  the sensor can see, so don't rely on it.
- The measurement can delay WLED by up to 24 ms at 400 cm, less with a shorter length. It is only active while the staircase is lit.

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

You can publish a message with either `up` or `down` on topic `/swipe` to trigger animation.
You can also use `on` or `off` for enabling or disabling the usermod.

These messages are published below the device topic. The last three need a
[position sensor](#following-the-person-with-a-position-sensor) and `position-sensor-mqtt` enabled:

| Topic              | Payload                                                                                                   |
|--------------------|-----------------------------------------------------------------------------------------------------------|
| `/motion/0`        | `on` while the top sensor is triggered, otherwise `off`                                                   |
| `/motion/1`        | `on` while the bottom sensor is triggered, otherwise `off`                                                |
| `/distance/0`      | Distance between the sensor and the person in cm, `0` if nobody is on the stairs. At most twice a second. |
| `/motion/WentUp`   | `on` after somebody walked all the way up, `off` 3 seconds later                                          |
| `/motion/WentDown` | `on` after somebody walked all the way down, `off` 3 seconds later                                        |

If several people are on the stairs at the same time, only one walk is published after the last one has left.

Messages are only sent when something changes and are not retained. After subscribing, or after a restart of Home Assistant,
the state is therefore unknown until the next change.

Enable `HA-autodiscovery` on the _Usermod_ Settings page to add these sensors to Home Assistant automatically, using its
[MQTT discovery](https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery). Disabling it removes them again.

Have fun with this usermod

`www.rolfje.com`

Modifications @blazoncek

## Change log

2026-12

- Added optional position sensor to follow the person on the stairs.
- Added optional Home Assistant discovery.

2021-04

- Adaptation for runtime configuration.
