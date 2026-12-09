# Plan: smooth animation and a meaningful speed slider

Status: Phases 0–3 and 5 implemented on branch `smooth-animation`. Phase 4 is deferred. Phase 6 (checking on the lamp, tuning base rates) is still open.

Deviations from the original draft:
- **LightBalls stays `Stepped`.** It blurs the previous frame every step, so running it every frame would change how long its trails are.
- **Wave's option is `mirror`, default `true`, not `waves`.** The old `speed % 2 == 0`, which was true at the old default of 100, drew a second mirrored wave. `mirror: true` keeps that look.
- **The effect clock and `get_millisecond_timer()` live in `EffectsManager.cpp`**, next to the frame loop that drives them, instead of a separate `EffectClock.cpp`.
- **Settings in place of the planned debounce:** `saveDelay` and `matrix.fps` are settings. The unused constructor argument of `Settings::Initialize()` was removed.

## 1. Goal

1. **Speed slider:** a consistent, useful control across every effect.
   - Higher always means faster.
   - The midpoint keeps each effect's current default look.
   - Each step of the slider changes speed by a similar, noticeable amount.
2. **Smooth motion:** no visible pixel steps at slow or default speeds.
   - The LEDs refresh at a fixed, steady rate.
   - Motion between simulation steps is smoothed.
   - No multi-second freezes after settings change.

Done means:

- Every registered effect is checked on the lamp at slider 0, 128 and 255.
- The serial log shows a steady output rate of about 50 frames per second.
- `esp32dev` compiles. The project targets ESP32 only, so the ESP8266 environments are not built or checked.

## 2. Root causes (summary)

| # | Cause | Where |
|---|---|---|
| A | `speed` is the delay between frames in ms. Higher means slower, and the frame rate drops. | `EffectsManager::loop()` |
| B | About 15 effects also use `speed` as a velocity, fade or parity flag, so the two meanings fight each other. | Noise family, Wave, MetaBalls, Sinusoid, Prismata, BouncingBalls, Spiral, WhiteColor, Animation |
| C | Many defaults are `s: 100`, about 10 frames per second. Effects that move whole pixels per frame visibly step. | `data/effects.json` |
| D | Each settings change rewrites all 3 JSON files and re-reads one to hash it. Flash writes block the animation. | `Settings::loop()`, `saveEffects()` |
| E | `show()` is called on every pass of `loop()` while waiting for the next frame. Each call blocks about 8 ms, which adds timing jitter. | `EffectsManager::loop()`, and `clear(true)` in `processMatrix()` while the lamp is off |
| F | If a save fails to open its file, `busy` stays `true` for good, and the button and web controls stop working. | `Settings::save*()` |

## 3. Design

### 3.1 Three clocks instead of one

```
real time ──► render loop (fixed ~50 fps) ──► FastLED.show(outLeds)
                 │
                 ├─► effect clock: effectTime += dt * speedFactor
                 │        (used by millis()-style and beat* animations)
                 │
                 └─► step accumulator: acc += dt * baseRate * speedFactor
                          while acc >= 1: tick()   (one simulation step)
                          alpha = fractional part of acc → frame interpolation
```

- **Render loop.** `EffectsManager::loop()` renders at a fixed interval, defaulting to 20 ms (50 fps). The interval comes from a new `matrix.fps` setting. Nothing is sent to the LEDs between frames.
- **Effect clock.** A virtual millisecond counter that runs at `speedFactor` × real time. Every place an effect currently reads time uses this clock instead:
  - Direct `millis()` calls in effects (about 20 places) are replaced with `effectMillis()`.
  - FastLED's `beatsin8/16`, `beat8/16`, `EVERY_N_MILLIS/SECONDS` read `GET_MILLIS`. Building with `-DUSE_GET_MILLISECOND_TIMER` redirects that to a function we provide, `get_millisecond_timer()`. I checked this hook exists in the pinned FastLED 3.4.0 (`lib8tion.h:951-968`). This makes all beat-based effects follow the speed slider without editing them.
- **Step accumulator.** Effects that simulate in discrete steps get `tick()` called `baseRate × speedFactor` times per second, however fast the LEDs refresh. Catch-up is capped at 8 steps per frame. After a stall, such as a flash write, the effect continues instead of fast-forwarding.

### 3.2 Frame interpolation (the generic fix for pixel steps)

The matrix gets two extra buffers:

