#include "find_history.h"
#pragma once
#include <windows.h>
#include <algorithm>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "config.h"
#include "launch_links.h"
#include "launch_drag_policy.h"
#include "indexed_find.h"
#include "find_edit.h"
#include "monitor_placement.h"
#include "lyrics.h"
#include "lyric_preload.h"
#include "media.h"
#include "spectrum.h"
#include "sys.h"
#include "bt.h"
#include "wifi.h"
#include "desk.h"
#include "extras.h"
#include "workspaces.h"
#include "mixer.h"
#include "share.h"
#include "notify.h"
#include "calendar.h"
#include "filejob.h"
#include "shelf.h"
#include "battery.h"
#include "dashboard_attention_policy.h"
#include "system_trends_policy.h"
#include "accent.h"
#include "alarms.h"
#include "gamelog.h"
#include "clipkeeper.h"
#include "sys_rec.h"
#include "sys_phrase.h"
#include "sys_inuse.h"
#include "sys_downloads.h"


enum : UINT { // posted to ui thread by services/worker
    WM_APP_MEDIA = WM_APP + 1,
    WM_APP_RADIOS,
    WM_APP_BRIGHT,
    WM_APP_WEATHER,
    WM_APP_WANIP,
    WM_APP_TRAY,
    WM_APP_APPBAR,
    WM_APP_STATS,
    WM_APP_BT,
    WM_APP_UPDATE,
    WM_APP_WIFI,
    WM_APP_SHARE,
    WM_APP_NOTIFY,
    WM_APP_PICKED, // the color picker finished: wParam rgb, lParam 1 picked / 0 cancelled
    WM_APP_CAL, // calendar events fetched
    WM_APP_SHELF, // a shelf preview is ready
    WM_APP_ACCENT, // windows' accent color changed
    WM_APP_HUDVOL, // reserved legacy notification, ignored
    WM_APP_HUDBRIGHT, // reserved legacy notification, ignored
    WM_APP_VOLKEY, // reserved legacy notification, ignored
    WM_APP_WS, // the workspaces changed
    WM_APP_UPDATES, // the update count is in
    WM_APP_PING, // a host answered, or didn't
    WM_APP_FEEDS, // a widget's feed has something new
    WM_APP_GAMES, // the games library was read again
    WM_APP_GAME, // a game session began (wparam GameLog::kStarted) or ended (kEnded), or a program is to be asked about (kAsk)
    WM_APP_GAMEPICK, // the games page asked for a program to add: the file picker opens after the frame
    WM_APP_CLIP, // a clip, or the recorder: wparam a ClipNews, which says what lparam is
    WM_APP_CLIPS, // the games page's clip pictures or list came in off the ui thread
    WM_APP_PHRASE, // the clip phrase was heard: wparam the milliseconds since it began
    WM_APP_INUSE, // an app started or stopped using the microphone or camera
    WM_APP_DOWNLOADS, // a download grew (wparam 0) or finished (1)
    WM_APP_FILEJOB, // the shelf's copy, move, zip or convert moved on, or finished
    WM_APP_CAPKEY, // a capture key: wparam 0 the screenshot's, 1 the recording's, sys::keys::kPicked with lparam the combo picked
    WM_APP_STUDIOSAVED, // a clip studio save finished after the studio was left: wparam 1 saved, 0 not, 2 a small copy made, 3 one that failed; lparam a new std::wstring* with what to say, for 2 the file
    WM_APP_SHOTTEXT, // a screenshot's words were read: lparam a new std::wstring*, empty when there were none
    WM_APP_SCROLLSHOT, // a scrolling capture finished: wparam 1 the screen could be read
    WM_APP_LYRICS, // a timed lyric document entered the process cache
    WM_APP_APPICON, // refresh Cove-owned Start menu shortcut after selecting its icon
    WM_APP_INDEXEDFIND, // current on-demand Windows index query finished
};

class Hist { // fixed-size rolling graph history
public:
    explicit Hist(size_t capacity, bool prefill = true) : values(prefill ? capacity : 0, 0.0f), limit(capacity) {values.reserve(capacity);}
    void Push(float v) {
        if(!limit)return;
        if(values.size()==limit)values.erase(values.begin()); // drop oldest when full
        values.push_back(v);
        ++version; // lets graphs skip redraw if unchanged
    }
    const std::vector<float>& Values() const { return values; }
    uint64_t Version() const { return version; }
    float Max() const {
        float m = 0;
        for (float v : values) m = v > m ? v : m;
        return m;
    }
    float Last() const { return values.empty()?0.f:values.back(); } // newest sample

private:
    std::vector<float> values;
    size_t limit;
    uint64_t version = 0;
};

class Model {
public:
    explicit Model(const Config& cfg);
    ~Model();
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;

    void Start(HWND notify);
    void Tick(); // cheap per-second sample on ui thread
    void SetLive(bool active, bool processes, bool ping = false); // gates worker polling
    void ReadAudio();
    void OnOpen(); // refresh slow stuff when drawer opens
    void Prefetch(); // a few seconds after launch: weather ready before the panel first opens

    void OnStats(); // pull worker results under lock
    void OnMedia();
    bool OnBright(WPARAM value,LPARAM ticket); // reject old brightness readbacks; true only if displayed state changed
    void OnWx();
    void OpenBt(); // starts bt watcher, only while menu shown
    void CloseBt(); // stops it and frees the list
    void OnBt();
    void OpenWifi(); // wi-fi picker sheet: opens wlan, only while shown
    void CloseWifi(); // frees it and the list
    void OnWifi();
    void ReopenWifi(); // start over, e.g. adapter appeared after opening
    void DropWifiList(); // free the list once the sheet has faded out
    void OnShare(); // refresh the shared-audio list, only while its tab shows

    void SetVol(float v);
    void ToggleMute();
    void SetMic(float v);
    void ToggleMic();
    bool StepVol(float by); // the output playing now, from where it is; false: there's none
    void SetBright(float v);
    void SetAwake(bool on);
    void SetLook(int look); // appearance: 0 dark, 1 light, 2 glass, 3 custom, 4 halobar's; persisted
    void SetPref(int& field, const wchar_t* key, int value); // store a settings value and remember it
    void OpenSettings(); // cove settings sheet, one sheet at a time
    void PickScreen(const std::wstring& name); // live on this screen only
    void CloseSettings();
    void OpenCal(); // the calendar sheet, from the weather card
    void CloseCal();
    void OpenMixer(); // per-app volume, from the volume slider on Home
    void CloseMixer();
    void SetAccent(int mode, int hex); // persisted, drawer crossfades to it; mode 0 wallpaper, 1 custom, 2 windows
    void SetNotifyPills(bool on); // persisted, starts or stops the watcher
    void SetQuiet(bool on); // do not disturb, shared with halobar
    void SetArtBack(bool on); // the media page's album art background, shared with halobar too
    bool PollShared(); // once a second: do not disturb, halobar's pills and theme; true when the look changed
    bool PillsWanted() const { return !quiet && !haloKeeps && (notifyPills || haloPills); } // windows notifications drop as pills now
    bool Following() const { return !(followSystem && systemLook >= 0) && look == kLookHalo; } // the look is halobar's
    bool WatchesDesk() const { return contextualIsland || pillDesk != 0 || deskPill != 0 || deskApps != 0 || appsTheme != 0; } // something here depends on what's under the panel
    int Look() const; // what's drawn: halobar's material while following it, else the pick
    int AccentMode() const; // these four: halobar's while following it and it has its own, else ours
    int AccentHex() const;
    int CustomBg() const;
    int GlassBlur() const;
    int BgOpacity() const; // the solid looks' body: halobar's while following it, the default while it follows us back
    bool CommitHex(); // apply the typed hex if it parses, ends typing either way
    static bool ParseHex(const std::wstring& text, int& rgb); // #rgb, #rrggbb, with or without #
    void CyclePower();
    void CycleOut();
    void SetOutTo(const std::wstring& id); // that output becomes the default: every app following the default goes with it
    std::vector<sys::MediaSource> mediaSources; // every app reporting media, as of the last change
    std::wstring mediaPin; // the one followed by hand, empty: whatever's playing

