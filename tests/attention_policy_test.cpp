#include "dashboard_attention_policy.h"
#include <cassert>
#include <limits>
using namespace cove::attention;
int main(){
    Debounced ram;
    assert(Memory(std::numeric_limits<double>::quiet_NaN(),true)==Band::Unknown);
    assert(ram.Observe(Memory(.92,true),1000,1000,MemoryTiming)==Status::Clear);
    // repeated frames cannot manufacture a sustained warning
    assert(ram.Observe(Memory(.92,true),1000,3000,MemoryTiming)==Status::Clear);
    for(unsigned i=2;i<11;++i)assert(ram.Observe(Memory(.92,true),i*1000,i*1000,MemoryTiming)==Status::Clear);
    assert(ram.Observe(Memory(.92,true),11000,11000,MemoryTiming)==Status::Alert);
    assert(ram.Observe(Memory(.88,true),12000,12000,MemoryTiming)==Status::Alert);
    for(unsigned i=13;i<18;++i)assert(ram.Observe(Memory(.82,true),i*1000,i*1000,MemoryTiming)==Status::Alert);
    assert(ram.Observe(Memory(.82,true),18000,18000,MemoryTiming)==Status::Clear);
    assert(ram.Observe(Band::Unknown,19000,19000,MemoryTiming)==Status::Unknown);
    assert(ram.Observe(Memory(.95,true),20000,25000,MemoryTiming)==Status::Unknown);
    constexpr auto gib=1024ull*1024*1024;
    Debounced disk;
    assert(Storage(0,0,false)==Band::Unknown);
    assert(disk.Observe(Storage(4*gib,1000*gib,true),1000,1000,StorageTiming)==Status::Alert);
    assert(disk.Observe(Storage(7*gib,1000*gib,true),31000,31000,StorageTiming)==Status::Alert);
    assert(disk.Observe(Storage(18*gib,1000*gib,true),61000,61000,StorageTiming)==Status::Clear);
    assert(disk.Observe(Storage(0,1000*gib,false),91000,91000,StorageTiming)==Status::Unknown);
    Debounced battery;
    assert(battery.Observe(Battery(12,false,false,20),1000,1000,BatteryTiming)==Status::Unknown);
    assert(battery.Observe(Battery(12,false,true,20),2000,2000,BatteryTiming)==Status::Alert);
    assert(battery.Observe(Battery(12,true,true,20),3000,3000,BatteryTiming)==Status::Clear);
    assert(Battery(-1,false,true,20)==Band::Unknown);

    assert(Read(battery,3000,BatteryTiming)==Reading::Quiet);
    assert(Read(battery,70000,BatteryTiming)==Reading::Missing);
    ram.Observe(Band::Bad,1000,1000,MemoryTiming);
    assert(Read(ram,1000,MemoryTiming)==Reading::Checking);
    ram.Observe(Band::Bad,15000,15000,MemoryTiming);
    assert(Read(ram,15000,MemoryTiming)==Reading::Checking);
    ram.Observe(Band::Bad,2000,2000,MemoryTiming);
    assert(Read(ram,1999,MemoryTiming)==Reading::Missing);
    assert(Read(ram,2000,MemoryTiming)==Reading::Checking);
    ram.Reset();
    assert(Read(ram,2100,MemoryTiming)==Reading::Missing);
}
