#pragma once
#include "indexed_find.h"
#include <functional>
namespace cove::indexed {
using CurrentQuery=std::function<bool()>;
std::vector<Hit> StartApps(const CurrentQuery&);
std::vector<Hit> ShellApps(const CurrentQuery&);
std::vector<Hit> WindowsSettings(const std::wstring& query);
Result EnrichApps(Result first,const std::vector<Hit>& apps,const std::wstring& query);
std::vector<Hit> RecentFiles(const std::wstring& query,const CurrentQuery&);
std::vector<Hit> MatchApps(const std::vector<Hit>&,const std::wstring&,size_t limit);
bool OpenCatalogTarget(HWND,const Hit&);
bool AppTargetValid(const Hit&); // validate OS item identity/parent without opening
bool RecentTargetAllowed(const std::wstring&);
}
