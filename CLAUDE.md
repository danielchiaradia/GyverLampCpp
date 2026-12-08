# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

Arduino/PlatformIO firmware for a 16x16 WS2812 LED matrix lamp (a C++ rewrite of AlexGyver's GyverLamp). This fork mainly targets **ESP32** (`esp32dev`, the default env). The ESP8266 envs (`nodemcu`, `esp01s`, `sonoff-r1`, `sonoff-r1-4m`) are still built in CI. Platform differences are handled with `#if defined(ESP32)` / `ESP8266` / `SONOFF` guards. Filesystem access goes through the `FLASHFS` macro, which is SPIFFS on ESP32 and LittleFS on ESP8266.

## Commands

There are no unit tests (`test/` holds only the PlatformIO placeholder) and no linter. A change is checked by compiling it.

```sh
pio run -e esp32dev                      # build firmware
pio run -e esp32dev --target upload      # flash over serial
pio run -e esp32dev --target buildfs     # build filesystem image from data/
pio run -e esp32dev --target uploadfs    # flash filesystem image
pio device monitor -b 115200             # serial log
pio run -e esp32ota --target upload      # ArduinoOTA (espota, port 8266; IP is hardcoded in platformio.ini)
```

- Local overrides go in `platformio_override.ini`, which is gitignored and loaded via `extra_configs`. `platformio_override_sample.ini` is the template.
- The `Makefile` only wraps the same `platformio run` targets.
- CI (`.github/workflows/build.yml`) builds firmware plus fs for all five envs and publishes a GitHub release on every push to master.

### Web UI / filesystem data

The web UI is **not in this repo**. It is built from https://github.com/danielchiaradia/led-lamp-webui, and the gzipped output (`index.html.gz`, `static/js/*.gz`, `static/css/*.gz`, `favicon.ico.gz`, `service-worker.js.gz`) is copied into `data/`. Those `*.gz` files are gitignored. Without them, `buildfs` produces an image with no UI.

The ESP32 flash layout is the custom `partition.csv`: two 0x150000 OTA app slots and a 0x150000 SPIFFS partition. Firmware size is bounded by the app slot.

## Architecture

### Singletons and boot order

Every subsystem is a singleton created by a static `Initialize()` and reached through a global macro: `mySettings`, `effectsManager`, `myMatrix`, `lampWebServer`, `alarmManager`, `timeClient`, `localDNS`. These macros are raw pointers that stay null until initialized, so the order in `setup()` in [src/main.cpp](src/main.cpp) matters:

1. `Settings::Initialize` → `readSettings()`
2. `EffectsManager::Initialize`, which registers all effect classes → `readEffects()`
3. `MyMatrix::Initialize`, which needs the matrix settings → `readAlarms()`
4. `LampWebServer::Initialize` → `autoConnect()` (WiFiManager)
5. In the `onConnected` callback: mDNS, `TimeClient`, then `activateEffect`

`loop()` returns early until the connection has finished, during an OTA upload, and in setup mode. Holding the button at boot enters setup mode: WiFi credentials are wiped and no effects run.

### Effects

- Base class: [src/effects/Effect.h](src/effects/Effect.h). Subclasses implement `tick()` and may override `activate()`/`deactivate()`/`update()`. Each effect draws into `myMatrix`, a `FastLED_NeoMatrix` subclass with XY helpers in [src/MyMatrix.h](src/MyMatrix.h). `Process()` calls `myMatrix->show()`.
- `EffectSettings.speed` is used as the **frame delay in ms** in `EffectsManager::loop()`, not as a speed multiplier.
- **Adding an effect takes two places:**
  - In [src/EffectsManager.cpp](src/EffectsManager.cpp), add the `#include` and `RegisterEffect<T>(F("Id"))`.
  - In [data/effects.json](data/effects.json), add an entry whose `"i"` matches that Id.
- The effect list, its order, and which effects are enabled all come from `effects.json`:
  - An effect that is registered but missing from the JSON is never used.
  - A JSON entry with no registered effect is skipped with "Missing effect".
  - Only when `effects.json` is missing entirely are all registered effects used, in `std::map` order.
- Effect JSON keys are short: `i` id, `n` name, `e` enabled, `s` speed, `l` scale, `b` brightness. `Effect::update()` also accepts long names (`name`, `speed`, `scale`, `brightness`).
- Removing an effect from the build means commenting out both its include and its `RegisterEffect` line.

### Settings persistence

[src/Settings.cpp](src/Settings.cpp) reads three files: `/settings.json`, `/effects.json` and `/alarms.json`.

- The files flashed from `data/` are **factory defaults**. On first boot each is copied to `<name>.json.save`, and from then on reads and writes go only to the `.save` copy. Because of this, uploading a new fs image does not change runtime state while `.save` files exist.
- Runtime changes call `mySettings->saveLater()`. That debounces a write of all three files (about 5 s) inside `Settings::loop()`.
- While a save is running, `busy` is set:
  - `processConfig` queues incoming messages into `pendingConfig`.
  - Button handling ignores input.
- `serializeSize` (512*22) caps the ArduinoJson document used for effects. Adding many effects can overflow it.

### Web server / control API

Defined in [src/LampWebServer.cpp](src/LampWebServer.cpp), on ESPAsyncWebServer.

- **WebSocket `/ws`**: clients send `{"event": ..., "data": ...}`. The events are `WORKING`, `ACTIVE_EFFECT`, `EFFECTS_CHANGED` and `ALARMS_CHANGED`, handled in `Settings::processConfig`. The server pushes `{activeEffect, working}` to all clients except the sender. That push is debounced by 2 s through a `Ticker` in `update()`.
- **HTTP**:
  - `GET /effects` returns the effect list, with an ETag set to the MD5 of the effects file.
  - `GET /effectJson` and `GET /effect?effect=<id>&state=on|off` return the current state as JSON (the `brightness` param is currently a stub).
  - Other routes: `GET /alarms`, `GET /reboot`, `POST /update`.
  - `POST /update` takes `firmware.bin`, `fs.bin`, `settings.json` or `effects.json`.
  - Static files are served from `FLASHFS`.
- WiFi provisioning uses tzapu WiFiManager. The fallback AP name and password are hardcoded in `autoConnect()`.
- ArduinoOTA also listens on port 8266.

### Alarms

[src/AlarmManager.cpp](src/AlarmManager.cpp) stores one alarm per weekday, from `alarms.json`. Each has `day`, `time` "HH:MM" and `enabled`. Starting a fixed number of minutes before the alarm time, it fades matrix brightness up to 255. Time comes from `TimeClient`, which uses NTP plus a POSIX TZ string from `connection.ntpTimezone`.

### MQTT removal (in progress)

The MQTT client (`MqttClient.*`) has been removed from the working tree. Some leftovers are intentionally still present:

- the `mqtt` block in settings
- `Settings::buildJsonMqtt`, still used by the `/effect` and `/effectJson` REST responses
- `processCommandMqtt`

The README still describes MQTT and Home Assistant support, and says alarms are not implemented. Both statements are out of date.

### Hardware specifics

- **Button:** GyverButton on GPIO 27 (ESP32). The pin can be overridden in settings; `255` means no button. The actions are:
  - single press: on/off
  - double press: next effect
  - triple press: previous effect
  - hold: brightness ramp
- **LED output:** the LED controller is platform-specific: `MyLedController32.h` (ESP32 RMT) or `MyLedController8266.h`.
- **Matrix wiring:** the `matrix.type` setting is a sum of NEO_MATRIX_* flags (README explains it). The boot-time `matrixTest()` shows the orientation.
- **SONOFF builds:** these drive the relay (GPIO12) and LED (GPIO13) from the `working` state.
