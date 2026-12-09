#pragma once
#include "effects/Effect.h"
#include "AmbientUtil.h"

// A bed of glowing coals at the bottom whose hot patches breathe slowly,
// a faint warm haze above it, and the odd soft spark drifting up. No flames.
class EmbersEffect : public Effect
{
public:
    explicit EmbersEffect(const String &id);
    void activate() override;
    void tick() override;
    void initialize(const JsonObject &json) override;
    void writeSettings(JsonObject &json) override;

    enum : uint8_t { kMaxSparks = 8 };

private:
    struct Spark {
        float x;
        float y;
        float vx;
        float vy;
        float age;
        float life;
        uint16_t seed;
        bool alive;
    };

    void spawnSpark(float bedTop);

    ambient::CylinderNoise coarse;
    ambient::CylinderNoise fine;
    ambient::CylinderNoise edge;
    uint32_t coarseDrift = 0;
    uint32_t fineDrift = 0;
    uint32_t edgeDrift = 0;
    float spawnAccumulator = 0.0f;
    float wobbleTime = 0.0f;
    Spark sparks[kMaxSparks] = {};
    uint8_t sparkRate = 60;
};
