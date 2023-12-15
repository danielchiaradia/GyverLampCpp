#pragma once
#include <Arduino.h>

#define timeClient TimeClient::instance()

class TimeClient
{
public:
    static void Initialize();
    static TimeClient *instance();

    String hours();
    String minutes();
    String seconds();
    int hoursInt();
    int minutesInt();
    int secondsInt();
    uint8_t weekday();
    void loop();

protected:
    TimeClient();
};

