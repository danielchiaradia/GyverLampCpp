#pragma once
#include "effects/Effect.h"
#include "AmbientUtil.h"
#include <vector>

// Northern lights: folded curtains of green light with a bright, wavy lower
// edge, fading through cyan to violet above it, drifting slowly around the
// rod against a deep night blue.
class NorthernLightsEffect : public Effect
{
public:
    explicit NorthernLightsEffect(const String &id);
    void tick() override;
    void initialize(const JsonObject &json) override;
    void writeSettings(JsonObject &json) override;

private:
    ambient::CylinderNoise foldNoise;
    ambient::CylinderNoise amplitudeNoise;
    ambient::CylinderNoise edgeNoise;
    ambient::CylinderNoise rayNoise;
    uint32_t foldDrift = 0;
    uint32_t amplitudeDrift = 0;
    uint32_t edgeDrift = 0;
    uint32_t rayRise = 0;
    float rotation = 0.0f;
    std::vector<float> strength;
    std::vector<float> edge;
    uint8_t hue = 0;
};
