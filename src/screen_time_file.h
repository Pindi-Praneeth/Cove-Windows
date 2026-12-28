#pragma once
#include "screen_time_daily.h"
#include <windows.h>
#include <vector>

namespace activity {
// The UI thread owns this store. An exclusive handle spans each session.
// A crash releases the lock. Only the committed name is ever loaded.
class DailyFile {
    HANDLE guard=INVALID_HANDLE_VALUE;
    std::vector<HANDLE> directories; // verified local components, no delete sharing
    std::wstring path;
    std::string previous;
    uint64_t lastCommitMs=0;
    bool Acquire();
public:
    DailyFile()=default;
    DailyFile(const DailyFile&)=delete;
    DailyFile& operator=(const DailyFile&)=delete;
    ~DailyFile(){Close();}
    void Close();
    uint64_t LastCommitMs()const{return lastCommitMs;}
    bool Start(bool fresh,int today,Ledger& target);
    bool Commit(const Ledger& data);
    bool Clear();
};
}
