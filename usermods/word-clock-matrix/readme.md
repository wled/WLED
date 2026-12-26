## Word clock usermod

By @bwente

This [8×8 word clock](https://www.hackster.io/bwente/word-clock-with-just-two-components-073834) reads local time in five-minute steps. At 10:34 it shows HALF PAST TEN. At 10:35 it shows TWENTY FIVE MINUTES TO ELEVEN.

### Setup

1. Add `word-clock-matrix` to `custom_usermods` in your PlatformIO environment and build WLED. Use the [stencil](word%20clock%20stencil.svg) and [baffle](Word%20Clock%20Baffle.stl) for the letter layout.
2. Set up exactly 64 LEDs as a single non-serpentine 1D strip. Leave 2D mode and the analog clock overlay off.
3. Enable NTP and select your local time zone in **Time & Macros**. The face stays dark until time synchronizes. Check **Info → WordClockMatrix** for status.
4. In **Usermods → WordClockMatrix**, adjust the settings below. To preview effects, disable the running clock and save. WLED selects the full strip in the word color at up to 32/255 brightness. Power stays off if already off. Re-enable the clock and save to return to the scheduled brightness and clock presets.

### Settings

| Setting | Default | Behavior |
| --- | --- | --- |
| `enabled` | true | Show the clock. A disabled clock leaves WLED alone at startup. |
| `dayBright`, `nightBright` | 180, 32 | Brightness from 1 to 255, applied on power-on, settings changes and each new minute. |
| `nightStart`, `nightEnd` | 22, 7 | Local hours from 0 to 23. Equal values disable night dimming. |
| `backgroundPreset` | 0 | Segment 0 effect between chimes. Zero keeps it off. |
| `foregroundPreset` | 0 | Primary color of segment 1 (IT IS). Zero keeps the current word color. |
| `chimePreset` | 1 on fresh installs, otherwise 0 | Segment 0 effect at the top of the hour. Zero disables it. |
| `chimeDuration` | 60 | Chime length in seconds, from 1 to 600. |

### Presets and upgrades

Back up your settings and presets before upgrading. The clock now manages segments 0–6. Remove any extra overlapping segments from old boot presets. The clock no longer applies the entire preset in slot 1 or uses fixed slots 12 and 13 for the chime. Choose the desired presets in **Usermods** after upgrading.

Use saved state presets 1–250. The clock reads just the requested segment and ignores global settings, commands and playlists. Save background and chime effects with segment 0 on. Change the word color live on segment 1. Save the usermod settings again to reload edited foreground and background presets.

On a fresh installation with empty preset storage, the clock creates **Hourly Chime** in slot 1. Upgrades leave existing files alone. To add the effect manually, follow these steps.

1. Disable **WordClockMatrix** and save so the clock releases segment 0.
2. Select segment 0 and turn it on. Choose Lighthouse, speed 76, intensity 218, segment brightness 165, default palette, primary color `#FF8A18` and both other colors black.
3. Save the effect as a new preset in an unused slot.
4. Set `chimePreset` to that slot, re-enable **WordClockMatrix** and save. Keep WLED on and synchronized across the hour change.

![image](https://user-images.githubusercontent.com/371964/197094071-f8ccaf59-1d85-4dd2-8e09-1389675291e1.png)


![image](https://user-images.githubusercontent.com/371964/197094211-6c736257-95ff-491f-9f0d-35d5135ecfea.png)





![mini_8x8_word_clock_reverse_stencil_sZFti6chj4(1)](https://user-images.githubusercontent.com/371964/197094410-7c275f3f-743b-477a-bc15-5e7bdbcbd833.svg)

![mini_8x8_word_clock_box_epUWJOBOhr(1)](https://user-images.githubusercontent.com/371964/197094496-fa49b355-164b-4bf5-84fd-f22f5206c645.svg)
