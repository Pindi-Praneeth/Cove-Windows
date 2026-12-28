#pragma once
#include <string>
#include <cwctype>
#include <cmath>

namespace cove {
// Ordinary browser videos are not inherently music. Use provider-declared
// music or explicit song metadata, not foreground windows, channel guesses,
// or network probing. A positive duration is mandatory for the fallback.
inline std::wstring SongLower(std::wstring text){
    for(auto& ch:text)ch=static_cast<wchar_t>(std::towlower(ch));
    return text;
}
inline std::wstring SongTrim(std::wstring text){
    const auto first=text.find_first_not_of(L" \r\n\t");
    if(first==std::wstring::npos)return {};
    return text.substr(first,text.find_last_not_of(L" \r\n\t")-first+1);
}
inline std::wstring BrowserSongArtist(std::wstring artist){
    artist=SongTrim(artist);
    if(SongLower(artist).ends_with(L" - topic"))artist.resize(artist.size()-8);
    return SongTrim(artist);
}
inline bool BrowserAlbumEvidence(const std::wstring& album,const std::wstring& artist){
    const auto a=SongLower(SongTrim(album)),who=SongLower(SongTrim(artist));
    return !a.empty()&&a!=who&&a!=L"unknown"&&a!=L"unknown album";
}
inline std::wstring BrowserSongTitle(const std::wstring& rawTitle,const std::wstring& rawArtist,
                                    double duration,bool providerMusic){
    if(!std::isfinite(duration)||duration<30||duration>1200||rawTitle.size()>300||rawArtist.size()>150)return {};
    auto title=SongTrim(rawTitle),artist=BrowserSongArtist(rawArtist);
    if(title.empty()||artist.empty())return {};
    auto low=SongLower(title),who=SongLower(artist);
    if(low==who||who==L"unknown"||who==L"youtube"||who==L"unknown artist")return {};
    bool explicitSong=false;
    for(const wchar_t* marker:{L"(official music video)",L"[official music video]",L"(official video)",
        L"[official video]",L"(official audio)",L"[official audio]",L"(lyric video)",L"[lyric video]",
        L"(official lyric video)",L"[official lyric video]",L"(lyrics)",L"[lyrics]"}){
        const std::wstring m=marker;
        if(low.ends_with(m)){
            title=SongTrim(title.substr(0,title.size()-m.size()));
            low=SongLower(title);explicitSong=true;break;
        }
    }
    if(!providerMusic&&!explicitSong&&!SongLower(SongTrim(rawArtist)).ends_with(L" - topic"))return {};
    // Remove an artist prefix only when it exactly corroborates the separate
    // artist field. Never infer the artist from arbitrary video titles.
    for(const wchar_t* delim:{L" - ",L" – ",L" — "}){
        const auto prefix=who+delim;
        if(low.starts_with(prefix)){title=SongTrim(title.substr(prefix.size()));break;}
    }
    return title.empty()||SongLower(title)==who?std::wstring{}:title;
}
}
