#include "editor_ui.hpp"
#include "ui_internal.hpp"
#include <windowsx.h>
#include <commctrl.h>
#include <richedit.h>
#include <algorithm>

namespace editor_ui {

DragFrame::~DragFrame() { clear(); }
void DragFrame::clear() {
    if (bitmap) {
        SelectObject(memory,previous);
        DeleteObject(bitmap);
    }
    if (memory) DeleteDC(memory);
    bitmap=nullptr;
    memory=nullptr;
}
bool DragFrame::matches(HWND editor) const {
    RECT r{};
    GetClientRect(editor,&r);
    return bitmap && r.right==width && r.bottom==height;
}
void DragFrame::capture(HWND editor) {
    clear();
    RECT r{};
    GetClientRect(editor,&r);
    width=r.right;
    height=r.bottom;
    if (width<=0 || height<=0) return;
    HDC device=GetDC(editor);
    if (!device) return;
    memory=CreateCompatibleDC(device);
    bitmap=memory ? CreateCompatibleBitmap(device,width,height) : nullptr;
    ReleaseDC(editor,device);
    if (!bitmap) return;
    previous=SelectObject(memory,bitmap);
    FillRect(memory,&r,ljui::paperBrush);
    SendMessageW(editor,WM_PRINTCLIENT,(WPARAM)memory,PRF_CLIENT|PRF_ERASEBKGND);
}

static POINTL charPosition(HWND editor,long index) {
    POINTL p{};
    SendMessageW(editor,EM_POSFROMCHAR,(WPARAM)&p,index);
    return p;
}
static long documentEnd(HWND editor) {
    GETTEXTLENGTHEX length{GTL_PRECISE|GTL_NUMCHARS,1200};
    return (long)SendMessageW(editor,EM_GETTEXTLENGTHEX,(WPARAM)&length,0);
}
static void selectGutterLine(HWND editor,int y) {
    RECT format{};
    SendMessageW(editor,EM_GETRECT,0,(LPARAM)&format);
    if (y<format.top || y>=format.bottom) return;
    POINTL hit{format.left,y};
    long character=SendMessageW(editor,EM_CHARFROMPOS,0,(LPARAM)&hit);
    long line=SendMessageW(editor,EM_EXLINEFROMCHAR,0,character);
    long start=SendMessageW(editor,EM_LINEINDEX,line,0);
    if (start<0) return;
    auto origin=charPosition(editor,start);
    long end=SendMessageW(editor,EM_LINEINDEX,line+1,0);
    if (end<0) {
        HDC dc=GetDC(editor);
        auto old=SelectObject(dc,(HFONT)SendMessageW(editor,WM_GETFONT,0,0));
        TEXTMETRICW metrics{};
        GetTextMetricsW(dc,&metrics);
        SelectObject(dc,old);
        ReleaseDC(editor,dc);
        UINT numerator=1, denominator=1;
        SendMessageW(editor,EM_GETZOOM,(WPARAM)&numerator,(LPARAM)&denominator);
        int height=metrics.tmHeight+metrics.tmExternalLeading;
        if (numerator && denominator) height=MulDiv(height,numerator,denominator);
        if (y>=origin.y+height) return;
        end=documentEnd(editor);
    }
    CHARRANGE range{start,end};
    SetFocus(editor);
    SendMessageW(editor,EM_EXSETSEL,0,(LPARAM)&range);
}
struct LineIndent {
    bool blank=true;
    std::vector<long> marks;
};
static LineIndent lineIndent(HWND editor,long line) {
    LineIndent result;
    long start=SendMessageW(editor,EM_LINEINDEX,line,0);
    long next=SendMessageW(editor,EM_LINEINDEX,line+1,0);
    long end=next<0 ? documentEnd(editor) : next-1;
    long boundary=start;
    int spaces=0;
    for (long at=start;at<end;) {
        wchar_t buffer[129]{};
        TEXTRANGEW text{{at,std::min(at+128,end)},buffer};
        long n=SendMessageW(editor,EM_GETTEXTRANGE,0,(LPARAM)&text);
        if (n<=0) break;
        for (long j=0;j<n;++j) {
            if (buffer[j]!=L' ' && buffer[j]!=L'\t') { result.blank=false; return result; }
            if (++spaces<4 && buffer[j]!=L'\t') continue;
            result.marks.push_back(boundary);
            spaces=0;
            boundary=at+j+1;
        }
        at+=n;
    }
    return result;
}
static COLORREF selectedLineColor() {
    return ljui::blend(ljui::palette().paper,ljui::palette().ink,16);
}

void drawSelection(HWND editor,HDC dc,int lastLineHeight) {
    CHARRANGE selection{};
    SendMessageW(editor,EM_EXGETSEL,0,(LPARAM)&selection);
    if (selection.cpMin==selection.cpMax) return;
    RECT format{};
    SendMessageW(editor,EM_GETRECT,0,(LPARAM)&format);
    auto font=SelectObject(dc,(HFONT)SendMessageW(editor,WM_GETFONT,0,0));
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc,&metrics);
    SelectObject(dc,font);
    auto color=ljui::palette().ink;
    Gdiplus::Graphics graphics(dc);
    graphics.SetClip(Gdiplus::Rect(format.left,format.top,format.right-format.left,format.bottom-format.top));
    Gdiplus::SolidBrush shade(Gdiplus::Color(40,GetRValue(color),GetGValue(color),GetBValue(color)));
    long count=SendMessageW(editor,EM_GETLINECOUNT,0,0);
    for (long line=SendMessageW(editor,EM_GETFIRSTVISIBLELINE,0,0);line<count;++line) {
        long first=SendMessageW(editor,EM_LINEINDEX,line,0);
        if (first<0 || first>=selection.cpMax) break;
        long next=SendMessageW(editor,EM_LINEINDEX,line+1,0);
        if (next>=0 && next<=selection.cpMin) continue;
        auto start=charPosition(editor,first);
        if (start.y>=format.bottom) break;
        int bottom=next<0 ? start.y+(lastLineHeight>0 ? lastLineHeight : metrics.tmHeight) : charPosition(editor,next).y;
        int left=selection.cpMin<=first ? format.left : charPosition(editor,selection.cpMin).x;
        int right=next>=0 && selection.cpMax>=next ? format.right : charPosition(editor,selection.cpMax).x;
        if (right>left && bottom>start.y) graphics.FillRectangle(&shade,left,(int)start.y,right-left,bottom-start.y);
    }
}

