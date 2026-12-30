#include "notify.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>

#include "notifs.h"
#include "notice_policy.h"

namespace sys {
namespace {

// Windows' own read-only notification database; no Cove history or new
// periodic worker. A specific DB/WAL change opens a bounded settle window.
// Win32 may delay file changes until cached writes flush. The 3s fallback
// stays at its original cadence and only reads on a changed metadata stamp.
constexpr size_t kReadMax = 20;
constexpr size_t kQueueMax = 4;
constexpr DWORD kChangeFilter=FILE_NOTIFY_CHANGE_FILE_NAME|FILE_NOTIFY_CHANGE_LAST_WRITE|
    FILE_NOTIFY_CHANGE_SIZE|FILE_NOTIFY_CHANGE_CREATION;

struct State {
    HWND hwnd = nullptr;
    UINT msg = 0;
    HANDLE dir = INVALID_HANDLE_VALUE;
    HANDLE change = nullptr;
    OVERLAPPED request{};
    alignas(DWORD) std::array<BYTE,4096> events{};
    bool watchPending=false; // scheduler protects pending overlapped request
    PTP_WAIT wait = nullptr;
    PTP_TIMER settle = nullptr, poll = nullptr;
    std::atomic<bool> live{true};
    std::mutex scheduler; // protects gate and timer/wait arming against Stop
    notice::Gate gate;
    notice::StampGate stamps;
    int64_t lastId = -1; // only the gate's single reader touches this and stamps
    std::mutex mu;
    std::deque<Toast> pending;
};

void ArmTimer(PTP_TIMER t,DWORD dueMs,DWORD periodMs) {
    ULARGE_INTEGER due;
    due.QuadPart = (ULONGLONG)(-(LONGLONG)dueMs * 10000);
    FILETIME ft = {due.LowPart,due.HighPart};
    SetThreadpoolTimer(t,&ft,periodMs,periodMs?1000:0);
}

void Schedule(State* s,notice::Arm arm) { // scheduler already locked
    if(arm!=notice::Arm::None&&s->settle)ArmTimer(s->settle,notice::Delay(arm),0);
}

bool Watch(State* s) { // scheduler already locked
    if(!s->wait||!s->change||s->watchPending)return false;
    if(!ResetEvent(s->change))return false;
    s->request={};s->request.hEvent=s->change;
    if(!ReadDirectoryChangesW(s->dir,s->events.data(),static_cast<DWORD>(s->events.size()),FALSE,
        kChangeFilter,nullptr,&s->request,nullptr))return false;
    s->watchPending=true;
    SetThreadpoolWait(s->wait,s->change,nullptr);
    return true;
}

bool RelevantEvents(const State& s,DWORD bytes) {
    // A zero-byte result means the OS discarded its change buffer. Force
    // one bounded read instead of treating that as "no changes."
    if(!bytes||bytes>s.events.size())return true;
    constexpr auto head=offsetof(FILE_NOTIFY_INFORMATION,FileName);
    size_t at=0;
    while(at<bytes){
        if(at%alignof(DWORD)||bytes-at<head)return true;
        const auto* e=reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(s.events.data()+at);
        const size_t n=e->FileNameLength;
        if(n%sizeof(wchar_t)||n>bytes-at-head)return true;
        if(notice::RelevantFile({e->FileName,n/sizeof(wchar_t)}))return true;
        const size_t next=e->NextEntryOffset;
        if(!next)break;
        if(next<head+n||next>bytes-at)return true;
        at+=next;
    }
    return false;
}

struct Result { bool ok=false, empty=false; };

Result Read(State* s,bool event) {
    const int64_t stamp=NotifStamp();
    const bool first=s->lastId<0;
    if(!first&&!s->stamps.Needs(stamp,event))return {true,false};
    if(first) {
        const auto high=NotificationHighWater();
        if(high<0)return {};
        s->lastId=high;
        s->stamps.Success(stamp);
        return {true,false};
    }
    bool ok=false;
    auto high=s->lastId;
    auto fresh=ReadNewPillNotifs(s->lastId,kReadMax,high,&ok);
    if(!ok)return {};
    if(!fresh.empty()&&s->live){
        {
            std::lock_guard lock(s->mu);
            for(auto it=fresh.rbegin();it!=fresh.rend();++it){
                s->pending.push_back(Toast{std::move(it->app),std::move(it->title),std::move(it->body)});
                while(s->pending.size()>kQueueMax)s->pending.pop_front();
            }
        }
        if(s->live&&IsWindow(s->hwnd))PostMessageW(s->hwnd,s->msg,0,0);
    }
    s->lastId=high;
    s->stamps.Success(stamp);
    // A WAL event may precede commit. Only an event-driven empty read
    // receives one confirmation; idle periodic reads never arm another.
    return {true,fresh.empty()};
}

void CALLBACK OnTimer(PTP_CALLBACK_INSTANCE,PVOID ctx,PTP_TIMER timer) {
    auto* s=static_cast<State*>(ctx);
    const bool fromSettle=timer==s->settle;
    {
        std::lock_guard lock(s->scheduler);
        if(!s->live||!s->gate.Begin(fromSettle))return;
    }
    Result result;
    try { result=Read(s,fromSettle); } catch (...) {}
    {
        std::lock_guard lock(s->scheduler);
        const auto arm=s->gate.Finished(result.ok,fromSettle,result.empty);
        if(s->live)Schedule(s,arm);
    }
}

void CALLBACK OnChange(PTP_CALLBACK_INSTANCE,PVOID ctx,PTP_WAIT,TP_WAIT_RESULT) {
    auto* s=static_cast<State*>(ctx);
    std::lock_guard lock(s->scheduler);
    if(!s->live||!s->watchPending)return;
    DWORD bytes=0;
    const bool ok=GetOverlappedResult(s->dir,&s->request,&bytes,FALSE)!=FALSE;
    const DWORD error=ok?ERROR_SUCCESS:GetLastError();
    if(error==ERROR_IO_INCOMPLETE){SetThreadpoolWait(s->wait,s->change,nullptr);return;}
    s->watchPending=false;
    const bool overflow=error==ERROR_NOTIFY_ENUM_DIR;
    const bool relevant=overflow||(ok&&RelevantEvents(*s,bytes));
    // Continue using the same buffered directory handle. The kernel keeps
    // changes between requests; no -shm or unrelated file wakes SQLite.
    if(ok||overflow)Watch(s);
    if(relevant)Schedule(s,s->gate.Changed());
    // On an unrecoverable watch error, the existing safety timer remains.
}

} // namespace

struct NotifyWatch::Impl { std::shared_ptr<State> s; };

NotifyWatch::NotifyWatch() = default;
NotifyWatch::~NotifyWatch() { Stop(); }

void NotifyWatch::Start(HWND notify,UINT msg) {
    if(impl)return;
    auto s=std::make_shared<State>();
    s->hwnd=notify;
    s->msg=msg;
    wchar_t dir[MAX_PATH]={};
    const DWORD n=ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\Microsoft\\Windows\\Notifications",dir,MAX_PATH);
    if(n&&n<=MAX_PATH){
        s->dir=CreateFileW(dir,FILE_LIST_DIRECTORY,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
            nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OVERLAPPED,nullptr);
        if(s->dir!=INVALID_HANDLE_VALUE)s->change=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    }
    s->settle=CreateThreadpoolTimer(OnTimer,s.get(),nullptr);
    s->poll=CreateThreadpoolTimer(OnTimer,s.get(),nullptr);
    if(s->change&&s->settle)s->wait=CreateThreadpoolWait(OnChange,s.get(),nullptr);
    impl=std::make_shared<Impl>(Impl{s});
    bool watched=false;
    {
        std::lock_guard lock(s->scheduler);
        watched=Watch(s.get());
        if(s->settle){s->gate.Changed();ArmTimer(s->settle,1,0);}
        if(s->poll)ArmTimer(s->poll,s->settle?notice::kPollMs:1,notice::kPollMs);
    }
    if(!watched&&!s->poll)Stop();
}

void NotifyWatch::Stop() {
    if(!impl)return;
    State* s=impl->s.get();
    {
        std::lock_guard lock(s->scheduler);
        s->live=false;
    }
    if(s->wait){
        SetThreadpoolWait(s->wait,nullptr,nullptr);
        WaitForThreadpoolWaitCallbacks(s->wait,TRUE);
        CloseThreadpoolWait(s->wait);
    }
    if(s->watchPending){
        CancelIoEx(s->dir,&s->request);
        DWORD ignored=0;
        GetOverlappedResult(s->dir,&s->request,&ignored,TRUE); // buffer/OVERLAPPED outlive cancellation
        s->watchPending=false;
    }
    for(PTP_TIMER t:{s->settle,s->poll}){
        if(!t)continue;
        SetThreadpoolTimer(t,nullptr,0,0);
        WaitForThreadpoolTimerCallbacks(t,TRUE);
        CloseThreadpoolTimer(t);
    }
    if(s->change)CloseHandle(s->change);
    if(s->dir!=INVALID_HANDLE_VALUE)CloseHandle(s->dir);
    impl.reset();
}

bool NotifyWatch::Pop(Toast& out) {
    if(!impl)return false;
    std::lock_guard lock(impl->s->mu);
    if(impl->s->pending.empty())return false;
    out=std::move(impl->s->pending.front());
    impl->s->pending.pop_front();
    return true;
}

bool NotifyWatch::More() const {
    if(!impl)return false;
    std::lock_guard lock(impl->s->mu);
    return !impl->s->pending.empty();
}

} // namespace sys