    const bool portable; // laptop: power mode tile, else output tile
    int pwrMode = -1; // 0 eco, 1 balanced, 2 perf, -1 unknown
    int batPct = -1; // laptop battery, -1 none or unknown
    bool charging = false;
    std::vector<sys::OutDev> outs;
    std::wstring outId;
    sys::Meter meter; // peak meter for visualizer
    std::unique_ptr<sys::Spectrum> spectrum; // frequency bands, only while a visualizer is on screen
    ULONGLONG spectrumAsked=0,vizSilentAt=0;
    void Bands(float (&out)[sys::Spectrum::kBands]); // starts the analyser on first use
    void IdleSpectrum(); // stops it once nothing has asked for a few seconds
    float pingMs = -2, jitterMs = 0; // latency to the internet while the network page shows; -1 no answer, -2 not measured
    Hist pingHist{60};
    // stopwatch and focus sessions, on the timer's own once-a-second tick
    int toolTab = 0; // 0 timer, 1 stopwatch, 2 focus, 3 alarm, 4 to-do, 5 servers
    enum ToolTab { kTabTimer, kTabWatch, kTabFocus, kTabAlarm, kTabTodo, kTabHosts, kToolTabs };
    struct Todo {
        std::wstring text;
        bool done = false;
        int due = 0; // yyyymmdd, 0 none; shown on the calendar's day too
    };
    static int TodoToday(); // today as yyyymmdd
    static int TodoAddDays(int ymd, int days);
    bool TodoDueOn(int y, int mo, int d) const; // anything not done due that day: the calendar marks it
    std::vector<Todo> todos; // the tools page's to-do list, kept in the registry
    std::vector<std::wstring> hosts; // the servers it watches
    enum Field { kFieldNone, kFieldTodo, kFieldHost, kFieldTimer, kFieldAlarmLabel, kFieldGameName, kFieldClipName, kFieldClipPhrase, kFieldCommand, kFieldRenameTodo, kFieldQuickTimer, kFieldQuickFocus, kFieldFocusBreak, kFieldLinkName, kFieldLinkUrl };
    std::vector<cove::launch::Link> launchLinks;
    bool launchEditing=false, launchManaging=false;
    int launchTab=1;
    int launchEditIndex=-1,launchSelected=0;
    bool launchSaveFailed=false,launchReveal=false;
    float launchScroll=0;
    cove::launch::Link launchDraft;
    bool launchIconPickRequested=false,launchIconError=false;
    uint64_t launchEditSession=0; // reject a modal result belonging to an older draft
    cove::launch::ReorderDrag launchDrag;
    bool SaveLaunchLinks(std::vector<cove::launch::Link> links,int select);
    bool MoveLaunchSelection(int delta); // explicitly requested adjacent move in manage mode
    void CancelLaunchEdit();
    bool CommitLaunchEdit();
    int renameTodo = -1;
    std::wstring gameNaming; // the game whose name is being typed
    int field = kFieldNone; // the list field taking keystrokes
    std::wstring fieldEdit;
    int coveResultCols = 1, coveResult = 0, covePage = -1, coveMotion = 0;
    std::wstring coveMessage;
    cove::FindEdit findEdit;
    float coveFindScroll=0;
    int coveFindSelection=-1;
    cove::indexed::Find indexedFind;
    // One active non-Find edit session; stores selection/scroll only, never text.
    enum TextSlot {kTextShelfSearch=1000,kTextShelfEdit,kTextSettings,kTextWidgets,kTextCity,kTextMixer,kTextHex,kTextPass,kTextCode};
    cove::FindEdit textEdit;
    int textEditSlot=0;
    bool textFocusSuspended=false;
    cove::FindEdit& EditFor(int slot) {
        if(textEditSlot!=slot){textEdit={};textEditSlot=slot;}
        return textEdit;
    }
    void ResetTextEdit(){textEdit={};textEditSlot=0;}
    cove::find_history::History coveFindHistory;
    bool coveFindReplayPending=false;
    std::vector<int> coveFindIds; // stable command/file/website IDs in the last rendered result order
    std::vector<cove::launch::Link> coveFindWebIdentities;
    bool coveFindNavigated=false;
    bool coveFindUnavailable=false; // never execute a replacement after a selected action disappears
    std::wstring coveFindQuery;
    int coveFindVisit=0;
    std::optional<cove::indexed::LaunchRequest> coveFindLaunch;
    bool coveFindLaunching=false;
    static constexpr size_t kFieldMax = 120;
    static constexpr int kMaxTodos = 50, kMaxHosts = 12;
    void CommitField(); // enter: the typed line joins its list
    void SaveTodos();
    void SaveHosts(); // and the monitor restarts with them
    AlarmStore alarms;
    int alarmBellTick = 0, alarmSeenTick = 0;
    int alarmEditId = -1; // -1 list view, 0 creating new alarm, >0 editing existing alarm
    int alarmHour = 8, alarmMin = 0;
    bool alarmDaily = false;
    std::wstring alarmLabel;
    void SaveAlarms();
    void SaveAlarmSeen();
    void BeginAlarmEdit(int id);
    void SaveAlarmEditor();
    void CancelAlarmEditor();
    bool TickAlarms();
    bool SnoozeAlarm();
    bool DismissAlarm();
    sys::Workspaces ws; // a tiling manager's workspaces or windows' desktops, only while a widget or tile shows them
    sys::WsState wsNow;
    sys::extras::Updates updates;
    sys::extras::UpdateCount updateNow;
    sys::extras::Pinger pinger;
    std::vector<sys::extras::HostHealth> hostNow;
    void SyncExtras(); // once a second: the workspaces and the monitor run only while something shows them
    bool WantsWs() const;
    int updateTick = 0;
    sys::Tiler tiler = sys::Tiler::kNone; // found at start: its workspaces tile turns on by itself
    bool swOn = false;
    ULONGLONG swStart = 0, swAccum = 0; // running since, and time banked before it
    std::vector<ULONGLONG> laps;
    ULONGLONG SwMs() const { return swAccum + (swOn ? GetTickCount64() - swStart : 0); }
    void SwToggle();
    void SwReset();
    void SwLap();
    bool focusOn = false, focusBreak = false;
    int focusRound = 1, focusMin = 25, breakMin = 5;
    ULONGLONG focusEnd = 0, focusLen = 0;
    bool focusPaused = false;
    ULONGLONG focusHeld = 0; // what's left of the block while paused
    void AdvanceCountdown(ULONGLONG at);
    void AdvanceFocus(ULONGLONG at);
    bool focusSkipped=false;
    ULONGLONG focusCompletedAt=0;
    int focusEvent = 0; // 1 a focus block ended, 2 a break ended; main shows it
    void StartFocus(int focus, int rest);
    void StopFocus();
    void SkipFocus(); // to the next block now
    void FocusPause(bool on);
    double FocusLeft() const;
    double FocusFrac() const;
    void StartPicker(); // the screen color picker
    bool pickPending = false; // asked for: starts once the panel has gone up, so it's not in the way
    void SaveTimer() const;
    void RestoreTimer();
    void StartTimer(int seconds);
    void ExtendTimer();
    void StopTimer();
    void TimerPause(bool on);
    int TimerSeconds() const { return (int)(timerTotal / 1000); } // the last timer's length, for its notification's "start again"
    struct Note {
        enum Kind : uint8_t { kHead, kGroup, kItem, kPara, kAside } kind; // a section, a group's name, a note, words between, a boxed aside
        std::wstring text; // its **bold** marks kept: the screen sets them in a heavier weight
    };
    bool newsDue = false; // just updated and not yet seen: the panel opens on its screen
    bool notesAsk = false; // settings asked for the notes: they show after the frame
    std::wstring notesName; // the update's own name, "The Games Update"
    std::vector<Note> notes; // read when the screen shows, let go when it's gone
    void LoadNews(bool justUpdated); // whether this version's screen is still to be seen
    bool LoadNotes(); // the notes built into the exe; false: there are none
    void FreeNotes();
    void DropNews(); // seen: not again for this version
    bool timerPaused = false;
    ULONGLONG timerHeld = 0; // what's left while paused
    ULONGLONG timerCompletedAt=0; // actual expiry; separate from one-shot notification
    bool TimerDone();
    double TimerLeft() const;
    double TimerFrac() const;
    std::wstring TimerName() const; // its length, for the notification: "25 min" or "1:30"

    const Config& cfg;
    HWND notify = nullptr;

    sys::Stats stats;
    sys::Net net;
    std::vector<sys::ProcRow> procs;
    Hist cpuHist{60}, ramHist{60}, upHist{60}, downHist{60}; // 60 samples = 1 min at 1 hz

    sys::Media media;
    sys::Track track;
    bool hasTrack = false;
    sys::LyricSrc lyrics; // synced lyrics, looked up only while the fullscreen player wants them