- `leds`: the existing buffer. It stays the simulation buffer that effects draw into and read back from. Many effects store their state in the framebuffer itself.
- `prevLeds`: a copy of `leds` taken just before each `tick()`.
- `outLeds`: the buffer FastLED is actually bound to (`addLeds(outLeds)`).

Each render frame computes `outLeds = blend(prevLeds, leds, alpha)`. A pixel that moves one row per step now fades across two rows instead of jumping. On a 16×16 matrix this looks like continuous motion. The cost is 768 bytes per buffer (2 × 768 B extra RAM) and one 256-pixel blend per frame, well under 1 ms.

The trade-off is that the display runs at most one simulation step behind. Interpolation can be turned off per effect where crossfades look wrong (`AlarmBlink`, `Text`).

`MyMatrix::show()` is overridden to copy `leds → outLeds` before `FastLED.show()`. Code that shows directly (`matrixTest`, setup-mode fill, `clear(true)`, `fillProgress` during OTA) keeps working unchanged.

### 3.3 Two effect modes

| Mode | When `tick()` runs | Interpolated | Used for |
|---|---|---|---|
| `Stepped` (default) | At `baseRate × speedFactor` | yes | Effects that are cellular, keep state in the framebuffer, or feed back on themselves. Behaviour per step is identical to today. |
| `Continuous` | Every render frame | no | Effects whose image is a pure function of time. They read `effectMillis()`/`effectDelta()` and come out perfectly smooth. |

New members on `Effect`:

- `enum class Timing { Stepped, Continuous }`
- `Timing timing = Stepped`
- `bool interpolate = true`
- `bool speedAware = true` (set `false` for effects with a fixed rate, such as AlarmBlink)
- `float baseRate`: steps per second at speed factor 1×, passed in at registration

### 3.4 Speed mapping

```
speedFactor = 2 ^ ((s - 128) / 42.5)      s = 0 → 0.125×   s = 128 → 1×   s = 255 → ~7.9×
```

The scale is exponential, so every slider step changes perceived speed by about the same ratio, covering three octaves either side of the middle.

`baseRate` is set per effect in the registration list:

```cpp
RegisterEffect<FireEffect>(F("Fire"), 27);
```

`baseRate` is chosen so that `s = 128` matches today's *default* look, using `baseRate = 1000 / oldDefaultDelay`. Two exceptions:

- Effects whose default was `1` (the noise family, Whirl) were limited by LED output time, not by their delay. They become `Continuous` with an explicit velocity.
- Effects that never used a step rate get `baseRate = 0`.

Initial values come from `data/effects.json` today, in steps per second:

| Effect | old `s` | baseRate | Effect | old `s` | baseRate |
|---|---|---|---|---|---|
| Fire | 37 | 27 | Spiral | 29 | 34 |
| Sparkles | 121 | 8 | Fire18 | 34 | 29 |
| Colors | 112 | 9 | RainNeo | 81 | 12 |
| Snow, Matrix | 255 | 4 | Twinkles | 51 | 20 |
| Lighters | 127 | 8 | Text, AlarmBlink | 55 | 18 |
| Starfall | 80 | 12.5 | Color | 10 | 100 (static) |
| all others at 100 | 100 | 10 | Whirl | 1 | 60 (see §5) |

The many effects at the placeholder default of `100` run at 10 steps per second. With interpolation they look smooth at that rate. Some will probably look better at 1× with a higher rate. That is a by-eye tuning pass on the lamp (Phase 5) and only means editing one number.

### 3.5 Migrating saved speeds

The lamp reads `/effects.json.save`, which holds speeds in the old meaning (delay in ms). Proposal:

- Add `"version": 2` to `settings.json`.
- On boot, if the saved settings have no version or a version below 2, reset every effect's `speed` to `128` once, then save.
- Ship `data/effects.json` with `"s": 128` everywhere.

**Decided: reset.** Converting the old values was considered and rejected: it was more code, and the old values had been tuned against the broken behaviour anyway.

### 3.6 Web UI

No UI change is needed.

- The speed slider already sends 0–255. Only the meaning changes on the lamp side.
- The UI builds each effect's form from the effect JSON. Whole-number keys get a 0–255 slider, true/false keys get a switch, and keys containing `color` get a color picker. The new options therefore show up on their own.
- New options must use types that map to a sensible control. `waves` is a true/false value (a switch). `tail` and `warmth` are 0–255 whole numbers (sliders).

