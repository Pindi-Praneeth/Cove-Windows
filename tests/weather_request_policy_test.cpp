#include "glyphs.h"
#include "weather_request_policy.h"
#include <cassert>
#include <iostream>

int main() {
    using namespace sys::weather_request;
    Policy gate;
    assert(gate.ModeNow() == Mode::Off);
    assert(!gate.Current(gate.Snapshot()));
    // A blocked city request completes after B and then Clear. No auto
    // permission was ever granted; neither response can be committed.
    gate.CityChanged(true);
    auto cityA = gate.Snapshot();
    assert(cityA.mode == Mode::Manual && gate.Current(cityA));
    gate.CityChanged(true);
    auto cityB = gate.Snapshot();
    assert(!gate.Current(cityA) && gate.Current(cityB));
    gate.CityChanged(false);
    assert(!gate.Current(cityA) && !gate.Current(cityB));
    assert(gate.ModeNow() == Mode::Off);
    assert(!gate.Current(gate.Snapshot()));
    // Explicit INI permission allows an automatic request. Revoking it
    // while a response is delayed invalidates that request and its retry.
    assert(gate.AutomaticAllowed(true));
    auto automatic = gate.Snapshot();
    assert(automatic.mode == Mode::Automatic && gate.Current(automatic));
    assert(gate.AutomaticAllowed(false));
    assert(!gate.Current(automatic) && gate.ModeNow() == Mode::Off);
    // Re-enabling doesn't resurrect the previous response.
    assert(gate.AutomaticAllowed(true));
    assert(!gate.Current(automatic));
    auto newAutomatic = gate.Snapshot();
    gate.CityChanged(true);
    assert(!gate.Current(newAutomatic));
    auto manual = gate.Snapshot();
    assert(manual.mode == Mode::Manual);
    // A manual explicit request may continue regardless of auto permission.
    assert(!gate.AutomaticAllowed(false));
    assert(gate.Current(manual));
    gate.CityChanged(true);
    assert(!gate.Current(manual)); // A -> B -> A still invalidates A
    gate.CityChanged(false);
    assert(gate.ModeNow() == Mode::Off);
    // Clear with explicit permission enters Automatic only through a fresh ticket.
    assert(gate.AutomaticAllowed(true));
    gate.CityChanged(true);
    auto old = gate.Snapshot();
    gate.CityChanged(false);
    assert(gate.ModeNow() == Mode::Automatic && !gate.Current(old));
    assert(gate.Current(gate.Snapshot()));
    // The shared icon mapping must preserve both former WMO call sites.
    for (int code=-1; code<=120; ++code) for (bool day : {false,true}) {
        const int expected=code==0?(day?glyph::ClearDay:glyph::ClearNight):
            code<=2?(day?glyph::PartlyDay:glyph::PartlyNight):
            code==3?glyph::Cloud:code==45||code==48?glyph::Fog:
            ((code>=71&&code<=77)||code==85||code==86)?glyph::Snow:
            code>=95?glyph::Storm:glyph::Rain;
        assert(glyph::WeatherIcon(code,day)==expected);
    }
    std::cout << "weather permission/generation checks passed\n";
}
