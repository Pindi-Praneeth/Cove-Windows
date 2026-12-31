#include "../src/radio_demand_policy.h"
#include <cassert>
#include <iostream>
using sys::radio_policy::Demand;
int main(){
    Demand d;
    assert(d.Request()); auto prime=d.Take();assert(prime&&!prime->active);
    assert(!d.Set(true));assert(!d.Accept(*prime));assert(!d.AcceptEvent(prime->epoch));
    auto open=d.Take();assert(open&&open->active&&d.Accept(*open)&&d.AcceptEvent(open->epoch));
    assert(!d.Set(false));assert(!d.AcceptEvent(open->epoch));assert(!d.Set(true));
    auto reopened=d.Take();assert(reopened&&reopened->active&&reopened->epoch!=open->epoch);
    assert(!d.Accept(*open));assert(d.AcceptEvent(reopened->epoch));assert(!d.Take());
    assert(d.Set(false));auto close=d.Take();assert(close&&!close->active&&!d.AcceptEvent(close->epoch));
    assert(!d.Take());assert(!d.Set(false));assert(d.Request());auto retry=d.Take();assert(retry&&!retry->active);
    d.Close();assert(!d.Accept(*retry));assert(!d.Set(true));assert(!d.Request());assert(!d.Take());
    Demand restart;assert(restart.Request());restart.Failed();assert(restart.Request());
    std::cout<<"Radio demand: startup, open/close/open race, stale events, failure and shutdown passed\n";
}
