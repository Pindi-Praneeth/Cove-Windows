#pragma once
#include "indexed_find.h"
#include <cstdint>
namespace cove::find_art::source {
using Pixels=std::shared_ptr<const std::vector<uint32_t>>;
enum class Route {None,ShortcutResource,PackageLogo,ShellCache,FileType,StockFileType};
struct Loaded {Pixels pixels;Route route=Route::None;};
// Call only on an MTA worker. Never launches an app or resolves a link.
Loaded Load(const indexed::Hit& hit,int px=32);
// Association metadata only. Accepts a normalized extension, never a file path.
Loaded FileType(const std::wstring& extension,int px=32);
// Already-observed executable identity only; caller validates provenance first.
Pixels LocalExecutable(const std::wstring& path,int px=32);
// Registered package identity observed from Windows; call on MTA only.
Pixels LocalPackageApp(const std::wstring& aumid,int px=32);
// Deterministic test seam for a temporary synthetic link. Production Load
// first verifies that the shortcut is below a known Start Programs root.
Pixels LocalShortcut(const std::wstring& path,int px=32);
}
