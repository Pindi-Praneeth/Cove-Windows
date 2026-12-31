#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "gfx.h"
#include "theme.h"
#include "icon_motion.h"
#include "control_component_policy.h"

struct Input {
    D2D1_POINT_2F mouse = {-1e6f, -1e6f}; // far offscreen = no hover
    bool down = false;
    bool pressed = false; // edge flags, true for one frame only
    bool released = false;
    D2D1_POINT_2F pressPos = {-1e6f, -1e6f}; // where the press began, for capture test
    float wheel = 0; // notches, consumed by first widget under mouse
    bool rclick = false; // right button released this frame
};

class Ui {
public:
    struct Hit {
        bool hover = false;
        bool down = false;
        bool clicked = false;
    };
    enum class Role : uint8_t { Button, Toggle, Slider };
    struct Item { // a control this frame: the mouse's target, the keyboard's stop, a screen reader's element
        uint32_t id = 0;
        D2D1_RECT_F r{};
        Role role = Role::Button;
        bool on = false, stop = true;
        float value = 0;
        std::wstring name, valueText; // only with a reader here
        bool textEntry=false;
    };

    // the keyboard, and a screen reader pressing on its behalf
    void Tab(int dir); // the next or previous control, in the order they're drawn
    void Fire(uint32_t id) { fire = id; } // pressed, next frame
    void FireFocus() { fire = focus; }
    void KeyHold(bool on) { keyHeld = on; } // enter or space stays down: a hold-to-confirm fills
    void FocusOn(uint32_t id) { focus = id; reveal = true; }
    void Unfocus() { focus = 0; keyHeld = false; reveal = false; }
    uint32_t Focused() const { return focus; }
    bool SliderFocused() const;
    void StepFocus(int dir) { stepId = focus; stepDir = dir; }
    void SetValue(uint32_t id, float v) { setId = id; setTo = v; }
    void Keyboard(bool on) { keyboard = on; } // the keyboard is in this window
    bool Keyed() const { return keyboard || listening || focus != 0 || fire != 0 || setId != 0; } // the keyboard or a reader works here: controls out of the mouse's reach still answer
    bool KeyMove(uint32_t id, float& value, float step); // this slider's share of the keyboard this frame; true when value changed
    void Mark(Role role, bool on = false, float value = 0); // what the control just registered is
    // Exclusive selectors register all hit targets before resolving selection.
    // Expose the resolved state to accessibility in the same frame as paint.
    void MarkToggle(uint32_t id,bool on) {
        if(blocked)return;
        const auto found=std::find_if(nextHits.begin(),nextHits.end(),[&](const auto& item){return item.id==id;});
        if(found!=nextHits.end()){found->role=Role::Toggle;found->on=on;}
    }
    void Name(const std::wstring& name, const std::wstring& valueText = L""); // and what to call it, when its words aren't drawn on it
    void MarkText(uint32_t id) { if(!blocked&&!nextHits.empty()&&nextHits.back().id==id)nextHits.back().textEntry=true; }
    bool IsTextEntry(uint32_t id) const { return id&&std::any_of(hits.begin(),hits.end(),[&](const auto& i){return i.id==id&&i.textEntry;}); }
    void NoStop(); // the same control as the next one: its words, say; no stop of its own
    void Listen(bool on) { listening = on; }
    void DrawFocus(Color ring, Color edge, float compactAbove=-1.f); // before End
    void Reveal(const D2D1_RECT_F& view, float shown, float& target); // a scrolling list brings the focused control into view
    const std::vector<Item>& Items() const { return hits; }
    const D2D1_MATRIX_3X2_F& BaseXf() const { return frameXf; }

    void Begin(Canvas& canvas, const Input& input, float dt, double now, bool reducedMotion = false);
    void End();

    Canvas& C() { return *canvas; }
    const Input& In() const { return in; }
    float Dt() const { return dt; }
    double Now() const { return now; }

    bool ReducedMotion() const { return reducedMotion; }
    void NoteScroll(uint32_t id) { rails[id].until = now + .15; }
    float ScrollEmphasis(uint32_t id, bool engaged); // finite interaction-only animation
    bool Busy() const { return animating; } // true = schedule next frame now
    bool Ambient() const { return ambient; } // slow anims, can render at lower rate
    void KeepAlive() { ambient = true; }
    // A caret requests only its next blink boundary, not ambient animation.
    void CaretWakeIn(unsigned ms){if(ms&&(!caretWakeMs||ms<caretWakeMs))caretWakeMs=ms;}
    unsigned CaretWakeMs() const{return caretWakeMs;}
    void Wake() { animating = true; }
    float IconPhase(uint32_t id,bool trigger=false);
    bool Hand() const { return hand; } // show hand cursor
    bool Captured() const { return active != 0; } // a widget owns the mouse
    bool IsActive(uint32_t id) const { return active == id; }
    void Block(bool on) { blocked = on; } // ignore input, e.g. page under an overlay
    bool Blocked() const { return blocked; }
    bool RClick(const D2D1_RECT_F& r) const { return !blocked && in.rclick && Inside(r, in.mouse); }
    bool FreePress() const { return in.pressed && active == 0 && !claimed; } // press on empty space, e.g. close panel

    static uint32_t Id(const char* s, int index = 0); // hashed string id, stable across frames

