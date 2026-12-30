#include "duration.h"
#include <cstdio>
using ULONGLONG = unsigned long long;
static ULONGLONG tick = 100;
ULONGLONG GetTickCount64() { return tick; }
struct Model {
    ULONGLONG timerEnd{}, timerTotal{}, timerHeld{}, timerCompletedAt{};
    bool timerOn{}, timerPaused{}, timerDone{};
    unsigned saved{};
    void SaveTimer() { ++saved; } // storage itself is exercised in the native checks
    int TimerSeconds() const { return int(timerTotal / 1000); }
    void StartTimer(int);
    void ExtendTimer();
    void StopTimer();
    void TimerPause(bool);
    double TimerLeft() const;
};
// METHODS
#define CHECK(expr) do { if (!(expr)) { puts(#expr); return 1; } } while (false)
int main() {
    using duration::Parse;
    CHECK(Parse(L"1 2") == 0);
    CHECK(Parse(L"1h 2 3") == 0);
    CHECK(Parse(L"1h 30") == 5400);
    CHECK(Parse(L"1.5H") == 5400);
    CHECK(Parse(L"1:30") == 90);
    CHECK(Parse(L"1:60") == 0);
    CHECK(Parse(L"24:00:00") == 86400);
    CHECK(duration::TooLong(L"24:00:01"));
    using duration::StepMinutes;
    for (int limit : {180, 1440}) {
        CHECK(StepMinutes(1, limit, false) == 1);
        CHECK(StepMinutes(1, limit, true) == 5);
        CHECK(StepMinutes(5, limit, true) == 10);
        CHECK(StepMinutes(10, limit, true) == 15);
        CHECK(StepMinutes(15, limit, false) == 10);
        CHECK(StepMinutes(10, limit, false) == 5);
        CHECK(StepMinutes(5, limit, false) == 1);
        CHECK(StepMinutes(2, limit, true) == 5);
        CHECK(StepMinutes(2, limit, false) == 1);
        CHECK(StepMinutes(17, limit, true) == 20);
        CHECK(StepMinutes(17, limit, false) == 15);
        CHECK(StepMinutes(limit, limit, true) == limit);
        CHECK(StepMinutes(limit, limit, false) == limit - 5);
        for (int value = 1; value <= limit; ++value) {
            const int down = StepMinutes(value, limit, false);
            const int up = StepMinutes(value, limit, true);
            CHECK(down >= 1 && down <= value);
            CHECK(up >= value && up <= limit);
            if (value > 1) CHECK(down < value && (down == 1 || down % 5 == 0));
            if (value < limit) CHECK(up > value && up % 5 == 0);
        }
    }
    CHECK(Parse(L"17") == 17 * 60);
    CHECK(Parse(L"1h 17m") == 77 * 60);
    CHECK(Parse(L"47s") == 47);
    Model m;
    m.timerCompletedAt=99;
    m.StartTimer(90);
    CHECK(m.timerCompletedAt==0);
    tick += 1500;
    m.ExtendTimer();
    CHECK(m.TimerLeft() == 148.5);
    m.TimerPause(true);
    tick += 900000;
    m.ExtendTimer();
    CHECK(m.timerPaused && m.TimerLeft() == 208.5);
    m.TimerPause(false);
    CHECK(m.TimerLeft() == 208.5);
    tick += 208500;
    m.TimerPause(true);
    m.ExtendTimer();
    CHECK(!m.timerPaused && m.TimerLeft() == 0);
    m.StartTimer(m.TimerSeconds());
    CHECK(m.TimerLeft() == 210);
    m.StartTimer(86340);
    m.ExtendTimer();
    m.ExtendTimer();
    CHECK(m.TimerLeft() == 86400);
    m.timerCompletedAt=tick;
    m.StopTimer();
    CHECK(m.timerCompletedAt==0);
    m.ExtendTimer();
    CHECK(!m.timerOn && m.TimerLeft() == 0);
    CHECK(m.saved == 9);
    puts("Timer lifecycle, exact entry and Quick Actions step checks passed");
}
