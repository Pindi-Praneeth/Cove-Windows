#pragma once
#include <windows.h>
#include <memory>
#include <string>
#include <vector>
#ifdef COVE_FIND_FIXTURE
#include <functional>
#endif

namespace cove::indexed {
enum class Target {File,StartApp,ShellApp,Setting,Recent,Website};
struct Hit {
    std::wstring path,name;
    bool directory=false, application=false;
    Target target=Target::File;
    std::shared_ptr<void> nativeItem; // OS-created AppsFolder PIDL; never parsed from user text
    int row=-1; // identity within this result, stable when late apps reorder rows
};
// Copied from a deliberate, already-rendered result. The drawer validates
// its visit, query and identity again before dispatch at a committed frame.
struct LaunchRequest {
    Hit hit;
    std::wstring query;
    int visit=0,id=0;
};
enum class Status {Idle,Pending,Ready,Unavailable};
struct Result {
    Status status=Status::Idle;
    std::vector<Hit> hits;
    bool indexUnavailable=false;
    bool appsPending=false;
    bool filesPending=false;
    int nextRow=0; // high-water identity, including rows dropped by a cap
};
class Find {
public:
    Find()=default;
#ifdef COVE_FIND_FIXTURE
    // Only compiled into the standalone synthetic benchmark/test executable.
    struct Fixture {
        std::vector<Hit> start,apps;
        std::function<Result(const std::wstring&,bool,const std::function<bool()>&)> files;
        bool staged=true;
    };
    explicit Find(std::shared_ptr<const Fixture> fixture):fixture_(std::move(fixture)){}
#endif
    ~Find();
    Find(const Find&)=delete;
    Find& operator=(const Find&)=delete;
    // UI thread only. Requests with the same normalized text share one result.
    void Request(const std::wstring&,HWND,UINT);
    std::shared_ptr<const Result> Snapshot(const std::wstring&) const;
    void Invalidate(); // invalidate typed query, retain visit-local cache
    void Cancel(); // leave Find: clear results and cached queries
private:
#ifdef COVE_FIND_FIXTURE
    std::shared_ptr<const Fixture> fixture_;
#endif
    struct State;
    std::shared_ptr<State> state_;
};
std::wstring FileUrlPath(const std::wstring&); // local drive paths only
bool Open(HWND,const Hit&);
// Synthetic-test seam: never discover the real Recent directory in tests.
std::vector<Hit> RecentMatchesAt(const std::wstring& folder,const std::wstring& query);
}
