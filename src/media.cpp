#include "media.h"
#include "radio_demand_policy.h"
#include "media_session_policy.h"
#include "shelf_provenance.h"
#include "browser_song_policy.h"

#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cwctype>
#include <map>
#include <mutex>

namespace sys {
namespace {

namespace WF = winrt::Windows::Foundation;
namespace MC = winrt::Windows::Media::Control;
namespace WM = winrt::Windows::Media;
namespace SS = winrt::Windows::Storage::Streams;
namespace WR = winrt::Windows::Devices::Radios;

using Manager = MC::GlobalSystemMediaTransportControlsSessionManager;
using Session = MC::GlobalSystemMediaTransportControlsSession;
using RepeatMode = WM::MediaPlaybackAutoRepeatMode; // shared with SMTC enums

constexpr int64_t kMsTicks = 10000; // winrt ticks are 100ns
constexpr int64_t kDayTicks = 24LL * 3600 * 1000 * kMsTicks;
constexpr int64_t kDrift = 250 * kMsTicks; // tolerance before position counts as changed; lyrics notice a quarter second
constexpr uint64_t kCoverRetry = 9000; // ms to keep refetching art after track change, some apps swap it in late
constexpr uint32_t kMaxCover = 16u << 20; // 16 MB cap on thumbnail
constexpr uint32_t kChunk = 64u << 10; // read size when stream size unknown
constexpr auto kDebounce = std::chrono::milliseconds(40); // debounce bursts of winrt events
constexpr auto kSettleFirst = std::chrono::milliseconds(600); // follow-up reads after a song change, catch late metadata
constexpr auto kSettleLast = std::chrono::milliseconds(1400); // second one lands 2 s after the change
constexpr auto kSettleMore = std::chrono::milliseconds(2500); // then, only while the art is still missing or may be the last song's, a few more
constexpr int kSettleSteps = 8; // up to ~17 s after the change, never forever
constexpr uint64_t kLoopLeadMs = 1000; // loop restarts this far before the end, ahead of players auto-advancing
constexpr double kLoopEndMs = 250; // paused this close to the end counts as finished, not paused by the user
constexpr uint64_t kLoopSlackMs = 250; // re-arm only when the restart time moves more than this
constexpr uint64_t kHoldMs = 3000; // a player pausing between songs isn't done: another app takes over only after this

void Log(const wchar_t* where, const wchar_t* what) noexcept {
    wchar_t buf[512];
    swprintf_s(buf, L"[Cove/media] %ls: %ls\n", where, what ? what : L""); // truncates safely
    OutputDebugStringW(buf);
}

void LogErr(const wchar_t* where) noexcept { // only valid inside a catch block
    try {
        throw; // rethrow current exception to classify it
    } catch (const winrt::hresult_error& e) {
        wchar_t buf[384];
        try {
            swprintf_s(buf, L"0x%08X %ls", static_cast<unsigned>(e.code().value), e.message().c_str());
        } catch (...) {
            swprintf_s(buf, L"0x%08X", static_cast<unsigned>(e.code().value)); // message() can throw
        }
        Log(where, buf);
    } catch (const std::exception&) {
        Log(where, L"std::exception"); // what() is narrow, skip it
    } catch (...) {
        Log(where, L"unknown exception");
    }
}

std::wstring ToW(const winrt::hstring& h) { return std::wstring(h.c_str(), h.size()); } // size-based, keeps embedded nulls

std::wstring Lower(std::wstring s) { // by value, returns modified copy
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

bool IsHex16(const std::wstring& s) { // chromium-style random session ids
    return s.size() == 16 && std::all_of(s.begin(), s.end(), [](wchar_t c) { return std::iswxdigit(c) != 0; });
}

std::wstring AppName(const std::wstring& id) { // aumid or exe path -> display name
    if (id.empty()) return {};
    if (IsHex16(id)) return L"Browser";
    if(id.find_last_of(L"\\/")!=std::wstring::npos){
        const auto owner=sys::shelfmeta::Lower(sys::shelfmeta::OwnerSourceFromPath(id));
        if(owner==L"helium")return L"Helium";
        if(owner==L"chrome-unverified")return L"Chromium-based browser";
        if(owner==L"chromium")return L"Chromium";
    }
    std::wstring seg = id;
    if (auto p = seg.find_last_of(L"\\/"); p != std::wstring::npos && p + 1 < seg.size()) seg = seg.substr(p + 1); // strip dir

    struct Known { const wchar_t* key; const wchar_t* name; };
    static const Known kContains[] = { // substring match on full id
        {L"spotify", L"Spotify"}, {L"zunemusic", L"Media Player"}, {L"zunevideo", L"Movies & TV"},
        {L"youtube music", L"YouTube Music"}, {L"youtube-music",L"YouTube Music"},{L"youtubemusic",L"YouTube Music"},{L"ytm-rs",L"YouTube Music"},{L"ytmdesktop", L"YouTube Music"},
        {L"cinhimbnkk", L"YouTube Music"}, {L"pjibgclleladliembfgfagdaldikeohf", L"Spotify"},
    };
    const std::wstring low = Lower(seg);
    for (const auto& k : kContains)
        if (low.find(k.key) != std::wstring::npos) return k.name;

    if (auto p = seg.rfind(L'!'); p != std::wstring::npos && p + 1 < seg.size()) seg = seg.substr(p + 1); // uwp "family!app" -> app
    if (seg.size() > 4 && Lower(seg.substr(seg.size() - 4)) == L".exe") seg.resize(seg.size() - 4);
    if (auto p = seg.rfind(L'_'); p != std::wstring::npos && p > 0 && seg.size() - p - 1 == 13 && // 13-char package publisher hash
        std::all_of(seg.begin() + static_cast<std::ptrdiff_t>(p) + 1, seg.end(),
                    [](wchar_t c) { return std::iswdigit(c) || (c >= L'a' && c <= L'z'); }))
        seg.resize(p);
    if (auto p = seg.rfind(L'.'); p != std::wstring::npos && p + 1 < seg.size()) seg = seg.substr(p + 1); // "vendor.app" -> app
    if (seg.empty()) return id;
    if (IsHex16(seg) || seg.find(L"_crx_") != std::wstring::npos) return L"Browser";

    static const Known kExact[] = { // exact match after stripping
        {L"chrome", L"Chrome"}, {L"msedge", L"Edge"}, {L"zen", L"Zen"}, {L"firefox", L"Firefox"},
        {L"brave", L"Brave"}, {L"opera", L"Opera"}, {L"vlc", L"VLC"}, {L"vivaldi", L"Vivaldi"},
        {L"helium", L"Helium"}, {L"chromium", L"Chromium"}, {L"winword", L"Microsoft Word"}, {L"excel", L"Microsoft Excel"},
        {L"whatsapp", L"WhatsApp"}, {L"msedgewebview2", L"WebView2 · app unknown"},
    };
    const std::wstring lowSeg = Lower(seg);
    for (const auto& k : kExact)
        if (lowSeg == k.key) return k.name;
    seg[0] = static_cast<wchar_t>(std::towupper(seg[0])); // fallback: capitalised segment
    return seg;
}

int64_t ElapsedAt(const Track& t, uint64_t tickMs) { // extrapolate position from last stamp
    double pos = static_cast<double>(t.position);
    if (t.playing && t.stamp && tickMs > t.stamp)
        pos += static_cast<double>(tickMs - t.stamp) * static_cast<double>(kMsTicks) * t.rate; // ms -> ticks, scaled by rate
    if (pos < 0) pos = 0;
    if (t.duration > 0 && pos > static_cast<double>(t.duration)) pos = static_cast<double>(t.duration); // clamp to end
    return static_cast<int64_t>(pos);
}

bool MusicApp(const std::wstring& id) { // the players people listen to music in, by their app id
    static const wchar_t* const kApps[] = {L"spotify", L"applemusic", L"itunes", L"tidal", L"deezer", L"amazonmusic", L"amazon music", L"youtube-music",
                                           L"youtubemusic", L"youtube music", L"ytm-rs.exe", L"ytmdesktop", L"soundcloud", L"pandora", L"qobuz", L"cider", L"plexamp", L"foobar2000", L"musicbee",
                                           L"aimp", L"winamp", L"zunemusic", L"dopamine", L"anghami", L"jiosaavn",
                                           L"cinhimbnkk", L"cinhimbnkkaeohfgghhklpknlkffjgod", L"pjibgclleladliembfgfagdaldikeohf"}; // youtube music and spotify installed as web apps
    const std::wstring low = Lower(id);
    for (const wchar_t* k : kApps)
        if (low.find(k) != std::wstring::npos) return true;
    return false;
}

bool Browser(const std::wstring& name) {
    for (const wchar_t* b : {L"Browser", L"Chrome", L"Edge", L"Firefox", L"Zen", L"Brave", L"Opera", L"Vivaldi", L"Helium", L"Chromium", L"Chromium-based browser"})
        if (name == b) return true;
    return false;
}

bool SameTrack(const Track& a, const Track& b) { // true = nothing worth repainting
    if (a.app != b.app || a.title != b.title || a.artist != b.artist || a.album != b.album || a.music != b.music || a.strictLyrics != b.strictLyrics) return false;
    if (a.recordingId != b.recordingId || a.status != b.status || a.playing != b.playing || a.canPrev != b.canPrev || a.canNext != b.canNext || a.canSeek != b.canSeek || a.seekAdvertised!=b.seekAdvertised ||
        a.canShuf != b.canShuf || a.canRep != b.canRep || a.shuffle != b.shuffle ||
        a.repeat != b.repeat || a.rate != b.rate || a.duration != b.duration || a.timelineStart != b.timelineStart ||
        a.coverId != b.coverId) // id compare, not bytes
        return false;
    const int64_t predicted = ElapsedAt(a, b.stamp); // where a should be at b's time
    return std::llabs(predicted - b.position) < kDrift; // only a real seek counts
}

template <class State>
void Ping(const State& s) noexcept { // wake ui thread, it pulls a snapshot
    if (s.closed.load()) return;
    const HWND hwnd = s.notify.load();
    if (hwnd && IsWindow(hwnd)) PostMessageW(hwnd, s.msg.load(), 0, 0); // post, never send: called off ui thread
}

struct MediaSt {
    std::atomic<HWND> notify{nullptr};
    std::atomic<UINT> msg{0};
    std::atomic<bool> closed{false}, started{false}, running{false}, pending{false}; // pending/running drive the worker
    std::atomic<uint64_t> metadataGen{0}; // invalidates in-flight artwork on source/metadata changes
    std::atomic<uint64_t> propertiesGen{0}; // actual selected-session metadata events, distinct from topology changes
    std::atomic<uint64_t> settleGen{0}; // bumps per song/app change, older follow-up reads drop out

    mutable std::mutex mu; // guards everything below
    Manager manager{nullptr};
    Session session{nullptr}; // currently hooked session
    Session publishedSession{nullptr}; // session of the visible track, not merely hooked
    Manager::SessionsChanged_revoker listRev;
    Manager::CurrentSessionChanged_revoker curRev;
    Session::MediaPropertiesChanged_revoker propsRev;
    Session::PlaybackInfoChanged_revoker pbRev;
    Session::TimelinePropertiesChanged_revoker tlRev;
    Track track;
    std::wstring selId;
    bool has = false;
    bool sent = false; // first result always pings
    uint64_t timelineAt=0; // latest confirmed timeline report or successful seek
    uint64_t playbackAt = 0; // selected session playback observation; never overwritten by an older full refresh

    std::wstring coverKey; // worker-only, no lock needed
    uint64_t keyTick = 0; // when coverKey last changed
    media_policy::MetadataGap metadataGap; // refresh-worker only
    std::atomic<bool> metadataPending{false}; // keep bounded settle checks active
    media_policy::NavigationRecovery navigationRecovery; // guarded by mu
    std::wstring navigationSource; // selected transport only, never reused across sources
    std::atomic<bool> artUnsure{false}; // the art read with a new song was the last song's: spotify names the song before it swaps the picture, so look again
    media_policy::TimelineLead timelineLead; // bounded evidence for out-of-order provider events, under mu
    uint64_t staleTlSig=0; // rejected previous-recording report until a newer timeline arrives
    uint64_t tlSig = 0; // the app's last timeline report, to tell a fresh one from a re-read of the old (guarded by mu)
    uint64_t seq = 0, recordingSeq = 0, sessionSeq=0; // under mu
    Track priorArt; // last accepted art before a recording changed; bounded to one image
    Session priorArtSession{nullptr}; // do not infer identity from a provider ID alone
    uint64_t publishedPropertiesGen=0;
    struct ArtRequest {
        SS::IRandomAccessStreamReference thumb{nullptr};
        uint64_t recording = 0, generation = 0;
    };
    ArtRequest nextArt;
    bool artRunning = false;
    uint64_t publishedGen = 0; // metadata generation of the visible recording
    uint64_t artAskedAt = 0, artAskedGen = 0;

    bool loop = false; // our own loop, for apps with no repeat of their own (guarded by mu)
    std::wstring loopSel; // session the loop was turned on for
    uint64_t loopGen = 0; // bumps to cancel a pending restart
    uint64_t loopDue = 0; // tick ms the pending restart fires, 0 = none

    struct Seen { // every app reporting media, watched so the one being heard can be followed (guarded by mu)
        Session session{nullptr};
        Session::PlaybackInfoChanged_revoker pb;
        Session::MediaPropertiesChanged_revoker props;
        std::wstring appId, app, title, artist;
        bool dirty=true;
        bool playing = false, music = false;
        Playback status=Playback::Unavailable;
        uint64_t since = 0, stopped = 0; // tick ms it last began and last stopped playing
    };
    std::map<std::wstring, Seen> seen;
    bool reread = false; // the next look reads every app's song, not only those that just started (guarded by mu)
    std::vector<MediaSource> sources, sourcesSent; // what the ui shows; what it was last told (guarded by mu)
    std::wstring pin; // followed by hand, empty: whatever's playing (guarded by mu)
};
using MediaP = std::shared_ptr<MediaSt>;

void Poke(const MediaP& s) noexcept;

Playback Status(const MC::GlobalSystemMediaTransportControlsSessionPlaybackInfo& pb) {
    if (!pb) return Playback::Unavailable;
    using P = MC::GlobalSystemMediaTransportControlsSessionPlaybackStatus;
    switch (pb.PlaybackStatus()) {
        case P::Playing: return Playback::Playing;
        case P::Paused: return Playback::Paused;
        case P::Stopped: return Playback::Stopped;
        case P::Changing: return Playback::Changing;
        default: return Playback::Unavailable;
    }
}
void PublishPlayback(const MediaP& s,const Session& sel) noexcept {
    try {
        if(!sel||s->closed.load())return;
        uint64_t at=GetTickCount64();
        const auto pb=sel.GetPlaybackInfo();
        if(!pb)return;
        const Playback status=Status(pb);
        const bool playing=status==Playback::Playing;
        const auto controls=pb.Controls();
        const bool canSeek=controls&&controls.IsPlaybackPositionEnabled();
        bool changed=false;
        {
            std::lock_guard lock(s->mu);
            if(s->closed.load()||!s->has||s->session!=sel||s->publishedSession!=sel||at<s->playbackAt)return;
            s->playbackAt=at;
            const bool transitional=status==Playback::Changing;
            changed=!transitional&&s->track.SetPlayingAt(playing,at);
            if(s->track.status!=status){s->track.status=status;changed=true;}
            if(!transitional&&controls&&s->track.seekAdvertised!=canSeek){s->track.seekAdvertised=canSeek;changed=true;}
            const bool seek=media_policy::SeekAvailable(s->track.seekAdvertised,s->track.duration)&&
                status!=Playback::Stopped&&status!=Playback::Unavailable&&status!=Playback::Changing;
            if(s->track.canSeek!=seek){s->track.canSeek=seek;changed=true;}
            if(status==Playback::Stopped||status==Playback::Unavailable){
                if(s->track.position!=0||s->track.stamp!=0){s->track.position=0;s->track.stamp=0;changed=true;}
            }
        }
        if(changed)Ping(*s);
    } catch(...) { LogErr(L"playback event"); }
}
void KickPlayback(const std::weak_ptr<MediaSt>& w,const Session& sel) noexcept {
    if(auto s=w.lock()){PublishPlayback(s,sel);Poke(s);}
}

void PublishTimeline(const MediaP& s,const Session& sel) noexcept;
void KickTimeline(const std::weak_ptr<MediaSt>& w,const Session& sel) noexcept {
    if(auto s=w.lock()){PublishTimeline(s,sel);Poke(s);}
}

void Kick(const std::weak_ptr<MediaSt>& w) noexcept { // weak so handlers don't keep state alive
    try {
        if (auto s = w.lock()) Poke(s);
    } catch (...) {
        LogErr(L"kick");
    }
}

winrt::fire_and_forget Settle(std::weak_ptr<MediaSt> w, uint64_t gen) { // apps like spotify publish a new song in steps: read again once it has landed
    try {
        for (int step = 0; step < kSettleSteps; ++step) {
            co_await winrt::resume_after(step == 0 ? kSettleFirst : step == 1 ? kSettleLast : kSettleMore);
            auto s = w.lock();
            if (!s || s->closed.load() || s->settleGen.load() != gen) co_return; // a newer change restarted the schedule
            if (step >= 2) { // past the usual two: keep going only while the song still has no art
                std::lock_guard lock(s->mu);
                const auto& t=s->track;
                const bool active=t.status!=Playback::Stopped&&t.status!=Playback::Unavailable;
                const bool nav=s->navigationRecovery.Needs(GetTickCount64(),s->navigationSource==s->selId,
                    active,t.duration>0,t.canSeek);
                if (!s->has || (!nav&&!s->metadataPending.load()&&t.duration>0&&t.cover&&!s->artUnsure.load()))
                    co_return; // complete recording; no perpetual background polling
            }
            Poke(s);
        }
    } catch (...) {
        LogErr(L"settle");
    }
}

void KickSettle(const std::weak_ptr<MediaSt>& w) noexcept { // song or app changed: read now and twice more shortly after
    try {
        if (auto s = w.lock()) {
            ++s->metadataGen; // invalidate artwork even while the metadata worker awaits a provider
            Poke(s);
            Settle(w, ++s->settleGen);
        }
    } catch (...) {
        LogErr(L"kick");
    }
}

void CloseMedia(const MediaP& s) noexcept {
    try {
        Manager::SessionsChanged_revoker r1; // locals outlive the lock scope
        Manager::CurrentSessionChanged_revoker r2;
        Session::MediaPropertiesChanged_revoker r3;
        Session::PlaybackInfoChanged_revoker r4;
        Session::TimelinePropertiesChanged_revoker r5;
        Manager mgr{nullptr};
        Session ses{nullptr},displayed{nullptr};
        std::map<std::wstring, MediaSt::Seen> gone; // and every watched app's handler
        {
            std::lock_guard lock(s->mu);
            s->closed.store(true);
            gone.swap(s->seen);
            r1 = std::move(s->listRev); // move revokers out so they die outside the lock
            r2 = std::move(s->curRev);
            r3 = std::move(s->propsRev);
            r4 = std::move(s->pbRev);
            r5 = std::move(s->tlRev);
            mgr = std::move(s->manager);
            ses = std::move(s->session);
            displayed=std::move(s->publishedSession);s->nextArt={};
        } // com release happens here, unlocked
    } catch (...) {
        LogErr(L"close");
    }
}

void KickProperties(const std::weak_ptr<MediaSt>& w, const Session& sender) noexcept {
    try { if(auto s=w.lock()){
        {
            std::lock_guard lock(s->mu);
            if(s->closed.load()||(s->session!=sender&&s->publishedSession!=sender))return;
            ++s->propertiesGen;
            ++s->metadataGen; // invalidate in-flight image under the same event lock
        }
        Poke(s);
        Settle(w,++s->settleGen);
    }}catch(...){LogErr(L"properties event");}
}

void Hook(const MediaP& s, const Session& sel) { // swap event handlers to the new session
    {
        std::lock_guard lock(s->mu);
        if (s->closed.load() || s->session == sel) return; // already hooked
    }
    Session::MediaPropertiesChanged_revoker a;
    Session::PlaybackInfoChanged_revoker b;
    Session::TimelinePropertiesChanged_revoker c;
    if (sel) {
        std::weak_ptr<MediaSt> w = s;
        try { // register outside the lock, winrt calls can block
            a = sel.MediaPropertiesChanged(winrt::auto_revoke, [w](const Session& sender,auto&&) { KickProperties(w,sender); }); // new song: metadata may still be landing
            b = sel.PlaybackInfoChanged(winrt::auto_revoke, [w](const Session& sender,auto&&) { KickPlayback(w,sender); });
            c = sel.TimelinePropertiesChanged(winrt::auto_revoke, [w](const Session& sender, auto&&) { KickTimeline(w,sender); });
        } catch (...) {
            LogErr(L"hook"); // partial hooks are fine, refresh still polls
        }
    }
    Session::MediaPropertiesChanged_revoker oa; // old handlers revoked at scope end
    Session::PlaybackInfoChanged_revoker ob;
    Session::TimelinePropertiesChanged_revoker oc;
    Session old{nullptr};
    {
        std::lock_guard lock(s->mu);
        if (s->closed.load()) return; // new revokers drop here and unhook
        oa = std::move(s->propsRev); // swap under lock, release after
        ob = std::move(s->pbRev);
        oc = std::move(s->tlRev);
        s->propsRev = std::move(a);
        s->pbRev = std::move(b);
        s->tlRev = std::move(c);
        old = std::move(s->session); // old session ref dropped outside lock
        s->session = sel;
        s->playbackAt=0;s->timelineAt=0;
    }
}

bool ReadPb(Track& t, const MC::GlobalSystemMediaTransportControlsSessionPlaybackInfo& pb) {
    if (!pb) return false;
    t.status = Status(pb);
    t.playing = t.status == Playback::Playing;
    if (auto c = pb.Controls()) {
        t.canPrev = c.IsPreviousEnabled();
        t.canNext = c.IsNextEnabled();
        t.seekAdvertised = c.IsPlaybackPositionEnabled();
        t.canShuf = c.IsShuffleEnabled();
        t.canRep = c.IsRepeatEnabled();
    }
    if (auto v = pb.IsShuffleActive()) t.shuffle = v.Value(); // IReference, null if app doesn't report
    if (auto r = pb.AutoRepeatMode()) {
        switch (r.Value()) {
            case RepeatMode::Track: t.repeat = 1; break;
            case RepeatMode::List: t.repeat = 2; break;
            default: t.repeat = 0; break;
        }
    }
    if (auto rate = pb.PlaybackRate()) {
        const double d = rate.Value();
        if (d > 0.0 && d < 16.0) t.rate = d; // ignore paused 0 and garbage rates
    }
    return true;
}

uint64_t ReadTl(Track& t, const MC::GlobalSystemMediaTransportControlsSessionTimelineProperties& tl,
                  uint64_t nowMs) { // returns a signature of the app's report, the same until it reports again
    t.stamp = nowMs; // default: position valid now
    if (!tl) return 0;
    const int64_t start = tl.StartTime().count();
    const int64_t end = tl.EndTime().count();
    if(end<=start)return 0; // an empty report is not a new timeline signature
    t.timelineStart=start;
    t.duration = end - start; // normalise to start = 0
    t.position = std::max<int64_t>(0, tl.Position().count() - start);
    if (t.duration > 0) t.position = std::min(t.position, t.duration);
    const WF::DateTime last = tl.LastUpdatedTime(); // when the app reported position
    const int64_t age = (winrt::clock::now() - last).count(); // ticks
    if (last.time_since_epoch().count() > 0 && age > 0 && age < kDayTicks) { // skip unset/bogus timestamps
        const uint64_t ageMs = static_cast<uint64_t>(age / kMsTicks);
        t.stamp = ageMs < nowMs ? nowMs - ageMs : 1; // backdate stamp so extrapolation catches up
    }
    const auto sig=(uint64_t)tl.Position().count()*1000003u ^ (uint64_t)last.time_since_epoch().count() ^
        (uint64_t)end ^ ((uint64_t)start*1000033u);
    return sig ? sig : 1; // reserve zero for absent/invalid reports
}

void PublishTimeline(const MediaP& s,const Session& sel) noexcept {
    try {
        const uint64_t at=GetTickCount64();
        const auto generation=s->metadataGen.load();
        Track t;
        const auto sig=ReadTl(t,sel.GetTimelineProperties(),at);
        if(!sig||t.duration<=0)return; // blank browser timeline does not replace a real one
        bool post=false;
        {
            std::lock_guard lock(s->mu);
            if(s->closed.load()||!s->has||s->publishedSession!=sel||s->session!=sel||
               generation!=s->publishedGen||generation!=s->metadataGen.load()||
               at<s->timelineAt||sig==s->tlSig||sig==s->staleTlSig)return;
            if(s->track.status==Playback::Stopped||s->track.status==Playback::Unavailable)return;
            s->timelineLead.Observe(sig,s->tlSig,at,t.duration,t.position,s->track.duration,ElapsedAt(s->track,at));
            s->tlSig=sig;s->staleTlSig=0;s->timelineAt=at;
            s->track.position=t.position;s->track.duration=t.duration;s->track.stamp=t.stamp;s->track.timelineStart=t.timelineStart;
            s->track.canSeek=media_policy::SeekAvailable(s->track.seekAdvertised,t.duration)&&s->track.status!=Playback::Changing;
            post=true;
        }
        if(post)Ping(*s);
    } catch(...) {LogErr(L"timeline event");}
}

WF::IAsyncAction ReadThumb(SS::IRandomAccessStreamReference thumb,
                               std::shared_ptr<std::vector<uint8_t>> out) { // shared_ptr survives coroutine suspends
    auto stream = co_await thumb.OpenReadAsync();
    const uint64_t size = stream.Size(); // may be 0 for unknown-length streams
    if (size > kMaxCover) {
        stream.Close();
        co_return;
    }
    SS::DataReader reader(stream);
    out->reserve(static_cast<size_t>(size));
    while (out->size() < kMaxCover) {
        const uint32_t want = size ? static_cast<uint32_t>(std::min<uint64_t>(kChunk, size - std::min<uint64_t>(size, out->size()))) : static_cast<uint32_t>(std::min<size_t>(kChunk,kMaxCover-out->size())); // rest or a chunk
        if (!want) break;
        const uint32_t got = co_await reader.LoadAsync(want); // 0 = eof
        if (!got) break;
        const size_t at = out->size();
        out->resize(at + got);
        reader.ReadBytes(winrt::array_view<uint8_t>(out->data() + at, out->data() + at + got)); // copy into tail
    }
    reader.Close();
}

// Exactly one thumbnail read in flight; a new request replaces the queued one.
winrt::fire_and_forget ArtworkWorker(MediaP s) {
    try {
        co_await winrt::resume_background();
        for (;;) {
            MediaSt::ArtRequest request;
            {
                std::lock_guard lock(s->mu);
                if (s->closed.load() || !s->nextArt.thumb) {s->artRunning=false;co_return;}
                request=std::move(s->nextArt);
                s->nextArt={};
            }
            auto bytes=std::make_shared<std::vector<uint8_t>>();
            std::optional<Seed> palette;
            try {
                co_await ReadThumb(request.thumb,bytes);
                if (!bytes->empty()) {
                    bool cached=false;
                    {
                        std::lock_guard lock(s->mu);
                        if(s->track.cover&&*s->track.cover==*bytes){palette=s->track.palette;cached=true;}
                        else if(s->priorArt.cover&&*s->priorArt.cover==*bytes){palette=s->priorArt.palette;cached=true;}
                    }
                    ComPtr<IWICImagingFactory> factory;
                    if (!cached) {
                        if(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)))) {
                            auto src=gfx::Decode(bytes->data(),bytes->size(),96,factory.Get());
                            if(src) palette=theme::FromBmp(src.Get(),factory.Get());
                            else bytes->clear();
                        }else bytes->clear(); // unverified image: keep the fallback
                    }
                }
            } catch (...) {bytes->clear();LogErr(L"thumbnail worker");}
            bool changed=false;
            {
                std::lock_guard lock(s->mu);
                if (s->closed.load()) {s->artRunning=false;co_return;}
                if (media_policy::CanPublishArtwork(s->has,s->track.recordingId,request.recording,
                    s->metadataGen.load(),s->publishedGen,request.generation,!bytes->empty())) {
                    Track& t=s->track;
                    if (t.AcceptArtwork(*bytes,s->priorArt,s->publishedSession==s->priorArtSession)) {
                        if (!t.cover || *t.cover!=*bytes) {
                            t.cover=std::move(bytes);t.coverId=++s->seq;t.palette=palette;changed=true;
                        }
                        s->artUnsure.store(false);
                    } else s->artUnsure.store(true);
                }
            }
            if (changed) Ping(*s);
        }
    } catch (...) {
        std::lock_guard lock(s->mu);s->artRunning=false;
        LogErr(L"artwork worker");
    }
}
void QueueArtwork(const MediaP& s,SS::IRandomAccessStreamReference thumb,uint64_t generation) {
    bool launch=false;
    {
        std::lock_guard lock(s->mu);
        if(s->closed.load()||!s->has||!thumb||generation!=s->metadataGen.load()||generation!=s->publishedGen)return;
        const uint64_t now=GetTickCount64();
        if(s->artAskedGen==generation&&s->artAskedAt&&now-s->artAskedAt<600)return;
        s->artAskedAt=now;s->artAskedGen=generation;
        s->nextArt={std::move(thumb),s->track.recordingId,generation};
        launch=!s->artRunning;
        if(launch)s->artRunning=true;
    }
    if(launch)ArtworkWorker(s);
}

