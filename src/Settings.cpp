#include "Settings.h"
#include "EffectsManager.h"
#include "AlarmManager.h"
#include "MyMatrix.h"
#include "LocalDNS.h"
#include "LampWebServer.h"

#include <ESPAsyncWebServer.h>


#include "effects/Effect.h"

#include<MD5Builder.h>

namespace {

const size_t serializeSize = 512 * 32;

Settings *object = nullptr;

// Settings::SaveWhat bits of the files that have unsaved changes.
uint8_t pendingSave = 0;
uint32_t settingsSaveTimer = 0;

// MD5 of the content last written to each file, to skip unchanged writes.
String lastSettingsHash;
String lastEffectsHash;
String lastAlarmsHash;

// Print sink that hashes whatever is written to it, so a JSON document can be
// hashed without serializing it into a buffer first.
class Md5Print : public Print
{
public:
    Md5Print() { builder.begin(); }

    size_t write(uint8_t c) override
    {
        builder.add(&c, 1);
        return 1;
    }

    size_t write(const uint8_t *buffer, size_t size) override
    {
        builder.add(const_cast<uint8_t *>(buffer), size);
        return size;
    }

    String result()
    {
        builder.calculate();
        return builder.toString();
    }

private:
    MD5Builder builder;
};

// Sets Settings::busy for its lifetime, so every return path clears it.
class BusyGuard
{
public:
    BusyGuard() { mySettings->busy = true; }
    ~BusyGuard() { mySettings->busy = false; }
};

const char* settingsFileName PROGMEM = "/settings.json";
const char* effectsFileName PROGMEM = "/effects.json";
const char* alarmsFileName PROGMEM = "/alarms.json";

const char* settingsFileNameSave PROGMEM = "/settings.json.save";
const char* effectsFileNameSave PROGMEM = "/effects.json.save";
const char* alarmsFileNameSave PROGMEM = "/alarms.json.save";

std::vector<String> pendingConfig;
std::vector<String> pendingCommand;

String GetUniqueID()
{
#if defined(ESP32)
  return String((uint32_t)ESP.getEfuseMac(), HEX);
#else
  return String((uint32_t)ESP.getChipId(), HEX);
#endif
}

bool copyFile(String fileFrom, String fileTo)
{
    mySettings->busy = true;
    Serial.printf_P(PSTR("Copying file from %s to %s\n"), fileFrom.c_str(), fileTo.c_str());

    File source = FLASHFS.open(fileFrom, "r");
    if (!source) {
        Serial.print(F("FLASHFS Error reading file: "));
        Serial.println(fileFrom);
        mySettings->busy = false;
        return false;
    }

    if (FLASHFS.exists(fileTo)) {
        FLASHFS.remove(fileTo);
    }

    File dest = FLASHFS.open(fileTo, "w");
    if (!dest) {
        Serial.print(F("FLASHFS Error opening file: "));
        Serial.println(fileTo);
        source.close();
        mySettings->busy = false;
        return false;
    }

    size_t blockSize = 64;
    uint8_t buf[blockSize];
    while (size_t n = source.read(buf, blockSize)) {
        if (dest.write(buf, n) == 0) {
            Serial.print(F("FLASHFS Error writing to file: "));
            Serial.println(fileTo);
            source.close();
            dest.close();
            FLASHFS.remove(fileTo);
            mySettings->busy = false;
            return false;
        }
    }

    dest.close();
    source.close();

    mySettings->busy = false;
    return true;
}

void restoreSettingsAndReboot()
{
    Serial.println(F("Restoring settings json save and rebooting"));
    copyFile(settingsFileName, settingsFileNameSave);
    ESP.restart();
    delay(5000);
}

void restoreAlarmsAndReboot()
{
    Serial.println(F("Restoring alarms json save and rebooting"));
    copyFile(alarmsFileName, alarmsFileNameSave);
    ESP.restart();
    delay(5000);
}

void restoreEffectsAndReboot()
{
    Serial.println(F("Restoring effects json save and rebooting"));
    copyFile(effectsFileName, effectsFileNameSave);
    ESP.restart();
    delay(5000);
}

} // namespace

Settings *Settings::instance()
{
    return object;
}

void Settings::Initialize()
{
    if (object) {
        return;
    }

    Serial.println(F("Initializing Settings"));
    object = new Settings();
}

size_t Settings::jsonSerializeSize()
{
    return serializeSize;
}

