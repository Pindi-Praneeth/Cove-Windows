// Local-only artwork: existing launcher/cache images and user-selected covers.
// There is deliberately no HTTP transport, title search, credential or relay path.
#include "games.h"
#include "game_art_policy.h"
#include "shelf_impl.h"

namespace sys::games {
std::wstring CoverFile(const std::wstring& key) {
    if (!game_art::ValidCoverKey(key)) return {};
    std::wstring dir = shelfio::Dir();
    return dir.empty() ? L"" : dir + L"\\gamecovers\\" + key + L".jpg";
}
}