winrt::fire_and_forget ArmLoop(MediaP s);

winrt::fire_and_forget LookAgain(std::weak_ptr<MediaSt> w, uint64_t ms) { // the hold on a paused player runs out with no event to say so
    co_await winrt::resume_after(std::chrono::milliseconds(ms));
    Kick(w);
}

// watches every app reporting media and picks the one to follow: the app pinned by hand; else the music heard most recently begun, so
// lyrics stay with the song; else whatever else is playing; else the last one followed, then windows' own pick
WF::IAsyncOperation<Session> Survey(MediaP s, Manager mgr) {
    const uint64_t now = GetTickCount64();
    std::map<std::wstring, Session> live;
    auto all = mgr.GetSessions();
    auto playback = [](const Session& x) {
        try {
            auto pb = x.GetPlaybackInfo();
            return Status(pb);
        } catch (...) {
            return Playback::Unavailable;
        }
    };
    // AUMID describes an application, not a transport session. Multiple
    // browser tabs/windows can expose identical AUMIDs. Assign a process-local
    // opaque identity per live WinRT Session and persist it until it disappears.
    Session current{nullptr};
    try {current=mgr.GetCurrentSession();}catch(...){LogErr(L"current session");}
    std::wstring cur;
    std::map<std::wstring,std::wstring> providers;
    for(uint32_t i=0;i<all.Size();++i){
        Session x=all.GetAt(i);
        if(!x)continue;
        const auto duplicate=media_policy::FindSession(live,x,[](const auto& e){return e.second;});
        if(duplicate!=live.end())continue;
        const std::wstring raw=ToW(x.SourceAppUserModelId());
        std::wstring key;
        {
            std::lock_guard lock(s->mu);
            const auto prior=media_policy::FindSession(s->seen,x,[](const auto& e){return e.second.session;});
            key=prior!=s->seen.end()&&prior->second.appId==raw?prior->first:L"session:"+std::to_wstring(++s->sessionSeq);
        }
        providers.emplace(key,raw);
        live.emplace(key,x);
        if(x==current)cur=key;
    }
    std::vector<std::wstring> look; // apps whose song to read: outside the lock
    std::map<std::wstring, MediaSt::Seen> dropped; // handlers released outside it too
    std::weak_ptr<MediaSt> w = s;
    {
        std::lock_guard lock(s->mu);
        if (s->closed.load()) co_return nullptr;
        for (auto it = s->seen.begin(); it != s->seen.end();) {
            if (live.count(it->first)) ++it;
            else dropped.insert(s->seen.extract(it++));
        }
        for (const auto& [id, x] : live) {
            MediaSt::Seen& e = s->seen[id];
            bool fresh = e.session != x;
            if (e.session != x) {
                e.session = x;
                e.title.clear();e.artist.clear();e.music=false;e.playing=false;e.since=0;e.stopped=0;
                e.appId=providers.at(id);
                e.app=AppName(e.appId);
                if(e.app.empty())e.app=L"Media session";
                e.dirty=true;
                try {
                    e.pb=x.PlaybackInfoChanged(winrt::auto_revoke,[w](auto&&,auto&&){Kick(w);});
                    e.props=x.MediaPropertiesChanged(winrt::auto_revoke,[w](const Session& sender,auto&&){
                        if(auto st=w.lock()){
                            {
                                std::lock_guard lk(st->mu);
                                for(auto& [key,seen]:st->seen){(void)key;if(seen.session==sender)seen.dirty=true;}
                            }
                            Kick(w);
                        }
                    });
                } catch (...) {
                    LogErr(L"watch");
                }
            }
            e.status=playback(x);
            const bool playing=e.status==Playback::Playing;
            if (playing && !e.playing) e.since = now, look.push_back(id); // windows' own pick wins a tie, as at start
            else if (!playing && e.playing) e.stopped = now;
            else if (fresh || e.dirty || s->reread || (playing && e.title.empty())) look.push_back(id); // active but still unidentified; retry only on existing refreshes
            e.playing = playing;e.dirty=false;
        }
        s->reread = false;
    }
    for (const std::wstring& id : look) { // a browser only says whether it's music through what's playing
        Session x{nullptr};
        {
            std::lock_guard lock(s->mu);
            auto it = s->seen.find(id);
            if (it != s->seen.end()) x = it->second.session;
        }
        if (!x) continue;
        std::wstring title, artist;
        try {
            if (auto props = co_await x.TryGetMediaPropertiesAsync()) title = ToW(props.Title()), artist = ToW(props.Artist());
        } catch (...) {
            LogErr(L"source properties");
        }
        const std::wstring raw=providers.at(id);
        bool music=MusicApp(raw); // generic browser evidence is qualified against its own committed timeline, not a nearby window
        std::lock_guard lock(s->mu);
        auto it = s->seen.find(id);
        if (it != s->seen.end()) it->second.title = title, it->second.artist = artist, it->second.music = music;
    }
    Session pick{nullptr};
    uint64_t holdFor = 0;
    {
        std::lock_guard lock(s->mu);
        auto best = [&]() {
            const std::wstring* found=nullptr;
            uint64_t newest=0;
            for(const auto& [id,e]:s->seen)
                if(media_policy::AutoCandidate(e.playing,!e.title.empty(),
                    s->has&&s->publishedSession==e.session&&!s->track.title.empty())&&
                    media_policy::PreferAuto(e.since,id==cur,id==s->selId,newest,
                        found&&*found==cur,found&&*found==s->selId,found!=nullptr)){
                    found=&id;newest=e.since;
                }
            return found;
        };
        const std::wstring* chosen = nullptr;
        auto pinned = s->pin.empty() ? s->seen.end() : s->seen.find(s->pin);
        auto now_ = s->seen.find(s->selId);
        if (pinned != s->seen.end()) {
            chosen = &pinned->first;
        } else {
            if (!s->pin.empty()) s->pin.clear(); // the app closed: back to following
            const std::wstring* heard=best();
            bool holding = now_ != s->seen.end() && now_->second.session==s->publishedSession && !now_->second.playing && now_->second.stopped && now - now_->second.stopped < kHoldMs;
            if (holding && (!heard || s->seen[*heard].since < now_->second.stopped)) holdFor = kHoldMs - (now - now_->second.stopped) + 50, chosen = &now_->first; // between songs
            else if (heard) chosen = heard;
            else if (now_ != s->seen.end()) chosen = &now_->first;
            else if (auto c = s->seen.find(cur); c != s->seen.end()) chosen = &c->first;
            else if (!s->seen.empty()) chosen = &s->seen.begin()->first;
        }
        std::vector<MediaSource> list;
        for (const auto& [id, e] : s->seen) list.push_back({id, e.app, e.title, e.artist, e.playing,e.music,chosen&&*chosen==id,e.status});
        s->sources = std::move(list);
        if (chosen) pick = s->seen[*chosen].session;
    }
    if (holdFor) LookAgain(w, holdFor);
    co_return pick;
}

