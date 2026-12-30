#pragma once
#include <cstdint>
#include <d2d1.h>
struct PageCtx;
class Canvas;
struct Theme;
class Model; // native Windows session
namespace cove {
int Header(PageCtx &, int, const D2D1_RECT_F* railArea=nullptr,float railMix=0.f);
int SideRail(PageCtx &, int);
inline constexpr float SideRailInset = 72.f;
void Page(PageCtx &, int);
void Submit(Model &);
void Tick(Model &);
bool HasPin(int);
bool PinStartupForCheck(int kind); // real prepared layered surface and exposed-cache blit fixture
bool PinMenuForCheck(Model&); // native menu labels, selection and themed raster fixture
bool PinBreakForCheck(); // native verification of phase label/ink state
int PinProgressForCheck(int); // native verification of exact rendered progress
uint32_t PinRailPixelForCheck(int kind,bool lower); // native verification of cached edge raster
uint64_t PinRasterCount(int); // native verification: count full card rasterizations, not cached blits
bool PinsNeedMeters();
void TogglePin(Model &, int);
void UpdatePins(bool close);
void SyncPinAppearance(const Model&); // cheap event-driven appearance invalidation
bool WatchGames();
void Workspace(Model &, int, int);
void PerformanceManager(Model&, HWND, int action);
inline constexpr unsigned WorkspaceMessage = 0x8000 + 129;
void Leave(Model &);
bool SceneActive();
void StartScene(Model &, int);
bool VerifySceneSelector(Canvas &, Model &, const Theme &); // isolated native renderer / hit-test fixture
} // namespace cove
