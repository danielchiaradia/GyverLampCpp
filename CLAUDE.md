# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

Arduino/PlatformIO firmware for a 16x16 WS2812 LED matrix lamp (a C++ rewrite of AlexGyver's GyverLamp). Platform differences are handled with `#if defined(ESP32)` / `ESP8266` / `SONOFF` guards. Filesystem access goes through the `FLASHFS` macro, which is SPIFFS on ESP32 and LittleFS on ESP8266.

**Focus on ESP32 only.** The lamp is an ESP32 (`esp32dev`, the default env), so build, check and size changes only against `esp32dev`. Don't build, test or work around problems in the ESP8266 envs (`nodemcu`, `esp01s`, `sonoff-r1`, `sonoff-r1-4m`), even though they are still in `platformio.ini` and CI.

## Commands

There are no unit tests (`test/` holds only the PlatformIO placeholder) and no linter. A change is checked by compiling `esp32dev`.

- **Platform pin:** the ESP32 envs pin `espressif32@3.5.0` (Arduino core 1.0.6). FastLED 3.4.0 and `MyLedController32` need `esp_intr.h`, which later platform versions removed.
- **Library pins:** libraries are pinned to versions that work with Arduino core 1.0.6. Unpinned registry names now resolve to forks that need newer cores: `AsyncTCP` and `ESP Async WebServer` both resolve to forks, and the me-no-dev web server package is gone from the registry. The web server is pinned to me-no-dev commit `a84f169`, where regex routes need `-DASYNCWEBSERVER_REGEX`. Leaving regex out saves about 190 KB of `std::regex`/locale code, and this project uses no `^…$` routes.
- **Size:** the app slot is about 83% used. Watch the `Flash:` line in the build output.
- **Speed:** a clean build takes a few minutes (deep library dependency scan), so run it in the background.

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

- Base class: [src/effects/Effect.h](src/effects/Effect.h). Subclasses implement `tick()` and may override `activate()`/`deactivate()`/`update()`. Each effect draws into `myMatrix`, a `FastLED_NeoMatrix` subclass with XY helpers in [src/MyMatrix.h](src/MyMatrix.h). Effects never call `show()`; `EffectsManager` does.
- **Timing** (design: [docs/plans/smooth-animation.md](docs/plans/smooth-animation.md)):
  - `EffectsManager::loop()` sends frames to the LEDs at a fixed rate (`matrix.fps`, default 50).
  - `speed` is relative: 128 = 1x, ±42.5 doubles or halves it. It scales the **effect clock**. Effects must read time through `effectMillis()` / `effectDelta()`, never `millis()`. FastLED's `beat*`, `beatsin*` and `EVERY_N_*` use the effect clock too, because of `-DUSE_GET_MILLISECOND_TIMER` and `get_millisecond_timer()`.
  - A `Stepped` effect (the default) runs `tick()` as one simulation step, `baseRate × speed factor` times per second. The output is crossfaded between the last two steps (`interpolate`).
  - A `Continuous` effect runs `tick()` once per frame and draws the image as a function of the effect clock.
  - Don't use `speed` for anything else inside an effect.
- **Buffers:** `MyMatrix` has three. `getLeds()` is the simulation buffer, which effects draw into and read back. There is also a snapshot taken before each step, and the output buffer FastLED is bound to. Clear and fill through `MyMatrix`, never `FastLED.clear()`.
- **Adding an effect takes two places:**
  - In [src/EffectsManager.cpp](src/EffectsManager.cpp), add the `#include` and `RegisterEffect<T>(F("Id"), baseRate)`.
  - In [data/effects.json](data/effects.json), add an entry whose `"i"` matches that Id.
- The effect list, its order, and which effects are enabled all come from `effects.json`:
  - An effect that is registered but missing from the saved JSON (new firmware, old `.save` file) is appended at the end with its constructor defaults by `appendMissingEffects()`, and the list is saved. Set the effect's default name, scale and brightness in its constructor for this case.
  - A JSON entry with no registered effect is skipped with "Missing effect".
  - Only when `effects.json` is missing entirely are all registered effects used, in `std::map` order.
- Effect JSON keys are short: `i` id, `n` name, `e` enabled, `s` speed (128 = 1x), `l` scale, `b` brightness. Extra keys from `writeSettings()` appear in the web UI automatically: whole numbers as 0–255 sliders, booleans as switches, keys containing `color` as colour pickers. `Effect::update()` also accepts long names (`name`, `speed`, `scale`, `brightness`).
- Removing an effect from the build means commenting out both its include and its `RegisterEffect` line.

### Settings persistence

[src/Settings.cpp](src/Settings.cpp) reads three files: `/settings.json`, `/effects.json` and `/alarms.json`.

- The files flashed from `data/` are **factory defaults**. On first boot each is copied to `<name>.json.save`, and from then on reads and writes go only to the `.save` copy. Because of this, uploading a new fs image does not change runtime state while `.save` files exist.
- Runtime changes call `mySettings->saveLater(Settings::SaveSettings | SaveEffects | SaveAlarms)`, naming the files that changed. `Settings::loop()` writes them `saveDelay` ms (default 10 s) after the last change, and skips a file whose content hash is unchanged.
- `settings.json` has a `version`. `Settings::migrate()` runs after loading and upgrades older saved files. Version 2 reset all effect speeds to 128 when speed changed meaning.
- While a save is running, `busy` is set:
  - `processConfig` queues incoming messages into `pendingConfig`.
  - Button handling ignores input.
- `serializeSize` (512*32) caps the ArduinoJson document used for effects. Adding many effects can overflow it.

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
