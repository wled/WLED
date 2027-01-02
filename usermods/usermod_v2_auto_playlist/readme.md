# Auto Playlist

Switches between an "ambient" and a "music" playlist, depending on whether the audioreactive usermod detects sound.
Ported from [WLED-MM](https://github.com/MoonModules/WLED-MM).

- `timeout`: seconds of silence before switching to the ambient playlist
- `ambientPlaylist`, `musicPlaylist`: preset IDs of the two playlists
- `autoChange`: pick a new random preset of the playlist when the music changes. Needs the zero crossing count
  provided by [WLED-AudioReactive-Usermod](https://github.com/MoonModules/WLED-AudioReactive-Usermod); has no effect with `audioreactive_v1`.
- `change_lockout`, `ideal_change_min`, `ideal_change_max`: timing of `autoChange` in milliseconds

Selecting another preset suspends the usermod until the music playlist is selected again.

Add `usermod_v2_auto_playlist` to `custom_usermods` to enable.
