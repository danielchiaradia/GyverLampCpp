#pragma once
#include "MyMatrix.h"
#include "Settings.h"
#define ARDUINOJSON_ENABLE_PROGMEM 1
#include <ArduinoJson.h>

// Effect clock: virtual milliseconds that run at the active effect's speed
// factor (0.125x .. 8x of real time). Effects must use this instead of
// millis(). FastLED's beat*/beatsin*/EVERY_N_* use it too, through
// get_millisecond_timer() (built with -DUSE_GET_MILLISECOND_TIMER).
uint32_t effectMillis();

// Virtual seconds elapsed since the previous tick() of the active effect.
float effectDelta();

class Effect
{
public:
    // Stepped: tick() advances the simulation by one step. It runs at
    //   baseRate * speedFactor steps per second, independent of the LED
    //   refresh rate, and the output is interpolated between the last two steps.
    // Continuous: tick() runs once per rendered frame and draws the image as a
    //   function of effectMillis()/effectDelta(). Not interpolated.
    enum class Timing : uint8_t {
        Stepped,
        Continuous
    };

    Effect(const String &id);
    virtual ~Effect();

    virtual void activate() {}
    virtual void deactivate() {}

    virtual void initialize(const JsonObject &json);
    virtual void update(const JsonObject &json);
    virtual void writeSettings(JsonObject &json);

    virtual void tick() = 0;

    Settings::EffectSettings settings;

    Timing timing = Timing::Stepped;
    // Crossfade between the last two simulation steps (Stepped only).
    bool interpolate = true;
    // When false, the speed setting is ignored and the effect runs at 1x.
    bool speedAware = true;
    // Simulation steps per second at speed 128 (1x). Set at registration.
    float baseRate = 10.0f;
};
