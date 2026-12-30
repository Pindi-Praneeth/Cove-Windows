#pragma once
#include "shelf_collections.h"
#include <string_view>
#include <utility>
namespace sys::shelfmeta {
// Only an observed process image path is supplied here. Do not retain that
// path: use a bounded canonical label for known installation layouts. Helium
// upstream's Windows builds deliberately retain chrome.exe (#159 and #374).
// An unidentified chrome.exe is not proof of Google Chrome.
inline std::wstring OwnerSourceFromPath(const std::wstring& path){
    auto basename=Source(path);
    if(Lower(basename)!=L"chrome")return basename;
    auto low=Lower(path);
    // Accept local Windows paths only; do not infer from URLs, arbitrary
    // filename fragments or a user-visible window title.
    if(low.size()<7||low[1]!=L':'||low[2]!=L'\\'||
       low[0]<L'a'||low[0]>L'z'||!low.ends_with(L"\\chrome.exe"))return L"chrome-unverified";
    if(low.ends_with(L"\\imput\\helium\\application\\chrome.exe"))return L"helium";
    if(low.ends_with(L"\\google\\chrome\\application\\chrome.exe"))return L"chrome";
    if(low.ends_with(L"\\chromium\\application\\chrome.exe"))return L"chromium";
    // Official portable release folders use helium_<version>_<arch>-windows.
    const auto end=low.find_last_of(L'\\');
    const auto start=low.find_last_of(L'\\',end-1);
    if(start==std::wstring::npos)return L"chrome-unverified";
    const std::wstring_view dir(low.data()+start+1,end-start-1);
    constexpr std::wstring_view prefix=L"helium_";
    if(dir.starts_with(prefix)){
        auto rest=dir.substr(prefix.size());
        const auto split=rest.find(L'_');
        if(split!=std::wstring_view::npos){
            const auto version=rest.substr(0,split),arch=rest.substr(split+1);
            if(!version.empty()&&version.front()>=L'0'&&version.front()<=L'9'&&
                version.back()>=L'0'&&version.back()<=L'9'&&
                version.find(L'.')!=std::wstring_view::npos&&
                version.find_first_not_of(L"0123456789.")==std::wstring_view::npos&&
                (arch==L"x64-windows"||arch==L"arm64-windows"||arch==L"x86-windows"))return L"helium";
        }
    }
    return L"chrome-unverified";
}
// Clipboard owner evidence is not a website, window title or original author.
// Known exact executable basenames map to presentation only; unknowns remain exact.
enum class OwnerKind{Unavailable,Relay,App,Browser,Files,Editor,Chat,Terminal,DropUnknown,DropContext};
struct OwnerPresentation{std::wstring label;OwnerKind kind;};
inline OwnerPresentation DescribeOwner(const std::wstring& source) {
    const auto basename=Source(source);
    if(basename.empty())return {L"Source unavailable",OwnerKind::Unavailable};
    const auto low=Lower(basename);
    // Colons cannot occur in an executable basename. These are deliberate
    // provenance tags, never evidence of the actual OLE source process.
    if(low==L"drop:unknown")return {L"Dropped · source unknown",OwnerKind::DropUnknown};
    constexpr std::wstring_view prefix=L"drop:active:";
    if(low.starts_with(prefix)){
        const auto app=basename.substr(prefix.size());
        if(app.empty()||app.find(L':')!=std::wstring::npos||PrivateApp(app))
            return {L"Dropped · source unknown",OwnerKind::DropUnknown};
        const auto owner=DescribeOwner(app);
        if(owner.kind==OwnerKind::Unavailable||owner.kind==OwnerKind::Relay)
            return {L"Dropped · source unknown",OwnerKind::DropUnknown};
        return {owner.label+L" active during drop",OwnerKind::DropContext};
    }
    struct App{const wchar_t* exe;const wchar_t* label;OwnerKind kind;};
    using K=OwnerKind;
    for(const App& app:{
        App{L"chrome",L"Google Chrome",K::Browser},App{L"helium",L"Helium",K::Browser},App{L"chromium",L"Chromium",K::Browser},
        App{L"chrome-unverified",L"Chromium-based browser",K::Browser},App{L"msedge",L"Microsoft Edge",K::Browser},App{L"firefox",L"Firefox",K::Browser},
        App{L"opera",L"Opera",K::Browser},App{L"brave",L"Brave",K::Browser},App{L"zen",L"Zen",K::Browser},App{L"vivaldi",L"Vivaldi",K::Browser},
        App{L"explorer",L"File Explorer",K::Files},App{L"rustyfiles",L"Rusty Files",K::Files},App{L"files.app",L"Files",K::Files},
        App{L"notepad",L"Notepad",K::Editor},App{L"code",L"Visual Studio Code",K::Editor},App{L"slack",L"Slack",K::Chat},
        App{L"winword",L"Microsoft Word",K::Editor},App{L"excel",L"Microsoft Excel",K::Editor},
        App{L"whatsapp",L"WhatsApp",K::Chat},App{L"msedgewebview2",L"Microsoft Edge WebView2",K::Relay},
        App{L"windowsterminal",L"Windows Terminal",K::Terminal},App{L"microsoft.photos",L"Microsoft Photos",K::App},
        App{L"snippingtool",L"Snipping Tool",K::App},App{L"applicationframehost",L"Windows app host",K::Relay},App{L"runtimebroker",L"Windows runtime broker",K::Relay},
        App{L"rdpclip",L"Remote clipboard",K::Relay},App{L"dllhost",L"Windows COM host",K::Relay},
        App{L"svchost",L"Windows service host",K::Relay},App{L"ctfmon",L"Windows text service",K::Relay},
        App{L"textinputhost",L"Windows text input",K::Relay}})
        if(low==app.exe)return {app.label,app.kind};
    return {basename,K::App};
}
inline std::wstring SourceLabel(const std::wstring& source){return DescribeOwner(source).label;}
inline std::wstring SourceShort(const std::wstring& source){
    auto p=DescribeOwner(source);
    if(p.kind==OwnerKind::Unavailable||p.kind==OwnerKind::DropUnknown||p.kind==OwnerKind::DropContext)return p.label;
    if(p.kind==OwnerKind::Relay)return p.label+L" · app unknown";
    return L"Via "+p.label;
}
// Compact observed-owner label only; uncertain and contextual evidence
// remains explicitly qualified in Preview instead of a guessed card source.
inline std::wstring SourceCardLabel(const std::wstring& source){
    const auto p=DescribeOwner(source);
    if(p.kind==OwnerKind::Unavailable||p.kind==OwnerKind::Relay||
       p.kind==OwnerKind::DropUnknown||p.kind==OwnerKind::DropContext)return {};
    const auto low=Lower(Source(source));
    if(low==L"chrome-unverified")return {};
    if(low==L"chrome")return L"Chrome";
    if(low==L"msedge")return L"Edge";
    if(low==L"winword")return L"Word";
    if(low==L"excel")return L"Excel";
    if(low==L"code")return L"VS Code";
    return p.label;
}
inline std::wstring SourceDetail(const std::wstring& source){
    auto p=DescribeOwner(source);
    if(p.kind==OwnerKind::Unavailable||p.kind==OwnerKind::DropUnknown)return p.label;
    if(p.kind==OwnerKind::DropContext)return p.label+L" (not verified origin)";
    if(p.kind==OwnerKind::Relay)return L"Clipboard owner: "+p.label+L" (original app unknown)";
    return L"Clipboard owner: "+p.label;
}
// Only exact, documented package families; IDs never persisted. No inference
// from arbitrary package strings or foreground windows. Existing basename wins.
inline std::wstring PackageSource(const std::wstring& family){
    const auto low=Lower(family);
    if(low==L"microsoft.windowsterminal_8wekyb3d8bbwe")return L"windowsterminal";
    if(low==L"microsoft.windows.photos_8wekyb3d8bbwe")return L"microsoft.photos";
    if(low==L"microsoft.screensketch_8wekyb3d8bbwe")return L"snippingtool";
    return {};
}
// A saved notification-time owner is usable only for exactly that nonzero
// clipboard sequence. If unavailable, one current-owner observation may help.
template<class ReadOwner> std::wstring SequenceOwner(uint32_t sequence,uint32_t snapSequence,const std::wstring& snap,ReadOwner read){
    if(!sequence)return {};
    if(sequence==snapSequence&&!snap.empty())return snap;
    return read();
}
// Deduplicated cards move to the latest accepted addition. An unknown new
// owner cannot inherit a previous source and imply a false attribution.
inline std::wstring LatestOwner(std::wstring incoming){return Source(std::move(incoming));}
inline std::wstring DropSource(const std::wstring& entry,const std::wstring& release,bool sameWindowProcess){
    const auto a=Source(entry),b=Source(release);
    if(!sameWindowProcess||a.empty()||Lower(a)!=Lower(b)||a.find(L':')!=std::wstring::npos||PrivateApp(a))return L"drop:unknown";
    const auto kind=DescribeOwner(a).kind;
    if(kind==OwnerKind::Relay||kind==OwnerKind::Unavailable||a.size()>kSourceMax-12)return L"drop:unknown";
    return L"drop:active:"+a;
}
// Only use a process path when its basename matches the observed owner.
// The path itself is kept in the short-lived job, never on a card or on disk.
inline uint64_t OwnerIconSignature(const std::wstring& source,const std::wstring& path){
    if(source.empty()||path.size()<7||path.size()>32767||path[1]!=L':'||path[2]!=L'\\'||
       !((path[0]>=L'A'&&path[0]<=L'Z')||(path[0]>=L'a'&&path[0]<=L'z'))||
       Lower(OwnerSourceFromPath(path))!=Lower(Source(source))||PrivateApp(source))return 0;
    const auto kind=DescribeOwner(source).kind;
    if(kind==OwnerKind::Relay||kind==OwnerKind::Unavailable||kind==OwnerKind::DropContext||kind==OwnerKind::DropUnknown)return 0;
    const auto low=Lower(path);
    if(!low.ends_with(L".exe"))return 0;
    uint64_t h=1469598103934665603ull;
    for(wchar_t ch:low)h=(h^static_cast<uint32_t>(ch))*1099511628211ull;
    return h?h:1;
}
// Historical cards can recover presentation only for a small set of
// canonical installed apps. A label, unverified Chromium owner, drop tag or
// arbitrary executable name is not permission to search the local filesystem.
inline bool PackageOwnerId(std::wstring_view family,std::wstring_view id){
    if(family.empty()||family.size()>255||id.size()>512||id.size()<=family.size()+1||
       id[family.size()]!=L'!')return false;
    if(Lower(std::wstring(id.substr(0,family.size())))!=Lower(std::wstring(family)))return false;
    const auto separator=family.find_last_of(L'_');
    if(separator==family.npos||family.size()-separator-1!=13)return false;
    for(const auto c:id)if(!((c>=L'a'&&c<=L'z')||(c>=L'A'&&c<=L'Z')||(c>=L'0'&&c<=L'9')||c==L'.'||c==L'_'||c==L'-'||c==L'!'))return false;
    return id.find(L'!')==family.size()&&id.find(L'!',family.size()+1)==id.npos;
}
inline uint64_t PackageOwnerIconSignature(const std::wstring& source,const std::wstring& id){
    const auto kind=DescribeOwner(source).kind;
    if(PrivateApp(source)||kind==OwnerKind::Relay||kind==OwnerKind::Unavailable||
       kind==OwnerKind::DropContext||kind==OwnerKind::DropUnknown)return 0;
    const auto split=id.find(L'!');
    if(split==id.npos||!PackageOwnerId(std::wstring_view(id).substr(0,split),id))return 0;
    uint64_t h=1099511628211ull;
    for(wchar_t c:Lower(id))h=(h^static_cast<uint32_t>(c))*1099511628211ull;
    return h?h:1;
}
// Historical cards can only recover precisely known registered package IDs.
// New copy events use the observed package AUMID for all packaged applications.
inline const wchar_t* InstalledOwnerPackageId(const std::wstring& key){
    if(key==L"snippingtool")return L"Microsoft.ScreenSketch_8wekyb3d8bbwe!App";
    if(key==L"microsoft.photos")return L"Microsoft.Windows.Photos_8wekyb3d8bbwe!App";
    if(key==L"windowsterminal")return L"Microsoft.WindowsTerminal_8wekyb3d8bbwe!App";
    return nullptr;
}
inline const wchar_t* InstalledOwnerIconExe(const std::wstring& key){
    if(key==L"firefox")return L"firefox.exe";
    if(key==L"chrome"||key==L"helium")return L"chrome.exe";
    if(key==L"msedge")return L"msedge.exe";
    if(key==L"winword")return L"WINWORD.EXE";
    if(key==L"excel")return L"EXCEL.EXE";
    if(key==L"code")return L"Code.exe";
    if(key==L"rustyfiles")return L"rustyfiles.exe";
    return nullptr;
}
inline const wchar_t* InstalledOwnerIconSuffix(const std::wstring& key){
    if(key==L"firefox")return L"\\Mozilla Firefox\\firefox.exe";
    if(key==L"chrome")return L"\\Google\\Chrome\\Application\\chrome.exe";
    if(key==L"helium")return L"\\imput\\Helium\\Application\\chrome.exe";
    if(key==L"msedge")return L"\\Microsoft\\Edge\\Application\\msedge.exe";
    if(key==L"winword")return L"\\Microsoft Office\\root\\Office16\\WINWORD.EXE";
    if(key==L"excel")return L"\\Microsoft Office\\root\\Office16\\EXCEL.EXE";
    if(key==L"code")return L"\\Microsoft VS Code\\Code.exe";
    if(key==L"rustyfiles")return L"\\RustyFiles\\rustyfiles.exe";
    return nullptr;
}
inline bool InstalledOwnerIconPath(const std::wstring& key,const std::wstring& path){
    const auto* suffix=InstalledOwnerIconSuffix(key);
    return suffix&&OwnerIconSignature(key,path)&&Lower(path).ends_with(Lower(suffix));
}
inline bool ImageUri(std::wstring value) {
    auto a=value.find_first_not_of(L" \t\r\n"),b=value.find_last_not_of(L" \t\r\n");
    if(a==std::wstring::npos||b-a+1>2048)return false;
    value=Lower(value.substr(a,b-a+1));
    if(value.find_first_of(L" \t\r\n?#@%\\\"'<>")!=std::wstring::npos||LooksSensitive(value))return false;
    auto start=value.starts_with(L"https://")?8u:value.starts_with(L"http://")?7u:0u;
    if(!start)return false;
    auto slash=value.find(L'/',start);
    if(slash==std::wstring::npos||slash==start||value.substr(start,slash-start).find(L'.')==std::wstring::npos)return false;
    for(const wchar_t* ext:{L".png",L".jpg",L".jpeg",L".webp",L".bmp",L".gif"})if(value.ends_with(ext))return true;
    return false;
}
inline uint32_t LE32(std::string_view s,size_t o){return uint32_t(static_cast<unsigned char>(s[o]))|(uint32_t(static_cast<unsigned char>(s[o+1]))<<8)|(uint32_t(static_cast<unsigned char>(s[o+2]))<<16)|(uint32_t(static_cast<unsigned char>(s[o+3]))<<24);}
inline uint32_t BE32(std::string_view s,size_t o){return uint32_t(static_cast<unsigned char>(s[o]))<<24|uint32_t(static_cast<unsigned char>(s[o+1]))<<16|uint32_t(static_cast<unsigned char>(s[o+2]))<<8|uint32_t(static_cast<unsigned char>(s[o+3]));}
inline bool RasterSize(uint32_t w,uint32_t h){return w&&h&&w<=8192&&h<=8192&&uint64_t(w)*h<=16ull*1024*1024;}
inline bool BoundedRaster(std::string_view bytes,bool dib) {
    if(!dib)return bytes.size()>=33&&bytes.substr(0,8)=="\x89PNG\r\n\x1a\n"&&BE32(bytes,8)==13&&bytes.substr(12,4)=="IHDR"&&RasterSize(BE32(bytes,16),BE32(bytes,20));
    if(bytes.size()<40)return false;
    const uint32_t header=LE32(bytes,0),width=LE32(bytes,4),rawHeight=LE32(bytes,8);
    const uint32_t height=rawHeight&0x80000000u?0u-rawHeight:rawHeight;
    const unsigned planes=static_cast<unsigned char>(bytes[12])|(static_cast<unsigned>(static_cast<unsigned char>(bytes[13]))<<8);
    const unsigned bits=static_cast<unsigned char>(bytes[14])|(static_cast<unsigned>(static_cast<unsigned char>(bytes[15]))<<8);
    const auto compression=LE32(bytes,16);
    if(!(header==40||header==108||header==124)||header>bytes.size()||!RasterSize(width,height)||planes!=1||
       !(bits==24||bits==32)||!(compression==0||(compression==3&&bits==32))||LE32(bytes,32)!=0)return false;
    if(header==124&&(LE32(bytes,112)!=0||LE32(bytes,116)!=0))return false; // embedded profiles are outside this narrow preference
    const uint64_t offset=header+(header==40&&compression==3?12ull:0ull);
    const uint64_t row=((uint64_t(width)*bits+31)/32)*4;
    return offset+row*height<=bytes.size();
}
}
