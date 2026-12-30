#include "find_result_visual.h"
#include <cassert>
#include <string_view>
int main(){
    using namespace cove::find_visual;
    assert(File(L"X.PNG",false).icon==glyph::Image);
    assert(File(L"x.svg",false).icon==glyph::Image);
    assert(File(L"README.PDF",false).icon==glyph::Note);
    assert(File(L"Main.java",false).icon==glyph::Keys);
    assert(File(L"x.pdf",true).icon==glyph::Folder);
    assert(File(L"x.tar.gz",false).icon==glyph::Shelf);
    assert(File(L"Movie.MKV",false).icon==glyph::Movie);
    assert(File(L"song.flac",false).icon==glyph::Music);
    assert(File(L"report.docx",false).icon==glyph::File);
    assert(std::wstring_view(File(L"report.DOCX",false).label)==L"Word document");
    assert(std::wstring_view(File(L"report.XLSX",false).label)==L"Excel workbook");
    assert(std::wstring_view(File(L"slides.pptx",false).label)==L"PowerPoint presentation");
    assert(File(L"unknown",false).icon==glyph::File);
    assert(std::wstring_view(File(L"x.png",false,true).label)==L"Recent image");
    assert(std::wstring_view(App(L"::{4234d49b-0245-4df3-b780-3893943456e1}\\windows.immersivecontrolpanel_cw5n1h2txyewy!microsoft.windows.immersivecontrolpanel").label)==L"Windows Settings app");
    assert(App(L"fakeSettings").icon==glyph::Window);
    assert(std::wstring_view(WindowsSetting().label)!=CoveSetting().label);
    assert(CoveSetting().icon!=WindowsSetting().icon);
}
