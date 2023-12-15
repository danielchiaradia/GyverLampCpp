#pragma once
#include <effects/Effect.h>

class AlarmBlinkEffect : public Effect
{
public:
    explicit AlarmBlinkEffect(const String &id);
    void tick() override;
    void activate() override;
    void initialize(const JsonObject &json) override;
    void writeSettings(JsonObject &json) override;
};

