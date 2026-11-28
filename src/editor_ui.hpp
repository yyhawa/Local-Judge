#pragma once
#include <windows.h>
#include "editor_folding.hpp"

namespace editor_ui {
inline constexpr UINT_PTR PaintTimer=7;

struct DragFrame {
    HDC memory{};
    HBITMAP bitmap{};
    HGDIOBJ previous{};
    int width=0,height=0;

    DragFrame()=default;
    DragFrame(const DragFrame&)=delete;
    DragFrame& operator=(const DragFrame&)=delete;
    ~DragFrame();
    void clear();
    bool matches(HWND editor) const;
    void capture(HWND editor);
};

void drawSelection(HWND editor,HDC dc,int lastLineHeight=0);
void highlight(HWND editor, bool python = false);
void highlightRange(HWND editor, bool python, std::wstring_view code, long offset);
LRESULT CALLBACK gutterProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref);
LRESULT CALLBACK editorProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref);
} // namespace editor_ui