WF::IAsyncAction Refresh(MediaP s) { // pull full state, publish if changed
    Manager mgr{nullptr};
    const uint64_t generation=s->metadataGen.load();
    const uint64_t propertiesGeneration=s->propertiesGen.load();
    {
        std::lock_guard lock(s->mu);
        mgr=s->manager;
    }
    if (!mgr) co_return;

    Session sel{nullptr};
    try {
        sel = co_await Survey(s, mgr);
    } catch (...) {
        LogErr(L"survey");
        co_return; // a failed enumeration is not evidence that every session closed
    }
    bool moved = false;
    {
        std::lock_guard lock(s->mu);
        moved = s->publishedSession != sel;
    }
    if(generation!=s->metadataGen.load()||propertiesGeneration!=s->propertiesGen.load()){s->pending.store(true);co_return;}
    Track t;
    bool providerMusic=false;
    uint64_t playbackAt=0,timelineAt=0,tlSig=0;
    std::wstring selId;
    SS::IRandomAccessStreamReference thumb{nullptr};
    const bool has = static_cast<bool>(sel);
    if (sel) {
        const auto provider=ToW(sel.SourceAppUserModelId());
        {
            std::lock_guard lock(s->mu);
            const auto it=media_policy::FindSession(s->seen,sel,[](const auto& e){return e.second.session;});
            if(it==s->seen.end())co_return;
            selId=it->first;
            t.app=it->second.app;
        }
        t.sourceId=selId;
        bool propsRead=false;
        try { // each read guarded separately so one failure keeps the rest
            if (auto props = co_await sel.TryGetMediaPropertiesAsync()) {
                t.title = ToW(props.Title());
                t.artist = ToW(props.Artist());
                t.album = ToW(props.AlbumTitle());
                thumb = props.Thumbnail(); // null for many browsers
                propsRead=true;
                const auto type=props.PlaybackType();
                providerMusic=type&&type.Value()==WM::MediaPlaybackType::Music;
            }
        } catch (...) {
            LogErr(L"media properties");
        }
        bool playbackRead=false;
        try {
            playbackAt=GetTickCount64();
            playbackRead=ReadPb(t, sel.GetPlaybackInfo());
        } catch (...) {
            LogErr(L"playback info");
        }
        // A provider can keep the same title while omitting the artist in a
        // valid report. An independently matching duration is enough to
        // restore that one field for the same selected transport only.
        int64_t partialDuration=0;
        if(!moved&&propsRead&&!t.title.empty()&&t.artist.empty()){
            try {
                const auto tl=sel.GetTimelineProperties();
                if(tl)partialDuration=(std::max)(int64_t{0},tl.EndTime().count()-tl.StartTime().count());
            } catch(...) { LogErr(L"partial metadata timeline"); }
        }
        {
            std::lock_guard lock(s->mu);
            const bool sameSession=!moved&&s->has&&s->selId==selId;
            const auto& old=s->track;
            if(t.artist.empty()&&!old.artist.empty()&&media_policy::ReuseMissingArtist(sameSession,t.title==old.title,
                t.album.empty()||old.album.empty()||t.album==old.album,old.duration,partialDuration))
                t.artist=old.artist;
            const bool incomplete=!propsRead||media_policy::PartialIdentity(t.title.empty(),
                t.title==old.title,t.artist.empty(),!old.artist.empty());
            if(sameSession&&!playbackRead){
                // A failed read is not a reported stop or a revocation of controls.
                t.playing=old.playing;t.status=old.status;t.canPrev=old.canPrev;t.canNext=old.canNext;
                t.seekAdvertised=old.seekAdvertised;t.canShuf=old.canShuf;t.canRep=old.canRep;
                t.shuffle=old.shuffle;t.repeat=old.repeat;t.rate=old.rate;
                playbackAt=s->playbackAt;
            }
            const bool active=t.status!=Playback::Stopped&&t.status!=Playback::Unavailable;
            const bool defer=s->metadataGap.Observe(sameSession,!old.title.empty(),incomplete,active,GetTickCount64());
            const bool wasPending=s->metadataPending.exchange(defer);
            if(defer&&!wasPending)Settle(s,++s->settleGen); // bounded retry even if no property event followed the partial read
            if(defer)co_return; // keep the committed recording atomically; do not mix a new timeline or picture into it
            // A blank failed topology read can be ignored without treating a real properties
            // change as the old recording once its bounded grace has expired.
            if(media_policy::KeepMetadata(sameSession,propertiesGeneration==s->publishedPropertiesGen,
                    !propsRead,!old.title.empty())&&active){
                t.title=old.title;t.artist=old.artist;t.album=old.album;
            }
        }
        // A previously identified candidate can become blank between Survey and the actual read.
        // Do not replace the still-playing published recording with an unready auto-selected source.
        if(moved&&t.title.empty()){
            std::lock_guard lock(s->mu);
            const auto previous=s->seen.find(s->selId);
            const bool incumbentPlaying=s->has&&previous!=s->seen.end()&&
                previous->second.session==s->publishedSession&&previous->second.playing&&!s->track.title.empty();
            if(media_policy::DeferUnidentifiedSwitch(s->pin.empty(),incumbentPlaying,!t.title.empty())){
                if(auto it=s->seen.find(selId);it!=s->seen.end()&&it->second.session==sel)
                    it->second.title.clear();
                co_return; // existing topology/metadata settle or playback events will retry
            }
        }
        const uint64_t nowMs = GetTickCount64();
        timelineAt=nowMs;
        try {
            tlSig = ReadTl(t, sel.GetTimelineProperties(), nowMs);
        } catch (...) {
            t.stamp = nowMs; // ReadTl may throw before setting it
            LogErr(L"timeline");
        }
        if (!moved && t.duration <= 0) { // firefox-based browsers blank the timeline ~1s after each real report: keep the last real one running
            std::lock_guard lock(s->mu);
            const Track& old = s->track;
            if (s->has && selId == s->selId && old.duration > 0 && t.SameRecording(old)) {
                t.position = ElapsedAt(old, nowMs);
                t.duration = old.duration;
                t.timelineStart = old.timelineStart;
                t.stamp = nowMs;
            }
        }
        if (tlSig && t.duration > 0) { // spotify and chromium report position only on play, pause, seek and song change
            std::lock_guard lock(s->mu);
            const Track& old = s->track;
            if (!moved && tlSig == s->tlSig && s->has && selId == s->selId && old.title == t.title && old.artist == t.artist) {
                t.position = ElapsedAt(old, nowMs); // nothing new reported: that old position is stale, keep our clock running
                t.stamp = nowMs;
            }
        }

        std::wstring key = selId + L'\x1f' + t.title + L'\x1f' + t.artist + L'\x1f' + t.album; // unit separator, can't clash with text
        const bool newKey = moved || key != s->coverKey;
        if (newKey) {
            s->coverKey = std::move(key);
            s->keyTick = nowMs;
        }
        t.music=MusicApp(provider); // stable direct app/PWA identity; opaque browsers need strict metadata


    } else {
        s->coverKey.clear();
        s->metadataGap.Reset();s->metadataPending.store(false);
    }

    if(generation!=s->metadataGen.load()||propertiesGeneration!=s->propertiesGen.load()){s->pending.store(true);co_return;}
    Hook(s, sel);
    if(moved&&sel)Settle(s,++s->settleGen); // another app: its song may still be landing
    bool changed = false, rearm = false, recoverNavigation=false;
    {
        std::lock_guard lock(s->mu);
        if (s->closed.load()) co_return;
        if(generation!=s->metadataGen.load()||propertiesGeneration!=s->propertiesGen.load()){s->pending.store(true);co_return;} // newer metadata must win
        const bool same=has&&s->has&&!moved&&selId==s->selId&&t.SameRecording(s->track);
        if(moved||!has){s->navigationRecovery.Reset();s->navigationSource.clear();}
        if(same){
            if(t.status==Playback::Changing){
                t.playing=s->track.playing;t.seekAdvertised=s->track.seekAdvertised;
            }
            t.recordingId=s->track.recordingId;t.cover=s->track.cover;t.coverId=s->track.coverId;t.palette=s->track.palette;
            if(t.album.empty())t.album=s->track.album;
        }else{
            if(s->track.cover){s->priorArt=s->track;s->priorArtSession=s->publishedSession;}
            // Same album is deliberately allowed only after matching the newly reported thumbnail.
            t.recordingId=has?++s->recordingSeq:0;
            s->artUnsure.store(has);
            s->artAskedAt=0;
            s->nextArt={};
        }
        s->publishedGen=generation;
        s->publishedPropertiesGen=propertiesGeneration;
        const bool sameSession=has&&s->has&&!moved&&selId==s->selId;
        const uint64_t handoffAt=GetTickCount64();
        if(sameSession&&!same&&!tlSig&&s->timelineLead.Matches(s->tlSig,handoffAt)){
            // Some providers blank the raw timeline immediately after the
            // valid event. The bounded candidate is still the verified report.
            tlSig=s->tlSig;
            t.position=ElapsedAt(s->track,handoffAt);t.duration=s->track.duration;
            t.timelineStart=s->track.timelineStart;t.stamp=handoffAt;
        }
        const bool led=sameSession&&!same&&s->timelineLead.Matches(tlSig,handoffAt);
        if(sameSession&&!same&&!tlSig&&s->tlSig)s->staleTlSig=s->tlSig; // don't forget the prior signature on a blank handoff
        const bool rejected=media_policy::RejectTimeline(tlSig,s->tlSig,s->staleTlSig,sameSession,same,led);
        if(rejected){
            s->staleTlSig=tlSig;
            t.position=0;t.duration=0;t.stamp=0;t.timelineStart=0;t.canSeek=false;
        }else if(moved||(tlSig&&tlSig!=s->staleTlSig))s->staleTlSig=0;
        if(!same)s->timelineLead.Reset(); // candidate can only serve one metadata transition
        if(same&&s->timelineAt>timelineAt){
            t.position=s->track.position;t.duration=s->track.duration;t.stamp=s->track.stamp;t.timelineStart=s->track.timelineStart;
        }else{
            if(tlSig&&!rejected){
                if(same)s->timelineLead.Observe(tlSig,s->tlSig,timelineAt,t.duration,t.position,
                    s->track.duration,ElapsedAt(s->track,timelineAt));
                s->tlSig=tlSig;
            }else if(!same)s->tlSig=0;
            if(!same||(tlSig&&!rejected))s->timelineAt=timelineAt; // a blank read cannot outrank a real callback
        }
        s->publishedSession=sel;
        if(has&&s->has&&!moved&&s->session==sel&&selId==s->selId&&s->playbackAt>playbackAt){
            t.playing=s->track.playing;t.status=s->track.status;t.seekAdvertised=s->track.seekAdvertised; // newer confirmed event wins
            if(same){
                if(s->timelineAt<=timelineAt){t.position=ElapsedAt(s->track,GetTickCount64());t.stamp=GetTickCount64();}
            }
        }else if(has&&s->session==sel)s->playbackAt=playbackAt;
        // Qualify generic songs only after the committed timeline is validated.
        if(has&&Browser(t.app)&&!t.music){
            const bool declared=providerMusic||cove::BrowserAlbumEvidence(t.album,t.artist)||(same&&s->track.strictLyrics);
            t.strictLyrics=!cove::BrowserSongTitle(t.title,t.artist,t.duration/1e7,declared).empty();
            t.music=t.music||t.strictLyrics;
        }
        if(has){
            if(auto seen=s->seen.find(selId);seen!=s->seen.end()&&seen->second.session==sel)
                seen->second.music=t.music,seen->second.title=t.title,seen->second.artist=t.artist;
            for(MediaSource& one:s->sources)
                if(one.id==selId)one.music=t.music,one.title=t.title,one.artist=t.artist;
        }
        if(t.status==Playback::Stopped||t.status==Playback::Unavailable){t.position=0;t.stamp=0;}
        if (s->loop && (moved || selId != s->loopSel)) s->loop = false; // loop belongs to the session it was turned on for
        t.canSeek=media_policy::SeekAvailable(t.seekAdvertised,t.duration)&&
            t.status!=Playback::Stopped&&t.status!=Playback::Unavailable&&t.status!=Playback::Changing;
        // An externally-triggered track change can also arrive before its
        // timeline/capability. Rearm on a real identity change, not each poll.
        if(has&&s->has&&!moved&&!same&&!t.title.empty()&&
           t.status!=Playback::Stopped&&t.status!=Playback::Unavailable&&
           (t.duration<=0||!t.canSeek)){
            s->navigationRecovery.Arm(GetTickCount64());s->navigationSource=selId;
            recoverNavigation=true;
        }
        if (!t.canRep && t.canSeek) { // no repeat of its own: we loop it by seeking back
            t.canRep = true;
            t.repeat = s->loop ? 1 : 0;
        }
        if (!t.canPrev && t.canSeek) t.canPrev = true; // no previous of its own: restart the track, like music players
        auto sameSource = [](const MediaSource& a, const MediaSource& b) { return a.id == b.id && a.playing == b.playing && a.followed == b.followed && a.title == b.title && a.artist == b.artist && a.app==b.app && a.music==b.music&&a.status==b.status; };
        bool listMoved = s->sources.size() != s->sourcesSent.size() || !std::equal(s->sources.begin(), s->sources.end(), s->sourcesSent.begin(), sameSource);
        if (listMoved) s->sourcesSent = s->sources;
        changed = !s->sent || has != s->has || selId != s->selId || listMoved || !SameTrack(s->track, t); // skip redundant repaints
        if (changed) {
            s->track = std::move(t);
            s->selId = std::move(selId);
            s->has = has;
            s->sent = true;
        }
        rearm = s->loop && s->has;
    }
    if (changed) Ping(*s); // ping outside the lock
    if(recoverNavigation)Settle(s,++s->settleGen);
    if (rearm) ArmLoop(s); // timeline may have moved, reschedule the restart
    bool want=false;
    {
        std::lock_guard lock(s->mu);
        want=has&&thumb&&(s->artAskedGen!=generation||!s->artAskedAt||GetTickCount64()-s->keyTick<kCoverRetry||((!s->track.cover||s->artUnsure.load())&&GetTickCount64()-s->keyTick<20000));
    }
    if(want)QueueArtwork(s,std::move(thumb),generation);
}

