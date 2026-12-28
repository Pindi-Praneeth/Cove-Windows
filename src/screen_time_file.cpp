#include "screen_time_file.h"
#include "verification.h"
#include <wincrypt.h>
#include <dpapi.h>
#include <shlobj.h>
#include <chrono>
#include <cstring>

namespace activity {
namespace {
constexpr size_t MaxEnvelope=MaxDailyBytes+16384;

// All file content is read from an already verified, no-follow disk handle.
// Reject directory/reparse/hardlink data entries, rather than following or
// mutating a redirected target. A hostile process running as this same
// Windows user is not an isolation boundary.
bool Regular(HANDLE file) {
    BY_HANDLE_FILE_INFORMATION info{};
    return file!=INVALID_HANDLE_VALUE && GetFileType(file)==FILE_TYPE_DISK &&
           GetFileInformationByHandle(file,&info) && info.nNumberOfLinks==1 &&
           !(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}
bool HoldDirectory(const std::wstring& name,std::vector<HANDLE>& held) {
    HANDLE h=CreateFileW(name.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,
                         OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(h==INVALID_HANDLE_VALUE)return false;
    BY_HANDLE_FILE_INFORMATION info{};
    if(GetFileType(h)!=FILE_TYPE_DISK || !GetFileInformationByHandle(h,&info) ||
       !(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) || (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)){
        CloseHandle(h);return false;
    }
    held.push_back(h); // no delete sharing, while storage is enabled
    return true;
}
bool Absent(const std::wstring& name) {
    HANDLE h=CreateFileW(name.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                         nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(h==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND;
    CloseHandle(h);return false;
}
bool ReadDaily(const std::wstring& name,std::string& out) {
    HANDLE h=CreateFileW(name.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    if(h==INVALID_HANDLE_VALUE)return false;
    LARGE_INTEGER size{};
    bool ok=Regular(h)&&GetFileSizeEx(h,&size)&&size.QuadPart>0&&
            static_cast<uint64_t>(size.QuadPart)<=MaxEnvelope;
    std::string bytes;
    if(ok){
        bytes.resize(static_cast<size_t>(size.QuadPart));DWORD count=0;
        ok=ReadFile(h,bytes.data(),static_cast<DWORD>(bytes.size()),&count,nullptr)&&count==bytes.size();
    }
    CloseHandle(h);
    if(ok)out=std::move(bytes);
    return ok;
}
bool DeleteVerified(HANDLE h) {
    FILE_DISPOSITION_INFO disposition{TRUE};
    return Regular(h)&&SetFileInformationByHandle(h,FileDispositionInfo,&disposition,static_cast<DWORD>(sizeof(disposition)));
}
bool RemoveDaily(const std::wstring& name) {
    HANDLE h=CreateFileW(name.c_str(),DELETE|FILE_READ_ATTRIBUTES,FILE_SHARE_READ,nullptr,
                         OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(h==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND;
    const bool removed=DeleteVerified(h);
    return CloseHandle(h)&&removed;
}
bool RenameDaily(HANDLE h,const std::wstring& name,bool replace) {
    if(!Regular(h)||name.empty()||name.size()>32767)return false;
    const size_t bytes=name.size()*sizeof(wchar_t);
    const size_t total=sizeof(FILE_RENAME_INFO)+bytes+sizeof(wchar_t);
    auto* info=static_cast<FILE_RENAME_INFO*>(HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,total));
    if(!info)return false;
    info->ReplaceIfExists=replace;
    info->RootDirectory=nullptr; // destination is the absolute name in held local directory
    info->FileNameLength=static_cast<DWORD>(bytes);
    std::memcpy(info->FileName,name.data(),bytes);
    const BOOL renamed=SetFileInformationByHandle(h,FileRenameInfo,info,static_cast<DWORD>(total));
    HeapFree(GetProcessHeap(),0,info);
    return renamed!=FALSE;
}
struct CommitTimer {
    uint64_t& milliseconds;
    std::chrono::steady_clock::time_point began=std::chrono::steady_clock::now();
    ~CommitTimer(){milliseconds=static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-began).count());}
};
bool ProtectDaily(std::string& input,std::string& result,bool encrypt) {
    if(input.empty() || input.size()>MaxEnvelope)return false;
    char purpose[]="Cove.Daily.v1";
    DATA_BLOB salt{static_cast<DWORD>(sizeof purpose),reinterpret_cast<BYTE*>(purpose)};
    const size_t skip=encrypt?0:4;
    if(!encrypt){
        std::string length;
        if(input.size()<=skip)return false;
        Put(length,static_cast<uint32_t>(input.size()-skip));
        if(input.compare(0,skip,length)!=0)return false;
    }
    DATA_BLOB in{static_cast<DWORD>(input.size()-skip),reinterpret_cast<BYTE*>(input.data()+skip)},out{};
    const BOOL ok=encrypt ?
        CryptProtectData(&in,L"Cove daily totals",&salt,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out) :
        CryptUnprotectData(&in,nullptr,&salt,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out);
    if(!ok)return false;
    if(out.cbData && out.cbData<=MaxEnvelope-4){
        if(encrypt)Put(result,out.cbData);
        result.append(reinterpret_cast<char*>(out.pbData),out.cbData);
    }
    SecureZeroMemory(out.pbData,out.cbData);
    LocalFree(out.pbData);
    return !result.empty();
}
}

bool DailyFile::Acquire() {
    if(guard!=INVALID_HANDLE_VALUE)return true;
    auto fail=[&]{Close();return false;};
    std::wstring base=verification::root;
    if(base.empty()){
        PWSTR folder=nullptr;
        if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,KF_FLAG_DONT_VERIFY,nullptr,&folder)))return false;
        base=folder;
        CoTaskMemFree(folder);
    }
    if(base.size()<4 || base[1]!=L':' || base[2]!=L'\\' ||
       GetDriveTypeW(base.substr(0,3).c_str())!=DRIVE_FIXED)return false;
    for(size_t pos=3;;){
        const auto end=base.find(L'\\',pos);
        const auto part=base.substr(pos,end==std::wstring::npos?end:end-pos);
        if(part.empty()||part==L"."||part==L".."||part.find(L':')!=std::wstring::npos||
           !HoldDirectory(base.substr(0,end),directories))return fail();
        if(end==std::wstring::npos)break;
        pos=end+1;
    }
    const auto dir=base+L"\\Cove";
    if(!CreateDirectoryW(dir.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS)return fail();
    if(!HoldDirectory(dir,directories))return fail();
    path=dir+L"\\screentime-daily.v1";
    guard=CreateFileW((path+L".lock").c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,
                      FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(!Regular(guard))return fail();
    return true;
}

void DailyFile::Close() {
    if(guard!=INVALID_HANDLE_VALUE)CloseHandle(guard);
    guard=INVALID_HANDLE_VALUE;
    for(auto it=directories.rbegin();it!=directories.rend();++it)CloseHandle(*it);
    directories.clear();
    previous.clear();
    path.clear();
    lastCommitMs=0;
}

bool DailyFile::Start(bool fresh,int today,Ledger& target) {
    if(guard!=INVALID_HANDLE_VALUE || !Acquire())return false;
    Ledger next;
    next.today=today;
    auto fail=[&]{Close();return false;};
    if(fresh){
        if(!Absent(path))return fail();
        next.dirty=true;
    } else {
        std::string plain;
        if(!ReadDaily(path,previous) || !ProtectDaily(previous,plain,false))return fail();
        const bool decoded=Decode(plain,today,next);
        SecureZeroMemory(plain.data(),plain.size());
        if(!decoded)return fail();
    }
    if(!RemoveDaily(path+L".tmp") || (next.dirty && !Commit(next)))return fail();
    next.enabled=true;
    next.dirty=false;
    target=std::move(next);
    return true;
}

bool DailyFile::Commit(const Ledger& data) {
    CommitTimer timer{lastCommitMs};
    if(guard==INVALID_HANDLE_VALUE)return false;
    std::string plain,blob;
    if(!Encode(data,plain))return false;
    const bool ok=ProtectDaily(plain,blob,true);
    SecureZeroMemory(plain.data(),plain.size());
    if(!ok)return false;
    // Verify the previously committed state immediately before replacing it.
    // This is an ordinary concurrent-write guard, not a boundary against a
    // malicious same-user process changing the destination name at this instant.
    const auto tmp=path+L".tmp";
    HANDLE file=CreateFileW(tmp.c_str(),GENERIC_WRITE|FILE_READ_ATTRIBUTES|DELETE,0,nullptr,CREATE_NEW,
                            FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_WRITE_THROUGH,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    DWORD written=0;
    bool saved=Regular(file)&&WriteFile(file,blob.data(),static_cast<DWORD>(blob.size()),&written,nullptr)&&
               written==blob.size()&&FlushFileBuffers(file);
    if(saved){
        if(previous.empty())saved=Absent(path);
        else {std::string current;saved=ReadDaily(path,current)&&current==previous;}
    }
    // Rename the verified temp handle itself, never a reopened temporary
    // path. Same-directory replacement preserves the previous entry on failure.
    if(saved)saved=RenameDaily(file,path,!previous.empty());
    if(!saved)DeleteVerified(file);
    CloseHandle(file);
    if(!saved)return false;
    previous=std::move(blob);
    return true;
}

bool DailyFile::Clear() {
    if(!Acquire())return false;
    const bool removed=RemoveDaily(path+L".tmp") && RemoveDaily(path);
    Close();
    return removed;
}
}
