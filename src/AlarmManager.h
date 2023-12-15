#pragma once
#include <Arduino.h>
#define ARDUINOJSON_ENABLE_PROGMEM 1
#include <ArduinoJson.h>

#define alarmManager AlarmManager::instance()

class AlarmManager
{
public:
    static AlarmManager *instance();
    static void Initialize();

    void loop();

    void processAlarmSettings(const JsonArray &root);
    void buildAlarmJson(JsonArray &alarms);

protected:
    AlarmManager();
};

