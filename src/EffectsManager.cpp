#include "EffectsManager.h"
#include "Settings.h"
#include "LampWebServer.h"

#include "effects/basic/SparklesEffect.h"
#include "effects/basic/FireEffect.h"
#include "effects/basic/MatrixEffect.h"
#include "effects/basic/VerticalRainbowEffect.h"
#include "effects/basic/HorizontalRainbowEffect.h"
#include "effects/basic/ColorEffect.h"
#include "effects/basic/ColorsEffect.h"
#include "effects/basic/SnowEffect.h"
#include "effects/basic/LightersEffect.h"
// #include "effects/basic/ClockEffect.h"
// #include "effects/basic/ClockHorizontal1Effect.h"
// #include "effects/basic/ClockHorizontal2Effect.h"
// #include "effects/basic/ClockHorizontal3Effect.h"
#include "effects/basic/StarfallEffect.h"
#include "effects/basic/DiagonalRainbowEffect.h"

#include "effects/noise/MadnessNoiseEffect.h"
#include "effects/noise/CloudNoiseEffect.h"
#include "effects/noise/LavaNoiseEffect.h"
#include "effects/noise/PlasmaNoiseEffect.h"
#include "effects/noise/RainbowNoiseEffect.h"
#include "effects/noise/RainbowStripeNoiseEffect.h"
#include "effects/noise/ZebraNoiseEffect.h"
#include "effects/noise/ForestNoiseEffect.h"
#include "effects/noise/OceanNoiseEffect.h"

#include "effects/sound/SoundEffect.h"
#include "effects/sound/SoundStereoEffect.h"

#include "effects/basic/WaterfallEffect.h"
#include "effects/basic/TwirlRainbowEffect.h"
#include "effects/basic/PulseCirclesEffect.h"
#include "effects/basic/AnimationEffect.h"
#include "effects/basic/StormEffect.h"
#include "effects/basic/Matrix2Effect.h"
#include "effects/basic/TrackingLightersEffect.h"
#include "effects/basic/LightBallsEffect.h"
#include "effects/basic/MovingCubeEffect.h"
#include "effects/basic/WhiteColorEffect.h"

#include "effects/fractional/PulsingCometEffect.h"
#include "effects/fractional/DoubleCometsEffect.h"
#include "effects/fractional/TripleCometsEffect.h"
#include "effects/fractional/RainbowCometEffect.h"
#include "effects/fractional/ColorCometEffect.h"
#include "effects/fractional/MovingFlameEffect.h"
#include "effects/fractional/FractorialFireEffect.h"
#include "effects/fractional/RainbowKiteEffect.h"

#include "effects/basic/BouncingBallsEffect.h"
#include "effects/basic/SpiralEffect.h"
#include "effects/basic/MetaBallsEffect.h"
#include "effects/basic/LavaLampEffect.h"
#include "effects/ambient/NorthernLightsEffect.h"
#include "effects/ambient/NebulaEffect.h"
#include "effects/ambient/FirefliesEffect.h"
#include "effects/ambient/TwilightEffect.h"
#include "effects/ambient/HelixEffect.h"
#include "effects/ambient/EmbersEffect.h"
#include "effects/basic/SinusoidEffect.h"
#include "effects/basic/WaterfallPaletteEffect.h"
#include "effects/basic/RainEffect.h"
#include "effects/basic/PrismataEffect.h"

#include "effects/aurora/FlockEffect.h"
#include "effects/aurora/WhirlEffect.h"
#include "effects/aurora/WaveEffect.h"

#include "effects/basic/Fire12Effect.h"
#include "effects/basic/Fire18Effect.h"
#include "effects/basic/RainNeoEffect.h"
#include "effects/basic/TwinklesEffect.h"

#include "effects/basic/ScrollingTextEffect.h"
#include "effects/basic/AlarmBlinkEffect.h"

#include <algorithm>
#include <map>

namespace  {

EffectsManager *object = nullptr;

std::map<String, Effect*> effectsMap;

uint8_t activeIndex = 0;

// --- Frame timing ---
// Most real time one frame may account for. After a stall (for example a flash
// write) the animation simply continues instead of fast-forwarding.
const uint32_t maxFrameDeltaMicros = 100000;
// Most simulation steps run in one frame. Steps above that are dropped.
const uint8_t maxStepsPerFrame = 8;

bool timingReset = true;
uint32_t lastFrameMicros = 0;
// Effect clock in virtual microseconds. Runs at the active effect's speed
// factor and never goes backwards, also across effect switches.
uint64_t virtualMicros = 0;
uint64_t lastTickVirtualMicros = 0;
float lastTickDelta = 0.0f;
// Simulation steps owed to a Stepped effect. Its fractional part is the
// interpolation position between the last two steps.
float stepAccumulator = 0.0f;

// --- Statistics, printed by logStats() ---
uint32_t statSince = 0;
uint32_t statFrames = 0;
uint32_t statSteps = 0;
uint32_t statMaxGapMicros = 0;
uint32_t statMaxWorkMicros = 0;
uint64_t statShowMicros = 0;

float speedFactor(const Effect *effect)
{
    if (!effect->speedAware) {
        return 1.0f;
    }
    // 128 = 1x; every 42.5 doubles or halves: 0 = 0.125x, 255 = ~7.9x.
    return powf(2.0f, (static_cast<int>(effect->settings.speed) - 128) / 42.5f);
}

void runTick(Effect *effect)
{
    lastTickDelta = (virtualMicros - lastTickVirtualMicros) / 1000000.0f;
    lastTickVirtualMicros = virtualMicros;
    effect->tick();
    ++statSteps;
}

} // namespace

