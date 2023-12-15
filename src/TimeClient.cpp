#include "TimeClient.h"
#include <WiFiUdp.h>
#include <time.h>
#include "Settings.h"

namespace  {

TimeClient *object = nullptr;
time_t now;
tm localTime;
} // namespace

void TimeClient::Initialize()
{
    if (object) {
        return;
    }

    Serial.println(F("Initializing TimeClient"));
    object = new TimeClient;
}

TimeClient *TimeClient::instance()
{
    return object;
}

void TimeClient::loop()
{
  time(&now);
  localtime_r(&now, &localTime);
}

String TimeClient::hours()
{
    return localTime.tm_hour < 10 ? String(0) + String(localTime.tm_hour) : String(localTime.tm_hour);
}

String TimeClient::minutes()
{
    return localTime.tm_min < 10 ? String(0) + String(localTime.tm_min) : String(localTime.tm_min);
}

String TimeClient::seconds()
{
    return localTime.tm_sec < 10 ? String(0) + String(localTime.tm_sec) : String(localTime.tm_sec);
}

int TimeClient::hoursInt()
{
    return localTime.tm_hour;
}

int TimeClient::minutesInt()
{
    return localTime.tm_min;
}

int TimeClient::secondsInt()
{
    return localTime.tm_sec;
}

uint8_t TimeClient::weekday() 
{
    if (localTime.tm_wday == 0) {
        return 6;
    }
    
    return localTime.tm_wday - 1;
}

TimeClient::TimeClient()
{
    configTzTime(mySettings->connectionSettings.ntpTimezone.c_str(), 
                 mySettings->connectionSettings.ntpServer.c_str(), 
                 mySettings->connectionSettings.ntpServer.c_str(), 
                 mySettings->connectionSettings.ntpServer.c_str());
}
