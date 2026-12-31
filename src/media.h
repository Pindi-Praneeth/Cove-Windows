#pragma once
#include <windows.h>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <optional>
#include "theme.h"
#include "track_title_policy.h"

namespace sys {

enum class Playback { Unavailable, Stopped, Paused, Playing, Changing };

struct Track {
    std::wstring app, title, artist, album, sourceId;
    bool playing = false;
    bool music = false; // trusted music source or credible browser song
    bool strictLyrics = false; // ordinary browser song: strict identity, known duration and one automatic lookup
    bool canPrev = false, canNext = false, canSeek = false, canShuf = false, canRep = false;
    bool seekAdvertised = false; // raw session capability, independent of a late timeline
    bool shuffle = false;
    int repeat = 0; // 0 off, 1 track, 2 list
    int64_t position = 0; // 100ns ticks
    int64_t duration = 0; // 100ns ticks, 0 = unknown
    int64_t timelineStart = 0; // absolute provider offset of the last verified timeline
    uint64_t stamp = 0; // GetTickCount64 ms when position was valid
    double rate = 1.0;
    std::shared_ptr<const std::vector<uint8_t>> cover; // raw encoded image bytes, shared to avoid copies
    uint64_t coverId = 0; // zero means missing; nonzero monotonically identifies accepted art
    uint64_t recordingId = 0; // selected session/recording generation
    Playback status = Playback::Unavailable;
    std::optional<Seed> palette; // computed off the UI thread alongside the accepted artwork

    std::wstring DisplayTitle() const { return cove::tracktitle::Display(title,music); } // never used as identity
    bool SameRecording(const Track& other) const;
    bool SharedAlbum(const Track& other) const;
    bool AcceptArtwork(const std::vector<uint8_t>& bytes, const Track& previous, bool samePriorSession=false) const;

    bool SetPlayingAt(bool value,uint64_t tickMs); // confirmed playback flip, preserve timeline continuity
    int64_t Elapsed() const; // position extrapolated to now
    double Progress() const;
};

struct MediaSource { // an app reporting media to windows
    std::wstring id, app, title, artist;
    bool playing = false, music = false, followed = false;
    Playback status=Playback::Unavailable;
    std::wstring DisplayTitle() const { return cove::tracktitle::Display(title,music); }
};

class Media {
public:
    Media();
    ~Media();
    Media(const Media&) = delete;
    Media& operator=(const Media&) = delete;

    void Start(HWND notify, UINT msg); // posts msg to notify on changes
    bool Snapshot(Track& track) const; // false = no active session
    void Sources(std::vector<MediaSource>& out, std::wstring& pinned) const;
    void Follow(const std::wstring& id); // stay on this app; empty: go back to following whatever's playing
    void RefreshSources(); // what the others are playing now: asked as their list opens, not kept up the whole time

    void TogglePlay();
    void PauseOnly();
    void Next();
    void Previous();
    void Seek(double fraction); // fraction of duration, 0..1
    void ToggleShuffle();
    void CycleRepeat();
private:
    struct Impl;
    std::unique_ptr<Impl> impl; // pimpl keeps winrt headers out
};

class Radios {
public:
    Radios();
    ~Radios();
    Radios(const Radios&) = delete;
    Radios& operator=(const Radios&) = delete;
    void Start(HWND notify, UINT msg);
    void SetDemand(bool active); // only the open drawer needs live radio events
    void Recheck(); // a radio missing so far (a usb adapter late at sign-in or after resume) is looked for again, at most every few seconds
    bool HasWifi() const;
    bool HasBt() const;
    bool WifiOn() const;
    bool BtOn() const;
    void SetWifi(bool on);
    void SetBt(bool on);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}
