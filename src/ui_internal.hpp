#pragma once
#include "ui.hpp"
#include <gdiplus.h>

namespace ljui {
inline constexpr UINT_PTR CollectionScrollTimer=0x4c4a;
inline constexpr int ConfirmRemoval=98;
inline constexpr int GuideFontPixels=16;
inline constexpr int GuideFontTwips=GuideFontPixels*1440/96;

void decorateStatement(HWND view);
void drawOval(HDC dc,int left,int top,int right,int bottom);
Gdiplus::Color paintColor(COLORREF color);
void paintCurve(HDC dc,Gdiplus::GraphicsPath& path);
bool roundRectPath(Gdiplus::GraphicsPath& path,int left,int top,int right,int bottom,int diameter);
} // namespace ljui