uint32_t effectMillis()
{
    return static_cast<uint32_t>(virtualMicros / 1000);
}

float effectDelta()
{
    return lastTickDelta;
}

// FastLED reads time through this when built with -DUSE_GET_MILLISECOND_TIMER,
// so beat*, beatsin* and EVERY_N_* follow the effect clock.
uint32_t get_millisecond_timer()
{
    return effectMillis();
}

EffectsManager *EffectsManager::instance()
{
    return object;
}

void EffectsManager::Initialize()
{
    if (object) {
        return;
    }

    Serial.println(F("Initializing EffectsManager"));
    object = new EffectsManager();
}

void EffectsManager::processEffectSettings(const JsonObject &json)
{
    const String effectId = json[F("i")].as<String>();

    if (effectsMap.count(effectId) <= 0) {
        Serial.print(F("Missing effect: "));
        Serial.println(effectId);
        return;
    }

    Effect *effect = effectsMap[effectId];
    effects.push_back(effect);
    effect->initialize(json);
}

void EffectsManager::processAllEffects()
{
    for (auto effectPair : effectsMap) {
        effects.push_back(effectPair.second);
    }
}

uint8_t EffectsManager::appendMissingEffects()
{
    uint8_t added = 0;
    for (auto effectPair : effectsMap) {
        if (std::find(effects.begin(), effects.end(), effectPair.second) != effects.end()) {
            continue;
        }
        effects.push_back(effectPair.second);
        Serial.print(F("Added new effect: "));
        Serial.println(effectPair.first);
        ++added;
    }
    return added;
}

void EffectsManager::loop()
{
    Effect *effect = activeEffect();
    if (!effect) {
        return;
    }

    const uint32_t now = micros();
    const uint32_t frameInterval = 1000000UL / mySettings->matrixSettings.fps;

    if (timingReset) {
        timingReset = false;
        lastFrameMicros = now - frameInterval;
        lastTickVirtualMicros = virtualMicros;
        // Run the first step right away.
        stepAccumulator = 1.0f;
        myMatrix->snapshot();
    }

    const uint32_t gap = now - lastFrameMicros;
    if (gap < frameInterval) {
        return;
    }
    // Keep a steady cadence, but resynchronize after falling far behind.
    lastFrameMicros = (gap > 2 * frameInterval) ? now : lastFrameMicros + frameInterval;

    const uint32_t dt = min(gap, maxFrameDeltaMicros);
    const float factor = speedFactor(effect);
    virtualMicros += static_cast<uint64_t>(dt * factor);

    uint32_t showStart = 0;
    if (effect->timing == Effect::Timing::Continuous) {
        runTick(effect);
        showStart = micros();
        myMatrix->show();
    } else {
        stepAccumulator += dt / 1000000.0f * effect->baseRate * factor;
        uint8_t steps = 0;
        while (stepAccumulator >= 1.0f && steps < maxStepsPerFrame) {
            myMatrix->snapshot();
            runTick(effect);
            stepAccumulator -= 1.0f;
            ++steps;
        }
        if (stepAccumulator >= 1.0f) {
            stepAccumulator -= floorf(stepAccumulator);
        }

        showStart = micros();
        if (effect->interpolate) {
            myMatrix->showInterpolated(static_cast<uint8_t>(stepAccumulator * 255.0f));
        } else {
            myMatrix->show();
        }
    }

    const uint32_t end = micros();
    ++statFrames;
    statShowMicros += end - showStart;
    statMaxGapMicros = max(statMaxGapMicros, gap);
    statMaxWorkMicros = max(statMaxWorkMicros, end - now);
}

void EffectsManager::resetTiming()
{
    timingReset = true;
}