    void Snap(uint32_t id,float value) { values[id]=value; } // immediate presentation for an explicitly instant page change
    float Smooth(uint32_t id, float target, float rate = 16); // exp ease toward target, snaps on first use
    float SmoothFrom(uint32_t id, float target, float initial, float rate = 16);
    float Soft(uint32_t id, float target); // starts at 0, flags ambient not busy
    float Live(uint32_t id, float target); // as Soft, at full frame rate: a reading being watched, not a glow
    float Env(uint32_t id, float target); // fast attack, slow decay (audio levels)
    Hit Button(uint32_t id, const D2D1_RECT_F& r);
    bool Slider(uint32_t id, const D2D1_RECT_F& r, float& value, bool vertical);
    bool ScrollSlider(uint32_t id,const D2D1_RECT_F& hit,float& value,float shown,float thumb); // vertical, bottom=0; retains grab point
    float Wheel(const D2D1_RECT_F& r);
    bool Hold(uint32_t id, const D2D1_RECT_F& r, float seconds, float& progress);
    void Forget();

    uint32_t HitAt(D2D1_POINT_2F p) const;
    uint32_t Hovered() const { return lastHover; }

private:
    void AddHit(uint32_t id, const D2D1_RECT_F& r);

    std::vector<Item> hits, nextHits; // last frame / being built
    uint32_t focus = 0, fire = 0, stepId = 0, setId = 0;
    int stepDir = 0;
    float setTo = 0;
    bool keyHeld = false, reveal = false, listening = false, keyboard = false;
    uint32_t lastHover = 0;
    D2D1_MATRIX_3X2_F frameXf = D2D1::IdentityMatrix();
    Canvas* canvas = nullptr;
    Input in;
    float dt = 0;
    double now = 0;
    unsigned caretWakeMs=0;
    bool animating = false, ambient = false, hand = false, claimed = false, blocked = false, reducedMotion = false;
    struct RailState { float emphasis=0; double until=-1; };
    std::unordered_map<uint32_t,RailState> rails;
    cove::icon_motion::State iconMotion;
    uint32_t active = 0;
    float scrollGrab=0;
    std::unordered_map<uint32_t, float> values; // per-id anim state, survives frames
    std::unordered_map<uint32_t, double> holdT; // press start time, -1 once fired
};

namespace w {
inline constexpr float kSpace4=4.f,kSpace8=8.f,kSpace12=12.f,kSpace16=16.f,kSpace24=24.f;
inline float ThumbAt(float from, float to, float radius, float v) { return from + radius + (to - from - 2 * radius) * v; } // where a slider's thumb sits: at 0 and at 1 its edge meets the track's end
void Card(Ui& ui, const Theme& t, const D2D1_RECT_F& r, float radius = 22);
// everything that floats over a page, menus and tips alike, comes in, sits and highlights the same way
constexpr float kPopRadius = 14; // a menu's corners; a one-line tip is a pill instead
constexpr float kPopFade = 20; // how fast a menu or a tip comes in
constexpr float kControlRadius = cove::control_component::kRadius;
inline constexpr float ControlRadius(float h){return cove::control_component::Radius(h);}
inline constexpr float kControlHoverEase = cove::control_component::kHoverEase;
inline constexpr float kControlPressEase = cove::control_component::kPressEase;
inline constexpr float kCardHoverEase = cove::control_component::kCardHoverEase;
inline float ControlInset(float width){return (std::min)(kSpace8,width*.18f);}
constexpr float kRowRadius = 9; // a menu row's highlight
constexpr float kRowFade = 20; // and how fast that highlight comes and goes
void Pop(Canvas& c, const Theme& t, const D2D1_RECT_F& r, float radius, float a); // soft drop below, solid body, hairline
float RowHover(Ui& ui, uint32_t id, bool hover); // a menu row's highlight, 0..1, eased
// Only the active icon is animated; geometry and hit regions never move.
float IconCue(Ui& ui,int glyph,uint32_t id,bool trigger); // immediate device glyphs skip new motion
void MotionIcon(Canvas& c,int glyph,D2D1_POINT_2F center,float size,Color ink,bool filled,float phase);
bool IconBtn(Ui& ui, const Theme& t, uint32_t id, D2D1_POINT_2F c, float size, int glyph, float iconPx,
                bool enabled = true, bool lit = false);
bool PlayBtn(Ui& ui, const Theme& t, uint32_t id, D2D1_POINT_2F c, float size, bool playing, bool enabled);
bool Tile(Ui& ui, const Theme& t, uint32_t id, const D2D1_RECT_F& r, int glyph, const wchar_t* label,
          const std::wstring& detail, bool on, bool enabled = true);
bool Pill(Ui& ui, const Theme& t, uint32_t id, const D2D1_RECT_F& r, int glyph, float& value, bool* iconTap, bool off = false); // off: muted, the fill greys out
void Gauge(Ui& ui, const Theme& t, uint32_t id, D2D1_POINT_2F c, float radius, float thick, float value, bool live = false); // live: eased at full frame rate
void Spark(Canvas& c, const D2D1_RECT_F& r, const std::vector<float>& values, uint64_t version, float maxV,
               Color line, bool flip = false, const D2D1_ROUNDED_RECT* in = nullptr); // in: kept inside a card's corners, and inside r
bool Chip(Ui& ui, const Theme& t, uint32_t id, const D2D1_RECT_F& r, const std::wstring& label, bool selected, int icon = 0);
bool Switch(Ui& ui, const Theme& t, uint32_t id, D2D1_POINT_2F c, bool on, bool enabled = true); // 40x22 toggle
std::wstring Pct(float v);
}