void Settings::loop()
{
    if (pendingSave && (millis() - settingsSaveTimer) > generalSettings.saveDelay) {
        const uint8_t what = pendingSave;
        pendingSave = 0;
        settingsSaveTimer = millis();
        if (what & SaveSettings) {
            saveSettings();
        }
        if (what & SaveEffects) {
            saveEffects();
        }
        if (what & SaveAlarms) {
            saveAlarms();
        }

        if (pendingConfig.size()) {
            for (const String &config : pendingConfig) {
                processConfig(config);
            }
            pendingConfig.clear();
        }

        if (pendingCommand.size()) {
            for (const String &command : pendingCommand) {
                processCommandMqtt(command);
            }
            pendingCommand.clear();
        }
    }
}

bool Settings::effectsSavePending()
{
    return pendingSave & SaveEffects;
}

void Settings::saveLater(uint8_t what)
{
    pendingSave |= what;
    settingsSaveTimer = millis();
}

namespace {

// Writes json to path unless it is identical to what was last written there.
// Returns false only when writing failed.
bool writeJsonIfChanged(const char *path, const JsonDocument &json, String &lastHash)
{
    Md5Print md5;
    serializeJson(json, md5);
    const String hash = md5.result();
    if (hash == lastHash) {
        Serial.println(F("unchanged, skipped"));
        return true;
    }

    File file = FLASHFS.open(path, "w");
    if (!file) {
        Serial.println(F("error opening file!"));
        return false;
    }
    const size_t written = serializeJson(json, file);
    file.close();
    if (written == 0) {
        Serial.println(F("failed to serialize!"));
        return false;
    }

    lastHash = hash;
    Serial.println(F("done"));
    return true;
}

} // namespace

void Settings::saveSettings()
{
    BusyGuard guard;
    Serial.print(F("Saving settings... "));

    DynamicJsonDocument json(serializeSize);
    JsonObject root = json.to<JsonObject>();
    buildSettingsJson(root);

    if (!writeJsonIfChanged(settingsFileNameSave, json, lastSettingsHash)) {
        saveLater(SaveSettings);
    }
}

void Settings::saveEffects()
{
    BusyGuard guard;
    Serial.print(F("Saving effects... "));

    DynamicJsonDocument json(serializeSize);
    JsonArray root = json.to<JsonArray>();
    buildEffectsJson(root);

    if (writeJsonIfChanged(effectsFileNameSave, json, lastEffectsHash)) {
        effectMD5 = lastEffectsHash;
    } else {
        saveLater(SaveEffects);
    }
}

void Settings::saveAlarms()
{
    BusyGuard guard;
    Serial.print(F("Saving alarms... "));

    DynamicJsonDocument json(1024);
    JsonArray root = json.to<JsonArray>();
    alarmManager->buildAlarmJson(root);

    if (!writeJsonIfChanged(alarmsFileNameSave, json, lastAlarmsHash)) {
        saveLater(SaveAlarms);
    }
}

void Settings::writeEffectsMqtt(JsonArray &array)
{
    for (Effect *effect : effectsManager->effects) {
        array.add(effect->settings.name);
    }
}

void Settings::processConfig(const String &message)
{
    processConfig(message, UINT32_MAX);
}

void Settings::processConfig(const String &message, uint32_t source)
{
    if (busy) {
        Serial.println(F("\nSaving in progress! Delaying operation.\n"));
        pendingConfig.push_back(message);
        lampWebServer->update();
        return;
    }

    Serial.print(F("<< "));
    Serial.println(message);

    {
        DynamicJsonDocument doc(1024);
        if (DeserializationError err = deserializeJson(doc, message)) {
            Serial.println(err.c_str());
            Serial.print(F("[processConfig] Error parsing json: "));
            return;
        }

        const String event = doc[F("event")];
        if (event == F("WORKING")) {
            const bool working = doc[F("data")];
            Serial.printf_P(PSTR("working: %s\n"), working ? PSTR("true") : PSTR("false"));
            mySettings->generalSettings.working = working;
            source = INT_MAX;
        } else if (event == F("ACTIVE_EFFECT")) {
            const int index = doc[F("data")];
            effectsManager->activateEffect(static_cast<uint8_t>(index));
            return;
        } else if (event == F("EFFECTS_CHANGED")) {
            const JsonObject effect = doc[F("data")];
            const String id = effect[F("i")];
            if (id == effectsManager->activeEffect()->settings.id) {
                effectsManager->updateCurrentSettings(effect);
            } else {
                effectsManager->updateSettingsById(id, effect);
            }
            saveLater(SaveEffects);
        } else if (event == F("ALARMS_CHANGED")) {
            JsonArray jsonData = doc[F("data")].as<JsonArray>();
            alarmManager->processAlarmSettings(jsonData);
            saveLater(SaveAlarms);
        }
    }

    lampWebServer->update(source);
}

