#pragma once
#include <windows.h>
#include <string>
#include <string_view>
#include <vector>

namespace editor_ui {
struct FoldBlock {
    long line, first, last;
    bool collapsed=false;
};
class Folding {
    std::wstring text;
    std::vector<long> starts{0};
    std::vector<FoldBlock> blocks;
    bool python=false;

    long lineEnd(long line) const;
    std::wstring_view lineText(std::wstring_view code,long line) const;
    void scanBraces(std::wstring_view code);
    void scanPython(std::wstring_view code);
    void apply(HWND editor) const;
public:
    void reset(HWND editor,bool pythonCode);
    void sync(HWND editor,bool restoreVisibility=false);
    long lineAt(long position) const;
    const FoldBlock* blockAt(long line) const;
    bool toggle(HWND editor,long line);
};

} // namespace editor_ui
