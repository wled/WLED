# wled_mdns

Link-time replacement for the precompiled ESP-IDF mDNS component (`libmdns.a`)
shipped with the Tasmota Arduino-ESP32 2.0.18 / ESP-IDF 4.4.8 platform used by
WLED's ESP32 V4 builds.

## Why

The framework's mDNS responder has a NULL pointer dereference in
`_mdns_remove_scheduled_answer()` that can be triggered remotely by ordinary
mDNS traffic, rebooting the device (wled/WLED#6005). The fix exists upstream
in esp-protocols but was never backported to IDF 4.4, and the platform is no
longer maintained.

## How it works

This library is built with `libArchive: false`, so its object files are passed
directly to the linker. They define every global symbol exported by the
framework's `libmdns.a` (`mdns.c.obj`, `mdns_networking_lwip.c.obj`,
`mdns_console.c.obj`), so no member of that archive is ever pulled in. If one
were, the duplicate definitions would cause a link error rather than a silent
mix of two implementations.

The public headers (`include/`) are identical to the framework's, so the ABI
seen by `ESPmDNS`, `ArduinoOTA` and precompiled consumers (e.g.
`libwifi_provisioning.a`) is unchanged. No caller changes are needed.

The library is picked up by PlatformIO's LDF through `ESPmDNS.h`'s
`#include "mdns.h"`.

## Provenance

Base: `components/mdns` from espressif/esp-idf @ `8ba0dc0bc3` (the commit named
in the framework's `tools/sdk/versions.txt`). That tree is a mirror of
espressif/esp-protocols @ `c73c797` (2022-11-07, between mdns-v1.0.7 and
v1.0.8); all files match modulo whitespace. Headers match the framework's
shipped `include/mdns/include/*.h` byte-for-byte (modulo line endings).

Configuration comes from the framework's precompiled `sdkconfig.h`, as for the
original build.

Applied fixes (cherry-picked from espressif/esp-protocols):

| Commit | Description |
|---|---|
| `4fa3023` | Fix deadly mdns crash (NULL `q->answers` in `_mdns_remove_scheduled_answer`) |
| `0a682e7` | Fix memory issues reported by valgrind (partial: `name.invalid` init in `_mdns_append_fqdn`; the other hunk targets code not present here) |
| `8fd2c99` | Fix parsing incorrect txt records (out-of-bounds write on malformed TXT) |
| `75a8e86` | Fixed potential overflow when allocating txt data |
| `d4e693e` | Schedule all queued Tx packets from timer task |
| `8ca45f3` | Fix potential task delete race (on `mdns_free()`) |
| `bd23c23` | Fix `_mdns_append_fqdn` excessive stack usage |
| `d5a393f` | Add null check for netif in mDNS networking (ported to `_udp_join_group`) |

Fixes were selected from the upstream history after `c73c797` for memory
safety on the receive path and the init/deinit cycle WLED performs on
reconnect. Not applied: fixes to code that does not exist in this version
(e.g. browse, subtype bye, txt copy helpers), fixes only reachable through
delegated hosts or service removal (unused by WLED), and larger API-race
refactors (`8a69050`, `21c84bf` and follow-ups).

Later upstream releases (mdns >= 1.0.8) require ESP-IDF >= 5.0 and change
public struct layouts, so they cannot be used as drop-in replacements.

## License

Apache-2.0, see `LICENSE`. Copyright Espressif Systems (Shanghai) CO LTD.