void Settings::processCommandMqtt(const String &message)
{
    if (busy) {
        Serial.println(F("\nSaving in progress! Delaying operation.\n"));
        pendingCommand.push_back(message);
        return;
    }

    Serial.println(message);
    Serial.println();

    {
        DynamicJsonDocument doc(1024);
        if (DeserializationError err = deserializeJson(doc, message)) {
            Serial.print(F("[processCommandMqtt] Error parsing json: "));
            Serial.println(err.c_str());
        }
        JsonObject json = doc.as<JsonObject>();

        if (json.containsKey(F("state"))) {
            const String state = json[F("state")];
            mySettings->generalSettings.working = state == F("ON");

            if (json.containsKey(F("effect"))) {
                const String effect = json[F("effect")];
                effectsManager->changeEffectByName(effect);
            }
            if (json.containsKey(F("color"))) {
                effectsManager->changeEffectById(F("Color"));
            }
        }
        effectsManager->updateCurrentSettings(json);
        saveLater();
    }

    lampWebServer->update();
}

void Settings::migrate()
{
    if (generalSettings.configVersion >= currentConfigVersion) {
        return;
    }

    Serial.printf_P(PSTR("Migrating settings from version %u to %u\n"),
                    generalSettings.configVersion, currentConfigVersion);

    if (generalSettings.configVersion < 2) {
        // Speed used to be a frame delay in ms. Its new meaning is a relative
        // speed, so old values are meaningless: reset to 1x.
        for (Effect *effect : effectsManager->effects) {
            effect->settings.speed = 128;
        }
    }

    generalSettings.configVersion = currentConfigVersion;
    saveLater(SaveSettings | SaveEffects);
}