void EffectsManager::logStats()
{
    const uint32_t elapsed = millis() - statSince;
    if (elapsed == 0 || statFrames == 0) {
        return;
    }

    const Effect *effect = activeEffect();
    Serial.printf_P(PSTR("[fx] %s speed %u: %u.%u fps, %u.%u steps/s, show avg %u us, max frame %u us, max gap %u us\n"),
                    effect ? effect->settings.id.c_str() : "-",
                    effect ? effect->settings.speed : 0,
                    statFrames * 1000 / elapsed, (statFrames * 10000 / elapsed) % 10,
                    statSteps * 1000 / elapsed, (statSteps * 10000 / elapsed) % 10,
                    static_cast<uint32_t>(statShowMicros / statFrames),
                    statMaxWorkMicros,
                    statMaxGapMicros);

    statSince = millis();
    statFrames = 0;
    statSteps = 0;
    statShowMicros = 0;
    statMaxGapMicros = 0;
    statMaxWorkMicros = 0;
}

void EffectsManager::next()
{
    myMatrix->clear();
    uint8_t aIndex = activeIndex;

    do {
        if (aIndex == effects.size() - 1) {
            aIndex = 0;
        } else {
            ++aIndex;
        }
    }
    while (!effects[aIndex]->settings.enabled);

    activateEffect(aIndex);
}

void EffectsManager::previous()
{
    myMatrix->clear();
    uint8_t aIndex = activeIndex;

    do {
        if (aIndex == 0) {
            aIndex = static_cast<uint8_t>(effects.size() - 1);
        } else {
            --aIndex;
        }
    }
    while (!effects[aIndex]->settings.enabled);
    
    activateEffect(aIndex);
}

void EffectsManager::changeEffectByName(const String &name)
{
    for (size_t index = 0; index < effects.size(); index++) {
        Effect *effect = effects[index];
        if (effect->settings.name == name) {
            activateEffect(index);
            break;
        }
    }
}

void EffectsManager::changeEffectById(const String &id)
{
    for (size_t index = 0; index < effects.size(); index++) {
        Effect *effect = effects[index];
        if (effect->settings.id == id) {
            activateEffect(index);
            break;
        }
    }
}

void EffectsManager::activateEffect(uint8_t index)
{
    if (index >= effects.size()) {
        index = 0;
    }
    myMatrix->clear();
    activeEffect()->deactivate();
    if (activeIndex != index) {
        activeIndex = index;
    }
    Effect *effect = effects[index];
    myMatrix->setBrightness(effect->settings.brightness);
    Serial.printf_P(PSTR("Activating effect[%u]: %s\n"), index, effect->settings.name.c_str());
    effect->activate();
    timingReset = true;
    lampWebServer->update();
    mySettings->saveLater(Settings::SaveSettings);
}

void EffectsManager::updateCurrentSettings(const JsonObject &json)
{
    activeEffect()->initialize(json);
    myMatrix->setBrightness(activeEffect()->settings.brightness);
    mySettings->saveLater(Settings::SaveEffects);
}

void EffectsManager::updateSettingsById(const String &id, const JsonObject &json)
{
    for (size_t index = 0; index < effects.size(); index++) {
        Effect *effect = effects[index];
        if (effect->settings.id == id) {
            if (effect != effects[activeIndex]) {
                activateEffect(index);
            }
            effect->initialize(json);
            break;
        }
    }
    myMatrix->setBrightness(activeEffect()->settings.brightness);
    mySettings->saveLater(Settings::SaveEffects);
}

uint8_t EffectsManager::count()
{
    return static_cast<uint8_t>(effects.size());
}

Effect *EffectsManager::activeEffect()
{
    if (effects.size() > activeIndex) {
        return effects[activeIndex];
    }

    return nullptr;
}

uint8_t EffectsManager::activeEffectIndex()
{
    return activeIndex;
}

// baseRate: simulation steps per second at speed 128 (1x), for Stepped
// effects. Chosen so that 1x matches the look of the old default frame delay
// (baseRate = 1000 / old delay in ms). Continuous effects ignore it.
template <typename T>
void RegisterEffect(const String &id, float baseRate = 10.0f)
{
    Effect *effect = new T(id);
    effect->baseRate = baseRate;
    effectsMap[id] = effect;
}

