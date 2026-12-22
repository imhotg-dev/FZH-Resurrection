// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// The magazine round count's digits, drawn smooth with the system's own font (17 Dec, G: the
// dot digits looked "a bit dot matrixy").

#include "core/vr/openxr_count_text.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>
#endif

namespace Core::Vr {

bool RenderCountText(int value, unsigned side, unsigned char* coverage) {
#ifdef _WIN32
    HDC dc = CreateCompatibleDC(nullptr);
    if (dc == nullptr) {
        return false;
    }
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = static_cast<LONG>(side);
    info.bmiHeader.biHeight = -static_cast<LONG>(side); // top row first
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitmap == nullptr || bits == nullptr) {
        DeleteDC(dc);
        return false;
    }
    HGDIOBJ old_bitmap = SelectObject(dc, bitmap);
    std::memset(bits, 0, static_cast<size_t>(side) * side * 4);
    HFONT font = CreateFontW(-static_cast<int>(side * 0.62f), 0, 0, 0, FW_BOLD, FALSE, FALSE,
                             FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                             ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    HGDIOBJ old_font = font ? SelectObject(dc, font) : nullptr;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    const std::wstring text = std::to_wstring(value);
    RECT rect{0, 0, static_cast<LONG>(side), static_cast<LONG>(side)};
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &rect,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    GdiFlush();
    const unsigned char* px = static_cast<const unsigned char*>(bits);
    for (unsigned i = 0; i < side * side; ++i) {
        // White on black: any channel is the coverage.
        const unsigned char g = px[i * 4 + 1];
        coverage[i] = g;
    }
    if (old_font) {
        SelectObject(dc, old_font);
    }
    if (font) {
        DeleteObject(font);
    }
    SelectObject(dc, old_bitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return true;
#else
    (void)value;
    (void)side;
    (void)coverage;
    return false;
#endif
}

} // namespace Core::Vr