winrt::fire_and_forget Worker(MediaP s) { // single refresh loop, holds a strong ref
    try {
        co_await winrt::resume_after(kDebounce); // let the event burst settle
        for (;;) {
            while (!s->closed.load() && s->pending.exchange(false)) { // coalesce pokes into one refresh
                try {
                    co_await Refresh(s);
                } catch (...) {
                    LogErr(L"refresh");
                }
            }
            s->running.store(false);
            if (s->closed.load() || !s->pending.load() || s->running.exchange(true)) break; // recheck: poke may race the store
        }
    } catch (...) {
        s->running.store(false);
        LogErr(L"worker");
    }
}

void Poke(const MediaP& s) noexcept { // request a refresh, start worker if idle
    if (s->closed.load()) return;
    s->pending.store(true);
    if (s->running.exchange(true)) return; // worker already active, it will see pending
    try {
        Worker(s);
    } catch (...) {
        s->running.store(false);
        LogErr(L"start worker");
    }
}

winrt::fire_and_forget StartMedia(MediaP s) {
    try {
        co_await winrt::resume_background(); // RequestAsync must not block the ui thread
        Manager mgr{nullptr};
        for(int attempt=0;attempt<4&&!s->closed.load();++attempt){
            try{mgr=co_await Manager::RequestAsync();}catch(...){LogErr(L"session manager");}
            if(mgr)break;
            if(attempt<3)co_await winrt::resume_after(std::chrono::seconds(1<<attempt));
        }
        if (!mgr||s->closed.load()) co_return;
        std::weak_ptr<MediaSt> w = s;
        auto r1 = mgr.SessionsChanged(winrt::auto_revoke, [w](auto&&, auto&&) { KickSettle(w); });
        auto r2 = mgr.CurrentSessionChanged(winrt::auto_revoke, [w](auto&&, auto&&) { KickSettle(w); });
        {
            std::lock_guard lock(s->mu);
            if (s->closed.load()) co_return; // closed meanwhile, revokers unhook on return
            s->manager = mgr;
            s->listRev = std::move(r1);
            s->curRev = std::move(r2);
        }
        Poke(s); // initial read
    } catch (...) {
        LogErr(L"start");
    }
}

