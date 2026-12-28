#pragma once
#include <string>
#include <string_view>

namespace cove::tracktitle {
using View=std::wstring_view;
inline bool Space(wchar_t c){return c==L' '||c==L'\t'||c==L'\r'||c==L'\n';}
inline View Trim(View s){
    while(!s.empty()&&Space(s.front()))s.remove_prefix(1);
    while(!s.empty()&&Space(s.back()))s.remove_suffix(1);
    return s;
}
inline std::wstring Lower(View s){
    std::wstring out(s);
    for(auto& c:out)if(c>=L'A'&&c<=L'Z')c=static_cast<wchar_t>(c+(L'a'-L'A'));
    return out;
}
inline bool EndsWord(View s,View word){
    if(!s.ends_with(word))return false;
    return s.size()==word.size()||Space(s[s.size()-word.size()-1]);
}
// Only exact terminal annotations are removable. Preserve creative titles,
// ordinary words such as "video" or "soundtrack", and real version labels
// (Live, Acoustic, Remix, numbered parts, etc.).
inline bool StrongMarker(View part){
    return part==L"official music video"||part==L"music video"||
        part==L"official lyric video"||part==L"lyric video"||part==L"official audio"||
        part==L"official instrumental"||part==L"instrumental remake";
}
inline bool MusicMarker(View part){
    return part==L"official video"||part==L"official visualizer"||part==L"visualizer"||
        part==L"lyrics"||part==L"lyric"||part==L"audio only"||part==L"instrumental version";
}
inline bool PlainRemake(View base){
    return base.ends_with(L" instrumental remake")||base.ends_with(L" instrumental version");
}
inline bool SoundtrackLabel(View part){
    return part.size()<=120&&EndsWord(part,L"soundtrack");
}
inline bool ExplicitLeftMusic(View left){
    const auto l=Lower(Trim(left));
    if(PlainRemake(l))return true;
    if(l.empty()||(l.back()!=L')'&&l.back()!=L']'))return false;
    const auto at=l.rfind(l.back()==L')'?L'(':L'[');
    return at!=View::npos&&StrongMarker(Trim(View(l).substr(at+1,l.size()-at-2)));
}
// A generic display budget (including the ellipsis); no title-specific
// rules. Count Unicode scalar positions on UTF-16 and UTF-32, not bytes,
// so the truncation never splits a surrogate pair.
inline constexpr size_t kDisplayLimit=56;
inline bool High(wchar_t c){return c>=0xd800&&c<=0xdbff;}
inline bool Low(wchar_t c){return c>=0xdc00&&c<=0xdfff;}
inline std::wstring Limit(View s){
    size_t pos=0,cut=0;
    for(size_t n=0;n<kDisplayLimit&&pos<s.size();++n){
        cut=pos;
        if(High(s[pos])&&pos+1<s.size()&&Low(s[pos+1]))pos+=2;
        else ++pos;
    }
    if(pos==s.size())return std::wstring(s);
    View prefix=s.substr(0,cut);
    // Prefer the final nearby word boundary rather than interrupt a word.
    const auto space=prefix.find_last_of(L" 	");
    if(space!=View::npos&&space>0&&prefix.size()-space<=10)prefix=Trim(prefix.substr(0,space));
    if(prefix.empty())prefix=s.substr(0,cut);
    return std::wstring(prefix)+L"\u2026";
}
// UI presentation only. Never call from transport, track ID, source matching,
// lyrics lookup, cache keys, or control dispatch. Unknown/ambiguous text is
// kept verbatim; existing UI ellipsis handles whatever space is available.
inline std::wstring Display(View raw,bool knownMusic=false){
    if(raw.empty()||raw.size()>4096)return Limit(raw);
    View title=Trim(raw);
    bool changed=false, music=knownMusic;
    for(int i=0;i<4&&!title.empty();++i){
        const auto lower=Lower(title);
        View remainder,part;
        if(title.back()==L')'||title.back()==L']'){
            const auto at=title.rfind(title.back()==L')'?L'(':L'[');
            if(at!=View::npos&&at>0&&Space(title[at-1])){
                remainder=Trim(title.substr(0,at));
                part=Trim(View(lower).substr(at+1,title.size()-at-2));
            }
        }
        if(remainder.empty()){
            // Last separator only; don't strip the artist/title or other
            // normal hyphenated text just because a video is playing.
            size_t last=View::npos,chars=0;
            for(const View sep:{View(L"|"),View(L" - "),View(L" – "),View(L" — "),View(L" · "),View(L" • ")}){
                const auto at=title.rfind(sep);
                if(at!=View::npos&&(last==View::npos||at>last)){last=at;chars=sep.size();}
            }
            if(last!=View::npos&&last>0){
                remainder=Trim(title.substr(0,last));
                part=Trim(View(lower).substr(last+chars));
            }
        }
        if(!remainder.empty()&&(StrongMarker(part)||(music&&MusicMarker(part))||
            (SoundtrackLabel(part)&&(music||ExplicitLeftMusic(remainder))))){
            title=remainder;changed=true;music=true;continue;
        }
        // Plain trailing phrases need independent music evidence. Example:
        // "MFS Bo instrumental remake | Overwatch 2 soundtrack" first loses
        // the explicit soundtrack field, then the upload's descriptive tag.
        if(music&&PlainRemake(lower)){
            const View suffix=lower.ends_with(L" instrumental remake")?View(L" instrumental remake"):View(L" instrumental version");
            const auto core=Trim(title.substr(0,title.size()-suffix.size()));
            if(!core.empty()){title=core;changed=true;continue;}
        }
        break;
    }
    return Limit(changed&&!title.empty()?title:raw);
}
}
