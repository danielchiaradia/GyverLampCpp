#pragma once
#include "effects/Effect.h"

// Soft colour bands spiral around the rod and turn slowly, so they seem to
// climb forever. The band angle breathes and the colours drift.
class HelixEffect : public Effect
{
public:
    explicit HelixEffect(const String &id);
    void tick() override;
    void initialize(const JsonObject &json) override;
    void writeSettings(JsonObject &json) override;

private:
    float rotation = 0.0f;  // turns
    float breath = 0.0f;    // 0..1
    float hue = 0.0f;       // 0..256
    uint8_t bands = 2;
    uint8_t saturation = 170;
};
