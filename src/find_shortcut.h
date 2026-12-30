#pragma once
#include <windows.h>

namespace cove {
// The host owns the registration. Only explicit settings changes or a config
// reload retry a clash. Space combinations are opt-in.
struct FindShortcut {
    int bound=-1;
    bool registered=false;
    static constexpr UINT Mods(int choice){
        return choice==1?MOD_WIN|MOD_ALT:choice==2?MOD_CONTROL|MOD_ALT:
            choice==3?MOD_ALT:choice==4?MOD_CONTROL:0;
    }
    static constexpr UINT Key(int choice){return choice<3?'F':VK_SPACE;}
    template<class Bind,class Unbind>
    bool Sync(int choice,Bind bind,Unbind unbind){
        if(!Mods(choice))choice=0;
        if(bound==choice)return false;
        if(registered)unbind();
        bound=choice;
        registered=choice!=0&&bind(Mods(choice)|MOD_NOREPEAT,Key(choice));
        return true;
    }
    bool Accept(int choice,LPARAM chord) const {
        return registered&&bound==choice&&HIWORD(chord)==Key(choice)&&
            (static_cast<UINT>(LOWORD(chord))&~static_cast<UINT>(MOD_NOREPEAT))==Mods(choice);
    }
};
}