    sys::Radios radios;
    sys::Bt bt;
    std::vector<sys::BtDev> btDevs; // ui copy, empty while closed
    bool btOpen = false, btScan = false;
    sys::Share share; // plays the main output on extra devices, idle unless something is shared
    std::vector<sys::ShareOut> shareOuts; // ui copy for the shared-audio tab
    bool shareTab = false; // bluetooth sheet shows the shared-audio tab
    sys::Wifi wifi;
    sys::Mixer mixer; // holds nothing unless the mixer sheet is open or a mixer group needs it
    bool mixerOpen = false;
    sys::Desk desk; // the mixer's groups, chat mix, ducking and profiles, shared with halobar
    sys::DeskEngine deskEngine; // applies them, in whichever app claimed it first
    std::vector<sys::OutDev> mics; // input choices, read while the mixer shows
    std::wstring micId;
    int deskEdit = -1; // the group whose editor is open, -1 none
    int nameFor = -1; // a group's name is being typed
    std::wstring nameEdit;
    std::wstring deskSay; // what a mixer shortcut did, for the banner; taken once
    static constexpr int kMixKeys = 12; // mic, next profile, chat mix both ways, eight groups
    static constexpr size_t kNameMax = 24;
    void DeskTick(float dt, bool fast); // once a second, and several times a second while ducking or metering
    bool DeskFast() const { return mixerOpen || deskEngine.NeedsMeter(desk); }
    void DeskSave(); // an edit: stored for halobar and applied at once
    void DeskKey(int k); // a mixer shortcut
    void CommitName();
    std::vector<sys::WifiNet> wifiNets; // ui copy, empty while closed
    bool wifiOpen = false, wifiScan = false;
    sys::WifiState wifiState = sys::WifiState::Ok;
    sys::WxSvc weather;
    sys::Wx wx;

    sys::AudioDev spk = sys::AudioDev::Spk();
    sys::AudioDev mic = sys::AudioDev::Micro();
    float vol = 0, micVol = 0;
    bool muted = false, micMuted = false;

    sys::Bright bright;
    int brightPct = -1; // -1 hides brightness slider
    UINT_PTR brightTicket=0; // current async read or user write

