#include "sys.h"
// Cove has no release feed. Never fetch or install an upstream executable.
namespace sys {
struct Updater::Impl {};
Updater::Updater() = default;
Updater::~Updater() = default;
void Updater::Check(HWND, UINT, bool) {}
std::wstring Updater::Applied() const { return {}; }
bool StartUpdate(bool){ return false; }
bool ApplyUpdate(const wchar_t*){ return false; }
bool HandOffUpdate(const wchar_t*){ return false; }
bool FinishUpdate(const wchar_t*){ return false; }
}
