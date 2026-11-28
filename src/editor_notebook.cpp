#include "editor_notebook.hpp"
#include "editor_document.hpp"
#include "editor_ui.hpp"
#include "ui.hpp"
#include <algorithm>
#include <commctrl.h>
#include <gdiplus.h>
#include <imm.h>
#include <richedit.h>
#include <windowsx.h>

namespace ljui {
namespace {
constexpr UINT_PTR RefreshNotebook=19;

COLORREF codeGutterBackground() {
    if (activeTheme()==Theme::Dark) return blend(palette().paper,RGB(76,77,80),34);
    return blend(palette().paper,palette().primary,isDarkTheme() ? 32 : 23);
}

int lineSpacingTwips(int points) { return points*30; }
int lineHeight(int points,UINT dpi) { return MulDiv(lineSpacingTwips(points),dpi,1440); }
int gutterPoints(int points) { return std::max(30,2*points); }
int foldSize(int points,UINT dpi) { return std::max(3,MulDiv(points,dpi,240)); }
int lineNumberRight(int codeLeft,int triangle,UINT dpi) { return codeLeft-2*triangle-pixels(5,dpi); }

POINTL linePosition(HWND editor,long character) {
    POINTL point{0,LONG_MIN};
    SendMessageW(editor,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&point),character);
    return point;
}
}

void NotebookEditor::setText(HWND editor,const std::wstring& text,int points) {
    // Use the same CJK-capable face for Latin text and Chinese comments.
    auto options=SendMessageW(editor,EM_GETLANGOPTIONS,0,0);
    SendMessageW(editor,EM_SETLANGOPTIONS,0,options & ~IMF_DUALFONT);
    CHARFORMAT2W format{};
    format.cbSize=sizeof(format);
    format.dwMask=CFM_SIZE|CFM_FACE|CFM_CHARSET;
    format.yHeight=points*20;
    format.bCharSet=GB2312_CHARSET;
    wcscpy_s(format.szFaceName,L"Microsoft YaHei UI");
    SendMessageW(editor,EM_SETCHARFORMAT,SCF_DEFAULT,reinterpret_cast<LPARAM>(&format));
    put(editor,text);
    SendMessageW(editor,EM_SETCHARFORMAT,SCF_ALL,reinterpret_cast<LPARAM>(&format));

    // Give every paragraph the same baseline spacing, even when font fallback is needed.
    PARAFORMAT2 paragraph{};
    paragraph.cbSize=sizeof(paragraph);
    paragraph.dwMask=PFM_LINESPACING;
    paragraph.bLineSpacingRule=4; // Exact spacing, in twips.
    paragraph.dyLineSpacing=lineSpacingTwips(points);
    SendMessageW(editor,EM_SETSEL,0,-1);
    SendMessageW(editor,EM_SETPARAFORMAT,0,reinterpret_cast<LPARAM>(&paragraph));
    SendMessageW(editor,EM_SETSEL,0,0);
}