    bool awake = false;
    int appIcon=0; // global app icon: black (default) or white; separate from theme and tray
    std::function<void()> onAppIconChanged; // shell shortcut refresh, posted by the host
    int look = 0; // appearance picked: 0 dark (default), 1 light, 2 glass, 3 custom, 4 follow halobar, 5 starfall, 6 clear, 7 chrome; Look() is what's drawn
    static constexpr int kLookHalo = 4;
    static constexpr int kLookStarfall = 5; // ours alone: halobar wears it only by following us, and never hands it back
    static constexpr int kLookClear = 6; // picked under glass: the resting pill is only ink, the panel glass on the wallpaper's side
    static constexpr int kLookChrome = 7; // polished metal; halobar numbers it the same, so following works both ways
    struct Halo { // halobar's own theme, read only while following it
        int look = -1; // -1 it follows us back, else 0..3 or clear, like ours
        int glassTint = -1;
        int accent = -1; // -1 ours, 0 wallpaper, 1 the hex
        int accentHex = 0x5B8CFF, customBg = 0x121826, glassBlur = 100, opacity = 100; // halobar's defaults
        bool here = false; // its settings key exists: installed, and run at least once
        bool FollowsUs() const { return here && look < 0; } // then following it back would only loop to dark: settings hides the choice
        bool operator==(const Halo&) const = default;
    } halo;
    int customBg = 0x0B0B0D; // custom look: the panel background, 0xRRGGBB
    int lyricOffsetMs = 0; // lyrics drawn later (+) or earlier (-): the song's own nudge and the output's, together
    int songOffsetMs = 0; // this song's own, [ and ] in fullscreen, kept with its lyrics
    bool energySaver=false; // sampled once per existing model tick
    int outDelayMs = 0; // this output's: wireless headphones play late. the visualizer waits as long
    int outTurn = 0; // bumps as the default output changes
    static constexpr int kSongOffsetMax = 3000, kOutDelayMax = 1000;
    void SetSongOffset(int ms);
    void SetOutDelay(int ms); // for the output playing now, kept for the next time it's used
    void SyncOut(); // cheap: the default output may have changed, its delay, level and meter come with it
    enum OutKind { kOutUnknown, kOutWired, kOutSpeaker, kOutPhones }; // the last two are bluetooth
    int OutWireless(); // which of them it is; looked up once an output
    int glassBlur = 100; // glass: 0 clear .. 100 fully frosted
    struct ThemeSet { int look, accentMode, accentHex, customBg, glassBlur, bgOpacity, glassTint; };
    int appsTheme = 0; // a whole theme of its own while an app is under the panel
    ThemeSet otherSet{}; // the theme not in the live fields: every reader keeps reading those, so nothing can be missed
    int setNow = 0; // which is in them: 0 the desktop's, 1 over apps
    int setTab = -1; // the one settings is editing, -1 whichever applies
    int haloSetWas = 0; // which of halobar's two themes was last read
    bool overApp = false; // an app is under it right now
    void SyncThemeSet(); // the theme that should be live now
    std::wstring ThemeKey(const wchar_t* key) const; // where this value is saved, for the theme that's live
    int glassTint = -1; // glass: its tint, 0xRRGGBB; -1 the plain dark one
    int GlassTint() const { return Following() ? halo.glassTint : glassTint; }
    bool Glassy() const { int l = Look(); return l == 2 || l == kLookClear; } // the look draws on the live blur
    int edge = 0; // 0 top (default), 1 left, 2 right: the user's pick
    int haloEdge = -1; // the edge halobar's dock holds, in our numbering; -1 none (bottom, or not running)
    int haloReach = 0; // pixels its bottom dock rises from the screen's bottom, 0 when it isn't there: the sidebar ends above it
    int Edge() const { return edge != haloEdge ? edge : edge == 0 ? 1 : 0; } // where the panel really docks: never on halobar's edge, off a side to the top, off the top to the left
    int screens = 0; // 0 one screen, 1 every screen (the panel follows the mouse)
    int islandSecs = 0; // the pill over maximized windows, after the mouse leaves: 0 brief, up to kIslandMaxSecs, -1 always
    static constexpr int kIslandMaxSecs = 300;
    bool IslandAlways() const { return islandSecs < 0; }
    UINT IslandLingerMs(UINT brief) const { return !contextualIsland && islandSecs > 0 ? (UINT)islandSecs * 1000 : brief; } // once the mouse is gone
    std::wstring screen; // the one screen, by device name; empty = primary
    std::wstring selectedScreenId; // stable monitor identity; legacy device name is retained for rollback
    int monitorPlacement = 0; // optional context-specific position and width per monitor
    int quickShelfKey = 0; // 0 off; 1 Win+Alt+V, 2 Ctrl+Alt+Shift+V, 3 Win+Alt+S
    bool quickShelfRegistered = false;
    int findShortcut=1;
    bool findRegistered=false;
    cove::MonitorPlacements monitorIslands;
    uint64_t monitorPlacementVersion=0; // no extra polling of monitors when settings are unchanged
    int MonitorWidth(const std::wstring& id, bool app) const;
    int MonitorPosition(const std::wstring& id, bool app) const;
    bool MonitorWidthExplicit(const std::wstring& id, bool app) const;
    void SetMonitorIsland(const std::wstring& id, bool app, int width, int position);
    void ClearMonitorIsland(const std::wstring& id);
    void LoadMonitorIslands();
    void SaveMonitorIslands() const;
    HMONITOR PreferredMonitor() const;
    std::vector<sys::Screen> screenList; // connected screens, read when settings opens
    int accentMode = 0; // 0 colors from the wallpaper (default), 1 custom
    int accentHex = 0xB8C4FF; // custom accent, 0xRRGGBB
    bool hexFocus = false; // the settings hex field is taking keystrokes
    bool passFocus = false, passShow = false, passWrong = false; // the wi-fi password field: taking keystrokes, shown in clear, last try failed
    std::string passFor; // raw ssid of the network being joined
    std::wstring passEdit; // what's typed so far, wiped once used
    bool Typing() const { return hexFocus || passFocus || cityFocus || faceKeys || faceSearch || setSearch || joinPicking || nameFor >= 0 || field != kFieldNone || shelfField != kShelfNone; } // the panel holds the keyboard
    void AskPass(const sys::WifiNet& n); // a new secured network: type its password in the panel
    bool SubmitPass(); // true: native join failed; caller defers the Windows flyout
    void CancelPass();
    int hexTarget = 0; // what the typed hex sets: 0 the accent, 1 the custom background
    std::wstring hexEdit; // what's typed so far, without the #
    int notifyPills = 0; // 1: windows notifications also drop as a pill
    int quiet = 0; // do not disturb: no notification pills; shared with halobar through the same value
    bool haloPills = false; // halobar runs with its pills on: it stays quiet while we're up, so we show them
    enum LivePill { kLiveMeet = 1, kLiveInUse = 2, kLiveDownload = 4, kLivePower = 8 };
    int haloLive = 0; // the live pills halobar shows itself: they don't drop here too
    bool HaloHas(LivePill p) const { return (haloLive & p) != 0; }
    bool haloKeeps = false; // halobar runs with its pills kept to itself: none drop here, ours included
    int fullLyrics = 0; // lyric lookups are opt-in in Cove
    int mediaLyrics = 0; // the media page shows them too, beside the song (off by default)
    int fahr = 0; // temperatures in fahrenheit; until it's set in settings, as the ini says
    bool settingsOpen = false;
    bool primaryReorder=false; double primaryReorderAt=0; // session-only cue
    bool detailSettings = false, changedOnly = false;
    int settingsGroup = 0, settingsUndoSlot = -1, settingsUndoValue = 0, settingsFeatureBand=0;
    static constexpr int kCoveHoverDefault = 400, kCoveHoverFloor = 300;
    int HoverDwell(int requested) const { return contextualIsland ? (std::max)(kCoveHoverFloor, requested) : (std::max)(1, requested); }
    int textFace = 0, peekDelay = kCoveHoverDefault, motionSpeed = 100, motionSpring = 100;
    int islandDouble = 0;
    std::wstring styleStatus;
    bool settingsThemes=false;
    // Isolated preview: no preferences are written until Apply. Closing Settings cancels.
    struct AppearancePreview {
        int look=0, background=0, accentMode=0, accentHex=0, tint=-1, followWindows=0;
    } appearanceBefore;
    int appearancePicked=-1, appearancePage=0;
    void BeginAppearancePreview();
    void PreviewAppearance(int material, int background, int accent);
    void RestoreAppearancePreview();
    void EndAppearancePreview(bool apply);
    std::wstring StyleCode() const;
    bool LoadStyle(const std::wstring& code);
    bool calOpen = false, calFresh = false; // fresh: just opened, start on this month
    bool calForecast = false; // the calendar sheet shows the forecast instead of the month
    sys::cal::Calendars cals; // the user's own calendars from their private links, shared with halobar
    bool calAgenda = false, calLinks = false; // the sheet shows the picked day's events / the connected calendars, in the month's place
    bool calWaiting = false; // "connect" was pressed: the next calendar link copied anywhere is taken
    std::vector<sys::cal::Event> TodayNext(size_t most) const; // what's on now and later today, timed events only
    std::wstring CalSig() const; // what a calendar on show draws, as one string to compare
    int joinKey = 0; // the shortcut into the current or next call, a stage-prefs combo; none until one is picked
    bool joinPicking = false, joinKeyClash = false; // the calendars' list waits for it; another app holds it
    void PickJoinKey(bool on); // the old one is let go meanwhile, so it can be pressed again
    void SetJoinKey(int combo);
    void JoinCall(); // the shortcut: from 10 minutes before a call until its end, else it says there's none
    void StartCalWait(bool google);
    void StopCalWait();
    bool OnClipboard(); // true when a calendar link was taken
    static constexpr UINT_PTR kCalWaitTimer = 7; // the drawer's timer that ends the wait
    int reduceMotion = 0; // calmer animation: no bounce, no drifting, no sliding
    sys::NotifyWatch notifyWatch; // only runs while PillsWanted
    bool timerOn = false;
    sys::Shelf shelf; // what was dropped on the island, and everything copied while that's switched on
    ULONGLONG shelfDropAt = 0, shelfSuccessAt = 0, shelfCancelAt = 0;
    int compactDrop = 0; // opt-in: accept on a visible island without opening the drawer
    bool shelfHot = false; // something droppable is over the panel right now
    uint64_t shelfDrag = 0; // a shelf item the page wants dragged out, started after the frame
    uint64_t shelfPaste = 0; // a card the page wants pasted into the app in front, also after the frame
    int shelfPasteHow = 0; // a sys::Shelf::CopyHow
    std::vector<size_t> shelfPicks; // the files of a stack that drag or paste is about; empty: all of them
    struct ShelfSend { // a card's files copied, moved, zipped or converted, started after the frame: the folder picker is modal
        uint64_t id = 0;
        int kind = sys::FileJob::kCopy, format = sys::FileJob::kPng;
        UINT maxSide = 0;
        std::wstring to; // the explorer window in front when the menu opened; empty: ask
        std::vector<size_t> picks;
    } shelfSend;
    sys::FileJob fileJob; // one at a time
    enum ShelfField { kShelfNone, kShelfSearch, kShelfNote, kShelfCollection };
    int shelfField = kShelfNone; // the shelf's field holding the keyboard
    bool shelfOpenSaved=false; // explicit note creation, consumed on Shelf entry
    std::wstring shelfQuery, shelfEdit; // the search, and a note being typed
    uint64_t shelfNoteFor = 0;
    uint32_t shelfCollectionFor = 0;
    void CommitShelfNote(); // the typed note onto its card, ends typing
    int shelfCapture = 0; // everything copied goes to the shelf too: off unless asked for
    int shelfHistory = sys::Shelf::kHistDef, shelfExpire = sys::Shelf::kExpireNever, shelfClearStart = 0;
    void SyncShelf(); // hands those four to the shelf
    int powerPills = 1; // a pill when it's plugged in or unplugged
    int batLow = 20; // the low battery pill shows at this percent, 5..50
    bool lowShown = false; // shown once per discharge
    void ReadBattery(); // power events and visible Attention only
    int batterySecs=-1;
    sys::BatteryInfo batInfo; // the battery tile's details, read when its tip opens
    int activityBubble = 1; // show active timing tools on the island
    int contextualIsland = 1; // one contextual activity, custom widget layouts are retained separately
    int contextPin = 0; // independent of the old always-visible default; opt in
    // One persisted shape/material, independent of the old dual-layout keys.
    int islandWidth=360, islandHeight=38, islandCurve=100, islandGap=10, islandFloat=0, islandTint=0, islandPos=500;
    int islandAppWidth=0, islandAppHeight=-1, islandAppCurve=-1, islandAppGap=-1, islandAppFloat=-1, islandAppMaterial=-1, islandAppPos=-1, islandAppWidgetMask=-1;
    int IslandAnchorWidth(bool app) const { return app && islandAppWidth>0 ? islandAppWidth : islandWidth; }
    int IslandHeightFor(bool app) const { return app && islandAppHeight>=0 ? islandAppHeight : islandHeight; }
    int IslandCurveFor(bool app) const { return app && islandAppCurve>=0 ? islandAppCurve : islandCurve; }
    int IslandGapFor(bool app) const { return app && islandAppGap>=0 ? islandAppGap : islandGap; }
    int IslandFloatFor(bool app) const { return app && islandAppFloat>=0 ? islandAppFloat : islandFloat; }
    int IslandMaterialFor(bool app) const { return app && islandAppMaterial>=0 ? islandAppMaterial : islandMaterial; }
    int IslandPositionFor(bool app) const { return app && islandAppPos>=0 ? islandAppPos : islandPos; }
    int islandMediaFirst=0, sideNav=0, musicAdaptiveTheme=0;
    int islandMaterial=0, islandCustom=0, islandLyrics=0, captureModule=0, gameModule=0;
    std::vector<int> islandDeskItems, islandAppItems;
    int islandWidgetMask=3; // separate from legacy desktop layout, clock is always present while idle
    bool SideNavigation(float width) const { return contextualIsland && sideNav && width >= 900; }
    int nowShortcutMask = 23, nowTimerMins = 15, nowFocusMins = 25, nowBreakMins = 5;
    int islandLyricScale = 100; // 80–150 percent, independent of fullscreen
    int coveTransition = 0; // dissolve, slide, instant
    bool islandOverApp = false; // actual foreground context, not the theme choice
    bool InstantMotion() const { return reduceMotion || coveMotion == 2; }
    bool InstantPage() const { return reduceMotion || coveTransition == 2; }
    bool sceneTriggerOpen=false; // transient secondary selector
    int dashboardWorkspace=0; // 0 overview, 1 personal Widgets workspace; selection persists
    int dashboardMask = 7; // system pulse, work session, and shortcuts
    int dashboardDetails=127; // CPU, memory, network, active session, tasks, power, storage
    bool dashboardEdit = false, dashboardInsights = false;
    int dashboardExtras = 0;
    bool dashboardTrendPanel = true;
    int dashboardTrends = cove::trends::Default, performanceThird = cove::trends::Gpu;
    Hist gpuTrend{60,false}, diskTrend{60,false};
    std::wstring performanceManager;
    int performanceAction = 0; // 1 launch, 2 choose; dispatched after paint
    void SetPerformanceDemand(bool gpu);
    bool PerformanceGpuValid() const {return stats.gpu >= 0 && gpuTrend.Version()!=0;}
    bool dashboardTime = false, confirmTimeClear = false;
    sys::ProcLeaders dashboardLeaders;
    cove::attention::Summary dashboardAttention;
    struct DriveReading {
        ULONGLONG checked = 0, available = 0, total = 0;
        bool valid = false;
    };
    const DriveReading& DashboardDrive();
    void SetDashboardDemand(int visible);
    bool nowShortcutEdit = false, nowNotes = false;
    uint64_t nowRemoveNote = 0;
    int IslandActivity() const {
        if (!contextualIsland || !activityBubble) return kActNone;
        const int active = Activity();
        // A paused stopwatch remains resumable; do not auto-pin it.
        return active == kActNone && swAccum ? kActWatch : active;
    }
    bool IslandMediaSelected(bool apps, int kind) const;
    bool IslandMusicFor(bool apps) const { return hasTrack && !track.title.empty() && (!contextualIsland ? pillMusic != 0 : track.playing && IslandMediaSelected(apps,kDMusic)); }
    bool IslandMusic() const { return IslandMusicFor(islandOverApp); }
    enum Act { kActNone, kActTimer, kActWatch, kActFocus };
    int IslandDisplayWidth(bool apps,const std::wstring* sampledLyric=nullptr,const std::wstring& monitorId={},bool fullTitle=false) const;
    int IslandHoverWidth(bool apps,const std::wstring& monitorId={}) const {const std::wstring none;return IslandDisplayWidth(apps,&none,monitorId);}
    cove::LyricPreload lyricPreload;
    mutable cove::LyricRecording lyricRecording;
    std::wstring lyricPriorityKey;
    const cove::LyricRecording& CurrentLyricRecording() const;
    std::wstring CurrentLyricKey() const;
    std::shared_ptr<const sys::Lyrics> CurrentLyricDoc() const;
    void PreloadLyrics(bool allowPaused=false,uint64_t now=0);
    mutable std::wstring compactLyricKey;
    mutable uint64_t compactLyricRecording=0;
    mutable std::shared_ptr<const sys::Lyrics> compactLyricDoc; // stable line timeline while the song plays
    float IslandLyricTextWidth(const std::wstring& line, bool apps,bool lyric=true) const;
    int Activity() const; // which one runs, the timer first
    int LiveCount() const { return (int)timerOn+(int)focusOn+(int)swOn; }
    int LiveAt(int index) const {
        if(timerOn && index--==0)return kActTimer;
        if(swOn && index--==0)return kActWatch;
        if(focusOn && index==0)return kActFocus;
        return kActNone;
    }
    std::wstring ActivityText(int act=-1) const; // its time, short enough for the bubble
    float ActivityFrac(int act=-1) const; // its ring, 0..1
    int rememberPage = 1, defaultPage = 0, lastPage = 0; // legacy rail only, by identity
    int initialTab = 0; // contextual drawer: explicit ordinary initial tab, Now by default
    enum PageId { kPgHome, kPgMedia, kPgSystem, kPgNetwork, kPgTools, kPgShelf, kPgWidgets, kPgGames, kPgCapture, kPgToday, kPgControls, kPgLaunch, kPgScenes, kPgFind, kPgClassic, kPgLinks, kPageIds }; // what a page is, wherever it sits on the rail; new ones go last, the numbers are saved
    GameLog games; // what's being played and what was: the games page and its pills
    int gameDetect = 1; // games are noticed as they come to the front
    int gamePill = 1; // a pill with the game's picture when one starts
    int gameSummary = 1; // and one with how long it ran when it closes
    int meetPill = 1, inusePill = 1, downloadPill = 1; // live pills: a meeting about to start, an app with the mic or camera, a download as it comes
    sys::inuse::Watch inuse;
    std::vector<sys::BtCharge> btCharges; // for the long pill: read on a worker, a minute apart, only while it shows them
    mutable std::mutex btChargeLock;
    ULONGLONG btChargesAt = 0;
    std::atomic<bool> btChargeBusy{false};
    void PollBtCharges();
    sys::downloads::Watch downloads;
    void SyncLive(); // the watchers run only while their pills are on
    int gameQuiet = 0; // do not disturb while a game plays
    bool quietByGame = false; // do not disturb was switched on by a game, and goes off with it
    int cueStyle = 0, cueVol = 60; // the games page's sounds: chime, glass or pulse, and how loud
    int cueOn = 1, cueOff = 1; // a sound when a game starts or closes where its pill can't be seen
    int cueAlways = 1; // and even where it can
    int gameSort = GameLog::kByName; // the games list: by name, last played, most played
    // clips: only the game's window is recorded, into a temp file, while a game is played and this is on
    static constexpr int kClipHotId = 0x5300, kClipPauseId = 0x5301, kClipLongId = 0x5302; // the save, pause and long clip shortcuts' ids, held while a game is played that's to be recorded
    static constexpr int kClipKeyIds[] = {kClipHotId, kClipPauseId, kClipLongId};
    static constexpr int kPhraseRoomSecs = 3; // kept past the length when the phrase is on: its clip reaches back to before the words
    static constexpr int kLongSecs = 120; // what the long clip shortcut keeps
    static constexpr int kClipAfters[] = {0, 5, 10}; // seconds still recorded after the key: the moment, and what came of it
    static constexpr int kClipHeights[] = {0, 1440, 1080, 720}; // 0: the game's own size
    static constexpr int kClipSecs[] = {15, 30, 45, 60, 90, 120, 180, 300, 600, 900, 1200, 1800}; // up to thirty minutes: it's kept on disk, not in memory
    static constexpr int kClipFpss[] = {30, 60, 120};
    static constexpr int kClipQualities = 4; // light, balanced, high, max
    static std::wstring ClipSpan(int secs); // "45 s", "1.5 min", "20 min"
    int clipOn = 0, clipSecs = 30, clipQuality = 1, clipAudio = 1, clipCursor = 0, clipFps = 60, clipHeight = 0, clipMic = 0;
    int clipKeyPause = 0, clipKeyLong = 0; // none until one is picked
    int clipAfter = 0;
    std::wstring clipMicId, clipMicName; // the microphone mixed in: empty, the one windows uses for voice chat; else this one, and its name to show
    int clipFull = 0; // always full quality: the recorder never eases off when the pc is full, whatever the game feels
    int clipMark = 1; // a save while a game has the screen: 1 a small mark over it and the sound, 0 only the sound
    int clipShareMb = 10; // the most a clip copied from the studio may weigh, megabytes; 0: as it is
    int clipStudioPlay = 0; // the studio plays by itself: a clip's last seconds as it opens, and a trim's end once it's let go. 0: only when asked
    int ClipKeep() const { return (clipKeyLong & 0xFF) ? (std::max)(clipSecs, kLongSecs) : clipSecs; } // what's kept: the long clip's two minutes only once its key is set
    int clipKeyWhich = 0; // a page waits for a key: 1 save, 2 pause, 3 long clip, 4 the pill away
    static constexpr int kAwayPick = 4;
    int awayKey = 0x300 | 'H'; // ctrl + alt + h: the pill away and back, a stage-prefs combo; 0 none
    bool awayKeyClash = false; // another app holds it
    std::unordered_set<std::wstring> clipsOff; // game ids never recorded
    void ClipOff(const std::wstring& id, bool off);
    std::wstring clipRenaming; // the clip whose new name is being typed
    int clipsEpoch = 0; // goes up when a clip is saved, trimmed, renamed or deleted: the page lists them again
    int clipKey = 0x200 | VK_F9; // alt + f9: a stage-prefs combo
    int clipKeyClash = 0; // the clip keys that couldn't be held, a bit each in kClipKeyIds' order
    std::wstring ClipKeysTaken() const; // those in words: "Alt + F9 (save)"
    ClipKeeper clip; // the game's recorder, kept going; false while there is none
    // capture: screenshots and screen recording, from their own page
    int capOn = 0; // the keys were handed over: asked once, on the page
    int capKeyShot = VK_SNAPSHOT, capKeyRec = 0x800 | 0x400 | 'R'; // printscreen; win + shift + r
    int capKeyWhich = 0; // the page waits for a key: 1 the screenshot's, 2 the recording's
    bool capChoosing = false; // the first-run card's "my own keys": picked before the page opens
    int capCopy = 1, capSave = 1, capEdit = 0, capCursor = 0, capFormat = 0, capQuality = 92;
    int capRecentOpen = 0; // the capture page's list of what was caught lately: folded away until asked for
    int recCodec = 0, recRate = 1, recMbps = 16, recQuality = 70, recFps = 60, recHeight = 0, recKeySecs = 2, recFrag = 0, recSound = 1, recMic = 0, recCursor = 1, recClicks = 0;
    enum CapAsk { kCapNone, kCapShot, kCapRecord, kCapStop, kCapScreen };
    int capAsk = kCapNone; // what the page asks the drawer to start after the frame
    std::wstring capOpen; // a saved screenshot the page asks to open in the editor
    int capDelay = 0; // seconds before a screenshot asked from the page
    int capEpoch = 0; // a capture was saved: the page lists them again
    HWND recWindow = nullptr; // the window being recorded, when it's one window
    std::wstring recWindowName; // what's being recorded, in words: a window's title, the whole screen or an area
    std::unique_ptr<sys::rec::Recorder> recorder; // recording now
    std::wstring recPath, recWhy; // the file being written; why the last one couldn't start
    static std::wstring ShotFolder(); // Pictures\Screenshots, as windows has it
    std::wstring lastClip; // the newest clip saved
    std::wstring clipNot; // why the newest clip couldn't be had: the games page says it, where no pill comes
    ULONGLONG clipNotAt = 0;
    ULONGLONG clipSavedAt = 0; // when the newest clip was safe on the disk: the long pill says so for a moment
    std::wstring clipRoot; // the clips folder, looked up as a game starts: the key press asks nothing of the disk
    int clipsSaving = 0; // clips being written now: the games page shows a card for them until they're done
    void ClipSync(); // once a second and after a change: recording follows the switch, the session and the game's window
    int clipVoice = 0; // a spoken phrase saves a clip too
    std::wstring clipPhrase; // what's said: "Astra clip that" until changed
    std::unique_ptr<sys::phrase::Listener> phrase; // listening only while a game records and the phrase is on
    void PhraseSync();
    std::wstring PhraseWhy() const { return phrase ? phrase->Why() : L""; }
    void ClipSave(bool longer = false, int leadMs = 0); // leadMs: how long ago it was asked for, kept on top of the length
    void ClipKeys(bool on);
    bool clipKeysOn = false; // held: a game is played that's to be recorded, or its last stretch can still be saved
    void ClipNothing(std::wstring why = {}); // a clip key was pressed and there's nothing for it: says why
    std::wstring ClipFolder() const; // videos\cove
    void OnGame(int event); // a session began or ended: do not disturb follows it
    void NotAGame(const std::wstring& id); // its pill said it's no game: what was recorded of it goes, and it's never recorded again
    std::vector<int> faceOn; // the widgets on the widgets page, in order
    std::map<int, int> faceSize; // each one's size there if it was ever chosen: 0 small, 1 wide, 2 large
    void SetFaceSize(int kind, int size);
    void PlaceFaces(const std::vector<int>& order); // the same widgets, in a new order
    void SetFaces(const std::vector<int>& on, const std::map<int, int>& sizes);
    bool faceSearch = false; // the widget gallery's search is taking the keyboard
    bool setSearch = false, setPick = false; // settings' search has the keyboard; enter picked the lit result
    std::wstring setQuery; // what's typed in it: results show in place of the cards while it isn't empty
    int setSel = 0; // the result lit for enter, moved by the arrows
    static constexpr size_t kSetQueryMax = 40;
    std::wstring faceQuery; // and what's typed there
    static constexpr size_t kFaceQueryMax = 40;
    int pageVisit = 0; // bumps as the page changes or the panel closes: what a page had open over itself goes then. not a timer: an idle panel draws no frames
    int facePanel = -1; // the one open in full
    bool faceKeys = false; // and it's taking the keyboard
    bool facesDue = false; // the widgets page drew: its clocks want the next second too
    void ToggleFace(int kind);
    void OpenFace(int kind);
    void CloseFace();
    void SyncFaces(); // what they fetch: everything while the panel's up, screen time's quiet note always
    std::vector<int> pages; // the rail's pages top to bottom, never empty
    int SlotOf(int id) const; // its place on the rail, -1 hidden
    bool HasPage(int id) const { return id >= 0 && id < kPageIds; }
    bool GamesOn() const { return clipOn != 0 && GameEnabled(); } // games are watched and recorded only while their page is on the rail: its switch can't be seen without it
    int DashboardTarget() const {return contextualIsland&&dashboardWorkspace==1?kPgWidgets:kPgClassic;}
    int PrimaryTarget(int id) const {return id==kPgClassic?DashboardTarget():id;}
    int PageAt(int slot) const { return PrimaryTarget(pages[(size_t)(std::clamp)(slot, 0, (int)pages.size() - 1)]); } // past either end: the end
    int OpenPage() const; // the last or the picked page, or the first shown when that one is hidden
    void SetPages(const std::vector<int>& order); // persisted by name; an empty list is refused
    static std::vector<int> DefaultPages();
    static std::vector<int> DefaultTiles();
    static const wchar_t* PageName(int id);
    static const wchar_t* PageAbout(int id);
    static int PageGlyph(int id);
    enum ToolTile { kTlSnip, kTlColor, kTlAwake, kTlAlerts, kTlDnd, kTlSaver, kTlAir, kTlSettings, kTlWork, kTlLang, kTlBin, kTlUpdates, kTlNight, kTlHdr, kTlHotspot, kTlNearby, kToolTiles }; // new ones go last: saved lists keep their meaning // the tools page's quick tiles
    std::vector<int> tiles; // the ones shown, in order, may be empty
    bool TileHere(int id) const { // keeping the screen awake is for laptops, workspaces for a pc with a tiling manager, hdr for a screen that has it, the hotspot for a pc that can share
        return id == kTlWork ? tiler != sys::Tiler::kNone : id == kTlAwake ? portable : id == kTlHdr ? toggles.hdrCan : id == kTlHotspot ? toggles.spot.load() != kSpotNone : true;
    }
    enum : int { kSpotOff, kSpotOn, kSpotBusy, kSpotNone };
    struct Toggles { // windows switches the newer tiles show, read now and then rather than every frame
        bool night = false, hdr = false, hdrCan = false, nearby = false;
        std::atomic<int> spot{kSpotNone}; // the hotspot: asked on a worker, it's slow
    } toggles;
    ULONGLONG togglesAt = 0;
    void ReadToggles(bool now = false); // at most every few seconds unless now
    void FlipHotspot();
    void CheckTiler(); // installed or removed since the last look: the tile, pill word and dashboard tile come and go with it
    ULONGLONG tilerAt = 0;
    void SetTiles(const std::vector<int>& order);
    static const wchar_t* TileName(int id);
    static const wchar_t* TileAbout(int id);
    static int TileGlyph(int id);
    enum HomeItem { kHmCpu = 100, kHmMem, kHmDown, kHmLock = 110, kHmSleep, kHmSignOut, kHmRestart, kHmShutdown, kHmWeather = 120, kHmWifi, kHmBt, kHmPower, kHmMic }; // the home page's right side; under 100, a tools tile by its number. saved as numbers: new ones take new numbers
    enum HomeSize { kHsSmall, kHsWide, kHsTall, kHsLarge, kHomeSizes }; // in grid cells: 1x1, 2x1, 1x2, 2x2
    struct HomeCard {
        int id = 0, size = kHsSmall;
        bool operator==(const HomeCard&) const = default;
    };
    static constexpr size_t kHomeSlots = 8; // the right side's spots: fixed, as the page always had them; only what's in them changes
    static constexpr int kSlotShape[kHomeSlots] = {kHsLarge, kHsSmall, kHsSmall, kHsSmall, kHsSmall, kHsTall, kHsTall, kHsTall}; // the calendar's, the four switches', the three graphs'
    std::vector<HomeCard> home; // a card per spot, id -1 where it's empty
    bool HomeHere(int id) const { return id < 0 ? false : id < kToolTiles ? TileHere(id) : true; }
    void SetHome(const std::vector<HomeCard>& cards, bool save = true); // spot by spot; shapes are the spots' own
    static std::vector<HomeCard> DefaultHome();
    const wchar_t* HomeName(int id) const;
    const wchar_t* HomeAbout(int id) const;
    int HomeGlyph(int id) const;
    static int HomeSizes(int id); // the sizes it can take, a bit each
    static int HomeSize0(int id); // the one it comes in
    float homeAreaW = 0, homeAreaH = 0; // where they sit on the page: their editor's board is that size
    bool homeTall = false; // the panel's a sidebar: one column under the player, two cells across
    int stageHide = 1; // the fullscreen player's controls fade while the mouse rests (on by default)
    int stageThump = 1; // the fullscreen cover thumps with the beat
    int stageVinyl = 0; // the fullscreen player as a record on a turntable
    int stageVinylCtl = 0; // and the buttons and seek line under its song; off, the record itself is the control
    int stageVinylSpeed = 50; // how fast the record turns: percent of a real one's 33 1/3, which reads hurried on a screen
    static constexpr int kVinylSpeedMin = 10, kVinylSpeedMax = 150;
    int stageVinylSound = 0; // a soft needle drop and crackle as the arm lands
    int stageVinylLabel = 0; // the song's name pressed around the label, the sheen's sway and the sleeve's card shading
    int stageVinylGlow = 0; // the sung line lit softly from behind in the album's color; off until it's asked for
    int stageVinylClassic = 0; // vinyl's words as the full player shows them, a scrolling column beside the record, not the one sung line; off until it's asked for
    static constexpr int kClockFaces = 6;
    int stageAwake = 1; // the screen stays on while the fullscreen player has a song's lyrics up
    int stageClockFace = 0; // the fullscreen clock's type: 0 the panel's own, then thin, bold, rounded, serif, narrow
    static constexpr int kVinylSpeedDef = 50, kLyricDef = 100, kVizGainDef = 100, kVizAlphaDef = 60, kRimGlowDef = 100; // what the editor's sliders start at, and reset to
    int stageLyrBtn = 1, stageEditBtn = 1; // the fullscreen player's corner: wrong lyrics, and its editor
    int uiScale = 100; // percent, 80..130, folded into the dpi scale
    enum { kContrastAuto, kContrastOn, kContrastOff };
    static constexpr int kTextMin = 100, kTextMax = 200;
    int a11yContrast = kContrastAuto; // high contrast: as windows has it, or always, or never
    int a11yFollow = 1; // windows' "make text bigger" counts
    int a11yText = 100; // percent, the text size picked here
    int a11yKeys = 1; // tab, enter and the arrows
    int a11yReader = 1; // screen readers can see the panel
    int autoUpdate = 1; // new releases install on their own; off: only a press of the button checks
    void ReadAccess(); // what windows has for high contrast and text size: at start, and when its settings change
    bool HighContrast() const;
    int TextPct() const; // the larger of the size picked here and windows'
    int ZoomPct() const { return uiScale * TextPct() / 100; } // the size everything's drawn at
    int lyricScale = 100; // percent, the fullscreen player's lyric type; 100 is the size it always had
    static constexpr int kLyricMin = 80, kLyricMax = 150;
    int bgOpacity = 100; // percent, the panel and pill body on the solid looks; BgOpacity() is what's drawn
    static constexpr int kMinOpacity = 40, kMaxOpacity = 100; // below 40 the cards float on nothing; halobar keeps the same range
    static constexpr int kAccentWindows = 2; // accent source: windows' own accent color
    sys::WinAccent winAccent; // listened to only while that source is picked
    int followSystem = 0, systemLook = -1;
    void SyncWindowsColors();
    int winAccentHex = -1;
    bool cityFocus = false; // the weather city field is taking keystrokes
    std::wstring cityEdit; // what's typed so far
    bool WeatherOn() const {return cfg.weather||!weather.City().empty();}
    void CommitCity(); // empty goes back to finding you by ip
    int pillAlways = 0; // the resting pill stays up with the clock
    int pillDesk = 0; // the pill stays up while the desktop is what's under it, always or not
    enum Widget { kWNone, kWWeather, kWBattery, kWCpu, kWRam, kWNet, kWWork, kWLang, kWTitle, kWDisk, kWGpu, kWMarket, kWidgets }; // new ones go last: their numbers are saved
    static constexpr char kMarketQuote[] = "quote:^GSPC"; // the pills' market: the s&p 500
    int pillFull = 0; // it stays up over fullscreen apps, rather than going away for them
    int pillFullOpen = 1; // and a click on it there opens the panel; off: only ever the pill
    bool pillGpu = false, pillMeters = false; // a showing pill has a gpu reading on it; a cpu or ram one
    void SetPillMeters(bool gpu, bool meters); // what a showing pill wants kept fresh
    int pillLeft = kWWeather, pillRight = kWCpu; // its two status widgets
    int deskPill = 0; // the long pill on the desktop, in its own window
    int deskEveryScreen = 0; // a long pill on every monitor at once
    bool LongPill() const { return deskPill != 0 && pillDesk != 0; } // the desktop pill's long form: with no pill on the desktop, no long one either
    bool AnyLong() const { return contextualIsland || LongPill() || deskApps != 0; } // the long pill shows somewhere: on the desktop, over apps, or both
    enum { kEditFromLong, kEditFromDesk, kEditFromApps }; // who opened the long pill's editor: itself or settings, or the regular pill on the desktop or over an app
    int deskCurve = 100, deskCurveApps = 100; // percentage of half the height
    int deskFillApps = 0; // its body while an app is under it
    int deskLenApps = 560, deskGapApps = 10, deskFloatApps = 1, deskThickApps = 30; // not on desktop it can be its own length, stuck or floating, thickness
    int deskPreview = -1; // its editor is showing this one's theme: 0 desktop, 1 not on desktop; -1 not open
    enum StudioAsk { kStudioNone, kStudioWidgets, kStudioTiles, kStudioPages, kStudioHome };
    int studioAsk = kStudioNone; // an editor over the wallpaper, asked for: it opens after the frame
    int tourNext = 0; // pending first-install tour, consumed when shown; replay is explicit
    bool tourAsk = false; // settings asked for it: it starts after the frame
    int studioKind = kStudioWidgets; // which one it is
    bool studioToSettings = false; // it was left for settings: they open with the panel
    bool railAcross = false; // the rail as the panel has it: along the top or down the side
    float railLen = 0, railThick = 0;
    bool studioOpen = false; // the widgets' one is open: what's in it keeps fetching
    int studioRun = 0; // bumps as an editor over the wallpaper opens: its undo starts afresh
    float faceAreaW = 0, faceAreaH = 0, tileAreaW = 0, tileAreaH = 0; // the room they have on their pages: their editors show them at just this size
    int deskEdge = 0, deskPos = 500, deskLen = 560, deskThick = 30, deskGap = 10, deskFloat = 1, deskFill = 0; // its edge, place along it in thousandths, size, gap, stuck or floating, body
    int deskApps = 0; // it also stands in for the small pill over maximized apps, on the same rules
    enum DeskItem { kDClock = 20, kDDate, kDVolume, kDWifi, kDMusic, kDTimer, kDCover, kDBars, kDScore, kDLyrics, kDRecord, kDBtBattery, kDNext, kDMark, kDTasks, kDDueTask, kDBatTime, kDStatus, kDLiveTimer, kDLiveFocus, kDLiveWatch, kDLayoutPivot }; // beyond the widgets above; new ones go last
    static const int kIslandWidgetKinds[8];
    static std::vector<int> IslandItems(int mask);
    static int IslandMask(const std::vector<int>& items);
    bool IslandWidgetOn(int kind) const;
    bool CaptureEnabled() const {return !contextualIsland || captureModule || recorder!=nullptr;}
    bool GameEnabled() const {return !contextualIsland || gameModule;}
    static std::vector<int> CleanIslandItems(const std::vector<int>&);
    void SaveIslandItems(const std::vector<int>& desktop,const std::vector<int>& apps);
    std::vector<int> IslandLayout(bool apps) const;
    bool PillLyrics() const; // the long pill shows the sung line somewhere: the song's lyrics are looked up for it
    int deskNextHide = 0; // the long pill's next event without its title
    static constexpr int kNextLeadSec = 3600; // it shows from this long before
    bool OnLong(int kind) const; // the long pill shows this item somewhere
    double LyricWait() const; // seconds until its line changes; -1: nothing coming while it plays
    int scoreAt = 0; // the long pill's score: which of the followed leagues' games it shows; the wheel over it steps on
    struct ScoreSeen { bool live = false; double end = 0; }; // a game seen on, and when it was seen to finish
    mutable std::map<std::wstring, ScoreSeen> scoreSeen; // by league and game: a game just over stays on the pill a while
    mutable std::mutex scoreLock; // the pills ask from more than one window
    void StepScore(int by) { scoreAt += by; }
    std::vector<int> deskItems; // what it shows, in order; the clock anchors the middle
    bool deskEditAsk = false; // settings asked for the editor: it opens after the frame
    static std::vector<int> DeskDefaults();
    static const wchar_t* DeskItemName(int kind);
    std::wstring DeskItemText(int kind, int& icon) const; // what an item shows now; empty and no icon: nothing right now
    void SetDeskItems(const std::vector<int>& items);
    std::vector<int> deskItemsApps; // its own set when not on desktop, while deskSplit is on
    int deskSplit = 0; // off: the same widgets everywhere
    static constexpr int kMidAuto = -1, kMidNone = -2; // what holds the long pill's middle: the clock if it's there, or nothing (one centred row); else an item's kind
    int deskMid = kMidAuto, deskMidApps = kMidAuto; // for the desktop's set, and for the set when not on desktop
    void SetDeskItemsApps(const std::vector<int>& items);
    void WantDeskAudio(); // the speakers read, for its volume
    std::wstring PillWidget(int which, int& icon) const; // what a widget shows now, empty when it has nothing
    int mediaCompact = 0, pillMusic = 1, showArt = 1, vizOn = 1; // media modules
    int artBack = 0; // the media page sits on its cover, blurred across the whole panel
    int stageArt = 0; // the fullscreen player on its cover too, switched apart from the media page
    static constexpr int kVizAlphaMin = 10, kVizGainMin = 50, kVizGainMax = 200, kSlideStep = 5; // percent ranges of the two shared sliders
    int vizAlpha = 60; // percent: how opaque the visualizer sits over the album art, shared with halobar
    int vizGain = 100; // percent: how hard the visualizer answers the music, shared with halobar
    float VizGain() const { return vizGain / 100.0f; }
    static constexpr int kRimGlowMin = 25, kRimGlowMax = 200; // percent range of the edge glow's slider
    int rimGlow = 100; // percent: how far in the edge glow reaches and how bright it is, together
    float RimGlow() const { return rimGlow / 100.0f; }
    bool Levels(float& left, float& right); // the meter's peaks, scaled by the sensitivity
    int keyOnly = 0; // only the shortcut opens the closed island: hover and clicks on it do nothing
    int appKeyOnly = 0; // an app window under the edge: hovering opens nothing, only the shortcut does
    static constexpr int kAppHoverMs = 500, kAppHoverMax = 1000, kAppHoverStep = 50; // the dwell over an app window: default, most, slider step
    int appHoverMs = kAppHoverMs; // how long the mouse rests at the edge over an app before the pill drops
    int hud = 0; // cove' own volume and brightness pill, off by default
    static constexpr int kLookGlow = 1, kLookBars = 2, kLookRim = 4, kLookAll = 7; // the fullscreen visualizer's looks, any of them together
    int vizLooks = kLookGlow; // fullscreen draws the soft glow, a waveform across behind the art, light round the screen's edge, or a mix. the dashboard's player has no edge: bars if they're on, else the glow
    int mediaWave = 0; // the media page's one visualizer, whatever fullscreen wears: 0 the soft glow, 1 the waveform, 2 the edge glow (rim::kMedia*)
    int vizFull = 0; // the visualizer ignores how loud windows plays: quiet music still moves it

