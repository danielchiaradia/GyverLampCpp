#pragma once
#include <Arduino.h>
#define ARDUINOJSON_ENABLE_PROGMEM 1
#include <ArduinoJson.h>

#define effectsManager EffectsManager::instance()

class Effect;
class EffectsManager
{
public:
    static EffectsManager *instance();
    static void Initialize();

    // Renders one frame when the next one is due (fixed rate, matrix.fps).
    void loop();
    // Restarts frame pacing, for example after the lamp was off.
    void resetTiming();
    // Prints frame statistics since the previous call.
    void logStats();

    void processEffectSettings(const JsonObject &json);
    void processAllEffects();
    // Appends registered effects that the saved list doesn't contain (new
    // firmware, old effects file). Returns how many were added.
    uint8_t appendMissingEffects();

    void next();
    void previous();
    void changeEffectByName(const String &name);
    void changeEffectById(const String &id);
    void activateEffect(uint8_t index);

    void updateCurrentSettings(const JsonObject &json);
    void updateSettingsById(const String &id, const JsonObject &json);

    uint8_t count();

    Effect *activeEffect();
    uint8_t activeEffectIndex();

    std::vector<Effect*> effects = {};

protected:
    EffectsManager();
};

