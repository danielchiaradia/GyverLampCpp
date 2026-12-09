#pragma once
#include "effects/Effect.h"
#include "AmbientUtil.h"

// Slowly swirling magenta and teal gas clouds, warped so they curl, with a
// few faint stars twinkling where the clouds are thin.
class NebulaEffect : public Effect
{
public:
    explicit NebulaEffect(const String &id);
    void activate() override;
    void tick() override;
    void initialize(const JsonObject &json) override;
    void writeSettings(JsonObject &json) override;

    enum : uint8_t { kMaxStars = 16 };

private:
    struct Star {
        uint8_t x;
        uint8_t y;
        float phase;   // 0..1, visible in the first half
        float period;  // seconds
    };

    void placeStar(Star &star);

    ambient::CylinderNoise warpNoise;
    ambient::CylinderNoise cloudNoise;
    uint32_t warpDrift = 0;
    uint32_t pinkDrift = 0;
    uint32_t tealDrift = 0;
    float rotation = 0.0f;
    float hueDrift = 0.0f;
    Star stars[kMaxStars] = {};
    uint8_t starCount = 8;
};
