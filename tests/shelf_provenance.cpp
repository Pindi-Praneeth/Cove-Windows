#include "../src/shelf_provenance.h"
#include "../src/shelf_content_origin.h"
#include <cassert>
#include <iostream>
using namespace sys::shelfmeta;
static void LE(std::string& bytes,size_t offset,uint32_t x){for(unsigned n=0;n<4;++n)bytes[offset+n]=char(x>>(8*n));}
int main(){
 assert(SourceLabel(L"msedge")==L"Microsoft Edge");
 assert(SourceLabel(L"WINWORD.EXE")==L"Microsoft Word");
 assert(SourceLabel(L"EXCEL.EXE")==L"Microsoft Excel");
 assert(SourceLabel(L"WhatsApp.exe")==L"WhatsApp");
 assert(DescribeOwner(L"msedgewebview2").kind==OwnerKind::Relay);
 assert(SourceShort(L"msedgewebview2").find(L"app unknown")!=std::wstring::npos);
 assert(SourceLabel(L"CHROME.EXE")==L"Google Chrome");
 assert(SourceLabel(L"C:\\Apps\\Firefox.EXE")==L"Firefox");
 assert(SourceLabel(L"chrome-beta")==L"chrome-beta");
 assert(OwnerSourceFromPath(L"C:\\Users\\Test\\AppData\\Local\\imput\\Helium\\Application\\chrome.exe")==L"helium");
 assert(OwnerSourceFromPath(L"D:\\Apps\\helium_0.16.6.1_x64-windows\\chrome.exe")==L"helium");
 assert(OwnerSourceFromPath(L"C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe")==L"chrome");
 assert(OwnerSourceFromPath(L"C:\\Apps\\Chromium\\Application\\chrome.exe")==L"chromium");
 assert(OwnerSourceFromPath(L"C:\\Apps\\NotHelium\\chrome.exe")==L"chrome-unverified");
 assert(OwnerSourceFromPath(L"C:\\Apps\\helium_fake_x64-windows\\chrome.exe")==L"chrome-unverified");
 assert(OwnerSourceFromPath(L"C:\\Apps\\helium_1.2_x64-windows\\evil.exe")==L"evil");
 assert(OwnerSourceFromPath(L"C:\\Apps\\Firefox.EXE")==L"Firefox");
 assert(SourceShort(L"helium")==L"Via Helium"&&SourceShort(L"chrome")==L"Via Google Chrome");
 assert(SourceShort(L"chrome-unverified")==L"Via Chromium-based browser");
 assert(OwnerIconSignature(L"helium",L"C:\\imput\\Helium\\Application\\chrome.exe"));
 assert(!OwnerIconSignature(L"chrome",L"C:\\imput\\Helium\\Application\\chrome.exe"));
 assert(OwnerIconSignature(L"chrome",L"C:\\Google\\Chrome\\Application\\chrome.exe"));
 assert(!OwnerIconSignature(L"helium",L"C:\\Google\\Chrome\\Application\\chrome.exe"));
 assert(SourceLabel(L"unknown.exe")==L"unknown");
 assert(SourceLabel(L"")==L"Source unavailable");
 assert(SourceDetail(L"explorer")==L"Clipboard owner: File Explorer");
 assert(SourceLabel(L"RustyFiles.EXE")==L"Rusty Files"&&DescribeOwner(L"rustyfiles").kind==OwnerKind::Files);
 assert(DescribeOwner(L"Files.App.exe").kind==OwnerKind::Files);
 assert(DescribeOwner(L"rustyfiles-helper").kind==OwnerKind::App); // never guess helper's original app
 assert(DescribeOwner(L"rustyfiles-fake").label==L"rustyfiles-fake");
 assert(DescribeOwner(L"rdpclip").kind==OwnerKind::Relay&&SourceShort(L"rdpclip").find(L"app unknown")!=std::wstring::npos);
 assert(SourceDetail(L"RuntimeBroker").find(L"original app unknown")!=std::wstring::npos);
 assert(DescribeOwner(L"chrome").kind==OwnerKind::Browser&&DescribeOwner(L"code").kind==OwnerKind::Editor);
 assert(DescribeOwner(L"").kind==OwnerKind::Unavailable);
 assert(PackageSource(L"Microsoft.WindowsTerminal_8wekyb3d8bbwe")==L"windowsterminal");
 assert(PackageSource(L"Microsoft.Windows.Photos_8wekyb3d8bbwe")==L"microsoft.photos");
 assert(PackageSource(L"Microsoft.WindowsTerminal_fake").empty()&&PackageSource(L"OtherApp").empty());
 int calls=0;auto reader=[&](){++calls;return std::wstring(L"explorer");};
 assert(SequenceOwner(19,19,L"rustyfiles",reader)==L"rustyfiles"&&calls==0);
 assert(SequenceOwner(19,18,L"chrome",reader)==L"explorer"&&calls==1);
 assert(SequenceOwner(19,19,L"",reader)==L"explorer"&&calls==2);
 assert(SequenceOwner(0,19,L"chrome",reader).empty()&&calls==2);
 assert(SequenceOwner(19,19,L"1password",reader)==L"1password"&&calls==2); // privacy snapshot survives owner loss
 assert(LatestOwner(L"").empty()&&LatestOwner(L"RustyFiles.EXE")==L"RustyFiles");
 assert(OwnerIconSignature(L"Firefox",L"C:\\Program Files\\Mozilla Firefox\\firefox.exe")!=0);
 assert(OwnerIconSignature(L"Firefox",L"C:\\Apps\\firefox.exe")==OwnerIconSignature(L"FIREFOX",L"c:\\apps\\FIREFOX.EXE"));
 assert(OwnerIconSignature(L"Firefox",L"C:\\Apps\\firefox.exe")!=OwnerIconSignature(L"Firefox",L"D:\\Apps\\firefox.exe"));
 assert(!OwnerIconSignature(L"Firefox",L"C:\\Apps\\chrome.exe"));
 assert(!OwnerIconSignature(L"Firefox",L"\\\\host\\share\\firefox.exe"));
 assert(!OwnerIconSignature(L"rdpclip",L"C:\\Windows\\rdpclip.exe"));
 assert(!OwnerIconSignature(L"1password",L"C:\\Apps\\1password.exe"));
 assert(!OwnerIconSignature(L"",L"C:\\Apps\\firefox.exe"));
 // Recovery is presentation-only and limited to canonical install paths.
 assert(InstalledOwnerIconExe(L"firefox")&&InstalledOwnerIconPath(L"firefox",L"C:\\Program Files\\Mozilla Firefox\\firefox.exe"));
 assert(!InstalledOwnerIconPath(L"firefox",L"C:\\Unknown\\firefox.exe"));
 assert(InstalledOwnerIconPath(L"helium",L"C:\\Users\\Test\\AppData\\Local\\imput\\Helium\\Application\\chrome.exe"));
 assert(!InstalledOwnerIconPath(L"helium",L"C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe"));
 assert(!InstalledOwnerIconPath(L"chrome",L"C:\\imput\\Helium\\Application\\chrome.exe"));
 assert(!InstalledOwnerIconExe(L"chrome-unverified")&&!InstalledOwnerIconExe(L"drop:active:firefox")&&!InstalledOwnerIconExe(L""));
 assert(!InstalledOwnerIconPath(L"firefox",L"\\\\host\\share\\Mozilla Firefox\\firefox.exe"));
 // Content-origin is derived from a strict address, independent of the clipboard owner.
 auto xOrigin=ReadAddressOrigin(L"https://x.com/Example_User/status/123456?s=20&t=private");
 assert(xOrigin.site==ContentSite::X&&xOrigin.title==L"@Example_User"&&xOrigin.type==L"Post link");
 assert(xOrigin.host==L"x.com"&&std::wstring_view(ContentMark(xOrigin.site))==L"X");
 assert(SourceLabel(L"chrome")==L"Google Chrome");
 assert(DropSource(L"Firefox",L"firefox.exe",true)==L"drop:active:Firefox");
 assert(SourceShort(DropSource(L"rustyfiles",L"rustyfiles",true))==L"Rusty Files active during drop");
 assert(SourceDetail(L"drop:active:firefox").find(L"not verified origin")!=std::wstring::npos);
 assert(SourceShort(L"drop:unknown")==L"Dropped · source unknown");
 assert(DropSource(L"firefox",L"code",true)==L"drop:unknown");
 assert(DropSource(L"firefox",L"firefox",false)==L"drop:unknown");
 assert(DropSource(L"1password",L"1password",true)==L"drop:unknown");
 assert(DropSource(L"rdpclip",L"rdpclip",true)==L"drop:unknown");
 assert(!OwnerIconSignature(L"drop:active:firefox",L"C:\\Apps\\firefox.exe"));
 assert(LatestOwner(L"drop:active:Firefox")==L"drop:active:Firefox");
 auto legacy=ReadAddressOrigin(L"HTTPS://MOBILE.TWITTER.COM/Another/status/123");
 assert(legacy.site==ContentSite::X&&legacy.title==L"@Another");
 assert(ReadAddressOrigin(L"https://x.com/i/status/123").title==L"Post on X");
 assert(ReadAddressOrigin(L"https://x.com/home").title==L"X / Twitter");
 assert(ReadAddressOrigin(L"https://x.com/https/status/not-a-number").type==L"X link");
 const auto yt=ReadAddressOrigin(L"https://www.youtube.com/watch?v=something&si=secret");
 assert(yt.site==ContentSite::YouTube&&yt.title==L"YouTube video"&&yt.type==L"Video link");
 assert(ReadAddressOrigin(L"https://youtu.be/abcDEFG_123?si=tracker").type==L"Video link");
 auto gh=ReadAddressOrigin(L"https://github.com/owner/repo/pull/12?utm_source=secret");
 assert(gh.site==ContentSite::GitHub&&gh.title==L"owner/repo / PR 12");
 assert(ReadAddressOrigin(L"https://github.com/owner/repo/actions/runs/246").title==L"owner/repo / Actions / 246");
 assert(ReadAddressOrigin(L"https://github.com/settings/profile").title==L"GitHub");
 assert(ReadAddressOrigin(L"https://gist.github.com/owner/123").type==L"Gist link");
 assert(ReadAddressOrigin(L"https://example.com/x.com").site==ContentSite::Generic);
 assert(ReadAddressOrigin(L"https://www.facebook.com/share/p/abc").site==ContentSite::Facebook);
 assert(ReadAddressOrigin(L"https://fb.watch/abc").title==L"Facebook");
 assert(ReadAddressOrigin(L"https://www.instagram.com/p/abc").site==ContentSite::Instagram);
 assert(ReadAddressOrigin(L"https://old.reddit.com/r/java/abc").site==ContentSite::Reddit);
 assert(ReadAddressOrigin(L"https://www.linkedin.com/feed/update/abc").site==ContentSite::LinkedIn);
 assert(ReadAddressOrigin(L"https://facebook.com.evil.test/x").site==ContentSite::Generic);
 assert(ReadAddressOrigin(L"https://evil.test@facebook.com/x").site==ContentSite::Generic);
 assert(ReadAddressOrigin(L"https://example.com/?site=facebook.com").site==ContentSite::Generic);
 for(auto v:{L"https://x.com.evil.example/abc/status/123",L"https://fake-x.com/abc/status/123",L"https://evil.com@x.com/abc/status/123",L"https://x.com@evil.com/abc/status/123",L"https://x.com:443/abc/status/123",L"https://x.com./abc/status/123",L"https://%78.com/abc/status/123",L"https://х.com/abc/status/123",L"https://cdn.youtube.com/watch",L"https://github.com.evil.com/owner/repo",L"file:///x.com/a",L"https://x.com\\@evil.com/a",L"https://x.com/a\nb"})assert(ReadAddressOrigin(v).site==ContentSite::Generic);
 assert(ReadAddressOrigin(L"https://x.com/%61bc/status/123").title==L"X / Twitter");
 assert(ReadAddressOrigin(L"https://x.com/abc/../status/123").title==L"X / Twitter");
 assert(ReadAddressOrigin(std::wstring(3000,L'x')).site==ContentSite::Generic);
 assert(ImageUri(L" https://cdn.example.com/image.PNG "));
 for(auto x:{L"https://github.com/me/repo",L"https://example.com/photo.png?token=1234",L"https://example.com/photo.png#private",L"https://user@example.com/photo.png",L"file:///image.png",L"data:image/png;base64,foo",L"password=photo.png",L"https://example.com/photo.png\nmore"})assert(!ImageUri(x));
 std::string png(33,'\0');png.replace(0,8,"\x89PNG\r\n\x1a\n");png[11]=13;png.replace(12,4,"IHDR");png[19]=100;png[23]=50;
 assert(BoundedRaster(png,false));png[16]=1;assert(!BoundedRaster(png,false));assert(!BoundedRaster("not a picture",false));
 std::string dib(124+40*20*4,'\0');LE(dib,0,124);LE(dib,4,40);LE(dib,8,20);dib[12]=1;dib[14]=32;assert(BoundedRaster(dib,true));
 LE(dib,8,uint32_t(0)-20);assert(BoundedRaster(dib,true));LE(dib,4,100000);assert(!BoundedRaster(dib,true));
 std::cout<<"Shelf source names and narrow image-selection evidence: PASS\n";
}