size_t NotebookEditor::lineAt(long position) const {
    return std::upper_bound(starts.begin(),starts.end(),std::max(0L,position))-starts.begin()-1;
}
long NotebookEditor::lineEnd(size_t line) const {
    return line+1<starts.size() ? starts[line+1]-1 : (long)text.size();
}
void NotebookEditor::rebuildLines() {
    starts.assign(1,0);
    for (long i=0;i<(long)text.size();++i)
        if (text[i]==L'\r' || text[i]==L'\n') starts.push_back(i+1);
}
void NotebookEditor::rebuildBlocks() {
    blocks.clear();
    for (size_t line=0;line<layout.size();) {
        if (layout[line]=='0') { ++line; continue; }
        size_t first=line++;
        while (line<layout.size() && layout[line]!='0') ++line;
        blocks.push_back({first,line-1});
    }
}
void NotebookEditor::attach(HWND field,const std::string& savedLayout,bool python,int points) {
    fontPoints=points;
    editor=field;
    preferredLanguage=python ? '2' : '1';
    text=editor_ui::documentText(editor);
    rebuildLines();
    layout=savedLayout;
    layout.resize(starts.size(),'0');
    for (char& flag:layout) if (flag!='1' && flag!='2') flag='0';
    rebuildBlocks();
    SetWindowSubclass(editor,editorEvents,19,reinterpret_cast<DWORD_PTR>(this));
    auto mask=SendMessageW(editor,EM_GETEVENTMASK,0,0);
    SendMessageW(editor,EM_SETEVENTMASK,0,mask|ENM_CHANGE|ENM_SELCHANGE);
    refresh();
}
void NotebookEditor::changed() {
    if (updating || composing) return;
    auto current=editor_ui::documentText(editor);
    if (current==text) return;
    size_t prefix=0,suffix=0;
    const auto shared=std::min(text.size(),current.size());
    while (prefix<shared && text[prefix]==current[prefix]) ++prefix;
    if (newlineAt>=0) prefix=std::min(prefix,static_cast<size_t>(newlineAt));
    while (suffix<shared-prefix && text[text.size()-1-suffix]==current[current.size()-1-suffix]) ++suffix;

    const size_t first=lineAt((long)prefix);
    const long oldEnd=(long)(text.size()-suffix);
    const size_t last=lineAt(oldEnd);
    const bool joinsNext=oldEnd==starts[last] && last>first;
    bool hadFolds=std::any_of(blocks.begin(),blocks.end(),[](const Block& block) { return block.collapsed; });
    text=std::move(current);
    rebuildLines();
    const size_t newLast=lineAt((long)(text.size()-suffix));
    indentsDirty=indentsDirty || first!=last || first!=newLast;
    if (newlineAt>=0 && first==last && newLast==first+1) {
        // Enter splits the text, but the code block keeps its original number of code slots.
        const auto prose=layout.find('0',first);
        const auto boundary=prose==std::string::npos ? layout.size() : std::max(first+1,prose);
        layout.insert(splitBeforeCode ? first : boundary,1,'0');
    } else if (last!=newLast) {
        const char original=layout[first], ending=layout[last];
        layout.replace(first,last-first+1,newLast-first+1,'0');
        layout[first]=original;
        if (joinsNext && (newLast>first || prefix==(size_t)starts[first])) layout[newLast]=ending;
    }
    rebuildBlocks();
    if (hadFolds) applyFolds();
    if (newlineAt<0) {
        SetTimer(editor,RefreshNotebook,35,nullptr);
        InvalidateRect(editor,nullptr,FALSE);
    }
}
void NotebookEditor::handleEnter() {
    CHARRANGE selection{};
    SendMessageW(editor,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selection));
    editor_ui::Interface<ITextDocument> doc;
    long frozen{};
    const bool batching=editor_ui::textDocument(editor,doc) && SUCCEEDED(doc.ptr->Freeze(&frozen));
    newlineAt=selection.cpMin;
    splitBeforeCode=leadingCaret;
    leadingCaret=false;
    SendMessageW(editor,EM_REPLACESEL,TRUE,reinterpret_cast<LPARAM>(L"\r"));
    if (splitBeforeCode) {
        CHARRANGE prose{newlineAt,newlineAt};
        SendMessageW(editor,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&prose));
    }
    newlineAt=-1;
    splitBeforeCode=false;
    refresh();
    if (batching) doc.ptr->Unfreeze(&frozen);
    POINT before{}, after{};
    SendMessageW(editor,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&before));
    SendMessageW(editor,EM_SCROLLCARET,0,0);
    SendMessageW(editor,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&after));
    if (before.y==after.y) KillTimer(editor,RefreshNotebook);
}