bool Settings::readSettings()
{
    bool settingsExists = FLASHFS.exists(settingsFileName);
    Serial.printf_P(PSTR("FLASHFS Settings file exists: %s\n"), settingsExists ? PSTR("true") : PSTR("false"));
    if (!settingsExists) {
        saveSettings();
        copyFile(settingsFileNameSave, settingsFileName);
        return false;
    }

    bool settingsSaveExists = FLASHFS.exists(settingsFileNameSave);
    Serial.printf_P(PSTR("FLASHFS Settings save file exists: %s\n"), settingsSaveExists ? PSTR("true") : PSTR("false"));
    if (!settingsSaveExists) {
        copyFile(settingsFileName, settingsFileNameSave);
    }

    File settings = FLASHFS.open(settingsFileNameSave, "r");
    Serial.printf_P(PSTR("FLASHFS Settings file size: %zu\n"), settings.size());
    if (!settings) {
        Serial.println(F("FLASHFS Error reading settings file"));
        restoreSettingsAndReboot();
        return false;
    }

    Serial.println("reading settings.json");
    while (settings.available()) {
        String buffer = settings.readStringUntil('\n');
        Serial.println(buffer);
    }
    settings.seek(0);

    DynamicJsonDocument json(1024);
    DeserializationError err = deserializeJson(json, settings);
    settings.close();
    if (err) {
        Serial.print(F("FLASHFS Error parsing settings json file: "));
        Serial.println(err.c_str());

        restoreSettingsAndReboot();
        return false;
    }

    JsonObject root = json.as<JsonObject>();
    if (root.size() == 0) {
        restoreSettingsAndReboot();
        return false;
    }

    if (root.containsKey(F("matrix"))) {
       JsonObject matrixObject = root[F("matrix")];
       if (matrixObject.containsKey(F("pin"))) {
           matrixSettings.pin = matrixObject[F("pin")];
       }
       if (matrixObject.containsKey(F("width"))) {
           matrixSettings.width = matrixObject[F("width")];
       }
       if (matrixObject.containsKey(F("height"))) {
           matrixSettings.height = matrixObject[F("height")];
       }
       if (matrixObject.containsKey(F("segments"))) {
           matrixSettings.segments = matrixObject[F("segments")];
       }
       if (matrixObject.containsKey(F("type"))) {
           matrixSettings.type = matrixObject[F("type")];
       }
       if (matrixObject.containsKey(F("maxBrightness"))) {
           matrixSettings.maxBrightness = matrixObject[F("maxBrightness")];
       }
       if (matrixObject.containsKey(F("currentLimit"))) {
           matrixSettings.currentLimit = matrixObject[F("currentLimit")];
       }
       if (matrixObject.containsKey(F("rotation"))) {
           matrixSettings.rotation = matrixObject[F("rotation")];
       }
       if (matrixObject.containsKey(F("dither"))) {
           matrixSettings.dither = matrixObject[F("dither")];
       }
       if (matrixObject.containsKey(F("fps"))) {
           const uint8_t fps = matrixObject[F("fps")];
           matrixSettings.fps = constrain(fps, 10, 100);
       }
    }

    if (root.containsKey(F("connection"))) {
       JsonObject connectionObject = root[F("connection")];
       if (connectionObject.containsKey(F("mdns"))) {
           connectionSettings.mdns = connectionObject[F("mdns")].as<String>();
       }
       if (connectionObject.containsKey(F("apName"))) {
           connectionSettings.apName = connectionObject[F("apName")].as<String>();
       }
       if (connectionObject.containsKey(F("apPassword"))) {
           connectionSettings.apPassword = connectionObject[F("apPassword")].as<String>();
       }
       if (connectionObject.containsKey(F("ntpServer"))) {
           connectionSettings.ntpServer = connectionObject[F("ntpServer")].as<String>();
       }
       if (connectionObject.containsKey(F("ntpTimezone"))) {
           connectionSettings.ntpTimezone = connectionObject[F("ntpTimezone")].as<String>();
       }
       if (connectionObject.containsKey(F("hostname"))) {
           connectionSettings.hostname = connectionObject[F("hostname")].as<String>();
       }
       if (connectionObject.containsKey(F("ssid"))) {
           connectionSettings.ssid = connectionObject[F("ssid")].as<String>();
       }
       if (connectionObject.containsKey(F("bssid"))) {
           connectionSettings.bssid = connectionObject[F("bssid")].as<String>();
       }
       if (connectionObject.containsKey(F("password"))) {
           connectionSettings.password = connectionObject[F("password")].as<String>();
       }
       if (connectionObject.containsKey(F("login"))) {
           connectionSettings.login = connectionObject[F("login")].as<String>();
       }
    }

    if (root.containsKey(F("mqtt"))) {
       JsonObject mqttObject = root[F("mqtt")];
       if (mqttObject.containsKey(F("host"))) {
           mqttSettings.host = mqttObject[F("host")].as<String>();
       }
       if (mqttObject.containsKey(F("port"))) {
           mqttSettings.port = mqttObject[F("port")];
       }
       if (mqttObject.containsKey(F("username"))) {
           mqttSettings.username = mqttObject[F("username")].as<String>();
       }
       if (mqttObject.containsKey(F("password"))) {
           mqttSettings.password = mqttObject[F("password")].as<String>();
       }
       if (mqttObject.containsKey(F("uniqueId"))) {
           mqttSettings.uniqueId = mqttObject[F("uniqueId")].as<String>();
       }
       if (mqttObject.containsKey(F("name"))) {
           mqttSettings.name = mqttObject[F("name")].as<String>();
       }
       if (mqttObject.containsKey(F("model"))) {
           mqttSettings.model = mqttObject[F("model")].as<String>();
       }
    }

    if (root.containsKey(F("spectrometer"))) {
       JsonObject spectrometerObject = root[F("spectrometer")];
       if (spectrometerObject.containsKey(F("active"))) {
           generalSettings.soundControl = spectrometerObject[F("active")];
       }
    }

    if (root.containsKey(F("button"))) {
       JsonObject buttonObject = root[F("button")];
       if (buttonObject.containsKey(F("pin"))) {
           uint8_t btnPin = buttonObject[F("pin")];
           buttonSettings.pin = btnPin;
       }
       if (buttonObject.containsKey(F("type"))) {
           buttonSettings.type = buttonObject[F("type")];
       }
       if (buttonObject.containsKey(F("state"))) {
           buttonSettings.state = buttonObject[F("state")];
       }
    }

    if (root.containsKey(F("logInterval"))) {
        generalSettings.logInterval = root[F("logInterval")];
    }

    if (root.containsKey(F("version"))) {
        generalSettings.configVersion = root[F("version")];
    }

    if (root.containsKey(F("saveDelay"))) {
        generalSettings.saveDelay = root[F("saveDelay")];
    }

    if (root.containsKey(F("activeEffect"))) {
        generalSettings.activeEffect = root[F("activeEffect")];
    }

    copyFile(settingsFileNameSave, settingsFileName);

    return true;
}

