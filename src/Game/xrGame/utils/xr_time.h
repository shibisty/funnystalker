#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "alife_space.h"

class XRGAMEPLAY_API xrTime
{
    ALife::_TIME_ID m_time;

public:
    xrTime() : m_time(0) {}
    xrTime(const xrTime& other) : m_time(other.m_time) {}
    xrTime(ALife::_TIME_ID t) : m_time(t) {}
    bool operator<(const xrTime& other) const { return m_time < other.m_time; }
    bool operator>(const xrTime& other) const { return m_time > other.m_time; }
    bool operator>=(const xrTime& other) const { return m_time >= other.m_time; }
    bool operator<=(const xrTime& other) const { return m_time <= other.m_time; }
    bool operator==(const xrTime& other) const { return m_time == other.m_time; }
    xrTime operator+(const xrTime& other) { return xrTime(m_time + other.m_time); }
    xrTime operator-(const xrTime& other) { return xrTime(m_time - other.m_time); }
    float diffSec(const xrTime& other);
    void add(const xrTime& other);
    void sub(const xrTime& other);

    void add_script(xrTime* other) { add(*other); };
    void sub_script(xrTime* other) { sub(*other); };
    // net1396: nil из скрипта (xrTime.diffSec(nil)) - раньше разыменование nullptr, вылет "segmentation fault" в shedule_Update
    float diffSec_script(xrTime* other)
    {
        if (!other)
        {
            Msg("! xrTime.diffSec: argument is nil (script bug), returning 0");
            return 0.f;
        }
        return diffSec(*other);
    }
    void setHMS(int h, int m, int s);
    void setHMSms(int h, int m, int s, int ms);
    void set(int y, int mo, int d, int h, int mi, int s, int ms);
    void get(u32& y, u32& mo, u32& d, u32& h, u32& mi, u32& s, u32& ms);

    LPCSTR dateToString(int mode);
    LPCSTR timeToString(int mode);
};

extern XRGAMEPLAY_API u32 get_time();
extern XRGAMEPLAY_API xrTime get_time_struct();
