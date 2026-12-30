# Changes to offer to the original repository

Everything this fork adds to [netmindz/matter_wifi_wled](https://github.com/netmindz/matter_wifi_wled), cut into pieces that could each become a pull request. The order matters: each step can build on the ones before it.

The starting point is upstream commit `904c937`. Update this file with every change.

## Before opening any PR

- Test it on a real bridge. The project's `AGENTS.md` asks for a build, a flash and the integration tests before a commit.
- Look at the open PRs upstream first, three of them overlap with this list (see below).
- Make a branch per step from upstream `main` and bring over only that step. The commits here mix several steps, so they can't be cherry-picked as they are.
- Leave out `HANDOFF.md`, `TASKS.md` and this file.
- Point the links back at `netmindz`: two in `README.md` and two in `docs/install/index.html`. In this fork they go to `samsoeapp`.

**Status:** `built` compiles, `tested` works on hardware, `sent` has a PR.

## The list

### 1. Small fixes

| # | Change | Why | Main files | Status |
|---|--------|-----|------------|--------|
| 1.1 | Fix the pairing QR code | The code had a field of the wrong size and missed its last character, so apps refused it | `matter_pairing.cpp` | Computer test passes. Upstream PR #4 does the same |
| 1.2 | Read the log in pieces | The page showed "OOM" as soon as there was no free block as large as the whole log | `log_ring`, `log_buffer` | Computer test passes |
| 1.3 | Search for WLED devices without large buffers on the stack | Can crash the web server. Also handles device info over 4 KB | `wled_discovery.cpp` | Not tested. Upstream PR #5 fixes the same crash |
| 1.4 | Pause the main loop for 1 ms per round | It kept one processor core fully busy | `main.cpp` | Not tested |

### 2. Up-to-date tools

| # | Change | Why | Main files | Status |
|---|--------|-----|------------|--------|
| 2.1 | PlatformIO 6.2, Arduino 3.3.13, Matter SDK 1.5.1 | The build action installs the newest PlatformIO, which no longer works with the old platform | `platformio.ini`, `idf_component.yml`, `sdkconfig.defaults` | Built by GitHub |
| 2.2 | Newer versions in the build action, and a button to start it by hand | Keeps the build working | `.github/workflows/build.yml` | Works on GitHub |

PR #4 pins the Matter SDK to 1.4.0 instead. Ask the maintainer which way they want to go.

### 3. More memory

| # | Change | Why | Main files | Status |
|---|--------|-----|------------|--------|
| 3.1 | Use PSRAM on the ESP32-S3 | With 16 shared items only 7 showed up in Apple Home. The 8 MB on N16R8 boards was never used | `sdkconfig.defaults.esp32s3` | Tested with PSRAM: all 16 items shared, 8.4 MB free. Not tested without |
| 3.2 | Smaller log and WiFi code outside the internal memory | Leaves more for boards without PSRAM | `log_ring.h`, `sdkconfig.defaults` | Built |
| 3.3 | Say on the page when devices were left out | They were missing without any message | `matter_manager.cpp`, `web_state.cpp` | Built |

### 4. Sync with WLED

| # | Change | Why | Main files | Status |
|---|--------|-----|------------|--------|
| 4.1 | Changes made in WLED show up in Matter, live through its WebSocket | The smart home app showed old values | `wled_output`, `wled_live`, `wled_protocol` | Simulated |
| 4.2 | Show offline lamps as not responding | | `wled_output`, `matter_endpoints` | Simulated |
| 4.3 | Don't lose commands for other lights during an update | | `matter_manager`, `light_inbox` | Computer test passes |
| 4.4 | Keep the running effect, switch on without delay, use the white LEDs for color temperature | | `light_inbox`, `color_convert`, `wled_protocol` | Computer test passes |

Check with Google Home whether 4.3 also solves upstream issue #2 (off becomes 1%).

### 5. Choose what to share

| # | Change | Why | Main files | Status |
|---|--------|-----|------------|--------|
| 5.1 | Fixed endpoint IDs, and changes without a restart | Lamps lost their room when the list changed | `bridge_config`, `config_store`, `matter_endpoints` | Shows up in Apple Home. Upstream PR #6 solves the IDs differently |
| 5.2 | Share segments as lights | | `matter_manager`, `web_wled_options` | Shows up in Apple Home |
| 5.3 | Share presets as switches | | same | Built |
| 5.4 | Web page in its own files, with a setup screen per device | It was one long text inside `web_ui.cpp` | `web/`, `generate_web_assets.py` | Tested in a browser |

### 6. Settings page

| # | Change | Why | Main files | Status |
|---|--------|-----|------------|--------|
| 6.1 | Split `web_ui.cpp` by job | It was over 1000 lines | `web_*.cpp`, `wifi_manager`, `firmware_upload` | Built |
| 6.2 | Menu with Restart and Settings, settings behind a PIN (0000 by default) | Anyone on the network could erase the bridge | `web_routes`, `pin_guard`, `bridge_settings`, `web/settings.js` | Tested in a browser |
| 6.3 | Show which smart home apps are paired, and pair another one | | `matter_homes` | Shows Apple Home and Apple Keychain on a real bridge |
| 6.8 | Say that a rename has to be done in Apple Home too | It keeps the name it read first | `web/device-editor.js` | Tested in a browser |
| 6.4 | Draw the QR code on the page itself | The pairing code went to an online QR service | `web/pairing-qr.js` | Scanned from the screen |
| 6.5 | Change WiFi, a password on the hotspot, and retry after an outage | After a power cut the bridge could stay in hotspot mode | `wifi_manager` | Built |
| 6.6 | Processor, memory, storage and signal | | `system_metrics` | Built |
| 6.7 | Log level | | `bridge_settings` | Built |

6.2 changes the API: scripts that call `/api/logs`, `/api/ota`, `/api/wifi` or the resets need an `X-Pin` header. The password on the hotspot is new for existing users too.

### 7. Installer page

Download buttons for the firmware files, with the version, for updating through the bridge's own page. Only changes `docs/install/index.html`. Checked in a browser.

### 8. Tests and documentation

C++ tests that run on a computer (`tests/native/`) and the changed integration tests. `README.md`, `AGENTS.md`, `research.md` and the installer page describe the new behavior too. Send each test and text with the step it belongs to. `AGENTS.md` had the wrong variable name for the tests (`BRIDGE_IP`, it is `BRIDGE_HOST`), which could go along with step 1.

Leave the line about `UPSTREAM.md` out of `AGENTS.md`.

## Overlap with open upstream work

Checked on 30 December 2026.

| Upstream | What | Our side |
|----------|------|----------|
| PR #4 | Pairing QR code, pins Matter SDK 1.4.0 | 1.1 and 2.1 |
| PR #5 | Crash while searching | 1.3 |
| PR #6 | Stable endpoint IDs | 5.1 |
| PR #1 | Embed files with a PlatformIO function | Not used here |
| Issue #2 | Off becomes 1% in Google Home | Maybe 4.3 |
| Issue #3 | Pairing with Google Home fails | 1.1 for the QR code, the rest is unknown |

If #4, #5 or #6 are merged first, drop our version of that step or build on theirs.

## Ideas, not started

- Show free memory while choosing what to share
- Build the 16 MB version in the action too
- Offer a list of WiFi networks to choose from