static void drawIndentGuides(HWND editor,HDC dc) {
    RECT format{};
    SendMessageW(editor,EM_GETRECT,0,(LPARAM)&format);
    int saved=SaveDC(dc);
    IntersectClipRect(dc,format.left,format.top,format.right,format.bottom);
    SelectObject(dc,GetStockObject(DC_PEN));
    SetDCPenColor(dc,ljui::palette().guide);
    auto oldFont=SelectObject(dc,(HFONT)SendMessageW(editor,WM_GETFONT,0,0));
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc,&metrics);
    SelectObject(dc,oldFont);
    UINT numerator=1, denominator=1;
    SendMessageW(editor,EM_GETZOOM,(WPARAM)&numerator,(LPARAM)&denominator);
    int lineHeight=metrics.tmHeight;
    if (numerator && denominator) lineHeight=MulDiv(lineHeight,numerator,denominator);
    long count=SendMessageW(editor,EM_GETLINECOUNT,0,0);
    CHARRANGE selection{};
    SendMessageW(editor,EM_EXGETSEL,0,(LPARAM)&selection);
    long blankUntil=-1;
    std::vector<long> contextMarks;
    for (long line=SendMessageW(editor,EM_GETFIRSTVISIBLELINE,0,0);line<count;++line) {
        long start=SendMessageW(editor,EM_LINEINDEX,line,0);
        auto pos=charPosition(editor,start);
        if (pos.y>=format.bottom) break;
        long next=SendMessageW(editor,EM_LINEINDEX,line+1,0);
        int bottom=next<0 ? pos.y+lineHeight : charPosition(editor,next).y;
        auto indent=lineIndent(editor,line);
        if (indent.blank && line>=blankUntil) {
            LineIndent before,after;
            for (long prev=line-1;prev>=0 && before.blank;--prev) before=lineIndent(editor,prev);
            blankUntil=line+1;
            while (blankUntil<count) {
                after=lineIndent(editor,blankUntil);
                if (!after.blank) break;
                ++blankUntil;
            }
            contextMarks=before.marks.size()>after.marks.size() ? before.marks : after.marks;
        }
        bool inherited=indent.blank && contextMarks.size()>indent.marks.size();
        const auto& marks=inherited ? contextMarks : indent.marks;
        for (long mark:marks) {
            long selectedAt=inherited ? start : mark;
            if (selectedAt>=selection.cpMin && selectedAt<selection.cpMax) continue;
            int x=charPosition(editor,mark).x;
            if (x>=format.right) break;
            MoveToEx(dc,x,pos.y,nullptr);
            LineTo(dc,x,bottom);
        }
    }
    RestoreDC(dc,saved);
}
LRESULT CALLBACK gutterProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ref) {
    HWND editor=(HWND)ref;
    auto* folding=reinterpret_cast<Folding*>(GetPropW(editor,L"LJFolding"));
    RECT r{};
    GetClientRect(hwnd,&r);
    UINT dpi=GetDpiForWindow(hwnd);
    int foldLeft=r.right-MulDiv(22,dpi,96);
    if (msg==WM_NCHITTEST) return HTCLIENT;
    if (msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK) {
        int y=GET_Y_LPARAM(lp);
        if (folding && GET_X_LPARAM(lp)>=foldLeft) {
            RECT format{};
            SendMessageW(editor,EM_GETRECT,0,(LPARAM)&format);
            if (IsWindowEnabled(editor) && y>=format.top && y<format.bottom) {
                POINTL hit{format.left,y};
                long index=SendMessageW(editor,EM_CHARFROMPOS,0,(LPARAM)&hit);
                long line=SendMessageW(editor,EM_EXLINEFROMCHAR,0,index);
                long start=SendMessageW(editor,EM_LINEINDEX,line,0);
                folding->sync(editor);
                if (start>=0 && folding->toggle(editor,folding->lineAt(start))) {
                    SetFocus(editor);
                    InvalidateRect(hwnd,nullptr,FALSE);
                }
            }
        } else selectGutterLine(editor,y);
        return 0;
    }
    if (msg==WM_ERASEBKGND) return 1;
    if (msg!=WM_PAINT && msg!=WM_PRINTCLIENT) return DefSubclassProc(hwnd,msg,wp,lp);
    PAINTSTRUCT ps{};
    HDC target=msg==WM_PRINTCLIENT ? (HDC)wp : BeginPaint(hwnd,&ps);
    HDC buffer=CreateCompatibleDC(target);
    HBITMAP bitmap=buffer && r.right>0 && r.bottom>0 ? CreateCompatibleBitmap(target,r.right,r.bottom) : nullptr;
    HGDIOBJ previousBitmap=bitmap ? SelectObject(buffer,bitmap) : nullptr;
    HDC dc=bitmap ? buffer : target;
    SetDCBrushColor(dc,ljui::palette().gutter);
    FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
    auto old=SelectObject(dc,(HFONT)SendMessageW(hwnd,WM_GETFONT,0,0));
    SetTextColor(dc,ljui::palette().muted);
    SetBkMode(dc,TRANSPARENT);
    long first=SendMessageW(editor,EM_GETFIRSTVISIBLELINE,0,0);
    long count=SendMessageW(editor,EM_GETLINECOUNT,0,0);
    CHARRANGE selected{};
    SendMessageW(editor,EM_EXGETSEL,0,(LPARAM)&selected);
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc,&metrics);
    for (long line=first; line<count; ++line) {
        auto index=SendMessageW(editor,EM_LINEINDEX,line,0);
        POINTL p{};
        SendMessageW(editor,EM_POSFROMCHAR,(WPARAM)&p,index);
        if (p.y>=r.bottom) break;
        long next=SendMessageW(editor,EM_LINEINDEX,line+1,0);
        long end=next<0 ? documentEnd(editor) : next;
        bool marked=selected.cpMin<selected.cpMax && selected.cpMin<end && selected.cpMax>index;
        if (marked) {
            RECT band{0,p.y,r.right,next<0 ? p.y+metrics.tmHeight : charPosition(editor,next).y};
            SetDCBrushColor(dc,selectedLineColor());
            FillRect(dc,&band,(HBRUSH)GetStockObject(DC_BRUSH));
        }
        SetTextColor(dc,marked ? ljui::palette().ink : ljui::palette().muted);
        long sourceLine=folding ? folding->lineAt(index) : line;
        auto* block=folding ? folding->blockAt(sourceLine) : nullptr;
        if (block) {
            int height=next<0 ? metrics.tmHeight : charPosition(editor,next).y-p.y;
            int cx=(foldLeft+r.right)/2, cy=p.y+height/2;
            int half=std::max(3,MulDiv(4,dpi,96));
            ljui::drawTriangle(dc,cx,cy,half,block->collapsed ? ljui::TriangleDirection::Right : ljui::TriangleDirection::Down,
                               marked ? ljui::palette().ink : ljui::palette().secondary);
            if (block->collapsed) {
                int bottom=p.y+(height>0 ? height : metrics.tmHeight);
                RECT divider{r.left,bottom-ljui::pixels(1,dpi),r.right,bottom};
                SetDCBrushColor(dc,marked ? ljui::palette().ink : ljui::palette().guide);
                FillRect(dc,&divider,(HBRUSH)GetStockObject(DC_BRUSH));
            }
        }
        RECT box{0,p.y,foldLeft-MulDiv(3,dpi,96),r.bottom};
        auto label=std::to_wstring(sourceLine+1);
        DrawTextW(dc,label.c_str(),-1,&box,DT_RIGHT|DT_TOP|DT_SINGLELINE|DT_NOPREFIX);
    }
    SelectObject(dc,old);
    if (bitmap) {
        BitBlt(target,0,0,r.right,r.bottom,buffer,0,0,SRCCOPY);
        SelectObject(buffer,previousBitmap);
        DeleteObject(bitmap);
    }
    if (buffer) DeleteDC(buffer);
    if (msg==WM_PAINT) EndPaint(hwnd,&ps);
    return 0;
}
static std::wstring rangeText(HWND editor,long start,long end) {
    std::wstring text(end-start+1,0);
    TEXTRANGEW range{{start,end},text.data()};
    text.resize(SendMessageW(editor,EM_GETTEXTRANGE,0,(LPARAM)&range));
    return text;
}
static void indentSelection(HWND editor,bool outdent) {
    CHARRANGE selected{};
    SendMessageW(editor,EM_EXGETSEL,0,(LPARAM)&selected);
    long first=SendMessageW(editor,EM_EXLINEFROMCHAR,0,selected.cpMin);
    long start=SendMessageW(editor,EM_LINEINDEX,first,0);
    if (!outdent && selected.cpMin==selected.cpMax) {
        size_t column=0;
        for (auto c:rangeText(editor,start,selected.cpMin)) column+=c==L'\t' ? 4-column%4 : 1;
        std::wstring spaces(4-column%4,L' ');
        SendMessageW(editor,EM_REPLACESEL,TRUE,(LPARAM)spaces.c_str());
        return;
    }
    long last=SendMessageW(editor,EM_EXLINEFROMCHAR,0,std::max(selected.cpMin,selected.cpMax-1));
    long end=SendMessageW(editor,EM_LINEINDEX,last+1,0);
    if (end<0) end=documentEnd(editor);
    auto text=rangeText(editor,start,end);
    std::wstring replacement;
    size_t offset=0;
    long removedFirst=0;
    for (long line=first;line<=last;++line) {
        size_t next=text.find_first_of(L"\r\n",offset);
        if (next==text.npos) next=text.size();
        else if (text[next++]==L'\r' && next<text.size() && text[next]==L'\n') ++next;
        size_t skip=0;
        if (outdent) {
            if (offset<next && text[offset]==L'\t') skip=1;
            else while (skip<4 && offset+skip<next && text[offset+skip]==L' ') ++skip;
        } else replacement+=L"    ";
        if (line==first) removedFirst=(long)skip;
        replacement.append(text,offset+skip,next-offset-skip);
        offset=next;
    }
    if (replacement==text) return;
    CHARRANGE lines{start,end};
    SendMessageW(editor,EM_EXSETSEL,0,(LPARAM)&lines);
    SendMessageW(editor,EM_REPLACESEL,TRUE,(LPARAM)replacement.c_str());
    if (selected.cpMin==selected.cpMax)
        lines.cpMax=lines.cpMin=std::max(start,selected.cpMin-removedFirst);
    else lines.cpMax=start+(long)replacement.size();
    SendMessageW(editor,EM_EXSETSEL,0,(LPARAM)&lines);
}
static void fitEditorViewport(HWND editor) {
    RECT client{},format{};
    GetClientRect(editor,&client);
    if (client.bottom<=0 || client.right<=0) return;
    SendMessageW(editor,EM_GETRECT,0,(LPARAM)&format);
    client.bottom=std::max(1L,client.bottom-MulDiv(10,GetDpiForWindow(editor),96));
    if (!EqualRect(&client,&format)) {
        SendMessageW(editor,EM_SETRECTNP,0,(LPARAM)&client);
        InvalidateRect(editor,nullptr,FALSE);
    }
}
static bool wheelAtEdge(HWND editor,int delta) {
    POINT position{};
    SendMessageW(editor,EM_GETSCROLLPOS,0,(LPARAM)&position);
    if (delta>0) return position.y<=0;
    RECT format{};
    SendMessageW(editor,EM_GETRECT,0,(LPARAM)&format);
    long lastLine=SendMessageW(editor,EM_GETLINECOUNT,0,0)-1;
    long index=SendMessageW(editor,EM_LINEINDEX,lastLine,0);
    if (index<0) return true;
    int lastY=charPosition(editor,index).y;
    if (lastY>=format.bottom) return false;
    if (lastLine>0) {
        long previous=SendMessageW(editor,EM_LINEINDEX,lastLine-1,0);
        int lineHeight=lastY-charPosition(editor,previous).y;
        if (lineHeight>0) return lastY+lineHeight<=format.bottom+1;
    }
    HDC dc=GetDC(editor);
    auto previous=SelectObject(dc,(HFONT)SendMessageW(editor,WM_GETFONT,0,0));
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc,&metrics);
    SelectObject(dc,previous);
    ReleaseDC(editor,dc);
    return lastY+metrics.tmHeight<=format.bottom+1;
}
namespace {
void showEditorMenu(HWND editor,LPARAM position) {
    POINT at{GET_X_LPARAM(position),GET_Y_LPARAM(position)};
    if (position==-1) {
        if (!GetCaretPos(&at)) at={8,8};
        else at.y+=ljui::pixels(18,GetDpiForWindow(editor));
        ClientToScreen(editor,&at);
    }
    CHARRANGE selection{};
    SendMessageW(editor,EM_EXGETSEL,0,(LPARAM)&selection);
    const bool canPaste=!(GetWindowLongPtrW(editor,GWL_STYLE)&ES_READONLY) &&
                        IsClipboardFormatAvailable(CF_UNICODETEXT);
    ljui::showPopupMenu(editor,{at.x,at.y,at.x,at.y},{
        {EM_SETSEL,ljui::englishUi() ? L"Select All" : L"全选"},
        {WM_COPY,ljui::englishUi() ? L"Copy" : L"复制",selection.cpMin!=selection.cpMax},
        {WM_PASTE,ljui::englishUi() ? L"Paste" : L"粘贴",canPaste}
    },[editor](int action) {
        SendMessageW(editor,action,0,action==EM_SETSEL ? -1 : 0);
    });
}
} // namespace

