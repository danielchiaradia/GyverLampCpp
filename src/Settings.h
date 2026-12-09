#pragma once
#include <Arduino.h>
#define ARDUINOJSON_ENABLE_PROGMEM 1
#include <ArduinoJson.h>

#if defined(ESP32)
#include <SPIFFS.h>
#define FLASHFS SPIFFS
#else
#include <LittleFS.h>
#define FLASHFS LittleFS
#endif

#define mySettings Settings::instance()

class AsyncWebSocket;
class AsyncWebSocketClient;
class Settings
{
public:
    struct EffectSettings {
        String id;
        String name;
        // Relative speed: 128 = 1x, each 42.5 steps doubles/halves (0.125x .. ~8x).
        uint8_t speed = 128;
        uint8_t scale = 100;
        uint8_t brightness = 80;
        bool enabled = true;
    };

    struct GeneralSettings {
        uint8_t activeEffect = 0;
        bool working = true;
        bool soundControl = false;
        uint32_t logInterval = 0;
        // Settings format version. Below currentConfigVersion, a migration runs after loading.
        uint8_t configVersion = 0;
        // Write changes to flash this many ms after the last change.
        uint32_t saveDelay = 10000;
    };

    struct MatrixSettings {
#if defined(SONOFF)
        uint8_t pin = 14;
#elif defined(ESP32)
        uint8_t pin = 21;
#else
        uint8_t pin = 2;
#endif
        uint8_t width = 16;
        uint8_t height = 16;
        uint8_t segments = 1;
        // NEO_MATRIX_BOTTOM + RIGHT + COLUMNS + ZIGZAG
        uint8_t type = 15;
        uint8_t maxBrightness = 80;
        uint16_t currentLimit = 1000;
        uint8_t rotation = 3;
        bool dither = true;
        // LED refresh rate in frames per second.
        uint8_t fps = 50;
    };

    struct ConenctionSettings {
        String mdns;
        String apName;
        String apPassword;
        String ntpServer;
        String ntpTimezone; // checkout for details https://github.com/nayarsystems/posix_tz_db/blob/master/zones.csv
        uint32_t ntpOffset = 10800;
        String hostname;
        String ssid;
        String bssid;
        String password;
        String login;
    };

    struct MqttSettings {
        String host;
        uint16_t port = 1883;
        String username;
        String password;
        String uniqueId;
        String name;
        String manufacturer;
        String model;
    };

    struct ButttonSettings {
        uint8_t pin = 255;
        uint8_t type = 1;
        uint8_t state = 0;
    };

    // Which files a change needs written; combine with |.
    enum SaveWhat : uint8_t {
        SaveSettings = 1,
        SaveEffects = 2,
        SaveAlarms = 4,
        SaveAll = SaveSettings | SaveEffects | SaveAlarms
    };

    // 2: effect speed changed from "frame delay in ms" to "relative speed, 128 = 1x".
    static const uint8_t currentConfigVersion = 2;

    String effectMD5;

    static Settings *instance();
    static void Initialize();

    size_t jsonSerializeSize();

    void loop();
    void reset();
    void saveLater(uint8_t what = SaveAll);
    // True while effect changes are waiting to be written; effectMD5 is stale then.
    bool effectsSavePending();
    void saveSettings();
    void saveEffects();
    void saveAlarms();

    void buildSettingsJson(JsonObject &root);
    void buildEffectsJson(JsonArray &effects);
    void buildAlarmsJson(JsonArray &alarms);
    void buildJsonMqtt(JsonObject &root);
    void writeEffectsMqtt(JsonArray &array);

    void processConfig(const String &message, uint32_t source);
    void processConfig(const String &message);
    void processCommandMqtt(const String &message);

    bool readSettings();
    bool readEffects();
    bool readAlarms();
    void migrate();

    GeneralSettings generalSettings;
    MatrixSettings matrixSettings;
    ConenctionSettings connectionSettings;
    MqttSettings mqttSettings;
    ButttonSettings buttonSettings;

    bool busy = false;

protected:
    Settings();

private:
    String calculateMD5(File &file);
};

