#include "../src/initial_tab.h"
#include <cassert>
#include <iostream>
int main(){
    using namespace cove;
    assert(InitialTabPage(0)==0);
    for(int i=0;i<6;++i){
        assert(InitialTabFromLegacy(InitialTabPage(i))==i);
        assert(ReadInitialTab(kInitialTabUnset,InitialTabPage(i))==i);
        assert(ReadInitialTab(i,14)==i);
    }
    for(int bad:{-1000,-1,6,9999}){
        assert(NormalizeInitialTab(bad)==0);
        assert(ReadInitialTab(bad,14)==0);
    }
    for(int legacy:{-1,1,2,3,4,6,7,8,11,13,15,9999})
        assert(ReadInitialTab(kInitialTabUnset,legacy)==0);
    std::cout<<"Initial tab defaults, six selections, legacy migration and invalid values passed\n";
}
