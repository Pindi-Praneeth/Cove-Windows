#pragma once
// Windows' own notifications, as apps from the store show them: Cove' name and icon, and buttons that act.
// A button opens an cove: link; windows starts us with it, and that start hands the word to the copy already running.
#include <string>
#include <vector>

namespace toast {

constexpr wchar_t kAppId[] = L"Cove.Preview.Local"; // windows ties notifications to this, through the start menu shortcut that carries it
constexpr wchar_t kScheme[] = L"cove-preview"; // the links the buttons open

struct Button {
    std::wstring label, action; // the action becomes cove:<action>
};

bool Show(const std::wstring& title, const std::wstring& body, const std::vector<Button>& buttons = {}, bool stay = false); // stay: until it's answered; false when windows won't take it
void Register(const std::wstring& exe); // the cove: links open this exe; kept pointing at it
std::wstring Action(const wchar_t* commandLine); // what an cove: link asked for, empty if it isn't one

}
