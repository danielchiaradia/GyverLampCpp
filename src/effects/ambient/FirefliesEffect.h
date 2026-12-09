#pragma once
#include "effects/Effect.h"

// A dark summer night: soft yellow-green glows wander lazily around the rod
// and blink slowly on and off, each at its own pace.
class FirefliesEffect : public Effect
{
public:
    explicit FirefliesEffect(const String &id);
    void activate() override;
    void tick() override;
    void initialize(const JsonObject &json) override;
    void writeSettings(JsonObject &json) override;

    enum : uint8_t { kMaxFlies = 16 };

private:
    enum class Phase : uint8_t { Dark, Rising, Glowing, Fading };

    struct Fly {
        float x;
        float y;
        float vx;
        float vy;
        float timer;     // seconds left in the current phase
        float duration;  // length of the current phase
        float tintR;
        float tintG;
        uint16_t seed;
        Phase phase;
    };

    void setup();
    void nextPhase(Fly &fly);
    float intensity(const Fly &fly) const;

    Fly flies[kMaxFlies];
    uint8_t activeFlies = 0;
    float noiseTime = 0.0f;
    uint8_t flyCount = 10;
    uint32_t color = 0xC8FF30;
};
