#include "find_file_icon_policy.h"
#include <cassert>
using namespace cove::find_art::file_type;
int main(){
 assert(Extension(L"dummy.PDF")==L".pdf" && Extension(L"dummy.DOCX")==L".docx");
 assert(Extension(L"two.parts.XLSX")==L".xlsx" && Extension(L"dummy.SVG")==L".svg");
 assert(Extension(L"dummy.pdf",true).empty() && Extension(L".pdf").empty());
 assert(Extension(L"C:\\personal.pdf").empty() && Extension(L"dummy.pdf:stream").empty());
 assert(Extension(L"dummy.fake").empty() && Extension(L"dummy.exe").empty());
 const auto good=Parse(L"\"C:\\Program Files\\App\\icons.dll\",-12");
 assert(good.path==L"C:\\Program Files\\App\\icons.dll" && good.index==-12);
 assert(Parse(L"%SystemRoot%\\System32\\shell32.dll,5").index==5);
 assert(Parse(L"C:\\icons.ico").index==0);
 assert(Parse(L"%1").path.empty() && Parse(L"%UNKNOWN%\\x.dll").path.empty());
 assert(Parse(L"%SystemRoot%\\%1.dll,1").path.empty() && Parse(L"@{invalid}").path.empty());
 assert(Parse(L"\"C:\\App.exe\" hello").path.empty() && Parse(L"C:\\x.dll,99999999").path.empty());
}
