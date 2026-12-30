# Matter WiFi WLED Bridge

ESP32 firmware that bridges [Matter](https://csa-iot.org/all-solutions/matter/) smart home protocol to [WLED](https://kno.wled.ge/) LED controllers over WiFi. Uses a **Matter Bridge architecture**, so every WLED lamp, segment or preset you choose appears under its own name in Apple Home, Google Home, and Amazon Alexa.

```
Apple Home / Google Home / Alexa
        |
    (Matter over WiFi)
        |
     ESP32 bridge (Aggregator)
        ├── Bridged Node 1 ──(HTTP JSON API)──> WLED device 1
        ├── Bridged Node 2 ──(HTTP JSON API)──> WLED device 2
        └── Bridged Node N ──(HTTP JSON API)──> WLED device N
        |
    Web config UI
```

## Features

- **Matter-compatible** — works with Apple Home, Google Home, and Alexa
- **Choose what you share** - the whole lamp, separate segments, presets, or any mix of them
- **Two-way sync** - changes made in WLED show up in your smart home app, and offline lamps are shown as not responding
- **Stable endpoint IDs** - devices keep their room and automations after a restart or a change in settings
- **Up to 16 WLED devices** - sharing 16 lights (lamps and segments) and 8 presets between them
- **Full color control** — hue/saturation, CIE XY, and color temperature, using the white LEDs of RGBW and RGBCCT strips
- **mDNS auto-discovery** — finds WLED devices on your network automatically
- **Web configuration UI** — captive portal for WiFi setup, device management, live updates via SSE
- **WiFi-only commissioning** — no Bluetooth/BLE required
- **OTA updates** — update firmware over the network via ArduinoOTA or web UI
- **Settings behind a PIN** - WiFi, pairing, firmware, logs and resets, with a view of the processor and memory
- **Factory reset** — Matter-only reset preserves WiFi credentials

## Hardware

| Target | Board | Flash | Status |
|--------|-------|-------|--------|
| `esp32s3` (default) | ESP32-S3-DevKitC-1 | 8MB | Tested, recommended |
| `esp32s3_16mb` | ESP32-S3-DevKitC-1-N16R8 | 16MB | Tested |
| `esp32` | ESP32 DevKit | 8MB | Experimental |

All targets require **8MB flash** minimum (the firmware is ~2MB, and 8MB allows OTA with two 3MB app partitions). Classic ESP32 builds and links successfully but is considered experimental — IRAM is at ~82% utilisation. ESP32-C3/C6 may work but have not been tested.

To share many segments and presets, use an ESP32-S3 with 8 MB of octal PSRAM, like the N16R8 or N8R8. Every light takes several KB of memory. Without PSRAM the bridge leaves out what doesn't fit and says so in the web UI.

## Quick Start

### Browser Install (Easiest)

Visit the [web installer](https://samsoeapp.github.io/matter_wifi_wled/) in Chrome or Edge to flash directly from your browser via USB. It also has the firmware files for updating a running bridge over WiFi, in the settings of its own page.

### Build from Source

**Prerequisites:** [PlatformIO](https://platformio.org/) 6.2 or later (CLI or IDE)

```bash
git clone https://github.com/samsoeapp/matter_wifi_wled.git
cd matter_wifi_wled
pio run -e esp32s3        # ESP32-S3 with 8MB flash (default)
# or: pio run -e esp32    # Classic ESP32 with 8MB flash
pio run -e esp32s3 -t upload
```

The first build takes several minutes as it downloads and compiles the ESP-IDF Matter SDK from source.

### Setup

1. Connect to the **MatterWLED-Setup** WiFi network, password `00000000`
2. Configure your home WiFi in the captive portal
3. Open the device's IP in a browser to discover and add WLED devices
4. Pair with your smart home platform by scanning the QR code in the web UI
5. Open **Settings** from the menu with PIN `0000` and choose your own PIN

### Matter Pairing

The device uses WiFi-only on-network commissioning. After connecting to your WiFi network, it advertises via mDNS. Pair using:

- **Google Home** — Add device > Matter-enabled device > enter pairing code
- **Apple Home** — Add Accessory > scan QR code or enter manual code
- **Alexa** — Devices > Add Device > Other > Matter > enter pairing code

Default pairing code: `34970112332` (test credentials — change before production)

## Architecture

The firmware uses PlatformIO's **dual framework mode** (`arduino` + `espidf`). Arduino provides OTA and WiFi management. ESP-IDF provides the HTTP server (`esp_http_server` with SSE for live UI updates), compiles the Matter SDK (`esp_matter`) from source via the IDF Component Manager, and generates a proper sdkconfig with BLE disabled.

### Matter Bridge Topology

```
Endpoint 0  — Root Node (Basic Information)
Endpoint 1  — Aggregator (device type 0x000E, bridge container)
Endpoint 2+ - Bridged Node + Extended Color Light (lamps added by firmware up to 0.1.0)
Endpoint 1000+ - Bridged Node + Extended Color Light (a lamp or segment)
               or Bridged Node + On/Off Plug-in Unit (a preset)
  ...
```

Each bridged node carries a `bridged_device_basic_information` cluster (0x0039) with per-endpoint `node_label`, `product_name`, and `unique_id` attributes. This is what allows controllers like Google Home to display each WLED device with its own name instead of a single "WLED Bridge".

### Endpoint ID Persistence

A controller recognises a bridged device by its endpoint ID. `ConfigStore` hands out these IDs, stores them with the configuration and never uses one twice. IDs from firmware up to 0.1.0 are taken over from the `mtwled_epmap` NVS namespace.

All bridged endpoints are created with `bridged_node::resume()` right after the Matter stack starts, so they can also be added and removed while it runs. The SDK only accepts an ID below its own stored counter, which is why `reserveEndpointIds()` raises that first.

### Source Files

| File | Purpose |
|------|---------|
| `src/main.cpp` | Entry point, setup/loop, ArduinoOTA |
| `src/matter_manager.cpp` | Matter stack: what is shared, commands from and reports to controllers |
| `src/matter_endpoints.cpp` | Creates and removes the bridged devices in the Matter data model |
| `src/matter_pairing.cpp` | Manual pairing code and QR payload |
| `src/light_inbox.cpp` | Turns a series of Matter attribute changes into one command |
| `src/color_convert.cpp` | Conversions between RGB, hue/saturation, CIE xy and color temperature |
| `src/bridge_config.cpp` | The configuration: limits, validation, JSON format, endpoint IDs |
| `src/matter_homes.cpp` | Which smart home apps are paired, and pairing with another one |
| `src/web_ui.cpp` | The web server, the page and the REST API for WLED devices |
| `src/web_settings.cpp` | REST API of the settings page |
| `src/web_routes.cpp`, `src/pin_guard.cpp` | Connect addresses to handlers and check the PIN |
| `src/web_events.cpp`, `src/web_state.cpp` | Status and lights for the web UI, sent live over SSE |
| `src/web_request.cpp` | Reading requests and sending answers |
| `src/firmware_upload.cpp` | Installs a firmware file sent from the web UI |
| `src/wifi_manager.cpp` | WiFi connection, hotspot and captive portal |
| `src/bridge_settings.cpp` | PIN and log level |
| `src/usage_reporter.cpp` | Anonymous usage reporting, only after consent in the web UI |
| `src/system_metrics.cpp` | Processor, memory and storage use |
| `src/log_buffer.cpp`, `src/log_ring.cpp` | Keep the latest log lines for the web UI |
| `src/config_store.cpp` | NVS persistence for the configuration |
| `src/web_wled_options.cpp` | Lists the segments and presets of a WLED device for the web UI |
| `src/wled_discovery.cpp` | mDNS discovery of WLED devices on the network |
| `src/wled_output.cpp` | Keeps the WLED devices and Matter in step |
| `src/wled_protocol.cpp` | Meaning of the WLED `/json/state` format |
| `src/wled_live.cpp`, `src/websocket_frames.cpp` | Live updates from the WLED WebSocket |
| `src/wled_http.cpp` | HTTP requests to WLED |
| `web/` | The web UI: page, styles and scripts |

### Build Scripts

| Script | Purpose |
|--------|---------|
| `setup_matter_component.py` | Pre-script: copies `idf_component.yml`, patches TypeTraits.h |
| `generate_web_assets.py` | Pre-script: packs `web/` into the compressed `include/web_assets.h` |
| `generate_embed_files.py` | Post-script: generates `.S` cert embed files, patches TypeTraits.h |
| `fix_nodelist.py` | Pre-script: fixes SCons `NodeList` flattening in dual-framework builds |

### Key Build Decisions

- **No BLE** — `CONFIG_BT_ENABLED` is not set. WiFi-only commissioning avoids the BT controller crash that occurs with precompiled Arduino framework libs.
- **Shared mDNS stack** — `CONFIG_USE_MINIMAL_MDNS` is disabled so CHIP uses the ESP-IDF mDNS service instead of its own "minimal mDNS". This allows both Matter commissioning advertising and WLED device discovery (`mdns_query_ptr`) to share a single mDNS stack.
- **C++20 downgrade** — The Matter SDK's `TypeTraits.h` has broken C++23 syntax. CMakeLists.txt downgrades from `gnu++2b` to `gnu++20`.
- **PSRAM where present** — `sdkconfig.defaults.esp32s3` turns on octal PSRAM and lets the Matter SDK use it. Boards without it start normally.
- **Native HTTP client** — Uses ESP-IDF's `esp_http_client` instead of Arduino's `HTTPClient` to avoid `ssl_client` linker errors in dual-framework mode.
- **esp_netif for WiFi state** — After Matter starts, Arduino's `WiFi.status()` reports disconnected (state 254) even when connected. All WiFi state queries use `esp_netif` directly.

## Choosing What to Share

Click **Set up** next to a WLED device in the web UI. Changes take effect right away, without a restart or pairing again.

**Whole lamp** is one light that controls every segment together. **Segments** can each be a light of their own. To control only a few segments, turn off the whole lamp and turn on those segments. Turning on a segment while the lamp is off lights up just that segment. WLED's own brightness for the whole lamp also limits its segments.

**Presets** appear as on/off switches. A switch is on while that preset or playlist is active in WLED. Switching it off turns the lamp off.

Every item can have its own name. Apple Home only reads it when an item is new, so if you rename something later, change the name there too. With nothing turned on, a device stays hidden from your smart home app but remains in the web UI.

| Behavior | Default | What it does |
|----------|---------|--------------|
| Keep the effect when picking a color | Off | The running effect takes over the new color, instead of the light turning solid |
| Switch on right away | On | Doesn't wait for a brightness that may follow. A scene can briefly show the old brightness |
| Keep preset switches on when dimming | On | WLED itself leaves a preset after any change, including the brightness |
| Live updates | On | Follows WLED through its WebSocket, for up to 8 devices at a time. Otherwise the bridge checks every 1.5 seconds |

If you remove something from the shared items, your smart home app forgets its room and automations. A whole lamp gets the same endpoint ID when you share it again, a segment or preset gets a new one.

## Settings

Open **Settings** from the menu at the top right. The PIN is `0000` until you change it. After five wrong PINs in a row the settings are locked for a minute. If you forget the PIN, reinstall over USB with the erase option.

Adding WLED devices, choosing what to share and restarting don't need the PIN. The PIN travels over plain HTTP, so it keeps housemates and guests out of the settings, not somebody who can listen in on your network.

- **Smart home apps** shows which apps are paired and whether they are connected. Use **Pair another app** to add one, the bridge then accepts it for 15 minutes.
- **WiFi** moves the bridge to another network. If it can't connect, it opens the `MatterWLED-Setup` hotspot and tries the network again every 3 minutes, unless somebody is using the hotspot.
- **System** shows the processor load, memory, storage, temperature and WiFi signal.

In the REST API, send the PIN in an `X-Pin` header.

## Matter Factory Reset

Reset Matter commissioning state without losing WiFi credentials:

**Via web UI:** Choose **Unpair all apps** in the settings.

**Via REST API:**
```bash
curl -X POST -H 'X-Pin: <pin>' http://<device-ip>/api/matter-reset
```

This erases Matter fabric data (`chip-config`, `chip-counters`, `chip-factory`, `CHIP_KVS`, `esp_matter_kvs`, `node`, `mtwled_epmap` NVS namespaces) and restarts the device. WiFi credentials, the configuration and its endpoint IDs are preserved.

## Partition Table (8MB Flash — Default)

| Partition | Offset | Size |
|-----------|--------|------|
| nvs | 0x9000 | 20KB |
| otadata | 0xE000 | 8KB |
| app0 (OTA 0) | 0x10000 | 3MB |
| app1 (OTA 1) | 0x310000 | 3MB |
| spiffs | 0x610000 | 256KB |
| coredump | 0x650000 | 64KB |

A 16MB variant is available in `partitions/matter_wled_16MB.csv` (used by the `esp32s3_16mb` environment) with the same app partitions plus a larger spiffs.

## Test Credentials

These are Matter test VID/PID values. They work for development and pairing with Google Home, Apple Home, and Alexa. Replace with allocated values before production.

| Parameter | Value |
|-----------|-------|
| Vendor ID | `0xFFF1` |
| Product ID | `0x8000` |
| Passcode | `20202021` |
| Discriminator | `3840` |

## Testing

Integration tests run against a live device over the network using pytest:

```bash
pip install pytest requests
BRIDGE_HOST=<device-ip> pytest tests/ -v
```

`tests/test_native.py` needs no device: it compiles the parts that don't depend on hardware, like the configuration, colors, log and pairing codes, for your computer and tests those.

The other tests cover the REST API (status, config, light states, settings), SSE event stream, WLED mDNS discovery, web UI, config persistence, and bridge-to-WLED forwarding. Run `pytest tests/ --run-destructive` to include tests that modify device state (factory reset, config wipe). If you changed the PIN of the settings, add `BRIDGE_PIN=<pin>`.

See [AGENTS.md](AGENTS.md#tests) for full test documentation.

## Based On

This project is based on the [Matter over WiFi usermod](https://github.com/netmindz/WLED-MM/tree/matter-over-wifi/usermods/matter_over_wifi/) for WLED-MM, extracted into a standalone bridge firmware. See [research.md](research.md) for detailed technical notes on the implementation.

## License

MIT