WF::IAsyncOperation<bool> SeekTicks(MediaP s, Session sel, int64_t rel, uint64_t expectedRecording=0) { // rel = ticks from track start
    uint64_t recording=0;
    int64_t target=0;
    {
        std::lock_guard lock(s->mu);
        if(s->closed.load()||!s->has||s->session!=sel||s->publishedSession!=sel||(!s->pin.empty()&&s->pin!=s->selId)||
           !s->track.canSeek||s->track.duration<=0||s->metadataGen.load()!=s->publishedGen)co_return false;
        recording=s->track.recordingId;
        if(expectedRecording&&recording!=expectedRecording)co_return false;
        rel=std::clamp<int64_t>(rel,0,s->track.duration);
        // The command uses the same verified timeline that drew this control.
        // A blank/previous raw report must not silently reset its offset.
        target=media_policy::SeekTarget(s->track.timelineStart,s->track.duration,rel);
    }
    const bool ok = co_await sel.TryChangePlaybackPositionAsync(target); // absolute provider timeline
    if (ok) {
        bool post = false;
        {
            std::lock_guard lock(s->mu);
            if (!s->closed.load() && s->has && s->session==sel&&s->publishedSession==sel&&(s->pin.empty()||s->pin==s->selId)&&s->track.recordingId==recording && s->track.duration > 0) {
                s->track.position = std::min(rel, s->track.duration); // optimistic update, app event lags
                s->track.stamp = GetTickCount64();s->timelineAt=s->track.stamp;
                post = true;
            }
        }
        if (post) Ping(*s);
    }
    co_return ok;
}

