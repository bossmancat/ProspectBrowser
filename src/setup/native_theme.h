#pragma once
#include <windows.h>

// The design tokens and controls for the few native windows: the installer and password dialogs.
namespace prospect::theme {

inline constexpr COLORREF kBack = RGB(0x14, 0x10, 0x18), kSurface = RGB(0x1D, 0x17, 0x22), kRaised = RGB(0x2A, 0x21, 0x31),
                          kLine = RGB(0x3B, 0x2F, 0x44), kControl = RGB(0x85, 0x73, 0x91), kText = RGB(0xF6, 0xED, 0xF3),
                          kMuted = RGB(0xB3, 0xA3, 0xB1), kPink = RGB(0xFF, 0x9D, 0xC0), kDanger = RGB(0xFF, 0x6F, 0x52);

inline HFONT MakeFont(UINT dpi, int size, int weight, const wchar_t* face) {
  return CreateFontW(-MulDiv(size, dpi, 96), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
}

inline void Fill(HDC dc, const RECT& r, COLORREF fill, COLORREF line, int radius) {
  HBRUSH brush = CreateSolidBrush(fill);
  HPEN pen = CreatePen(PS_SOLID, 1, line);
  auto old_brush = SelectObject(dc, brush);
  auto old_pen = SelectObject(dc, pen);
  RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);
  SelectObject(dc, old_brush);
  SelectObject(dc, old_pen);
  DeleteObject(brush);
  DeleteObject(pen);
}

// An owner-drawn button; `primary` is the pink one.
inline void DrawButton(const DRAWITEMSTRUCT& item, HFONT font, UINT dpi, bool primary) {
  auto px = [dpi](int v) { return MulDiv(v, dpi, 96); };
  wchar_t text[100];
  GetWindowTextW(item.hwndItem, text, 100);
  HBRUSH back = CreateSolidBrush(kBack);
  FillRect(item.hDC, &item.rcItem, back);
  DeleteObject(back);
  bool focus = (item.itemState & ODS_FOCUS) != 0, off = (item.itemState & ODS_DISABLED) != 0;
  COLORREF fill = primary && !off ? kPink : kRaised;
  RECT r = item.rcItem;
  Fill(item.hDC, r, fill, focus ? kText : primary && !off ? kPink : kLine, px(20));
  if (focus) {
    InflateRect(&r, -px(2), -px(2));
    Fill(item.hDC, r, fill, kBack, px(16));
  }
  SetBkMode(item.hDC, TRANSPARENT);
  SelectObject(item.hDC, font);
  SetTextColor(item.hDC, off ? kMuted : primary ? kBack : kText);
  DrawTextW(item.hDC, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

}  // namespace prospect::theme