bool NotebookEditor::handleBackspace() {
    CHARRANGE selection{};
    SendMessageW(editor,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selection));
    const auto first=lineAt(selection.cpMin), last=lineAt(selection.cpMax);
    if (first!=last) {
        // Preserve paragraph separators when a selection crosses a code line.
        const auto code=layout.find_first_not_of('0',first);
        if (code==std::string::npos || code>last) return false;
        const std::wstring separators(last-first,L'\r');
        SendMessageW(editor,EM_REPLACESEL,TRUE,reinterpret_cast<LPARAM>(separators.c_str()));
        return true;
    }
    if (selection.cpMin!=selection.cpMax || selection.cpMin!=starts[first]) return false;
    const bool wasLeading=leadingCaret;
    if (!wasLeading && layout[first]!='0') {
        leadingCaret=true;
        positionCaret();
        return true;
    }
    if (wasLeading && first==0) return true;
    leadingCaret=false;
    if (first && (wasLeading || layout[first-1]!='0')) {
        for (auto& block:blocks) {
            if (block.collapsed && block.last==first-1) {
                block.collapsed=false;
                applyFolds();
                break;
            }
        }
        CHARRANGE previous{lineEnd(first-1),lineEnd(first-1)};
        SendMessageW(editor,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&previous));
        SendMessageW(editor,EM_SCROLLCARET,0,0);
        return true;
    }
    return false;
}

void NotebookEditor::positionCaret() {
    if (GetFocus()!=editor) return;
    CHARRANGE caret{};
    SendMessageW(editor,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&caret));
    if (caret.cpMin!=caret.cpMax) return;
    const auto point=linePosition(editor,caret.cpMin);
    if (point.y==LONG_MIN) return;
    const auto dpi=GetDpiForWindow(editor);
    const int offset=leadingCaret ? MulDiv(gutterPoints(fontPoints),dpi,72)-pixels(1,dpi) : 0;
    SetCaretPos(point.x-offset,point.y);
}
bool NotebookEditor::handleCaretArrow(WPARAM key) {
    if ((key!=VK_LEFT && key!=VK_RIGHT) || GetKeyState(VK_SHIFT)<0 || GetKeyState(VK_CONTROL)<0)
        return false;
    if (leadingCaret) {
        leadingCaret=false;
        positionCaret();
        return key==VK_RIGHT;
    }
    if (key!=VK_LEFT) return false;
    CHARRANGE caret{};
    SendMessageW(editor,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&caret));
    const auto line=lineAt(caret.cpMin);
    if (caret.cpMin!=caret.cpMax || caret.cpMin!=starts[line] || layout[line]=='0') return false;
    leadingCaret=true;
    positionCaret();
    return true;
}

void NotebookEditor::deleteCodeLine() {
    CHARRANGE selection{};
    SendMessageW(editor,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selection));
    const auto line=lineAt(selection.cpMin);
    if (composing || layout[line]=='0') return;

    leadingCaret=false;
    for (auto& block:blocks) block.collapsed=false;
    applyFolds();
    const bool hasNext=line+1<starts.size();
    const long from=!hasNext && line ? lineEnd(line-1) : starts[line];
    const long to=hasNext ? starts[line+1] : lineEnd(line);
    CHARRANGE removed{from,to};
    updating=true;
    SendMessageW(editor,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&removed));
    SendMessageW(editor,EM_REPLACESEL,TRUE,reinterpret_cast<LPARAM>(L""));
    updating=false;
    text=editor_ui::documentText(editor);
    rebuildLines();
    layout.erase(line,1);
    if (layout.empty()) layout="0";
    rebuildBlocks();
    indentsDirty=true;
    SetFocus(editor);
    refresh();
    SendMessageW(editor,EM_SCROLLCARET,0,0);
}