LRESULT CALLBACK editorProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ref) {
    if (msg==WM_RBUTTONDOWN) {
        SetFocus(hwnd);
        return 0;
    }
    if (msg==WM_RBUTTONUP) {
        POINT pointer{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        ClientToScreen(hwnd,&pointer);
        showEditorMenu(hwnd,MAKELPARAM(pointer.x,pointer.y));
        return 0;
    }
    if (msg==WM_CONTEXTMENU) {
        showEditorMenu(hwnd,lp);
        return 0;
    }
    if (msg==WM_GETDLGCODE) return DefSubclassProc(hwnd,msg,wp,lp)|DLGC_WANTTAB;
    if (msg==WM_KEYDOWN && (wp=='Z' || wp=='Y') && GetKeyState(VK_CONTROL)<0 && GetKeyState(VK_MENU)>=0) {
        int action=wp=='Y' || GetKeyState(VK_SHIFT)<0 ? ljui::RedoEdit : ljui::UndoEdit;
        SendMessageW(GetParent(hwnd),WM_COMMAND,MAKEWPARAM(action,0),(LPARAM)hwnd);
        return 0;
    }
    if (msg==WM_CHAR && (wp==25 || wp==26)) return 0;
    if (msg==WM_CHAR && wp==L'\t') {
        if (!(GetWindowLongPtrW(hwnd,GWL_STYLE)&ES_READONLY))
            indentSelection(hwnd,GetKeyState(VK_SHIFT)<0);
        return 0;
    }
    if (msg==WM_PASTE && IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        SendMessageW(hwnd,EM_PASTESPECIAL,CF_UNICODETEXT,0);
        return 0;
    }
    if (msg==WM_MOUSEWHEEL && !(GET_KEYSTATE_WPARAM(wp)&(MK_SHIFT|MK_CONTROL))) {
        int delta=GET_WHEEL_DELTA_WPARAM(wp);
        int remainder=(int)(INT_PTR)GetPropW(hwnd,L"LJWheelDelta");
        RemovePropW(hwnd,L"LJWheelDelta");
        if (!delta || wheelAtEdge(hwnd,delta)) return 0;
        delta+=remainder;
        if (int partial=delta%WHEEL_DELTA)
            SetPropW(hwnd,L"LJWheelDelta",(HANDLE)(INT_PTR)partial);
        UINT lines=3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);
        int steps=delta/WHEEL_DELTA;
        if (steps && lines==WHEEL_PAGESCROLL)
            SendMessageW(hwnd,WM_VSCROLL,steps>0 ? SB_PAGEUP : SB_PAGEDOWN,0);
        else if (steps && lines)
            SendMessageW(hwnd,EM_LINESCROLL,0,-steps*(int)lines);
        return 0;
    }
    if (msg==WM_NCDESTROY) {
        RemovePropW(hwnd,L"LJWheelDelta");
        RemovePropW(hwnd,L"LJSelectionHidden");
    }
    auto syncSelectionVisibility=[&] {
        CHARRANGE selection{};
        SendMessageW(hwnd,EM_EXGETSEL,0,(LPARAM)&selection);
        bool hide=selection.cpMin!=selection.cpMax;
        bool hidden=GetPropW(hwnd,L"LJSelectionHidden")!=nullptr;
        if (hide==hidden) return;
        if (hide) SetPropW(hwnd,L"LJSelectionHidden",(HANDLE)1);
        else RemovePropW(hwnd,L"LJSelectionHidden");
        DefSubclassProc(hwnd,EM_HIDESELECTION,hide,0);
    };
    if (msg==WM_ERASEBKGND) return 1;
    if (msg==WM_PAINT && !wp) {
        syncSelectionVisibility();
        // Keep the native caret out of the buffered blit, then restore its blink state.
        bool caretHidden=GetFocus()==hwnd && HideCaret(hwnd);
        auto* frame=reinterpret_cast<const DragFrame*>(GetPropW(hwnd,L"LJDragFrame"));
        if (frame && frame->matches(hwnd)) {
            PAINTSTRUCT paint{};
            HDC dc=BeginPaint(hwnd,&paint);
            const RECT& r=paint.rcPaint;
            BitBlt(dc,r.left,r.top,r.right-r.left,r.bottom-r.top,frame->memory,r.left,r.top,SRCCOPY);
            EndPaint(hwnd,&paint);
            if (caretHidden) ShowCaret(hwnd);
            return 0;
        }
        ljui::paintBufferedClient(hwnd,[&](HDC dc) {
            RECT client{};
            GetClientRect(hwnd,&client);
            FillRect(dc,&client,ljui::paperBrush);
            DefSubclassProc(hwnd,WM_PRINTCLIENT,(WPARAM)dc,PRF_CLIENT|PRF_ERASEBKGND);
            drawSelection(hwnd,dc);
            drawIndentGuides(hwnd,dc);
        });
        if (caretHidden) ShowCaret(hwnd);
        return 0;
    }
    bool scrolling=msg==WM_MOUSEWHEEL || msg==WM_VSCROLL || msg==WM_KEYUP || msg==EM_SCROLLCARET || msg==EM_LINESCROLL;
    POINT before{},after{};
    if (scrolling) SendMessageW(hwnd,EM_GETSCROLLPOS,0,(LPARAM)&before);
    if (msg==WM_PRINTCLIENT) syncSelectionVisibility();
    auto answer=DefSubclassProc(hwnd,msg,wp,lp);
    if (msg==WM_SETFOCUS) {
        RemovePropW(hwnd,L"LJSelectionHidden");
        syncSelectionVisibility();
        InvalidateRect(hwnd,nullptr,FALSE);
    }
    if (msg==WM_SIZE) fitEditorViewport(hwnd);
    if (msg==WM_PRINTCLIENT && wp) {
        drawSelection(hwnd,(HDC)wp);
        drawIndentGuides(hwnd,(HDC)wp);
    }
    if (scrolling) SendMessageW(hwnd,EM_GETSCROLLPOS,0,(LPARAM)&after);
    if ((scrolling && before.y!=after.y) || msg==WM_SIZE) {
        InvalidateRect((HWND)ref,nullptr,FALSE);
        SetTimer(GetParent(hwnd),PaintTimer,70,nullptr);
    }
    return answer;
}

} // namespace editor_ui
