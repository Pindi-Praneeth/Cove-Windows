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
    puts("18 timer checks passed");
}
