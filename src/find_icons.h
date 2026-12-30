#pragma once
#include "gfx.h"
#include "indexed_find.h"

namespace cove::find_art {
void Visible(const std::shared_ptr<const indexed::Result>& rows,int first,int end,HWND hwnd,UINT msg,float dpi=96.f);
ID2D1Bitmap* Bitmap(Canvas& canvas,const indexed::Hit& hit);
void Reset();
}
