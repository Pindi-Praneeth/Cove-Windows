#pragma once
#include "glyphs.h"
#include <string_view>

namespace cove::find_visual {
struct Visual {int icon;const wchar_t* label;};
constexpr wchar_t Lower(wchar_t c){return c>=L'A'&&c<=L'Z'?c+(L'a'-L'A'):c;}
constexpr bool Equal(std::wstring_view a,std::wstring_view b){
    if(a.size()!=b.size())return false;
    for(size_t i=0;i<a.size();++i)if(Lower(a[i])!=Lower(b[i]))return false;
    return true;
}
template<size_t N> constexpr bool OneOf(std::wstring_view ext,const std::wstring_view (&types)[N]){
    for(auto type:types)if(Equal(ext,type))return true;
    return false;
}
inline constexpr std::wstring_view images[]={L".png",L".jpg",L".jpeg",L".webp",L".gif",L".bmp",L".svg",L".ico",L".tiff",L".tif",L".heic",L".avif"};
inline constexpr std::wstring_view documents[]={L".doc",L".docx",L".rtf",L".txt",L".odt",L".xlsx",L".xls",L".csv",L".ods",L".pptx",L".ppt",L".odp",L".epub"};
inline constexpr std::wstring_view codes[]={L".c",L".cpp",L".cc",L".h",L".hpp",L".cs",L".rs",L".java",L".kt",L".py",L".js",L".jsx",L".ts",L".tsx",L".html",L".css",L".json",L".xml",L".yaml",L".yml",L".toml",L".sql",L".go",L".swift",L".sh",L".ps1",L".bat",L".cmd",L".md",L".ini",L".log"};
inline constexpr std::wstring_view archives[]={L".zip",L".7z",L".rar",L".tar",L".gz",L".xz",L".bz2",L".tgz"};
inline constexpr std::wstring_view audio[]={L".mp3",L".wav",L".flac",L".m4a",L".aac",L".ogg",L".opus",L".wma",L".aiff",L".mid",L".midi"};
inline constexpr std::wstring_view videos[]={L".mp4",L".mkv",L".mov",L".avi",L".webm",L".wmv",L".mpeg",L".mpg",L".m4v"};
constexpr Visual File(std::wstring_view name,bool directory,bool recent=false){
    if(directory)return {glyph::Folder,recent?L"Recent folder":L"Folder"};
    const auto slash=name.find_last_of(L"\\/");
    if(slash!=name.npos)name.remove_prefix(slash+1);
    const auto dot=name.find_last_of(L'.');
    const auto ext=dot==name.npos?std::wstring_view{}:name.substr(dot);
    // Metadata-only distinctions; no thumbnail providers, hydration or reads.
    if(OneOf(ext,images))return {glyph::Image,recent?L"Recent image":L"Image"};
    if(Equal(ext,L".pdf"))return {glyph::Note,recent?L"Recent PDF":L"PDF document"};
    if(Equal(ext,L".doc")||Equal(ext,L".docx"))return {glyph::File,recent?L"Recent Word document":L"Word document"};
    if(Equal(ext,L".xls")||Equal(ext,L".xlsx"))return {glyph::File,recent?L"Recent Excel workbook":L"Excel workbook"};
    if(Equal(ext,L".ppt")||Equal(ext,L".pptx"))return {glyph::File,recent?L"Recent PowerPoint":L"PowerPoint presentation"};
    if(OneOf(ext,codes))return {glyph::Keys,recent?L"Recent code / text":L"Code / text"};
    if(OneOf(ext,archives))return {glyph::Shelf,recent?L"Recent archive":L"Archive"};
    if(OneOf(ext,audio))return {glyph::Music,recent?L"Recent audio":L"Audio file"};
    if(OneOf(ext,videos))return {glyph::Movie,recent?L"Recent video":L"Video file"};
    if(OneOf(ext,documents))return {glyph::File,recent?L"Recent document":L"Document"};
    return {glyph::File,recent?L"Recent file":L"File"};
}
constexpr Visual App(std::wstring_view identity){
    constexpr std::wstring_view settings=L"::{4234d49b-0245-4df3-b780-3893943456e1}\\windows.immersivecontrolpanel_cw5n1h2txyewy!microsoft.windows.immersivecontrolpanel";
    // Explicit OS identity, not a user-controlled display-name guess.
    if(Equal(identity,settings))return {glyph::Settings,L"Windows Settings app"};
    return {glyph::Window,L"App"};
}
constexpr Visual WindowsSetting(){return {glyph::Settings,L"Windows settings page"};}
constexpr Visual CoveSetting(){return {glyph::Tune,L"Cove settings"};}
}
