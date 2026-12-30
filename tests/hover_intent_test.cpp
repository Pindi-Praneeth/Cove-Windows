#include "hover_intent.h"
#include <cassert>
#include <iostream>
int main(){
 cove::HoverIntent h;
 assert(!h.Active()&&!h.Ready(100));
 h.Arm(100,400,10,10);assert(h.Next(100)==150&&!h.ShouldWarm(249));
 assert(h.ShouldWarm(250)&&!h.Ready(250));
 h.warmed=true;assert(h.Next(250)==250);
 assert(!h.Move(300,400,13,13));assert(h.Move(300,400,20,10));
 assert(h.warmed&&!h.Ready(500)&&h.Ready(700));
 h.Cancel();assert(!h.Ready(800)&&h.Next(800)==0);
 h.Arm(900,300,0,0);assert(!h.Ready(1000));
 h.Cancel();h.Arm(1100,300,0,0);assert(!h.Ready(1200)&&h.Ready(1400));
 h.Arm(2000,100,0,0);assert(!h.ShouldWarm(2099)&&h.Ready(2100));
 std::cout<<"Hover intent motion, absolute deadlines, stale timer cancellation and delayed warmup passed\n";
}