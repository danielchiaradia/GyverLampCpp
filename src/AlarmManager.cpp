#include "AlarmManager.h"
#include "TimeClient.h"
#include "MyMatrix.h"
#include <list>

namespace
{
    AlarmManager *object = nullptr;

    struct Alarm {
        public:
            String day;
            int hour = 12;
            int minute = 0;
            bool enabled = false;
    };

    std::vector<Alarm> alarms;
    uint8_t brightness = 0;
    uint8_t alarmFadeMinutes = 1;
    int alarmTicker = 0;
} // namespace

AlarmManager *AlarmManager::instance()
{
    return object;
}

void AlarmManager::Initialize()
{
    if (object)
    {
        return;
    }

    Serial.println(F("Initializing AlarmManager"));
    object = new AlarmManager();
}

void AlarmManager::loop() 
{
    Alarm alarm = alarms[timeClient->weekday()];
    if (alarm.enabled && alarm.hour == timeClient->hoursInt() && 
        (alarm.minute - alarmFadeMinutes == timeClient->minutesInt())) {
        Serial.println("Alarm: " + alarm.day);

        if (timeClient->secondsInt() > alarmTicker) {
            alarmTicker = timeClient->secondsInt();

            brightness = brightness + 255 / (alarmFadeMinutes * 60);
            if (brightness > 255)
            {
                brightness = 255;
            }

            myMatrix->setBrightness(brightness);
        }
    }
    else 
    {
        brightness = 0;
        alarmTicker = 0;
    }
}

void AlarmManager::processAlarmSettings(const JsonArray &root)
{
    alarms.clear();

    for (JsonObject json : root) {
        Alarm alarm;
        String day = json[F("day")];
        alarm.day = day;
        alarm.enabled = json[F("enabled")];

        String time = json[F("time")];
        if (time.length() > 2) {
            alarm.hour = time.substring(0, 2).toInt();
        }

        if (time.length() > 4) {
            alarm.minute = time.substring(3, 5).toInt();
        }
        alarms.push_back(alarm);
    }
}

void AlarmManager::buildAlarmJson(JsonArray &alarmsJson)
{
    for (Alarm alarm : alarms) {
        JsonObject alarmObject = alarmsJson.createNestedObject();
        alarmObject[F("day")] = alarm.day;

        char time[5];
        sprintf(time, "%02d:%02d", alarm.hour, alarm.minute);

        alarmObject[F("time")] = time;
        alarmObject[F("enabled")] = alarm.enabled;
    }
}