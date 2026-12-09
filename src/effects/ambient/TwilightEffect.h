#pragma once
#include "effects/Effect.h"
#include "AmbientUtil.h"

// A sky that cycles from dusk through a starry night to dawn, with faint
// clouds drifting around the rod, lit by the horizon. With cycle off it
// holds one moment of the cycle (stage).
class TwilightEffect : public Effect
{
public:
    explicit TwilightEffect(const String &id);
    void activate() override;
    void tick() override;
    void initialize(const JsonObject &json) override;
    void writeSettings(JsonObject &json) override;

    enum : uint8_t { kStars = 10 };

private:
    struct Star {
        uint8_t x;
        uint8_t y;
        float phase;
        float period;
    };

    void placeStar(Star &star);

    ambient::CylinderNoise cloudNoise;
    uint32_t cloudDrift = 0;
    float rotation = 0.0f;
    float cyclePhase = 0.0f;
    Star stars[kStars] = {};
    bool cycle = true;
    uint8_t stage = 20;
};