Optional, in the separate `led-lamp-webui` repo, not part of this plan: show speed as "1×" and mark the midpoint on the slider.

## 4. Implementation phases

Each phase compiles on its own, and each can be checked on the lamp before moving on.

### Phase 0: measurement (small, first)

- In `EffectsManager`, count rendered frames, simulation steps, the slowest frame, and time spent in `show()`.
- Print these once per `logInterval`, using the existing setting in `settings.json`.
- This gives you before/after numbers on your hardware, and makes flash-write stalls visible as the slowest frame.

### Phase 1: render engine

| File | Change |
|---|---|
| `src/MyMatrix.h/.cpp` | Allocate `outLeds` and `prevLeds`, and bind FastLED to `outLeds`. Add `snapshot()` (copies `leds → prevLeds`), `renderInterpolated(uint8_t alpha)`, and an override of `show()` that copies, then shows. |
| `src/effects/Effect.h/.cpp` | Add timing fields (§3.3) and `baseRate`. `Process()` is removed; the manager calls `tick()`. Declare `effectMillis()` / `effectDelta()`. |
| `src/EffectsManager.h/.cpp` | Replace `effectTimer` logic with the fixed-interval render loop, effect clock (`effectMillis()`, `effectDelta()`, `get_millisecond_timer()`), step accumulator and catch-up cap. Reset the accumulator and `prevLeds` in `activateEffect()`. `RegisterEffect<T>(id, baseRate)`. |
| `platformio.ini` | Add `-DUSE_GET_MILLISECOND_TIMER` to `common.build_flags` and the ESP8266 flags. |
| `src/main.cpp` | `processMatrix()`: when the lamp is off, clear and show once on the transition, not on every loop. |

After Phase 1, every effect is stepped and interpolated at its old default rate. The speed slider is still broken, but motion is already smooth at defaults. This is a good checkpoint.

### Phase 2: speed semantics

- Apply the mapping in §3.4, setting `baseRate` for every registration.
- Remove the internal uses of `speed` (§5, "speed fix" column).
- Run the migration in §3.5, and update `data/effects.json` to `s: 128` and `settings.json` to `version: 2`.
- Update README: the `s` field means relative speed, 128 = normal.

### Phase 3: Continuous conversions

Convert the time-function effects in §5 to `Continuous`, so they are recomputed every frame from `effectMillis()` and need no interpolation. The biggest visible wins are the noise family and the rainbows.

### Phase 4: sub-pixel drawing for moving dots (optional polish)

Interpolation already removes the jumps. Moving *points*, however, look best when they are drawn anti-aliased at fractional positions.

- Add `MyMatrix::drawPixelXYF(float x, float y, CRGB)`, a 2×2 weighted ("Wu") pixel.
- Use it in Lighters, TrackingLighters and MovingCube, which already track positions in 1/10-pixel units.
- Also use it in BouncingBalls, LightBalls, the MetaBalls markers, and the Double/TripleComets heads.

### Phase 5: flash-write stalls

| Change | Detail |
|---|---|
| Per-file dirty flags | Replace `saveLater()` with `saveLater(SaveWhat mask)` (Settings / Effects / Alarms). Callers pass only what changed: the working flag and active effect go to settings, effect parameters to effects, alarm changes to alarms. Keep the no-argument version marking everything, for the update/upload paths. |
| Skip unchanged writes | Serialize to a `String` first, hash it with MD5, and write only if the hash differs from the last saved hash. `effectMD5` comes from that hash, so the file no longer needs re-reading. |
| `busy` guard | Use a small RAII guard so every `return` path in the save functions clears `busy` (fixes F). |
| Debounce | Keep "N ms after the last change", and make N a setting (default 10 s, up from 5 s), so a slider drag writes once. |

The engine's catch-up cap (§3.1) means an unavoidable write shows as a short freeze, with no fast-forward burst afterwards.

### Phase 6: verification

- `pio run -e esp32dev` compiles. (ESP8266 environments are out of scope: the project is ESP32-only.)
- On the lamp, using the frame stats from Phase 0:
  1. Output is steady at about 50 fps. The slowest frame is under 30 ms, except while saving.
  2. For each effect: slider at 0, 128 and 255. Higher is faster, 128 looks like today's default, and there is no stepping at 128.
  3. Drag a slider: exactly one save about 10 s later, and only the effects file is written.
  4. Button actions, effect switching, alarm fade and OTA progress bar all still work.
- Tune `baseRate` values by eye where 1× looks wrong (a one-number edit per effect).

