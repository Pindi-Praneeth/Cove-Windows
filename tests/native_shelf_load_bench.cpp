#define main cove_native_unused_main
#include "native.cpp"
#undef main
#include "shelf_impl.h"

static std::wstring Record(unsigned i) {
    std::wstring text(4096,L'A');
    text[7]=L'\\';text[100]=L'\t';text[3000]=L'\n';text[3900]=L'\r';
    text.replace(0,6,std::to_wstring(100000u+i));
    return text;
}
int wmain(int argc,wchar_t** argv) {
    if(argc!=4)return 2;
    const std::wstring mode=argv[1],fixture=argv[2];
    const unsigned count=static_cast<unsigned>(wcstoul(argv[3],nullptr,10));
    if((count!=250&&count!=1000)||fixture.find(L"experiment-046H-shelf-load")==std::wstring::npos)return 3;
    if(FAILED(OleInitialize(nullptr))||!verification::Start()||!gfx::Init(L"fonts"))return 4;
    if(!verification::Active()||sys::shelfio::Dir()!=verification::root)return 5;
    if(mode==L"generate") {
        std::vector<sys::ShelfItem> items;items.reserve(count);
        for(unsigned i=0;i<count;++i){
            sys::ShelfItem v;v.text=Record(i);v.at=sys::shelfio::Now();v.pinned=true;v.note=L"synthetic fixture";items.push_back(std::move(v));
        }
        auto plain=sys::shelfio::Utf8(sys::shelfio::Serialize(items));
        std::string encrypted;
        if(!sys::shelfio::Protect(plain,encrypted)||!sys::shelfio::WriteAtomic(fixture,encrypted))return 6;
        puts("Generated synthetic encrypted Shelf fixture");
    }else if(mode==L"load"){
        const auto dest=verification::root+L"\\shelf.dat";
        if(!CopyFileW(fixture.c_str(),dest.c_str(),TRUE))return 7;
        sys::SaveNum(L"ShelfKeep",1); // native test in-memory prefs only
        sys::Shelf shelf;sys::Shelf::Opts opts;opts.capture=false;opts.limit=1000;shelf.Configure(opts);
        PROCESS_MEMORY_COUNTERS_EX before{},after{};before.cb=sizeof(before);after.cb=sizeof(after);
        if(!GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&before),sizeof(before)))return 8;
        const auto start=std::chrono::steady_clock::now();
        shelf.Start(nullptr,0); // real DPAPI store loader, isolated profile root
        const auto stop=std::chrono::steady_clock::now();
        if(!GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&after),sizeof(after)))return 9;
        if(shelf.Items().size()!=count)return 10;
        for(unsigned i=0;i<count;++i){
           const auto& it=shelf.Items()[i];
           if(it.text!=Record(i)||it.note!=L"synthetic fixture"||!it.pinned)return 11;
        }
        printf("{\"cards\":%u,\"load_ms\":%.3f,\"before_peak_commit\":%zu,\"after_peak_commit\":%zu,\"working_delta\":%lld,\"fault_delta\":%lu}\n",
            count,std::chrono::duration<double,std::milli>(stop-start).count(),static_cast<size_t>(before.PeakPagefileUsage),static_cast<size_t>(after.PeakPagefileUsage),
            static_cast<long long>(after.WorkingSetSize)-static_cast<long long>(before.WorkingSetSize),after.PageFaultCount-before.PageFaultCount);
    }else return 12;
    gfx::Shutdown();OleUninitialize();return 0;
}
