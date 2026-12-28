// Standalone portable smoke tests for pure Shelf metadata and capture rules.
// Windows-only persistence and actual Shelf operations are in --verify-shelf.
#include "../src/shelf_collections.h"
#include <cassert>
#include <iostream>
int main() {
    using namespace sys;
    namespace sm=sys::shelfmeta;
    std::vector<ShelfCollection> cols{{1,L"Work",true},{3,L"Personal",false}};
    assert(sm::NextId(cols)==2);
    assert(sm::CollectionId(L"2147483646")==sm::kIdMax);
    assert(sm::CollectionId(L"0003")==3);
    for (const auto* invalid : {L"",L"-1",L"1junk",L" 1",L"2147483647",L"99999999999999999999"})
        assert(sm::CollectionId(invalid)==0);
    assert(sm::Clean(L" \t Project\n",40)==L"Project");
    assert(sm::ValidName(cols,L"Research"));
    assert(!sm::ValidName(cols,L"work"));
    assert(sm::ValidName(cols,L"WORK",1));
    assert(!sm::ValidName(cols,L"Unfiled"));
    assert(sm::Source(L"C:\\Apps\\Notepad.EXE")==L"Notepad");
    assert(sm::Source(L"/usr/bin/editor")==L"editor");
    assert(sm::PrivateApp(L"Bitwarden"));
    assert(sm::PrivateApp(L"1Password"));
    assert(!sm::PrivateApp(L"notepad"));
    assert(sm::LooksSensitive(L"password=Example-secret"));
    assert(sm::LooksSensitive(L"-----BEGIN PRIVATE KEY-----"));
    assert(sm::LooksSensitive(L"123456"));
    assert(sm::LooksSensitive(L"https://calendar.google.com/calendar/ical/demo%40example.test/private-synthetic/basic.ics"));
    assert(sm::LooksSensitive(L"https://outlook.office.com/owa/calendar/synthetic/calendar.ics"));
    assert(sm::LooksSensitive(L"webcal://p01-calendarws.icloud.com/published/synthetic"));
    assert(!sm::LooksSensitive(L"https://calendar.google.com/calendar/ical/demo%40example.test/public/basic.ics"));
    assert(!sm::LooksSensitive(L"1234567"));
    assert(!sm::LooksSensitive(L"Daily meeting at 10"));
    assert(!sm::LooksSensitive(L"password=${ENV_PASS}"));
    assert(sm::MatchesCollection(0,0)&&sm::MatchesCollection(3,sm::kAll));
    assert(!sm::MatchesCollection(0,3));
    std::vector<ShelfCollection> full;
    for(uint32_t i=1;i<=sm::kCollectionsMax;++i)full.push_back({i,L"test",false});
    assert(!sm::NextId(full));
    for(unsigned mask=0;mask<32;++mask)
        assert(sm::SafePaste((mask&1)!=0,(mask&2)!=0,(mask&4)!=0,(mask&8)!=0,(mask&16)!=0)==(mask==31));
    std::cout << "Shelf collection and privacy rule checks passed\n";
}
