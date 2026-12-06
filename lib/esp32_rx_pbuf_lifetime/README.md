# esp32-rx-pbuf-lifetime

Keeps lwIP-held RX packets safe to free after their network interface is destroyed or the Wi-Fi driver is shut down, on ESP-IDF 5.0 and later.

## Background

With zero-copy receive (`CONFIG_LWIP_L2_TO_L3_COPY=n`, the default), network drivers pass their own RX buffers to lwIP, wrapped in custom pbufs made by `esp_pbuf_allocate()`. Whoever frees such a pbuf last returns the buffer to the driver. Packets can stay queued in a socket for a long time, so that release can happen long after the interface has gone away. Two ESP-IDF problems follow:

1. **The pbuf depends on its `esp_netif`.** Before ESP-IDF 6.2, the pbuf stores a raw `esp_netif_t*` and releases the buffer through it. Destroying the netif while packets are still queued (for example arduino-esp32 v3 `WiFi.mode(WIFI_OFF)` or `ETH.end()`) leaves those pbufs dangling, and freeing them later jumps through freed memory. This affects every zero-copy driver. Fixed upstream in esp-idf [4179c6b72f](https://github.com/espressif/esp-idf/commit/4179c6b72f) (release/v6.2).
2. **The Wi-Fi driver cannot take buffers back while it is deinitialised.** On ESP32-S3 and the RISC-V parts (C3, C5, C6), `esp_wifi_internal_free_rx_buffer()` runs the mask-ROM `ppRecycleRxPkt()`, which dispatches through a function table that `esp_wifi_deinit()` frees and sets to NULL. Releasing an RX buffer between `esp_wifi_deinit()` and the next `esp_wifi_init()` faults. ESP32 and ESP32-S2 use a library copy of that function that calls the release path directly. Not fixed upstream as of ESP-IDF 6.2.

## How it works

Everything is done with linker `--wrap`; nothing needs to be called.

- **`netif_rx_pbuf.c`** backports the upstream fix for IDF < 6.2 (on later versions its wrappers pass straight through). `esp_netif_t` is opaque outside esp_netif, so a small table keyed by netif shadows each netif's RX free callback and driver handle. It is kept up to date by wrapping every public function that sets them: `esp_netif_new()` (driver config passed inline), `esp_netif_attach()` (handle only) and `esp_netif_set_driver_config()`. `esp_pbuf_allocate()` copies them into each pbuf, so the pbuf no longer needs the netif. `esp_netif_destroy()` removes the table entry.
- **`wifi_rx_release.c`** handles the Wi-Fi driver. Every Wi-Fi RX buffer that reaches lwIP is a standalone heap block, and the driver's own release ends in `free()` plus some in-use accounting. Wi-Fi RX pbufs record the driver "generation" they came from (bumped by each `esp_wifi_init()`). A pbuf is released through the driver only while the driver is up and of the same generation; otherwise the buffer is freed directly, since the accounting it belonged to no longer exists. `esp_wifi_deinit()` waits for any release already in progress before the driver is torn down.

`rx_pbuf_lifetime.py` chooses what to build: the Wi-Fi layer only on chips with native Wi-Fi (not ESP32-P4, whose Wi-Fi goes through `esp_wifi_remote`). It adds the wraps to the library's own build environment, so they reach the firmware link only when the library is actually used.

## Limitations

- The table holds 8 netifs (Wi-Fi ones included). An unrecorded netif keeps upstream behaviour, except Wi-Fi interfaces on chips with the Wi-Fi layer, which do not depend on the table.
- Wi-Fi interfaces are recognised by their lwIP names (`st`, `ap`, `na`, set by `wlanif_init_sta/ap/nan`).
- If `esp_wifi_deinit()` fails, buffers released during the attempt bypass the driver's in-use accounting. For `ESP_ERR_WIFI_NOT_STOPPED` (returned before anything is torn down) the driver is still up and the skew lasts until it is deinitialised and initialised again. For any other error the driver is treated as down: the IDF can return an error after the driver is already gone, and a buffer released into a dead driver crashes, while one freed directly only skews the count until the next `esp_wifi_init()` resets it.