## 5. Effect inventory

Mode after the change. "Speed fix" lists any internal speed usage that must go.

| Effect | Mode | Speed fix / notes |
|---|---|---|
| Fire, Fire12 | Stepped | none |
| Fire18 | Stepped | `millis()` → `effectMillis()` |
| Sparkles, Snow, Matrix, Matrix2, Rain, RainNeo, Starfall, Storm | Stepped | none. These scroll the framebuffer, so interpolation does the smoothing. |
| Waterfall, WaterfallPalette, Twinkles, PulseCircles | Stepped | none |
| Lighters, TrackingLighters, MovingCube | Stepped | none. Wu pixels in Phase 4. |
| Animation | Stepped | Remove `speed != 255` freeze special case. |
| Spiral | Stepped | `dimAll(255 - speed/10)` → constant (today's default gives `253`) |
| Flock, Whirl | Stepped | `EVERY_N_*` follows the effect clock through the FastLED hook. Whirl's default was 1 ms, so it needs a by-eye `baseRate`. |
| Wave | Stepped | `waveCount = speed % 2` → new true/false JSON option `mirror` (default `true` = today's look at `s: 100`) |
| BouncingBalls | Stepped | Physics `millis()` → `effectMillis()`. `dimAll(255 - speed)` → new JSON option `tail` (default 155 = today). |
| Prismata | Stepped | `GET_MILLIS()*speed` → `GET_MILLIS()` (the clock already scales). Keep the beat multiplier at today's default (100). |
| 8 × Fractional (comets, flame, kite) | Stepped | `millis()` → `effectMillis()`. The feedback (`dimAll` + noise shift) stays per step. |
| 9 × Noise | **Continuous** | `z/x/y` advance by velocity × `effectDelta()`. `dataSmoothing` no longer depends on speed. `ihue` is time-based. |
| Vertical/Horizontal/Diagonal/TwirlRainbow, Colors | **Continuous** | `hue = effectMillis() * k`, with `k` chosen to match today's default rate |
| MetaBalls, Sinusoid | **Continuous** | Remove the `speed` multiplier, since the clock does the scaling. Sinusoid's `time_shift` modulo becomes based on `effectMillis()`. |
| LightBalls | Stepped | `millis()` → `effectMillis()`. It keeps stepping because it blurs the previous frame. |
| Color (with breath) | **Continuous** | `millis()` → `effectMillis()`, so the slider controls breathing speed |
| WhiteColor | **Continuous** (static) | Speed currently sets colour warmth. Move that to a new JSON option `warmth`, defaulting to today's value. |
| AlarmBlink | Stepped, `speedAware = false`, no interpolation | Fixed blink rate. Also fix `activate()` setting a counter to `millis()`. |
| Text | Stepped, no interpolation | The slider still controls scroll speed |
| DMX (in JSON, not registered) | n/a | Already logged as "Missing effect". Unchanged. |

## 6. Risks and open questions

1. **Interpolation look.** Crossfading may look soft on Sparkles/Twinkles at low speed. If you dislike it, turn it off per effect (one flag).
2. **`USE_GET_MILLISECOND_TIMER` is global.** Anything in FastLED using `GET_MILLIS` follows the effect clock. In 3.4.0 that is only the lib8tion timing helpers, which is the intent. I'll check for other users during Phase 1.
3. **CPU budget.** Sending to the LEDs takes about 7.7 ms per frame for 256 LEDs. At 50 fps that is about 40% of the main loop, which is already less than today's constant resending. `matrix.fps` can be lowered if heavy effects such as Sinusoid miss frames. A separate rendering task on core 0 is possible, but out of scope.
4. **ESP8266.** Out of scope: the project is ESP32-only. The code keeps its ESP8266 guards, but those environments were not built.
5. **Base rates need eyes.** I can't see the lamp. The defaults keep today's look at 1×, and finding the nicest 1× per effect is a tuning pass you do on the hardware.
6. **Decided:** reset saved speeds to 128 (§3.5).
7. **Decided:** Phase 4 is deferred until Phases 1–3 have been seen on the lamp.

## 7. Out of scope

- Moving to LittleFS or NVS on ESP32 to make flash writes faster. Worth doing later, but it changes the partition and filesystem format.
- Changes to the web UI. The slider already sends 0–255. Only the meaning changes, so no UI rebuild is needed.
- Sound effects (commented out) and clock effects (commented out).