    enum Layout { kLayHorizontal, kLayVertical, kLayouts }; // the panel's shape: the wide island, or a narrow column
    int layout = kLayHorizontal;
    int pinned = 0; // the panel stays open, windows make room for it
    int pillReserve = 0; // reserve room for the island, windows end below it
    int floating = 0; // the panel is a card clear of the edge, not dripping from it
    static const wchar_t* LayoutName(int l);

    struct BoardTile { // one tile of the display dashboard, in grid cells
        int kind = 0, x = 0, y = 0, w = 2, h = 2;
    };
    enum BoardKind { kBdClock, kBdCalendar, kBdWeather, kBdMedia, kBdLyrics, kBdCpu, kBdGpu, kBdRam, kBdNet, kBdDisk, kBdProcs, kBdVolume, kBdTodo, kBdWork, kBdShelf, kBdTimer, kBdServers, kBdBattery, kBoardKinds }; // new ones go last
    bool BoardOffered(int kind) const; // whether this pc can show it: no workspaces without a tiling manager, no battery on a desktop
    static constexpr int kBoardCols = 12; // the grid is always 12 across; its rows follow the screen's shape
    struct BoardSpot { // a screen that shows the dashboard, with its own tiles
        std::wstring screen; // the monitor's own id, the same after a replug
        std::vector<BoardTile> tiles;
        bool edited = false; // never arranged: the preset, made for that screen's shape
    };
    std::vector<BoardSpot> boards; // persisted
    std::vector<std::wstring> boardsAway; // dashboards switched to the plain desktop for now, by the shortcut or their button; forgotten at restart
    BoardSpot* Spot(const std::wstring& screen);
    void SetBoardOn(const std::wstring& screen, bool on); // persisted
    void SetBoardTiles(const std::wstring& screen, const std::vector<BoardTile>& t); // persisted
    std::vector<BoardTile> BoardPreset(int rows) const; // the starting layout, for a grid this many rows deep
    int boardsUp = 0; // dashboards showing now: the stats they show keep coming
    std::vector<BoardTile> boardShown; // every tile on a showing dashboard, so polling follows what they need
    bool BoardHas(int kind) const;
    static const wchar_t* BoardName(int kind);
    static int BoardGlyph(int kind);
    void SetBoardLive(int up, std::vector<BoardTile> shown); // the dashboards came or went

