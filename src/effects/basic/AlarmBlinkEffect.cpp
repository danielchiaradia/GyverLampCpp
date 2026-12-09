#include "AlarmBlinkEffect.h"

namespace  {
    uint32_t color = 0;
    unsigned long passed = 0;

} // namespace

AlarmBlinkEffect::AlarmBlinkEffect(const String &id)
    : Effect(id)
{
    // A wake-up alarm blinks at a fixed rate, crisp.
    speedAware = false;
    interpolate = false;
}

void AlarmBlinkEffect::activate() {
    passed = 0;
}

void AlarmBlinkEffect::tick()
{
    if (passed > 20)  {
        passed = 0;
    }
    else if (passed > 10) {
        myMatrix->fill(CRGB::Black);
    }
    else {
        myMatrix->fill(color);
    }
    passed++;
}

void AlarmBlinkEffect::initialize(const JsonObject &json)
{
    Effect::initialize(json);
    if (json.containsKey(F("color"))) {
        const JsonVariant myColor = json[F("color")];
        if (myColor.is<uint32_t>()) {
            color = json[F("color")];
        } else if (myColor.is<JsonObject>()) {
            color = json[F("color")]["r"].as<uint8_t>() << 16 |
                      json[F("color")]["g"].as<uint8_t>() << 8 |
                      json[F("color")]["b"].as<uint8_t>();
        }
    }
}

void AlarmBlinkEffect::writeSettings(JsonObject &json)
{
    json[F("color")] = color;
}
