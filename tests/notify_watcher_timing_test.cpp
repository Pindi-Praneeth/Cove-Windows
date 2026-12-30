#ifdef NDEBUG
#error Compile this self-contained fake database fixture with assertions enabled (never against the real profile).
#endif
#include "../src/sys_notify.cpp"
#include <winsqlite/winsqlite3.h>
#include <filesystem>
#include <cassert>
#include <iostream>
#include <atomic>
#include <vector>

#pragma comment(lib,"winsqlite3.lib")
namespace fs=std::filesystem;
namespace {
std::wstring dbPath;
std::string dbUtf8;
std::atomic<bool> frozen{false};
std::atomic<unsigned> queries{0}, baseline{0};
std::atomic<ULONGLONG> hitAt{0};
std::atomic<int64_t> latestRead{0};
sys::NotifyWatch* activeWatch=nullptr;
constexpr UINT kMsg=WM_APP+55;
unsigned seen=0;
ULONGLONG seenAt=0;

std::string Utf8(const std::wstring& s){
    int len=WideCharToMultiByte(CP_UTF8,0,s.c_str(),-1,nullptr,0,nullptr,nullptr);
    assert(len>0);
    std::string out(static_cast<size_t>(len),'\0');
    assert(WideCharToMultiByte(CP_UTF8,0,s.c_str(),-1,out.data(),len,nullptr,nullptr)==len);
    out.pop_back();return out;
}
sqlite3* Reader(){
    sqlite3* db=nullptr;
    if(sqlite3_open_v2(dbUtf8.c_str(),&db,SQLITE_OPEN_READONLY|SQLITE_OPEN_NOMUTEX,nullptr)!=SQLITE_OK){sqlite3_close(db);return nullptr;}
    sqlite3_busy_timeout(db,200);
    return db;
}
void Sql(sqlite3* db,const char* sql){assert(sqlite3_exec(db,sql,nullptr,nullptr,nullptr)==SQLITE_OK);}
LRESULT CALLBACK Sink(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
    if(msg==kMsg&&activeWatch){
        sys::Toast toast;
        while(activeWatch->Pop(toast)){++seen;seenAt=GetTickCount64();}
        return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
template<class Pred> bool Wait(Pred p,DWORD timeout){
    const auto end=GetTickCount64()+timeout;
    do{
        MSG message{};
        while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}
        if(p())return true;
        Sleep(2);
    }while(GetTickCount64()<end);
    return p();
}
int64_t RealStamp(){
    uint64_t h=1469598103934665603ull;
    for(const auto& p:{dbPath,dbPath+L"-wal"}){
        WIN32_FILE_ATTRIBUTE_DATA a{};
        if(!GetFileAttributesExW(p.c_str(),GetFileExInfoStandard,&a))continue;
        const DWORD parts[]={a.ftLastWriteTime.dwLowDateTime,a.ftLastWriteTime.dwHighDateTime,a.nFileSizeLow,a.nFileSizeHigh};
        for(auto v:parts){h^=v;h*=1099511628211ull;}
    }
    return static_cast<int64_t>(h);
}
void Begin(sys::NotifyWatch& watch,HWND hwnd){
    activeWatch=&watch;
    const auto prev=baseline.load();
    watch.Start(hwnd,kMsg);
    assert(Wait([&]{return baseline.load()>prev;},5000));
    Sleep(220); // ensure first reader and any incidental shm event settle
}
struct DirectoryProbe {
    HANDLE dir=INVALID_HANDLE_VALUE,event=nullptr;
    OVERLAPPED ov{};
    alignas(DWORD) unsigned char bytes[4096]{};
    ULONGLONG seenAt=0;
    unsigned events=0, wal=0, db=0, shm=0;
    DirectoryProbe(){
        const auto parent=fs::path(dbPath).parent_path();
        dir=CreateFileW(parent.c_str(),FILE_LIST_DIRECTORY,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
            nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OVERLAPPED,nullptr);
        assert(dir!=INVALID_HANDLE_VALUE);
        event=CreateEventW(nullptr,TRUE,FALSE,nullptr);assert(event);
        Arm();
    }
    void Arm(){
        ResetEvent(event);ov={};ov.hEvent=event;
        assert(ReadDirectoryChangesW(dir,bytes,sizeof(bytes),FALSE,
            FILE_NOTIFY_CHANGE_FILE_NAME|FILE_NOTIFY_CHANGE_LAST_WRITE|FILE_NOTIFY_CHANGE_SIZE|FILE_NOTIFY_CHANGE_CREATION|FILE_NOTIFY_CHANGE_ATTRIBUTES,
            nullptr,&ov,nullptr));
    }
    void Sample(){
        if(WaitForSingleObject(event,0)!=WAIT_OBJECT_0)return;
        DWORD n=0;
        assert(GetOverlappedResult(dir,&ov,&n,FALSE));
        if(n){
            size_t at=0;
            while(at<n){
                auto* info=reinterpret_cast<FILE_NOTIFY_INFORMATION*>(bytes+at);
                std::wstring name(info->FileName,info->FileNameLength/sizeof(wchar_t));
                ++events;
                if(name==L"wpndatabase.db-wal"){++wal;if(!seenAt)seenAt=GetTickCount64();}
                if(name==L"wpndatabase.db"){++db;if(!seenAt)seenAt=GetTickCount64();}
                if(name==L"wpndatabase.db-shm")++shm;
                if(!info->NextEntryOffset)break;
                at+=info->NextEntryOffset;
            }
        }
        Arm();
    }
    ~DirectoryProbe(){
        CancelIoEx(dir,&ov);DWORD ignored=0;GetOverlappedResult(dir,&ov,&ignored,TRUE);
        CloseHandle(event);CloseHandle(dir);
    }
};
void TouchWal(){
    // Synthetic-only relevant metadata event, independent of the fake stamp
    // supplied to the watcher. Does not change any WAL content.
    const auto path=dbPath+L"-wal";
    HANDLE file=CreateFileW(path.c_str(),FILE_WRITE_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,0,nullptr);
    assert(file!=INVALID_HANDLE_VALUE);
    FILETIME time{};GetSystemTimeAsFileTime(&time);
    assert(SetFileTime(file,nullptr,nullptr,&time));
    CloseHandle(file);
}
bool Commit(sqlite3* db,const char* label,DWORD timeout,bool touch=false){
    auto before=seen, q=queries.load();
    auto stamp=RealStamp();
    DirectoryProbe probe;
    Sql(db,"INSERT INTO Notification DEFAULT VALUES");
    const auto committed=GetTickCount64();
    if(touch)TouchWal();
    bool delivered=Wait([&]{probe.Sample();return seen>before;},timeout);
    std::cout<<label<<": "<<(delivered?"delivered":"not delivered")<<", latency="<<(delivered?seenAt-committed:timeout)
        <<"ms, query-to-message="<<(delivered&&seenAt>=hitAt.load()?seenAt-hitAt.load():0)
        <<"ms, read calls="<<queries.load()-q<<", file stamp changed="<<(stamp!=RealStamp())
        <<", direct directory probe DB/WAL="<<probe.db<<"/"<<probe.wal<<", SHM="<<probe.shm
        <<", first DB/WAL event="<<(probe.seenAt?probe.seenAt-committed:timeout)<<"ms\n";
    return delivered;
}
}

// Production watcher and timers above; only the backend is redirected to
// the synthetic SQLite file. No call can open the real notification store.
namespace sys {
int64_t NotifStamp() noexcept {return frozen.load()?123456:RealStamp();}
int64_t NotificationHighWater() noexcept {
    auto* db=Reader();
    if(!db)return -1;
    sqlite3_stmt* st=nullptr;
    int64_t id=-1;
    if(sqlite3_prepare_v2(db,"SELECT COALESCE(MAX(Id),0) FROM Notification",-1,&st,nullptr)==SQLITE_OK&&sqlite3_step(st)==SQLITE_ROW)
        id=sqlite3_column_int64(st,0);
    sqlite3_finalize(st);sqlite3_close(db);
    if(id>=0){latestRead=id;++baseline;}
    return id;
}
std::vector<Notif> ReadNewPillNotifs(int64_t after,size_t max,int64_t& high,bool* ok) noexcept {
    ++queries;
    if(ok)*ok=false;
    auto* db=Reader();
    if(!db)return {};
    sqlite3_stmt* st=nullptr;
    std::vector<Notif> rows;
    int result=SQLITE_ERROR;
    if(sqlite3_prepare_v2(db,"SELECT Id FROM Notification WHERE Id>?1 ORDER BY Id DESC LIMIT ?2",-1,&st,nullptr)==SQLITE_OK){
        sqlite3_bind_int64(st,1,after);sqlite3_bind_int64(st,2,static_cast<int64_t>(max));
        while((result=sqlite3_step(st))==SQLITE_ROW){
            Notif n;
            n.id=sqlite3_column_int64(st,0);n.app=L"Fixture";n.title=L"Synthetic";
            high=(std::max)(high,n.id);rows.push_back(std::move(n));
        }
    }
    sqlite3_finalize(st);sqlite3_close(db);
    if(result!=SQLITE_DONE)return {};
    if(ok)*ok=true;
    latestRead=high;
    if(!rows.empty())hitAt=GetTickCount64();
    return rows;
}
}

int wmain(int argc,wchar_t** argv){
    assert(argc==2);
    const auto home=fs::absolute(argv[1]);
    const auto dir=home/L"Microsoft"/L"Windows"/L"Notifications";
    assert(!fs::exists(home));
    assert(fs::create_directories(dir));
    assert(SetEnvironmentVariableW(L"LOCALAPPDATA",home.c_str()));
    dbPath=(dir/L"wpndatabase.db").wstring();
    dbUtf8=Utf8(dbPath);
    sqlite3* writer=nullptr;
    assert(sqlite3_open(dbUtf8.c_str(),&writer)==SQLITE_OK);
    Sql(writer,"PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA wal_autocheckpoint=0;"
        "CREATE TABLE Notification(Id INTEGER PRIMARY KEY); CREATE TABLE Other(Id INTEGER PRIMARY KEY);"
        "INSERT INTO Notification DEFAULT VALUES;");
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{};wc.lpfnWndProc=Sink;wc.hInstance=instance;wc.lpszClassName=L"CoveNoticePrivateFixture";
    assert(RegisterClassW(&wc));
    const auto hwnd=CreateWindowExW(0,wc.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,instance,nullptr);
    assert(hwnd);
    sys::NotifyWatch watch;
    Begin(watch,hwnd);
    assert(seen==0);
    bool append=Commit(writer,"WAL append",4500);
    Sql(writer,"PRAGMA wal_checkpoint(RESTART)");
    Sleep(220);
    bool reuse=Commit(writer,"checkpoint/WAL reuse",4500);
    watch.Stop();
    frozen=true;
    Begin(watch,hwnd);
    auto q=queries.load();
    Sql(writer,"INSERT INTO Other DEFAULT VALUES"); // a real WAL write, no new toast
    TouchWal();
    Wait([&]{return queries.load()>q;},500);
    Sleep(150);
    bool same=Commit(writer,"frozen metadata after empty event",3500,true);
    assert(same); // the exact event must not be rejected by same-stamp metadata
    Sleep(400); // bounded follow-up has finished
    q=queries.load();
    const auto unrelated=dir/L"unrelated.tmp";
    HANDLE marker=CreateFileW(unrelated.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    assert(marker!=INVALID_HANDLE_VALUE);
    const char byte='x';DWORD written=0;
    assert(WriteFile(marker,&byte,1,&written,nullptr)&&written==1);CloseHandle(marker);
    Sleep(3400); // includes existing 3sec fallback; frozen stamp has not changed
    std::cout<<"Unrelated directory write plus unchanged fallback: "<<queries.load()-q<<" read calls\n";
    assert(queries.load()==q);
    watch.Stop();
    activeWatch=nullptr;
    DestroyWindow(hwnd);
    assert(sqlite3_close(writer)==SQLITE_OK);
    std::cout<<"Observed append/reuse/frozen delivery: "<<append<<"/"<<reuse<<"/"<<same<<"\n";
    assert(append&&reuse);
}