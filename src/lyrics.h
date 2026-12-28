#pragma once
#include <windows.h>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sys {

struct Word {
    double at = 0; // when it starts, seconds
    int offset = 0; // where it starts in the line's text
    float held = 0; // how long it's sung, seconds; 0 unknown, a guess by its length does
};

struct LyricLine {
    double start = 0, end = 0; // seconds; end is where the singing is guessed to stop, not the next line
    std::wstring text;
    std::vector<Word> words; // in order; a line without word timing gets guessed beats
    std::wstring said, meant; // the same line spelled out in latin letters, and translated; empty where the source has none
};

struct Lyrics {
    std::wstring key; // the song these belong to
    bool done = false; // looked up; lines empty = no synced lyrics for it
    bool interim = false; // shown early: a word-timed version may still replace it
    int offsetMs = 0; // this song's own nudge, [ and ] in fullscreen; kept with it on disk
    bool chosen = false; // picked by hand: kept for good, an empty one means no lyrics for this song
    int version = -1, versions = 0; // just cycled to: which of how many, 0 hidden; -1 none were found; as loaded, unknown
    std::vector<LyricLine> lines;
    bool said = false, meant = false; // some line has that second line; worked out as the song is kept
    bool aged = false; // read from an older version's file and not looked up since: saved so it still will be
    uint64_t negativeRetryAt = 0; // transient empty result from a manual version search
    long long negativeDay = 0; // definitive unchosen empty cache entry, same TTL as on disk
    bool foreign = false; // retained for the previous provider parser
};

struct LyricChoice { // one version of a song's lyrics, as a menu shows it
    std::wstring source;
    bool worded = false; // timed word by word
    size_t lines = 0;
};

// Time-synced lyrics from lrclib.net, looked up on a worker thread one song at a time, the last few kept in memory.
class LyricSrc {
public:
    LyricSrc();
    ~LyricSrc();
    LyricSrc(const LyricSrc&) = delete;
    LyricSrc& operator=(const LyricSrc&) = delete;

    // Recordings with identical titles can differ in album and duration. Lengths delimit metadata unambiguously.
    static std::wstring Key(const std::wstring& title, const std::wstring& artist, const std::wstring& album, double seconds,bool strict=false);
    void Notify(HWND hwnd,UINT msg); // cache publication wakes the UI, not a poller
    void Prioritize(const std::wstring& key); // supersede obsolete automatic work; never cancel explicit choices
    void CancelPending(); // discard automatic work, no effect on an explicit lyrics action
    unsigned VerifyRequests() const; // test-only request count; production returns 0
    bool VerifyFixture(const std::wstring& key,const std::wstring& lrc); // isolated synthetic lyrics only; no network
    bool Retry(const std::wstring& title,const std::wstring& artist,const std::wstring& album,double seconds,bool strict=false); // explicit retry, throttled
    void Want(const std::wstring& title, const std::wstring& artist, const std::wstring& album, double seconds,bool strict=false); // no-op if known or underway
    std::shared_ptr<const Lyrics> Get(const std::wstring& key) const; // null until looked up
    void SetOffset(const std::wstring& key, int ms); // remembered for that song, on disk too
    void NextVersion(const std::wstring& title, const std::wstring& artist, const std::wstring& album, double seconds,bool strict=false); // these lyrics are wrong: the next copy any source has, then none, then round again; remembered
    void AskVersions(const std::wstring& title, const std::wstring& artist, const std::wstring& album, double seconds,bool strict=false); // every source's copies, gathered for a menu
    bool Versions(const std::wstring& key, std::vector<LyricChoice>& out, int& current) const; // false until gathered; current: which is showing, -1 none, -2 something else
    void PickVersion(const std::wstring& title, const std::wstring& artist, const std::wstring& album, double seconds, int index,bool strict=false); // that one, -1 no lyrics; remembered
private:
    void Send(const std::wstring& title, const std::wstring& artist, const std::wstring& album, double seconds, int mode, int pick,bool strict);
    struct Impl;
    std::shared_ptr<Impl> impl;
};

}