double LeftMs(const Track& t) { // real time until the track ends, at its playback rate
    return static_cast<double>(t.duration - ElapsedAt(t, GetTickCount64())) / kMsTicks / t.rate;
}

winrt::fire_and_forget ArmLoop(MediaP s) { // one pending restart per loop cycle, a newer arm cancels the older
    try {
        uint64_t gen = 0, waitMs = 0;
        {
            std::lock_guard lock(s->mu);
            if (s->closed.load() || !s->loop || !s->has || s->track.duration <= 0) co_return;
            const double left = LeftMs(s->track);
            if (!s->track.playing && left > kLoopEndMs) { // paused by the user: nothing pending, play re-arms
                ++s->loopGen;
                s->loopDue = 0;
                co_return;
            }
            waitMs = left > kLoopLeadMs ? static_cast<uint64_t>(left) - kLoopLeadMs : 0;
            const uint64_t due = GetTickCount64() + waitMs;
            const uint64_t drift = due > s->loopDue ? due - s->loopDue : s->loopDue - due;
            if (s->loopDue && drift < kLoopSlackMs) co_return; // pending restart still on time, don't stack another
            gen = ++s->loopGen;
            s->loopDue = due;
        }
        co_await winrt::resume_after(std::chrono::milliseconds(waitMs));
        Session sel{nullptr};
        bool replay = false, early = false;
        {
            std::lock_guard lock(s->mu);
            if (s->closed.load() || !s->loop || gen != s->loopGen || !s->has) co_return; // turned off or re-armed meanwhile
            s->loopDue = 0;
            const double left = LeftMs(s->track);
            if (!s->track.playing && left > kLoopEndMs) co_return; // paused by the user while we waited: leave it
            early = left > 2.0 * kLoopLeadMs; // timeline moved while we waited
            replay = !s->track.playing; // ran to the end and stopped
            sel = s->session;
        }
        if (early) {
            ArmLoop(s);
            co_return;
        }
        if (!sel || !co_await SeekTicks(s, sel, 0)) co_return;
        if (replay) co_await sel.TryPlayAsync();
        ArmLoop(s); // next cycle
    } catch (...) {
        LogErr(L"loop");
    }
}

enum class Cmd { PauseOnly, TogglePlay, Next, Previous, Seek, Shuffle, Repeat };