EffectsManager::EffectsManager()
{
    randomSeed(micros());

    RegisterEffect<SparklesEffect>(F("Sparkles"), 8);
    RegisterEffect<FireEffect>(F("Fire"), 27);
    RegisterEffect<VerticalRainbowEffect>(F("VerticalRainbow"));
    RegisterEffect<HorizontalRainbowEffect>(F("HorizontalRainbow"));
    RegisterEffect<ColorsEffect>(F("Colors"));
    RegisterEffect<MadnessNoiseEffect>(F("MadnessNoise"));
    RegisterEffect<CloudNoiseEffect>(F("CloudNoise"));
    RegisterEffect<LavaNoiseEffect>(F("LavaNoise"));
    RegisterEffect<PlasmaNoiseEffect>(F("PlasmaNoise"));
    RegisterEffect<RainbowNoiseEffect>(F("RainbowNoise"));
    RegisterEffect<RainbowStripeNoiseEffect>(F("RainbowStripeNoise"));
    RegisterEffect<ZebraNoiseEffect>(F("ZebraNoise"));
    RegisterEffect<ForestNoiseEffect>(F("ForestNoise"));
    RegisterEffect<OceanNoiseEffect>(F("OceanNoise"));
    RegisterEffect<ColorEffect>(F("Color"));
    RegisterEffect<SnowEffect>(F("Snow"), 4);
    RegisterEffect<MatrixEffect>(F("Matrix"), 4);
    RegisterEffect<LightersEffect>(F("Lighters"), 8);
    // RegisterEffect<ClockEffect>(F("Clock"), 4);
    // RegisterEffect<ClockHorizontal1Effect>(F("ClockHorizontal1"), 4);
    // RegisterEffect<ClockHorizontal2Effect>(F("ClockHorizontal2"), 4);
    // RegisterEffect<ClockHorizontal3Effect>(F("ClockHorizontal3"), 4);
    RegisterEffect<StarfallEffect>(F("Starfall"), 12.5f);
    RegisterEffect<DiagonalRainbowEffect>(F("DiagonalRainbow"));
    RegisterEffect<WaterfallEffect>(F("Waterfall"), 10);
    RegisterEffect<TwirlRainbowEffect>(F("TwirlRainbow"));
    RegisterEffect<PulseCirclesEffect>(F("PulseCircles"), 10);
    RegisterEffect<AnimationEffect>(F("Animation"), 10);
    RegisterEffect<StormEffect>(F("Storm"), 10);
    RegisterEffect<Matrix2Effect>(F("Matrix2"), 10);
    RegisterEffect<TrackingLightersEffect>(F("TrackingLighters"), 10);
    RegisterEffect<LightBallsEffect>(F("LightBalls"), 10);
    RegisterEffect<MovingCubeEffect>(F("MovingCube"), 10);
    RegisterEffect<WhiteColorEffect>(F("WhiteColor"));
    RegisterEffect<PulsingCometEffect>(F("PulsingComet"), 10);
    RegisterEffect<DoubleCometsEffect>(F("DoubleComets"), 10);
    RegisterEffect<TripleCometsEffect>(F("TripleComets"), 10);
    RegisterEffect<RainbowCometEffect>(F("RainbowComet"), 10);
    RegisterEffect<ColorCometEffect>(F("ColorComet"), 10);
    RegisterEffect<MovingFlameEffect>(F("MovingFlame"), 10);
    RegisterEffect<FractorialFireEffect>(F("FractorialFire"), 10);
    RegisterEffect<RainbowKiteEffect>(F("RainbowKite"), 10);
    RegisterEffect<BouncingBallsEffect>(F("BouncingBalls"), 10);
    RegisterEffect<SpiralEffect>(F("Spiral"), 34);
    RegisterEffect<MetaBallsEffect>(F("MetaBalls"));
    RegisterEffect<LavaLampEffect>(F("LavaLamp"));
    RegisterEffect<NorthernLightsEffect>(F("NorthernLights"));
    RegisterEffect<NebulaEffect>(F("Nebula"));
    RegisterEffect<FirefliesEffect>(F("Fireflies"));
    RegisterEffect<TwilightEffect>(F("Twilight"));
    RegisterEffect<HelixEffect>(F("Helix"));
    RegisterEffect<EmbersEffect>(F("Embers"));
    RegisterEffect<SinusoidEffect>(F("Sinusoid"));
    RegisterEffect<WaterfallPaletteEffect>(F("WaterfallPalette"), 10);
    RegisterEffect<RainEffect>(F("Rain"), 10);
    RegisterEffect<PrismataEffect>(F("Prismata"), 10);
    RegisterEffect<FlockEffect>(F("Flock"), 10);
    RegisterEffect<WhirlEffect>(F("Whirl"), 100);
    RegisterEffect<WaveEffect>(F("Wave"), 10);
    RegisterEffect<Fire12Effect>(F("Fire12"), 10);
    RegisterEffect<Fire18Effect>(F("Fire18"), 29);
    RegisterEffect<RainNeoEffect>(F("RainNeo"), 12);
    RegisterEffect<TwinklesEffect>(F("Twinkles"), 20);
//    RegisterEffect<SoundEffect>(F("Sound"), 10);
//    RegisterEffect<SoundStereoEffect>(F("Stereo"), 10);
    RegisterEffect<ScrollingTextEffect>(F("Text"), 18);
    RegisterEffect<AlarmBlinkEffect>(F("AlarmBlink"), 18);
}
