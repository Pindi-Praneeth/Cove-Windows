#define main cove_native_unused_main
#include "native.cpp"
#undef main
#include <cstdlib>

static uint64_t HashPixels(const std::vector<BYTE>& pixels){
    uint64_t h=14695981039346656037ull;
    for(auto c:pixels){h^=c;h*=1099511628211ull;}return h;
}
static double Median(std::vector<double> s){std::sort(s.begin(),s.end());return s[s.size()/2];}
int wmain(int argc,wchar_t**argv){
    if(argc!=3)return 2;
    const UINT maxPx=static_cast<UINT>(wcstoul(argv[2],nullptr,10));
    if(maxPx!=256&&maxPx!=800&&maxPx!=1920)return 3;
    if(FAILED(OleInitialize(nullptr))||!verification::Start()||!gfx::Init(L"fonts"))return 4;
    UINT width=0,height=0;uint64_t hash=0;
    std::vector<double> times;
    constexpr unsigned rounds=9;
    for(unsigned i=0;i<rounds;++i){
        const auto start=std::chrono::steady_clock::now();
        auto img=gfx::DecodeFile(argv[1],maxPx);
        if(!img)return 5;
        UINT w=0,h=0;WICPixelFormatGUID fmt{};
        if(FAILED(img->GetSize(&w,&h))||!w||!h||FAILED(img->GetPixelFormat(&fmt))||fmt!=GUID_WICPixelFormat32bppPBGRA)return 6;
        std::vector<BYTE> pixels(static_cast<size_t>(w)*h*4);
        if(FAILED(img->CopyPixels(nullptr,w*4,static_cast<UINT>(pixels.size()),pixels.data())))return 7;
        const auto end=std::chrono::steady_clock::now();
        const auto digest=HashPixels(pixels);
        if(i&&(w!=width||h!=height||hash!=digest))return 8;
        width=w;height=h;hash=digest;
        times.push_back(std::chrono::duration<double,std::milli>(end-start).count());
    }
    PROCESS_MEMORY_COUNTERS_EX counter{};counter.cb=sizeof(counter);
    if(!GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counter),sizeof(counter)))return 9;
    printf("{\"max_px\":%u,\"width\":%u,\"height\":%u,\"hash\":\"%016llx\",\"rounds\":%u,\"p50_ms\":%.4f,\"peak_commit_bytes\":%zu,\"peak_working_set_bytes\":%zu,\"page_fault_count\":%lu}\n",
       maxPx,width,height,static_cast<unsigned long long>(hash),rounds,Median(times),static_cast<size_t>(counter.PeakPagefileUsage),static_cast<size_t>(counter.PeakWorkingSetSize),counter.PageFaultCount);
    gfx::Shutdown();OleUninitialize();return 0;
}
