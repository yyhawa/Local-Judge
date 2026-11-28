#pragma once
#include <windows.h>
#include <richole.h>
#include <tom.h>
#include <string>
#include <string_view>

namespace editor_ui {
template<class T> struct Interface {
    T* ptr = nullptr;
    ~Interface() { if (ptr) ptr->Release(); }
};
bool textDocument(HWND editor,Interface<ITextDocument>& doc);
std::wstring documentText(HWND editor);
size_t quotedEnd(std::wstring_view text,size_t start,bool python);
} // namespace editor_ui