    float dropX = -1, dropY = -1; // Shelf attraction point in panel coordinates

private:
    bool panelLive = false, panelProcs = false, panelPing = false; // what the open panel asked for; the dashboard adds its own
    void ApplyLive();
    void HoldJoinKey();
    HWND joinWnd = nullptr; // hears the shortcut; only there while one is set
    ULONGLONG calSynced = 0;
    void SyncCals(); // the calendars kept fresh while something on show reads them, whether or not reminders are on
    long long planAt = 0, planTurns = 0; // the calendar widgets' day: when it was read, and when it next changes
    uint64_t planEpoch = 0;
    size_t planTodos = 0;
    void SyncPlan(bool now = false);
    void LoadBoard(); // the dashboard's switch, screen and tiles
    void Worker();

    sys::NetSrc netSrc;
    sys::StatSrc statSrc;
    sys::ProcSrc procSrc;
    std::thread worker;
    std::mutex lock; // guards fields shared with worker
    std::condition_variable wake;
    bool quit = false, pollOn = false, wantProcs = false, ready = false; // ready = fresh sample waiting
    ULONGLONG listAt = 0; // worker only: when the process list was last walked, its cpu baseline
    bool wantPing = false; // the network page is showing: measure latency
    DriveReading dashboardDrive;
    ULONGLONG dashboardPowerAt = 0;
    int panelInsights = 0; // UI thread
    bool performanceGpu = false, priorTrendsGpu = false;
    bool wantSpotlight = false;
    uint64_t spotlightEpoch = 0;
    sys::ProcLeaders newLeaders;
    bool statsReady = false, listReady = false;
    bool wantList = false; // the process list, costly: only the system page or a processes tile
    bool sysContrast = false; // windows' high contrast is on
    int sysText = 100; // windows' text size, percent
    float newPing = -2; // worker writes, -1 no answer, -2 not measured
    HANDLE icmp = INVALID_HANDLE_VALUE; // opened the first time latency is wanted
    sys::Stats newStats; // worker writes, OnStats copies out
    std::vector<sys::ProcRow> newProcs;
    ULONGLONG timerEnd = 0, timerTotal = 0;
    bool timerDone = false; // one-shot flag, cleared on read
    unsigned long long lastIdle = 0, lastTotal = 0; // prev cpu ticks for delta
    bool shown = false; // panel open, ui thread copy of SetLive
    int unsampled = 0; // seconds since the last stats sample
    void Sample(int seconds); // read cpu/ram/net, push one graph point per second covered
    void SyncNotify(); // watcher on exactly while PillsWanted
    bool haloRuns = false; // a halobar window exists
    bool watching = false; // the watcher was last asked to run
    struct Lag; // the last moments of music, for an output that plays late; none while there's no delay
    std::unique_ptr<Lag> lag;
    std::wstring lagOut; // the output its delay was read for
    bool lagKept = false; // some output has a delay saved
    int outKind = kOutUnknown;
    std::atomic<bool> spotWorking{false};
    std::jthread spotThread, chargeThread; // joined before their storage disappears
    void CheckSpot(int requested);
};
