#pragma once
#include "effects/Effect.h"

// Classic lava lamp: wax blobs heat up in a pool at the bottom, rise slowly,
// cool at the top and sink back. Blobs merge and split through a metaball
// field with soft edges. The matrix is wrapped around a rod, so x is periodic.
class LavaLampEffect : public Effect
{
public:
    explicit LavaLampEffect(const String &id);
    void activate() override;
    void tick() override;
    void initialize(const JsonObject &json) override;
    void writeSettings(JsonObject &json) override;
};