bool Settings::readEffects()
{
    bool effectsExists = FLASHFS.exists(effectsFileName);
    Serial.printf_P(PSTR("FLASHFS Effects file exists: %s\n"), effectsExists ? PSTR("true") : PSTR("false"));
    if (!effectsExists) {
        effectsManager->processAllEffects();
        saveEffects();
        copyFile(effectsFileNameSave, effectsFileName);
        return false;
    }
    bool effectsSaveExists = FLASHFS.exists(effectsFileNameSave);
    Serial.printf_P(PSTR("FLASHFS Effects save file exists: %s\n"), effectsSaveExists ? PSTR("true") : PSTR("false"));
    if (!effectsSaveExists) {
        copyFile(effectsFileName, effectsFileNameSave);
    }

    File effects = FLASHFS.open(effectsFileNameSave, "r");
    Serial.printf_P(PSTR("FLASHFS Effects file size: %zu\n"), effects.size());
    if (!effects) {
        Serial.println(F("FLASHFS Error reading effects file"));
        restoreEffectsAndReboot();
        return false;
    }

    Serial.println("reading effects.json");
    while(effects.available()) {
        String buffer = effects.readStringUntil('\n');
        Serial.println(buffer);
    }
    effects.seek(0);
    
    mySettings->effectMD5 = calculateMD5(effects);

    DynamicJsonDocument json(serializeSize);
    DeserializationError err = deserializeJson(json, effects);
    effects.close();
    if (err) {
        Serial.print(F("FLASHFS Error parsing effects json file: "));
        Serial.println(err.c_str());
        restoreEffectsAndReboot();
        return false;
    }

    JsonArray root = json.as<JsonArray>();
    if (root.size() == 0) {
        restoreEffectsAndReboot();
        return false;
    }

    for (JsonObject effect : root) {
        effectsManager->processEffectSettings(effect);
    }

    if (effectsManager->appendMissingEffects() > 0) {
        saveLater(SaveEffects);
    }

    copyFile(effectsFileNameSave, effectsFileName);

    return true;
}

bool Settings::readAlarms()
{
    bool alarmsExists = FLASHFS.exists(alarmsFileName);
    Serial.printf_P(PSTR("FLASHFS Alarm file exists: %s\n"), alarmsExists ? PSTR("true") : PSTR("false"));
    if (!alarmsExists) {
        effectsManager->processAllEffects();
        saveEffects();
        copyFile(alarmsFileNameSave, alarmsFileName);
        return false;
    }
    bool alarmsSaveExists = FLASHFS.exists(alarmsFileNameSave);
    Serial.printf_P(PSTR("FLASHFS Alarms save file exists: %s\n"), alarmsSaveExists ? PSTR("true") : PSTR("false"));
    if (!alarmsSaveExists) {
        copyFile(effectsFileName, effectsFileNameSave);
    }

    File alarms = FLASHFS.open(alarmsFileNameSave, "r");
    Serial.printf_P(PSTR("FLASHFS Alarms file size: %zu\n"), alarms.size());
    if (!alarms) {
        Serial.println(F("FLASHFS Error reading alarms file"));
        restoreAlarmsAndReboot();
        return false;
    }

    Serial.println("reading alarms.json");
    while(alarms.available()) {
        String buffer = alarms.readStringUntil('\n');
        Serial.println(buffer);
    }
    alarms.seek(0);
    DynamicJsonDocument json(1024);
    DeserializationError err = deserializeJson(json, alarms);
    alarms.close();
    if (err) {
        Serial.print(F("FLASHFS Error parsing alarms json file: "));
        Serial.println(err.c_str());
        restoreAlarmsAndReboot();
        return false;
    }

    JsonArray root = json.as<JsonArray>();
    if (root.size() == 0) {
        restoreAlarmsAndReboot();
        return false;
    }

    alarmManager->processAlarmSettings(root);

    // copyFile(alarmsFileNameSave, alarmsFileName);

    return true;
}

String Settings::calculateMD5(File &file) {
    MD5Builder builder = MD5Builder();
    builder.begin();
    
    file.seek(0);
    while(file.available()) {
        String buffer = file.readStringUntil('\n');
        builder.add(buffer);
    }

    file.seek(0);
    builder.calculate();

    return builder.toString();
}

