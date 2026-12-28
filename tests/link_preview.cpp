#include "../src/shelf_copied_page.h"
#include <cassert>
#include <iostream>
using namespace sys::linkpreview;

static S Clipboard(V source, V head, V fragment) {
    S header = "Version:1.0\r\nStartHTML:0000000000\r\nEndHTML:0000000000\r\nStartFragment:0000000000\r\nEndFragment:0000000000\r\nSourceURL:" + S(source) + "\r\n";
    const S before = "<html><head>" + S(head) + "</head><body><!--StartFragment-->";
    const S html = before + S(fragment) + "<!--EndFragment--></body></html>";
    const size_t start = header.size(), first = start + before.size();
    for (size_t n : {start, start + html.size(), first, first + fragment.size()}) {
        const auto digits = std::to_string(n);
        header.replace(header.find("0000000000") + 10 - digits.size(), digits.size(), digits);
    }
    return header + html;
}

static void TestCopiedPage() {
    constexpr V address = "https://site.example.com/docs";
    const auto html = Clipboard(address,
        "<title>Proof &amp; punctuation</title><meta name='description' content='Local &#x2603;'>"
        "<meta property='og:image' content='/tracker.png'>", "selected");
    const auto details = CopiedPage(html, address);
    assert(details.title == "Proof & punctuation" && details.description == "Local \xe2\x98\x83" && details.image.empty());
    assert(!CopiedPage(html, "https://site.example.com/other"));
    assert(!CopiedPage(html.substr(0, html.size()-1), address));
    assert(!CopiedPage(html + S(MaxHead,'x'), address));
    auto bad = html;
    bad.replace(bad.find("StartFragment:") + 14, 10, "4294967296");
    assert(!CopiedPage(bad,address));
    bad = html;
    bad[bad.find("Proof")] = 0;
    assert(!CopiedPage(bad,address));
    assert(!CopiedPage(Clipboard("https://site.example.com/docs?secret", "<title>Hidden</title>", "text"),
                       "https://site.example.com/docs?secret"));
    const auto anchor = Clipboard("https://other.example.com/", "<title>Wrong page</title>",
                                  "<a href=\"https://site.example.com/docs\">Real &amp; copied</a>");
    assert(CopiedPage(anchor,address).title == "Real & copied");
    for (V fragment : {"<a href=\"https://site.example.com/other\">Other</a>",
                       "<a href=\"https://site.example.com/docs\"><img src=\"picture\"></a>",
                       "<a href=\"https://site.example.com/docs\" href=\"https://other.example.com/\">Other</a>"})
        assert(!CopiedPage(Clipboard("https://other.example.com/", "", fragment), address));
}

int main(){
 TestCopiedPage();
 const auto url=Eligible("https://github.com/owner/repo/actions");assert(url&&url.host=="github.com");
 for(V s:{"http://example.com/","https://127.0.0.1/","https://[::1]/","https://example.com:443/","https://user@example.com/","https://example.com/?secret=1","https://example.com/#token","https://printer.local/","https://intranet.company.com/","https://example.com/%2fprivate","https://example.com/oauth","https://example.com/a/../b","https://example.com\\a","https://169.254.169.254/","https://localhost/"})assert(!Eligible(s));
 assert(EligibleClipboard(L"https://github.com/owner/repo/actions"));
 assert(!EligibleClipboard(L"https://example.com/?secret=1"));
 assert(!EligibleClipboard(L"https://localhost/"));
 assert(!EligibleClipboard(L"https://example.com/\u0141"));
 assert(!EligibleClipboard(L"https://example.com/path\u0100"));
 assert(!EligibleClipboard(std::wstring(MaxUrl+1,L'x')));
 assert(std::wstring_view(OfflineStatus(L"https://github.com/owner/repo")).find(L"not yet available")!=std::wstring_view::npos);
 assert(std::wstring_view(OfflineStatus(L"https://example.com/#private")).find(L"not eligible")!=std::wstring_view::npos);
 assert(!SameOrigin(url,"https://evil.com/abc"));assert(!SameOrigin(url,"//evil.com/abc"));
 auto m=Parse("<html><head><!-- <meta property='og:title' content='Bad'> --><script>let data=\"<meta property='og:title' content='Bad'>\";</script><title>Escaped &amp; title</title><meta CONTENT='Good &quot;page&quot;' PROPERTY='og:title'><meta name='description' content='fallback'><meta property='og:description' content='Snow &#x2603;'><meta property='og:image' content='/images/card.png'></head><body>text</body></html>",url);
 assert(m.title=="Good \"page\"");assert(m.description=="Snow \xe2\x98\x83");assert(m.image=="https://github.com/images/card.png");
 assert(!Parse("<body><title>Bad</title></body>",url));
 assert(!Parse("<!-- <head><title>Bad</title></head> -->",url));
 assert(!Parse("<header><title>Bad</title></header>",url));
 assert(Parse("<!DOCTYPE html><html><head><!-- </head> --><meta property='og:title' content='Real'></head>",url).title=="Real");
 assert(Parse("<head><meta-bad property='og:title' content='Bad'><title>Real</title></head>",url).title=="Real");
 assert(!Parse("<head><title><script>bad</script></title></head>",url));
 assert(Parse("<head><title>A &amp; B</title><meta property='og:image' content='https://evil.com/a.png'></head>",url).image.empty());
 assert(Parse("<head><title>"+S(1024,'x')+"</title></head>",url).title.size()==MaxTitle);
 assert(!Parse(S(MaxHead+1,'x'),url));assert(Plain("a&#x202e;b",32)=="ab");
 int calls=0;unsigned time=0; bool stop=false;
 auto always=[&](const Url&,size_t limit,unsigned deadline){assert(limit==MaxHead&&deadline<=DeadlineMs);++calls;return Reply{200,true,false,"text/html; charset=utf-8","","<head><title>Public</title></head>"};};
 assert(FetchExplicit(url.String(),always,[&]{return stop;},[&]{return time;}).title=="Public");assert(calls==1);
 assert(!FetchExplicit("https://example.com/?secret=1",always,[&]{return stop;},[&]{return time;}));assert(calls==1);
 auto privateHost=[](const Url&,size_t,unsigned){return Reply{200,false,false,"text/html","","<head><title>Denied</title></head>"};};
 assert(!FetchExplicit(url.String(),privateHost,[&]{return stop;},[&]{return time;}));
 auto auth=[](const Url&,size_t,unsigned){return Reply{404,true,true,"text/html","","<head><title>Private</title></head>"};};
 assert(!FetchExplicit(url.String(),auth,[&]{return stop;},[&]{return time;}));
 auto redir=[&](const Url&,size_t,unsigned){++calls;return Reply{302,true,false,"","/other",""};};
 int old=calls;assert(!FetchExplicit(url.String(),redir,[&]{return stop;},[&]{return time;}));assert(calls-old==3);
 stop=true;old=calls;assert(!FetchExplicit(url.String(),always,[&]{return stop;},[&]{return time;}));assert(calls==old);
 stop=false;auto slow=[&](const Url&,size_t,unsigned){time=3000;return Reply{200,true,false,"text/html","","<head><title>Late</title></head>"};};time=0;assert(!FetchExplicit(url.String(),slow,[&]{return stop;},[&]{return time;}));
 std::cout<<"Link metadata policy and fake transport: passed\n";
}