void NotebookEditor::insertCodeLine() {
    leadingCaret=false;
    CHARRANGE selection{};
    SendMessageW(editor,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selection));
    size_t line=lineAt(selection.cpMax);
    auto blank=[&](size_t index) {
        return text.find_first_not_of(L" \t",starts[index])>=static_cast<size_t>(lineEnd(index));
    };
    bool reuse=layout[line]=='0' && blank(line);
    if (!reuse && line+1<starts.size() && layout[line+1]=='0' && blank(line+1)) {
        ++line;
        reuse=true;
    }

    if (std::any_of(blocks.begin(),blocks.end(),[](const Block& block) { return block.collapsed; })) {
        for (auto& block:blocks) block.collapsed=false;
        applyFolds();
    }
    char language=preferredLanguage;
    if (!reuse && layout[line]!='0') language=layout[line];
    if (reuse && line && layout[line-1]!='0') language=layout[line-1];
    long destination=starts[line];
    if (!reuse) {
        const long insertion=lineEnd(line);
        CHARRANGE at{insertion,insertion};
        updating=true;
        SendMessageW(editor,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&at));
        SendMessageW(editor,EM_STOPGROUPTYPING,0,0);
        SendMessageW(editor,EM_REPLACESEL,TRUE,reinterpret_cast<LPARAM>(L"\r"));
        SendMessageW(editor,EM_STOPGROUPTYPING,0,0);
        updating=false;
        auto current=editor_ui::documentText(editor);
        if (current==text) return;
        text=std::move(current);
        rebuildLines();
        ++line;
        layout.insert(line,1,language);
        destination=starts[line];
    } else {
        layout[line]=language;
    }
    rebuildBlocks();
    indentsDirty=true;
    CHARRANGE caret{destination,destination};
    SendMessageW(editor,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&caret));
    SetFocus(editor);
    refresh();
    SendMessageW(editor,EM_SCROLLCARET,0,0);
}
void NotebookEditor::applyFolds() {
    editor_ui::Interface<ITextDocument> doc;
    editor_ui::Interface<ITextRange> range;
    if (!editor_ui::textDocument(editor,doc) || FAILED(doc.ptr->Range(0,0,&range.ptr))) return;
    updating=true;
    long frozen{};
    doc.ptr->Freeze(&frozen);
    doc.ptr->Undo(tomSuspend,nullptr);
    auto hide=[&](long first,long last,long value) {
        editor_ui::Interface<ITextFont> font;
        if (first<last && SUCCEEDED(range.ptr->SetRange(first,last)) &&
            SUCCEEDED(range.ptr->GetFont(&font.ptr))) font.ptr->SetHidden(value);
    };
    hide(0,(long)text.size()+1,tomFalse);
    for (const auto& block:blocks)
        if (block.collapsed) hide(lineEnd(block.first),lineEnd(block.last),tomTrue);
    doc.ptr->Undo(tomResume,nullptr);
    doc.ptr->Unfreeze(&frozen);
    updating=false;
    InvalidateRect(editor,nullptr,FALSE);
}
void NotebookEditor::applyIndents() {
    editor_ui::Interface<ITextDocument> doc;
    editor_ui::Interface<ITextRange> range;
    if (!editor_ui::textDocument(editor,doc) || FAILED(doc.ptr->Range(0,0,&range.ptr))) return;
    updating=true;
    long frozen{};
    doc.ptr->Freeze(&frozen);
    doc.ptr->Undo(tomSuspend,nullptr);
    auto indent=[&](long first,long last,float points) {
        editor_ui::Interface<ITextPara> paragraph;
        if (SUCCEEDED(range.ptr->SetRange(first,last)) && SUCCEEDED(range.ptr->GetPara(&paragraph.ptr)))
            paragraph.ptr->SetIndents(0,points,0);
    };
    indent(0,(long)text.size()+1,0);
    for (const auto& block:blocks)
        indent(starts[block.first],lineEnd(block.last)+1,(float)gutterPoints(fontPoints));
    doc.ptr->Undo(tomResume,nullptr);
    doc.ptr->Unfreeze(&frozen);
    indentsDirty=false;
    updating=false;
}
void NotebookEditor::refresh() {
    if (updating || composing) return;
    if (indentsDirty) applyIndents();
    editor_ui::Interface<ITextDocument> doc;
    editor_ui::Interface<ITextRange> range;
    if (!editor_ui::textDocument(editor,doc) || FAILED(doc.ptr->Range(0,0,&range.ptr))) return;
    const long visible=SendMessageW(editor,EM_GETFIRSTVISIBLELINE,0,0);
    const long first=std::max(0L,(long)SendMessageW(editor,EM_LINEINDEX,visible,0));
    RECT rect{};
    GetClientRect(editor,&rect);
    POINTL bottom{rect.right,rect.bottom};
    const long last=SendMessageW(editor,EM_EXLINEFROMCHAR,0,SendMessageW(editor,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&bottom)));
    long end=SendMessageW(editor,EM_LINEINDEX,last+2,0);
    if (end<0) end=(long)text.size();
    updating=true;
    long frozen{};
    doc.ptr->Freeze(&frozen);
    doc.ptr->Undo(tomSuspend,nullptr);
    editor_ui::Interface<ITextFont> font;
    if (first<end && SUCCEEDED(range.ptr->SetRange(first,end)) &&
        SUCCEEDED(range.ptr->GetFont(&font.ptr))) {
        font.ptr->SetBackColor(tomAutoColor);
        font.ptr->SetForeColor(palette().ink);
    }
    doc.ptr->Undo(tomResume,nullptr);
    for (const auto& block:blocks) {
        if (lineEnd(block.last)<=first || starts[block.first]>=end) continue;
        size_t line=block.first;
        while (line<=block.last) {
            size_t start=line++;
            while (line<=block.last && layout[line]==layout[start]) ++line;
            const long offset=starts[start];
            auto code=std::wstring_view(text).substr(offset,lineEnd(line-1)-offset);
            editor_ui::highlightRange(editor,layout[start]=='2',code,offset);
        }
    }
    doc.ptr->Unfreeze(&frozen);
    updating=false;
    InvalidateRect(editor,nullptr,FALSE);
}
std::vector<NotebookEditor::CodeRow> NotebookEditor::visibleCodeRows() const {
    RECT bounds{};
    GetClientRect(editor,&bounds);
    const auto dpi=GetDpiForWindow(editor);
    const int width=MulDiv(gutterPoints(fontPoints),dpi,72);
    const int height=lineHeight(fontPoints,dpi);
    std::vector<CodeRow> rows;
    const long visible=SendMessageW(editor,EM_GETFIRSTVISIBLELINE,0,0);
    const size_t first=lineAt((long)SendMessageW(editor,EM_LINEINDEX,visible,0));
    for (const auto& block:blocks) {
        const auto last=block.collapsed ? block.first : block.last;
        for (size_t line=std::max(block.first,first);line<=last;++line) {
            const auto point=linePosition(editor,starts[line]);
            if (point.y>=bounds.bottom) break;
            if (point.y==LONG_MIN) continue;
            const size_t after=block.collapsed ? block.last+1 : line+1;
            const long nextY=after<starts.size() ? linePosition(editor,starts[after]).y :
                             block.collapsed ? LONG_MIN : linePosition(editor,lineEnd(line)).y+height;
            rows.push_back({{point.x-width,point.y,point.x,nextY>point.y ? nextY : point.y+height},
                            (block.collapsed ? block.last : line)-block.first+1,
                            line==block.first && block.last>block.first,block.collapsed,
                            starts[line],after<starts.size() ? starts[after] : (long)text.size()});
        }
    }
    return rows;
}
void NotebookEditor::beginComposition() {
    if (composing) return;
    if (leadingCaret) {
        leadingCaret=false;
        positionCaret();
    }
    // The native control inserts temporary IME text that can shift document offsets.
    // Reuse the last stable gutter geometry until that text is committed.
    compositionRows=visibleCodeRows();
    SendMessageW(editor,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&compositionScroll));
    composing=true;
    KillTimer(editor,RefreshNotebook);
}
void NotebookEditor::endComposition() {
    if (!composing) return;
    composing=false;
    compositionRows.clear();
    changed();
    SetTimer(editor,RefreshNotebook,35,nullptr);
}
void NotebookEditor::paintDecorations(HDC dc,bool selection) {
    RECT bounds{};
    GetClientRect(editor,&bounds);
    const auto dpi=GetDpiForWindow(editor);
    const int triangle=foldSize(fontPoints,dpi);
    const int height=lineHeight(fontPoints,dpi);
    auto rows=composing ? compositionRows : visibleCodeRows();
    if (composing) {
        POINT scroll{};
        SendMessageW(editor,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
        for (auto& row:rows)
            OffsetRect(&row.band,compositionScroll.x-scroll.x,compositionScroll.y-scroll.y);
    }
    if (!rows.empty()) {
        Gdiplus::Graphics graphics(dc);
        const auto accent=activeTheme()==Theme::Dark ? RGB(76,77,80) : palette().primary;
        Gdiplus::SolidBrush tint(Gdiplus::Color(isDarkTheme() ? 49 : 31,
                                                 GetRValue(accent),GetGValue(accent),GetBValue(accent)));
        for (const auto& row:rows)
            graphics.FillRectangle(&tint,0,(int)row.band.top,(int)bounds.right,(int)(row.band.bottom-row.band.top));
    }
    if (selection) editor_ui::drawSelection(editor,dc,height);
    if (rows.empty()) return;

    auto old=SelectObject(dc,fontAt(dpi,FontRole::Code,fontPoints));
    auto shade=CreateSolidBrush(codeGutterBackground());
    CHARRANGE selected{};
    SendMessageW(editor,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selected));
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,palette().muted);
    SetDCBrushColor(dc,blend(palette().paper,palette().ink,16));
    for (const auto& row:rows) {
        const auto& band=row.band;
        if (band.right<=bounds.left) continue;
        const bool marked=selection && selected.cpMin<selected.cpMax &&
                          selected.cpMin<row.end && selected.cpMax>row.first;
        FillRect(dc,&band,marked ? (HBRUSH)GetStockObject(DC_BRUSH) : shade);
        RECT numberBounds{band.left,band.top,lineNumberRight(band.right,triangle,dpi),band.top+height};
        auto number=std::to_wstring(row.number);
        DrawTextW(dc,number.c_str(),-1,&numberBounds,DT_RIGHT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
        if (row.fold)
            drawTriangle(dc,band.right-triangle-pixels(2,dpi),band.top+height/2,triangle,
                         row.collapsed ? TriangleDirection::Right : TriangleDirection::Down,palette().muted);
    }
    SelectObject(dc,old);
    DeleteObject(shade);
}
bool NotebookEditor::clickGutter(int x,int y) {
    const auto dpi=GetDpiForWindow(editor);
    const int width=MulDiv(gutterPoints(fontPoints),dpi,72);
    const int triangle=foldSize(fontPoints,dpi);
    const int height=lineHeight(fontPoints,dpi);
    RECT bounds{};
    GetClientRect(editor,&bounds);
    for (auto& block:blocks) {
        const auto last=block.collapsed ? block.first : block.last;
        for (size_t line=block.first;line<=last;++line) {
            auto point=linePosition(editor,starts[line]);
            if (point.y>=bounds.bottom) break;
            if (y<point.y || y>=point.y+height || x<point.x-width || x>=point.x) continue;
            const int numberRight=lineNumberRight(point.x,triangle,dpi);
            const auto number=std::to_wstring((block.collapsed ? block.last : line)-block.first+1);
            SIZE size{};
            if (HDC dc=GetDC(editor)) {
                auto old=SelectObject(dc,fontAt(dpi,FontRole::Code,fontPoints));
                GetTextExtentPoint32W(dc,number.c_str(),(int)number.size(),&size);
                SelectObject(dc,old);
                ReleaseDC(editor,dc);
            }
            if (x<numberRight-size.cx) {
                CHARRANGE caret{starts[line],starts[line]};
                SendMessageW(editor,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&caret));
                leadingCaret=true;
            } else if (line==block.first && block.last>block.first && x>=numberRight) {
                block.collapsed=!block.collapsed;
                CHARRANGE caret{starts[line],starts[line]};
                SendMessageW(editor,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&caret));
                applyFolds();
            } else {
                CHARRANGE row{starts[line],lineEnd(line)};
                SendMessageW(editor,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&row));
            }
            SetFocus(editor);
            if (leadingCaret) positionCaret();
            return true;
        }
    }
    return false;
}
LRESULT CALLBACK NotebookEditor::editorEvents(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR ref) {
    auto& note=*reinterpret_cast<NotebookEditor*>(ref);
    if (msg==WM_SETCURSOR && LOWORD(lp)==HTCLIENT) {
        SetCursor(LoadCursorW(nullptr,IDC_IBEAM));
        return TRUE;
    }
    if (msg==WM_IME_STARTCOMPOSITION || (msg==WM_IME_COMPOSITION && (lp&GCS_COMPSTR)))
        note.beginComposition();
    if (msg==WM_IME_ENDCOMPOSITION || (msg==WM_IME_COMPOSITION && (lp&GCS_RESULTSTR) && !(lp&GCS_COMPSTR))) {
        auto result=DefSubclassProc(hwnd,msg,wp,lp);
        note.endComposition();
        return result;
    }
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(hwnd,editorEvents,id);
    if (msg==WM_ERASEBKGND) return 1;
    if (msg==WM_PAINT && !wp) {
        if (!note.composing) {
            CHARRANGE selection{};
            SendMessageW(hwnd,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selection));
            const bool hide=selection.cpMin!=selection.cpMax;
            if (hide!=note.selectionHidden) {
                note.selectionHidden=hide;
                DefSubclassProc(hwnd,EM_HIDESELECTION,hide,0);
            }
        }
        bool caretHidden=GetFocus()==hwnd && HideCaret(hwnd);
        paintBufferedClient(hwnd,[&](HDC dc) {
            RECT client{};
            GetClientRect(hwnd,&client);
            FillRect(dc,&client,paperBrush);
            DefSubclassProc(hwnd,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT|PRF_ERASEBKGND);
            note.paintDecorations(dc,!note.composing);
        });
        if (note.leadingCaret) note.positionCaret();
        if (caretHidden) ShowCaret(hwnd);
        return 0;
    }
    if (msg==WM_PRINTCLIENT && wp) {
        auto result=DefSubclassProc(hwnd,msg,wp,lp);
        note.paintDecorations(reinterpret_cast<HDC>(wp),!note.composing);
        return result;
    }
    if (note.composing) return DefSubclassProc(hwnd,msg,wp,lp);
    if (msg==WM_TIMER && wp==RefreshNotebook) {
        KillTimer(hwnd,RefreshNotebook);
        note.refresh();
        return 0;
    }
    if (msg==WM_GETDLGCODE && wp==VK_RETURN && lp)
        return DefSubclassProc(hwnd,msg,wp,lp)|DLGC_WANTMESSAGE;
    if (msg==WM_KEYDOWN && wp==VK_BACK) {
        note.handledBackspace=note.handleBackspace();
        if (note.handledBackspace) return 0;
    }
    if (msg==WM_CHAR && (wp==VK_BACK || wp==127)) {
        if (note.handledBackspace) {
            note.handledBackspace=false;
            return 0;
        }
        if (note.handleBackspace()) return 0;
    }
    if (msg==WM_KEYUP && wp==VK_BACK) note.handledBackspace=false;
    if (msg==WM_CHAR && wp==VK_RETURN) return 0;
    if (msg==WM_KEYDOWN && wp==VK_RETURN) {
        note.handleEnter();
        return 0;
    }
    if (msg==WM_KEYDOWN && note.handleCaretArrow(wp)) return 0;
    if (msg==WM_LBUTTONDOWN) {
        note.leadingCaret=false;
        if (note.clickGutter(GET_X_LPARAM(lp),GET_Y_LPARAM(lp))) return 0;
    }
    if (note.leadingCaret && (msg==WM_KEYDOWN || msg==WM_CHAR || msg==WM_PASTE ||
        msg==WM_CUT || msg==WM_UNDO || msg==EM_UNDO || msg==EM_REDO || msg==WM_RBUTTONDOWN)) {
        note.leadingCaret=false;
        note.positionCaret();
    }
    auto result=DefSubclassProc(hwnd,msg,wp,lp);
    if (msg==WM_SETFOCUS) {
        note.selectionHidden=false;
        InvalidateRect(hwnd,nullptr,FALSE);
    }
    if (!note.updating && (msg==WM_VSCROLL || msg==WM_HSCROLL || msg==WM_MOUSEWHEEL || msg==WM_MOUSEHWHEEL || msg==EM_LINESCROLL ||
        msg==EM_SETSCROLLPOS || msg==EM_SCROLLCARET || msg==WM_KEYDOWN || msg==WM_SIZE)) {
        SetTimer(hwnd,RefreshNotebook,35,nullptr);
        InvalidateRect(hwnd,nullptr,FALSE);
    }
    return result;
}
} // namespace ljui
