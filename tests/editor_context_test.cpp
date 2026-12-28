#include "editor_context_policy.h"
#include "cove_logic.h"
#include <cmath>
#include <cstdio>

int main(){
    using cove::FrontContext;
    cove::ForegroundContext<int> context;
    if(!context.DesktopOn(1)||!context.DesktopOn(2))return 1;
    context.Observe(FrontContext::App,1);
    if(context.DesktopOn(1)||!context.DesktopOn(2))return 2; // adjacent visible app is irrelevant
    context.Observe(FrontContext::Transient,2);
    if(context.DesktopOn(1)||!context.DesktopOn(2))return 3; // Cove/shell focus does not replace real context
    context.Observe(FrontContext::Desktop);
    if(!context.DesktopOn(1)||!context.DesktopOn(2))return 4; // wallpaper selected while app remains visible
    context.Observe(FrontContext::Transient,1);
    if(!context.DesktopOn(1))return 5;
    context.Observe(FrontContext::App,2);
    if(!context.DesktopOn(1)||context.DesktopOn(2))return 6;
    // Every Home/App pin combination, with context and hover independent.
    for(bool appPin:{false,true})for(bool homePin:{false,true})
        for(bool desktop:{false,true})for(bool hover:{false,true})for(bool busy:{false,true}){
            const bool expected=!busy&&(hover||(desktop?homePin:appPin));
            if(cove::CompactVisible(appPin,homePin,desktop,hover,busy)!=expected)return 30;
        }
    float alpha=0;
    for(int i=0;i<6;i++)if(!cove::StepEditorControls(alpha,true,false,1.f/60))return 7;
    const float halfway=alpha;
    if(!(halfway>0.4f&&halfway<0.6f))return 8;
    cove::StepEditorControls(alpha,false,false,1.f/60);
    if(!(alpha<halfway&&alpha>0))return 9;
    cove::StepEditorControls(alpha,true,false,1.f/60);
    if(std::fabs(alpha-halfway)>0.001f)return 10; // reversal from current visible position
    for(int i=0;i<20;i++)cove::StepEditorControls(alpha,false,false,1.f/60);
    if(alpha!=0)return 11;
    if(cove::StepEditorControls(alpha,true,true,1.f/60)||alpha!=1)return 12;
    if(cove::StepEditorControls(alpha,false,true,1.f/60)||alpha!=0)return 13;
    cove::StepEditorControls(alpha,true,false,.1f);
    if(alpha>.181f||alpha<=0)return 14; // late frame cannot jump to full
    // The shared editor body never disappears during section/scope changes.
    float section=1.f;bool reached=false;
    for(int i=0;i<8&&!reached;++i){
        const float previous=section;
        reached=cove::StepEditorSection(section,true,false,1.f/60);
        if(section<.419f||section>previous)return 15;
    }
    if(!reached||section>.421f)return 16;
    for(int i=0;i<8;++i)cove::StepEditorSection(section,false,false,1.f/60);
    if(section!=1.f)return 17;
    if(!cove::StepEditorSection(section,true,true,.2f)||section!=1.f)return 18;
    if(cove::StepEditorSection(section,true,false,.2f)||section<.69f)return 19;
    std::puts("Editor foreground context, entry/exit opacity and bounded section transitions passed");
}
