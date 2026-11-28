#pragma once
#include <windows.h>
#include <string>
#include <vector>

namespace ljui {

class NotebookEditor {
    struct Block { size_t first, last; bool collapsed=false; };
    struct CodeRow { RECT band; size_t number; bool fold, collapsed; long first, end; };
    HWND editor{};
    std::wstring text;
    std::string layout;
    std::vector<long> starts;
    std::vector<Block> blocks;
    std::vector<CodeRow> compositionRows;
    POINT compositionScroll{};
    int fontPoints=12;
    char preferredLanguage='1';
    bool updating=false, selectionHidden=false, indentsDirty=true, composing=false;
    bool handledBackspace=false, leadingCaret=false, splitBeforeCode=false;
    long newlineAt=-1;

    size_t lineAt(long position) const;
    long lineEnd(size_t line) const;
    void rebuildLines();
    void rebuildBlocks();
    void applyFolds();
    void refresh();
    void applyIndents();
    bool handleBackspace();
    void handleEnter();
    void positionCaret();
    bool handleCaretArrow(WPARAM key);
    std::vector<CodeRow> visibleCodeRows() const;
    void paintDecorations(HDC dc,bool selection);
    void beginComposition();
    void endComposition();
    bool clickGutter(int x,int y);
    static LRESULT CALLBACK editorEvents(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
public:
    static void setText(HWND editor,const std::wstring& text,int points);
    void attach(HWND field,const std::string& savedLayout,bool python,int points);
    void changed();
    void insertCodeLine();
    void deleteCodeLine();
    bool isComposing() const { return composing; }
    const std::wstring& contents() const { return text; }
    const std::string& codeLayout() const { return layout; }
};

} // namespace ljui