void Settings::buildSettingsJson(JsonObject &root)
{
    root[F("version")] = generalSettings.configVersion;
    root[F("activeEffect")] = effectsManager->activeEffectIndex();
    root[F("logInterval")] = generalSettings.logInterval;
    root[F("saveDelay")] = generalSettings.saveDelay;
    root[F("working")] = generalSettings.working;

    JsonObject matrixObject = root.createNestedObject(F("matrix"));
    matrixObject[F("pin")] = matrixSettings.pin;
    matrixObject[F("width")] = matrixSettings.width;
    matrixObject[F("height")] = matrixSettings.height;
    matrixObject[F("segments")] = matrixSettings.segments;
    matrixObject[F("type")] = matrixSettings.type;
    matrixObject[F("maxBrightness")] = matrixSettings.maxBrightness;
    matrixObject[F("currentLimit")] = matrixSettings.currentLimit;
    matrixObject[F("rotation")] = matrixSettings.rotation;
    matrixObject[F("dither")] = matrixSettings.dither;
    matrixObject[F("fps")] = matrixSettings.fps;

    JsonObject connectionObject = root.createNestedObject(F("connection"));
    connectionObject[F("mdns")] = connectionSettings.mdns;
    connectionObject[F("apName")] = connectionSettings.apName;
    connectionObject[F("apPassword")] = connectionSettings.apPassword;
    connectionObject[F("ntpServer")] = connectionSettings.ntpServer;
    connectionObject[F("ntpTimezone")] = connectionSettings.ntpTimezone;
    connectionObject[F("hostname")] = connectionSettings.hostname;
    connectionObject[F("ssid")] = connectionSettings.ssid;
    connectionObject[F("bssid")] = connectionSettings.bssid;
    connectionObject[F("password")] = connectionSettings.password;
    connectionObject[F("login")] = connectionSettings.login;

    JsonObject mqttObject = root.createNestedObject(F("mqtt"));
    mqttObject[F("host")] = mqttSettings.host;
    mqttObject[F("port")] = mqttSettings.port;
    mqttObject[F("username")] = mqttSettings.username;
    mqttObject[F("password")] = mqttSettings.password;
    mqttObject[F("uniqueId")] = mqttSettings.uniqueId;
    mqttObject[F("model")] = mqttSettings.model;
    mqttObject[F("name")] = mqttSettings.name;

    JsonObject buttonObject = root.createNestedObject(F("button"));
    buttonObject[F("pin")] = buttonSettings.pin;
    buttonObject[F("type")] = buttonSettings.type;
    buttonObject[F("state")] = buttonSettings.state;

    JsonObject spectrometerObject = root.createNestedObject(F("spectrometer"));
    spectrometerObject[F("active")] = generalSettings.soundControl;
}

void Settings::buildEffectsJson(JsonArray &effects)
{
    for (Effect *effect : effectsManager->effects) {
        JsonObject effectObject = effects.createNestedObject();
        effectObject[F("i")] = effect->settings.id;
        effectObject[F("n")] = effect->settings.name;
        effectObject[F("e")] = effect->settings.enabled;
        effectObject[F("s")] = effect->settings.speed;
        effectObject[F("l")] = effect->settings.scale;
        effectObject[F("b")] = effect->settings.brightness;
        effect->writeSettings(effectObject);
    }
}

void Settings::buildAlarmsJson(JsonArray &alarmsJson)
{
    alarmManager->buildAlarmJson(alarmsJson);
}

void Settings::buildJsonMqtt(JsonObject &root)
{
    root[F("state")] = generalSettings.working ? F("ON") : F("OFF");
    root[F("brightness")] = effectsManager->activeEffect()->settings.brightness;
    root[F("speed")] = effectsManager->activeEffect()->settings.speed;
    root[F("enabled")] = effectsManager->activeEffect()->settings.enabled;
    root[F("scale")] = effectsManager->activeEffect()->settings.scale;
    root[F("effect")] = effectsManager->activeEffect()->settings.id;
    root[F("localIp")] = WiFi.localIP().toString();
#if defined(ESP8266)
    root[F("device")] = F("esp8266");
#else
    root[F("device")] = F("esp32");
#endif
    effectsManager->activeEffect()->writeSettings(root);
}

Settings::Settings()
{
    connectionSettings.mdns = F("firelamp");
    connectionSettings.apName = F("Fire Lamp");
    connectionSettings.ntpServer = F("europe.pool.ntp.org");
    connectionSettings.hostname = F("firelamp");

    mqttSettings.uniqueId = GetUniqueID();
    mqttSettings.manufacturer = F("coderus");
}
