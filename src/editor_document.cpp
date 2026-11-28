#include "editor_document.hpp"
#include <richedit.h>

namespace editor_ui {

bool textDocument(HWND editor,Interface<ITextDocument>& doc) {
    Interface<IRichEditOle> ole;
    if (!SendMessageW(editor,EM_GETOLEINTERFACE,0,(LPARAM)&ole.ptr)) return false;
    constexpr GUID id{0x8cc497c0,0xa1df,0x11ce,{0x80,0x98,0,0xaa,0,0x47,0xbe,0x5d}};
    return SUCCEEDED(ole.ptr->QueryInterface(id,(void**)&doc.ptr));
}
std::wstring documentText(HWND editor) {
    GETTEXTLENGTHEX length{GTL_NUMCHARS|GTL_PRECISE,1200};
    auto n=SendMessageW(editor,EM_GETTEXTLENGTHEX,(WPARAM)&length,0);
    if (n<=0) return {};
    std::wstring text(n+1,0);
    GETTEXTEX request{(DWORD)(text.size()*sizeof(wchar_t)),GT_DEFAULT,1200,nullptr,nullptr};
    text.resize(SendMessageW(editor,EM_GETTEXTEX,(WPARAM)&request,(LPARAM)text.data()));
    return text;
}
size_t quotedEnd(std::wstring_view text,size_t start,bool python) {
    wchar_t quote=text[start];
    bool triple=python && start+2<text.size() && text[start+1]==quote && text[start+2]==quote;
    for (size_t i=start+(triple ? 3 : 1);i<text.size();++i) {
        if (text[i]==L'\\' && i+1<text.size()) { ++i; continue; }
        if (!triple && (text[i]==L'\r' || text[i]==L'\n')) return i;
        if (text[i]!=quote) continue;
        if (!triple) return i+1;
        if (i+2<text.size() && text[i+1]==quote && text[i+2]==quote) return i+3;
    }
    return text.size();
}

} // namespace editor_ui
