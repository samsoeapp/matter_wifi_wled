## Share segments and presets

- Test on a real ESP32-S3 and WLED device: pairing, segments, presets, live updates, offline lamps
- Upgrade a bridge that is already paired and check that its lamps keep their room
- Check `minFreeHeap` in `/api/status` with 16 lights, 8 presets and live updates
- Try color temperature on a real RGBCCT strip
- `src/web_ui.cpp` is still over 1000 lines: split WiFi, firmware upload and events from the REST API