winrt::fire_and_forget RunCmd(MediaP s, Cmd cmd, double arg) { // by value: keeps state alive across awaits
    try {
        Session sel{nullptr};
        uint64_t recording=0;
        {
            std::lock_guard lock(s->mu);
            if(s->closed.load()||!s->has||(!s->pin.empty()&&s->pin!=s->selId))co_return;
            sel=s->publishedSession; // capture the visible session before yielding off the UI thread
            recording=s->track.recordingId;
        }
        if(!sel)co_return;
        co_await winrt::resume_background(); // provider commands remain off the UI thread
        {
            std::lock_guard lock(s->mu);
            if(!media_policy::CanDispatchCommand(!s->closed.load()&&s->has&&(s->pin.empty()||s->pin==s->selId),s->publishedSession==sel,s->track.recordingId,recording))co_return;
        }
        bool ok = false, navigated=false;
        switch (cmd) {
            case Cmd::PauseOnly: ok = co_await sel.TryPauseAsync(); break;
            case Cmd::TogglePlay: {
                const auto before=sel.GetPlaybackInfo();
                const bool playing=before&&before.PlaybackStatus()==MC::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
                // Explicit play/pause on capable providers; avoid waiting for a rejected toggle.
                const bool direct=before&&before.Controls()&&(playing?before.Controls().IsPauseEnabled():before.Controls().IsPlayEnabled());
                if(direct)ok=playing?co_await sel.TryPauseAsync():co_await sel.TryPlayAsync();
                else ok=co_await sel.TryTogglePlayPauseAsync();
                if(!ok){
                    {
                        std::lock_guard lock(s->mu);
                        if(!media_policy::CanDispatchCommand(!s->closed.load()&&s->has&&(s->pin.empty()||s->pin==s->selId),s->publishedSession==sel,s->track.recordingId,recording))co_return;
                    }
                    const auto after=sel.GetPlaybackInfo();
                    const bool now=after&&after.PlaybackStatus()==MC::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
                    if(before&&after&&now==playing){
                        {
                            std::lock_guard lock(s->mu);
                            if(!media_policy::CanDispatchCommand(!s->closed.load()&&s->has&&(s->pin.empty()||s->pin==s->selId),s->publishedSession==sel,s->track.recordingId,recording))co_return;
                        }
                        if(direct)ok=co_await sel.TryTogglePlayPauseAsync();
                        else ok=playing?co_await sel.TryPauseAsync():co_await sel.TryPlayAsync();
                    }
                }
                break;
            }
            case Cmd::Next: ok = co_await sel.TrySkipNextAsync(); navigated=ok; break;
            case Cmd::Previous: {
                const auto pb = sel.GetPlaybackInfo();
                if (pb && pb.Controls() && pb.Controls().IsPreviousEnabled()) {
                    ok = co_await sel.TrySkipPreviousAsync();navigated=ok;
                } else ok = co_await SeekTicks(s, sel, 0); // no previous of its own: restart the track
                break;
            }
            case Cmd::Seek: {
                int64_t dur=0;
                {
                    std::lock_guard lock(s->mu);
                    if(!media_policy::CanDispatchCommand(!s->closed.load()&&s->has&&(s->pin.empty()||s->pin==s->selId),s->publishedSession==sel,s->track.recordingId,recording)||!s->track.canSeek)co_return;
                    // The user's fraction belongs to the committed recording's
                    // verified timeline, not a raw report left over after a skip.
                    dur=s->track.duration;
                }
                if (dur <= 0) break;
                const double f = std::clamp(arg, 0.0, 1.0);
                ok = co_await SeekTicks(s, sel, static_cast<int64_t>(f * static_cast<double>(dur)),recording);
                break;
            }
            case Cmd::Shuffle: {
                const auto pb = sel.GetPlaybackInfo();
                bool cur = false;
                if (pb)
                    if (auto v = pb.IsShuffleActive()) cur = v.Value(); // null treated as off
                ok = co_await sel.TryChangeShuffleActiveAsync(!cur);
                break;
            }
            case Cmd::Repeat: {
                const auto pb = sel.GetPlaybackInfo();
                if (!(pb && pb.Controls() && pb.Controls().IsRepeatEnabled())) { // no repeat of its own: we loop it
                    bool on = false;
                    {
                        std::lock_guard lock(s->mu);
                        if(!media_policy::CanDispatchCommand(!s->closed.load()&&s->has&&(s->pin.empty()||s->pin==s->selId),s->publishedSession==sel,s->track.recordingId,recording))co_return;
                        on = s->loop = !s->loop;
                        s->loopSel = s->selId;
                        ++s->loopGen; // cancel any pending restart
                        s->loopDue = 0;
                        if (s->has && s->track.canRep) s->track.repeat = on ? 1 : 0; // show it right away
                    }
                    Ping(*s);
                    if (on) ArmLoop(s);
                    ok = true;
                    break;
                }
                RepeatMode cur = RepeatMode::None;
                if (pb)
                    if (auto v = pb.AutoRepeatMode()) cur = v.Value();
                const RepeatMode next = cur == RepeatMode::None ? RepeatMode::List // cycle none -> list -> track
                                      : cur == RepeatMode::List ? RepeatMode::Track
                                                                : RepeatMode::None;
                ok = co_await sel.TryChangeAutoRepeatModeAsync(next);
                break;
            }
        }
        if(cmd==Cmd::TogglePlay||cmd==Cmd::PauseOnly)PublishPlayback(s,sel);
        if(navigated){
            bool follow=false;
            {
                std::lock_guard lock(s->mu);
                // An acknowledgement may arrive after a different source was
                // selected. Never let this command resync another transport.
                if(!s->closed.load()&&s->has&&s->publishedSession==sel&&
                   (s->pin.empty()||s->pin==s->selId)){
                    s->navigationRecovery.Arm(GetTickCount64());s->navigationSource=s->selId;
                    follow=true;
                }
            }
            // Coalesce rapidly accepted skips into the existing settle sequence.
            // No additional transport commands, and no idle timer.
            if(follow)Settle(s,++s->settleGen);
        }
        Poke(s); // also recover if a provider accepts a control without emitting an event
        if (!ok) Log(L"command", L"not accepted by the session"); // app refused, events will resync ui
    } catch (...) {
        LogErr(L"command");
    }
}

struct RadioState {
    std::atomic<HWND> notify{nullptr};
    std::atomic<UINT> msg{0};
    std::atomic<bool> closed{false}, started{false}, asked{false}, desiredActive{false};
    std::atomic<ULONGLONG> tried{0};
    std::atomic<bool> hasWifi{false}, hasBt{false}, wifiOn{false}, btOn{false};
    std::mutex mu; // guards handles, revokers and demand
    radio_policy::Demand demand;
    WR::Radio wifi{nullptr}, bt{nullptr};
    WR::Radio::StateChanged_revoker wifiRev, btRev;
};
using RadioP = std::shared_ptr<RadioState>;

void OnRadio(const std::weak_ptr<RadioState>& w, const WR::Radio& sender, uint64_t epoch) noexcept {
    try {
        auto s=w.lock();
        if(!s || s->closed.load() || !sender) return;
        {
            std::lock_guard lock(s->mu);
            if(!s->demand.AcceptEvent(epoch)) return;
        }
        const auto kind=sender.Kind();
        const bool on=sender.State()==WR::RadioState::On;
        bool changed=false;
        {
            std::lock_guard lock(s->mu);
            if(!s->demand.AcceptEvent(epoch)) return;
            if(kind==WR::RadioKind::WiFi) changed=s->wifiOn.exchange(on)!=on;
            else if(kind==WR::RadioKind::Bluetooth) changed=s->btOn.exchange(on)!=on;
        }
        if(changed) Ping(*s);
    } catch (...) { LogErr(L"radio changed"); }
}

// Keep radio objects (instant commands and a cached snapshot), not their
// expensive Windows StateChanged monitors, while the drawer is closed.
// All subscription changes happen off the UI thread. A new visibility
// epoch arriving during an asynchronous operation schedules reconciliation.
winrt::fire_and_forget StartRadios(RadioP s) {
    try {
        co_await winrt::resume_background();
        for(;;) {
            radio_policy::Plan plan{};
            WR::Radio wifi{nullptr}, bt{nullptr};
            WR::Radio::StateChanged_revoker oldW, oldB;
            {
                std::lock_guard lock(s->mu);
                auto next=s->demand.Take();
                if(!next) co_return;
                plan=*next;
                wifi=s->wifi; bt=s->bt;
                if(!plan.active) {
                    oldW=std::move(s->wifiRev);
                    oldB=std::move(s->btRev);
                }
            }
            // Revoke unlocked, and before reading a closed drawer snapshot.
            oldW={}; oldB={};
            try {
                const bool initial=!s->asked.exchange(true);
                if(initial) {
                    const auto access=co_await WR::Radio::RequestAccessAsync();
                    if(access!=WR::RadioAccessStatus::Allowed) Log(L"radios", L"access not allowed; states are read-only");
                }
                if((initial || plan.active) && (!wifi || !bt)) {
                    s->tried.store(GetTickCount64());
                    const auto radios=co_await WR::Radio::GetRadiosAsync();
                    const bool haveW=!!wifi, haveB=!!bt;
                    for(const auto& r:radios) {
                        const auto kind=r.Kind();
                        if(kind==WR::RadioKind::WiFi && !haveW && (!wifi || (wifi.State()!=WR::RadioState::On && r.State()==WR::RadioState::On))) wifi=r;
                        else if(kind==WR::RadioKind::Bluetooth && !bt && !haveB) bt=r;
                    }
                }
                // Handles are useful even if the panel closed during discovery.
                // A late worker must not install watchers for an obsolete epoch.
                {
                    std::lock_guard lock(s->mu);
                    if(s->closed.load()) co_return;
                    s->wifi=wifi; s->bt=bt;
                    if(!s->demand.Accept(plan)) continue;
                }
                std::weak_ptr<RadioState> w=s;
                WR::Radio::StateChanged_revoker wr, br;
                if(plan.active) {
                    if(wifi) wr=wifi.StateChanged(winrt::auto_revoke,[w,epoch=plan.epoch](const WR::Radio& r,auto&&){OnRadio(w,r,epoch);});
                    if(bt) br=bt.StateChanged(winrt::auto_revoke,[w,epoch=plan.epoch](const WR::Radio& r,auto&&){OnRadio(w,r,epoch);});
                }
                const bool wifiOn=wifi && wifi.State()==WR::RadioState::On;
                const bool btOn=bt && bt.State()==WR::RadioState::On;
                {
                    std::lock_guard lock(s->mu);
                    if(!s->demand.Accept(plan)) continue;
                    oldW=std::move(s->wifiRev);oldB=std::move(s->btRev);
                    s->wifiRev=std::move(wr); s->btRev=std::move(br);
                    s->hasWifi.store(!!wifi);s->hasBt.store(!!bt);
                    s->wifiOn.store(wifiOn);s->btOn.store(btOn);
                }
                oldW={};oldB={};
                // Re-read after subscription publication, catching a state
                // transition between registering and installing the snapshot.
                if(plan.active) {
                    if(wifi) OnRadio(w,wifi,plan.epoch);
                    if(bt) OnRadio(w,bt,plan.epoch);
                }
                Ping(*s);
            } catch (...) { LogErr(L"radios reconcile"); }
        }
    } catch (...) {
        std::lock_guard lock(s->mu);
        s->demand.Failed();
        LogErr(L"radios start");
    }
}

