#define main cove_native_unused_main
#include "native.cpp"
#undef main
#include "shelf_impl.h"

static double quantile(std::vector<double> x,double q) {
    std::sort(x.begin(),x.end());
    return x[static_cast<size_t>(std::ceil(q*static_cast<double>(x.size())))-1];
}
int main(int argc,char** argv){
    if(FAILED(OleInitialize(nullptr))||!verification::Start())return 1;
    const unsigned count=argc>1?static_cast<unsigned>(strtoul(argv[1],nullptr,10)):250u;
    if(count!=250&&count!=1000)return 2;
    std::vector<sys::ShelfCollection> collections{{1,L"Sample collection",true}};
    std::vector<sys::ShelfItem> input;
    input.reserve(count+1);
    for(unsigned i=0;i<count;++i){
        sys::ShelfItem v;
        v.text.assign(4096,L'x');v.text[55]=L'\\';v.text[100]=L'\t';v.text[1100]=L'\n';v.text[2020]=L'\r';
        v.text.replace(0,5,std::to_wstring(i));
        v.at=1700000000+i;v.collection=i%3==0?1u:0u;v.sourceApp=sys::shelfmeta::Source(L"firefox.exe");
        v.note=L"synthetic note";v.pinned=i%2==0;v.captured=i%4==0;
        input.push_back(std::move(v));
    }
    sys::ShelfItem stack;stack.kind=sys::ShelfKind::File;stack.at=1700000000;
    for(unsigned i=0;i<20;++i){sys::ShelfFile file;file.path=L"C:\\CoveSynthetic\\sample-"+std::to_wstring(i)+L".txt";file.name=L"sample-"+std::to_wstring(i)+L".txt";stack.files.push_back(std::move(file));}
    input.push_back(std::move(stack));
    const auto body=sys::shelfio::Serialize(input,collections);
    const auto canonical=sys::shelfio::Utf8(body);
    input.clear();input.shrink_to_fit();
    constexpr unsigned rounds=40;
    std::vector<double> parseTimes,fullTimes;
    using Clock=std::chrono::steady_clock;
    for(unsigned i=0;i<rounds;++i){
        std::vector<sys::ShelfItem> out;std::vector<sys::ShelfCollection> col;
        const auto start=Clock::now();
        if(!sys::shelfio::Parse(body,out,&col))return 3;
        const auto parsed=Clock::now();
        if(out.size()!=count+1||out.back().files.size()!=20||col.size()!=1||sys::shelfio::Utf8(sys::shelfio::Serialize(out,col))!=canonical)return 4;
        const auto done=Clock::now();
        parseTimes.push_back(std::chrono::duration<double,std::milli>(parsed-start).count());
        fullTimes.push_back(std::chrono::duration<double,std::milli>(done-start).count());
    }
    std::vector<sys::ShelfItem> bad;std::vector<sys::ShelfCollection> badcol;
    if(sys::shelfio::Parse(L"cove-shelf 20\n",bad,&badcol))return 5;
    PROCESS_MEMORY_COUNTERS_EX mem{};mem.cb=sizeof(mem);
    if(!GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem),sizeof(mem)))return 6;
    printf("{\"cards\":%u,\"rounds\":%u,\"body_bytes\":%zu,\"parse_p50_ms\":%.4f,\"parse_p95_ms\":%.4f,\"roundtrip_p50_ms\":%.4f,\"roundtrip_p95_ms\":%.4f,\"peak_commit_bytes\":%zu,\"peak_working_set_bytes\":%zu,\"page_fault_count\":%lu}\n",
       count,rounds,body.size()*sizeof(wchar_t),quantile(parseTimes,.5),quantile(parseTimes,.95),quantile(fullTimes,.5),quantile(fullTimes,.95),static_cast<size_t>(mem.PeakPagefileUsage),static_cast<size_t>(mem.PeakWorkingSetSize),mem.PageFaultCount);
    OleUninitialize();
    return 0;
}