void LaunchRadios(const RadioP& s) noexcept {
    try { StartRadios(s); }
    catch (...) {
        std::lock_guard lock(s->mu);
        s->demand.Failed();
        LogErr(L"radios launch");
    }
}

winrt::fire_and_forget SetRadio(RadioP s, bool wifiRadio, bool on) {
    try {
        co_await winrt::resume_background();
        WR::Radio r{nullptr};
        {
            std::lock_guard lock(s->mu);
            if (s->closed.load()) co_return;
            r = wifiRadio ? s->wifi : s->bt;
        }
        if (!r) co_return;
        const auto res=co_await r.SetStateAsync(on ? WR::RadioState::On : WR::RadioState::Off);
        if(res!=WR::RadioAccessStatus::Allowed) Log(L"radios", L"SetStateAsync was not allowed");
        // Explicit clicks still work with no subscription, e.g. when the
        // drawer closes during SetStateAsync. Never publish an optimistic value.
        const bool observed=r.State()==WR::RadioState::On;
        bool changed=false;
        {
            std::lock_guard lock(s->mu);
            if(s->closed.load() || (wifiRadio?s->wifi:s->bt)!=r) co_return;
            changed=(wifiRadio?s->wifiOn:s->btOn).exchange(observed)!=observed;
        }
        if(changed) Ping(*s);
    } catch (...) { LogErr(L"radios set"); }
}

void CloseRadios(const RadioP& s) noexcept {
    try {
        WR::Radio::StateChanged_revoker a, b; // released after lock scope
        WR::Radio wifi{nullptr}, bt{nullptr};
        {
            std::lock_guard lock(s->mu);
            s->closed.store(true); // stops late callbacks from pinging
            s->demand.Close();
            a = std::move(s->wifiRev);
            b = std::move(s->btRev);
            wifi = std::move(s->wifi);
            bt = std::move(s->bt);
        } // radios + revokers released unlocked
    } catch (...) {
        LogErr(L"radios close");
    }
}

}

bool Track::SameRecording(const Track& other) const {
    return app==other.app&&sourceId==other.sourceId&&title==other.title&&artist==other.artist&&(album==other.album||album.empty()||other.album.empty());
}
bool Track::SharedAlbum(const Track& other) const {
    return app==other.app&&sourceId==other.sourceId&&!album.empty()&&!artist.empty()&&album==other.album&&artist==other.artist;
}
bool Track::AcceptArtwork(const std::vector<uint8_t>& bytes,const Track& previous,bool samePriorSession) const {
    // Same bytes are only suspicious on a different recording. Returning to a
    // verified recording must not reject its own thumbnail forever.
    const bool sameRecording=(samePriorSession&&SameRecording(previous)&&!title.empty())||
        media_policy::VerifiedArtworkRecording(!app.empty()&&app==previous.app,
            !title.empty()&&title==previous.title,!artist.empty()&&artist==previous.artist,
            album.empty()||previous.album.empty()||album==previous.album,duration,previous.duration);
    return media_policy::AcceptArtwork(!bytes.empty(),previous.cover&&bytes==*previous.cover,
        SharedAlbum(previous),sameRecording);
}
bool Track::SetPlayingAt(bool value,uint64_t tickMs) {
    if(playing==value||tickMs<stamp)return false;
    position=ElapsedAt(*this,tickMs);stamp=tickMs;playing=value;
    return true;
}
int64_t Track::Elapsed() const { return ElapsedAt(*this, GetTickCount64()); }

double Track::Progress() const {
    if (duration <= 0) return 0.0; // unknown length, avoid div by zero
    return std::clamp(static_cast<double>(Elapsed()) / static_cast<double>(duration), 0.0, 1.0);
}

struct Media::Impl {
    MediaP s; // shared so in-flight coroutines outlive Media
};

Media::Media() {
    try {
        impl = std::make_unique<Impl>();
        impl->s = std::make_shared<MediaSt>();
    } catch (...) {
        impl.reset(); // null impl = every call is a no-op
        LogErr(L"Media()");
    }
}

Media::~Media() {
    if (impl && impl->s) CloseMedia(impl->s); // coroutines see closed and bail
}

void Media::Start(HWND notify, UINT msg) {
    if (!impl || !impl->s) return;
    auto& s = impl->s;
    s->notify.store(notify); // re-targeting allowed on repeat calls
    s->msg.store(msg);
    if (s->started.exchange(true)) return; // start once
    try {
        StartMedia(s); // returns at first co_await
    } catch (...) {
        LogErr(L"Media::Start");
    }
}

bool Media::Snapshot(Track& track) const {
    try {
        if (!impl || !impl->s) {
            track = Track{};
            return false;
        }
        const auto& s = impl->s;
        std::lock_guard lock(s->mu);
        track = s->track; // cheap copy, cover is a shared_ptr
        return s->has;
    } catch (...) {
        LogErr(L"Media::Snapshot");
        return false;
    }
}

void Media::Sources(std::vector<MediaSource>& out, std::wstring& pinned) const {
    if (!impl || !impl->s) return;
    std::lock_guard lock(impl->s->mu);
    out = impl->s->sources;
    for(auto& row:out)row.followed=impl->s->has&&row.id==impl->s->selId;
    pinned = impl->s->pin;
}

void Media::Follow(const std::wstring& id) {
    if (!impl || !impl->s) return;
    {
        std::lock_guard lock(impl->s->mu);
        if(!id.empty()&&!impl->s->seen.count(id))return;
        if(impl->s->pin==id)return;
        impl->s->pin=id;
        if(!id.empty()&&id!=impl->s->selId){impl->s->loop=false;++impl->s->loopGen;}
        ++impl->s->metadataGen;
    }
    Ping(*impl->s);
    Poke(impl->s);
}

void Media::RefreshSources() {
    if (!impl || !impl->s) return;
    {
        std::lock_guard lock(impl->s->mu);
        impl->s->reread = true;
    }
    Poke(impl->s);
}

void Media::PauseOnly() { if (impl && impl->s) try { RunCmd(impl->s, Cmd::PauseOnly, 0); } catch (...) {} }
void Media::TogglePlay() { if (impl && impl->s) try { RunCmd(impl->s, Cmd::TogglePlay, 0); } catch (...) {} } // swallow: ui must not throw
void Media::Next() { if (impl && impl->s) try { RunCmd(impl->s, Cmd::Next, 0); } catch (...) {} }
void Media::Previous() { if (impl && impl->s) try { RunCmd(impl->s, Cmd::Previous, 0); } catch (...) {} }
void Media::Seek(double fraction) {
    if (!(fraction >= 0.0)) fraction = 0.0; // negated form also catches nan
    if (impl && impl->s) try { RunCmd(impl->s, Cmd::Seek, fraction); } catch (...) {}
}
void Media::ToggleShuffle() { if (impl && impl->s) try { RunCmd(impl->s, Cmd::Shuffle, 0); } catch (...) {} }
void Media::CycleRepeat() { if (impl && impl->s) try { RunCmd(impl->s, Cmd::Repeat, 0); } catch (...) {} }

struct Radios::Impl {
    RadioP s; // shared with async start/set
};

Radios::Radios() {
    try {
        impl = std::make_unique<Impl>();
        impl->s = std::make_shared<RadioState>();
    } catch (...) {
        impl.reset(); // degrade to no radios
        LogErr(L"Radios()");
    }
}

Radios::~Radios() {
    if (impl && impl->s) CloseRadios(impl->s); // unhook before window dies
}

void Radios::Start(HWND notify, UINT msg) {
    if (!impl || !impl->s) return;
    auto& s=impl->s;
    s->notify.store(notify);s->msg.store(msg);
    if(s->started.exchange(true)) return;
    bool launch=false;
    {std::lock_guard lock(s->mu);launch=s->demand.Set(s->desiredActive.load());if(!launch)launch=s->demand.Request();}
    if(launch) LaunchRadios(s);
}

void Radios::SetDemand(bool active) {
    if(!impl || !impl->s) return;
    auto& s=impl->s;
    s->desiredActive.store(active);
    if(!s->started.load())return;
    bool launch=false;
    {std::lock_guard lock(s->mu);launch=s->demand.Set(active);}
    if(launch) LaunchRadios(s);
}

void Radios::Recheck() {
    constexpr ULONGLONG kRecheckMs=10000;
    if(!impl || !impl->s || !impl->s->started.load() || (HasWifi()&&HasBt()))return;
    auto& s=impl->s;
    bool launch=false;
    {
        std::lock_guard lock(s->mu);
        if(!s->demand.Active() || GetTickCount64()-s->tried.load()<kRecheckMs)return;
        launch=s->demand.Request();
    }
    if(launch)LaunchRadios(s);
}

bool Radios::HasWifi() const { return impl && impl->s && impl->s->hasWifi.load(); } // lock-free reads for paint
bool Radios::HasBt() const { return impl && impl->s && impl->s->hasBt.load(); }
bool Radios::WifiOn() const { return impl && impl->s && impl->s->wifiOn.load(); }
bool Radios::BtOn() const { return impl && impl->s && impl->s->btOn.load(); }

void Radios::SetWifi(bool on) {
    if (impl && impl->s) try { SetRadio(impl->s, true, on); } catch (...) {} // ui flips when StateChanged fires
}
void Radios::SetBt(bool on) {
    if (impl && impl->s) try { SetRadio(impl->s, false, on); } catch (...) {}
}

}
