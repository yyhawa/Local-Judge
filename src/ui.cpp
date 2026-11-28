#include "ui_internal.hpp"
#include <windowsx.h>
#include <commctrl.h>
#include <richedit.h>
#include <dwmapi.h>
#include <algorithm>
#include <map>
#include <stdexcept>
#include <tuple>

namespace ljui {

static bool uiEnglish=false;
bool englishUi() { return uiEnglish; }
void setEnglishUi(bool enabled) { uiEnglish=enabled; }

const wchar_t* uiText(const wchar_t* text) {
    static constexpr struct { const wchar_t* chinese; const wchar_t* english; } translations[]={
        {L"运行结果将显示在这里",L"Run output will appear here"},
        {L"取消星标",L"Unstar problem"},
        {L"添加星标",L"Star problem"},
        {L"题库",L"Problem Library"},
        {L"提交时间\t语言\t结果\r\n",L"Submitted at\tLanguage\tVerdict\r\n"},
        {L"未知",L"Unknown"},
        {L"暂无提交记录",L"No submissions yet"},
        {L" · 提交记录",L" · Submissions"},
        {L"标准输入",L"Standard input"},
        {L"比较预期输出（留空仅运行）",L"Check expected output (blank to run only)"},
        {L"自定义运行",L"Custom"},
        {L"正在编译并评测",L"Compiling and judging"},
        {L"暂无题集",L"No collections yet"},
        {L"选择左侧题集查看题目",L"Select a collection on the left"},
        {L"暂无题目",L"No problems yet"},
        {L"暂无题目，可从右下角导入",L"Use Import to add a problem"},
        {L"题目",L"Problems"},
        {L"完成",L"Done"},
        {L"编辑",L"Edit"},
        {L"题集名称",L"Collection name"},
        {L"请输入题集名称",L"Enter a collection name"},
        {L"名称过长",L"Name is too long"},
        {L"已有同名题集",L"A collection with this name already exists"},
        {L"题集已不存在",L"Collection no longer exists"},
        {L"无法保存题集名称，请重试",L"Unable to save the collection name. Try again."},
        {L"重命名题集",L"Rename Collection"},
        {L"题目备注",L"Problem Note"},
        {L"备注过长",L"Note is too long"},
        {L"无法保存备注，请重试",L"Unable to save the note. Try again."},
        {L"删除「",L"Delete “"},
        {L"」及其中所有题目和草稿和提交记录？",L"” and all its problems, drafts and submissions?"},
        {L"」及其草稿和提交记录？",L"” and its drafts and submissions?"},
        {L"删除题集",L"Delete Collection"},
        {L"删除题目",L"Delete Problem"},
        {L"浅蓝",L"Blue"},
        {L"浅绿",L"Green"},
        {L"灰白",L"Gray"},
        {L"暗黑",L"Dark"},
        {L"蓝黑",L"Midnight"},
        {L"编译器与解释器",L"Compilers and Interpreters"},
        {L"编辑器字号",L"Editor font"},
        {L"笔记字号",L"Notebook font"},
        {L"将格式声明文件添加至桌面",L"Copy FORMAT.md to Desktop"},
        {L"添加",L"Copy"},
        {L"使用指南",L"User Guide"},
        {L"主页显示题目难度值",L"Show difficulty on home page"},
        {L"关闭主页题目难度显示",L"Hide difficulty on home page"},
        {L"开启主页题目难度显示",L"Enable home-page difficulty"},
        {L"主题色",L"Theme"},
        {L"自定义",L"Browse"},
        {L"恢复自带版本",L"Use bundled"},
        {L"手动指定",L"Custom path"},
        {L"未找到程序",L"Tool not found"},
        {L"选择 Python 解释器",L"Select Python Interpreter"},
        {L"选择编译器",L"Select Compiler"},
        {L"找不到 FORMAT.md",L"FORMAT.md not found"},
        {L"找不到桌面目录",L"Desktop folder not found"},
        {L"无法使用桌面上的同名路径",L"Desktop path unavailable"},
        {L"FORMAT.md 已在桌面",L"FORMAT.md is already on the Desktop"},
        {L"桌面已有 FORMAT.md，是否替换？",L"Replace the existing FORMAT.md on the Desktop?"},
        {L"要将 FORMAT.md 复制到桌面吗？",L"Copy FORMAT.md to the Desktop?"},
        {L"将 FORMAT.md 添加至桌面",L"Copy FORMAT.md to Desktop"},
        {L"替换",L"Replace"},
        {L"确定",L"OK"},
        {L"FORMAT.md 已添加到桌面",L"Copied to Desktop"},
        {L"桌面已有 FORMAT.md，请重试",L"FORMAT.md already exists. Try again."},
        {L"无法将 FORMAT.md 复制到桌面",L"Unable to copy FORMAT.md"},
        {L"‹\u2009返回",L"‹ Back"},
        {L"我的题库",L"My Library"},
        {L"新建题集",L"New Set"},
        {L"导入题目",L"Import"},
        {L"设置",L"Settings"},
        {L"提交记录",L"History"},
        {L"调整输出区高度",L"Resize output panel"},
        {L"收起编辑器",L"Hide editor"},
        {L"展开编辑器",L"Show editor"},
        {L"样例测试",L"Samples"},
        {L"正式提交",L"Submit"},
        {L"撤销",L"Undo"},
        {L"重做",L"Redo"},
        {L"评测正在运行，请等本次评测结束。",L"Judging is in progress. Wait for it to finish."},
        {L"比较预期输出",L"Check expected output"},
        {L"取消",L"Cancel"},
        {L"关闭",L"Close"},
        {L"删除",L"Delete"},
        {L"运行",L"Run"},
        {L"导入失败",L"Import Failed"},
        {L"请一次拖入一个题目文件",L"Drop one problem file at a time"},
        {L"无法打开文件浏览器",L"Unable to open the file picker"},
        {L"将题目文件拖到这里",L"Drop a problem file here"},
        {L"浏览文件",L"Browse"},
        {L"进度",L"Progress"},
    };
    for (const auto& entry:translations)
        if (lstrcmpW(text,entry.chinese)==0 || lstrcmpW(text,entry.english)==0)
            return uiEnglish ? entry.english : entry.chinese;
    return text;
}

std::map<std::tuple<UINT, FontRole, int>, HFONT> fonts;
void drawTriangle(HDC dc,float cx,float cy,int halfBase,TriangleDirection direction,COLORREF color,bool equilateral) {
    float radius=halfBase*1.2f;
    // Height = half the base / tan(apex angle / 2).
    float height=radius*(equilateral ? 1.73205081f : 0.70020754f);
    float dx=(direction==TriangleDirection::Right)-(direction==TriangleDirection::Left);
    float dy=(direction==TriangleDirection::Down)-(direction==TriangleDirection::Up);
    auto point=[&](float along,float across) {
        return Gdiplus::PointF(cx+dx*along-dy*across,cy+dy*along+dx*across);
    };
    const float offset=equilateral ? height/6 : 0;
    Gdiplus::PointF vertices[]={point(height/2+offset,0),point(-height/2+offset,radius),point(-height/2+offset,-radius)};
    Gdiplus::Graphics graphics(dc);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::SolidBrush brush(paintColor(color));
    graphics.FillPolygon(&brush,vertices,3);
}

void releaseFonts() {
    for (auto& entry : fonts) DeleteObject(entry.second);
    fonts.clear();
}
int pixels(int units, UINT dpi) { return MulDiv(units, dpi, 96); }
HFONT fontAt(UINT dpi, FontRole role, int points) {
    auto& font = fonts[{dpi, role, points}];
    if (!font) {
        int size = role==FontRole::Difficulty ? 14 : role==FontRole::RecycleDate ? 15 : role == FontRole::Verdict ? 25 : role == FontRole::Masthead ? 54 :
                   role == FontRole::Heading ? 24 : role == FontRole::LibraryHeading ? 22 : role == FontRole::LibraryTab ? 18 :
                   (role == FontRole::CollectionTitle || role == FontRole::ProblemNote) ? 16 : role == FontRole::GuideText ? GuideFontPixels : 17;
        int height = role==FontRole::Code ? MulDiv(points,dpi,72) : pixels(size,dpi);
        int weight=(role==FontRole::Verdict || role==FontRole::ProblemTitle || role==FontRole::Difficulty || role==FontRole::RecycleDate) ? FW_BOLD :
                   (role==FontRole::Heading || role==FontRole::LibraryHeading || role==FontRole::LibraryTab || role==FontRole::Masthead) ? FW_SEMIBOLD : FW_NORMAL;
        const wchar_t* face=role==FontRole::Masthead ? L"Bahnschrift" : role==FontRole::Code ? L"Consolas" : L"Microsoft YaHei UI";
        font = CreateFontW(-height, 0, 0, 0, weight,
            FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,face);
    }
    return font;
}
void setFont(HWND hwnd, FontRole role) {
    auto font=fontAt(GetDpiForWindow(hwnd),role);
    if ((HFONT)SendMessageW(hwnd,WM_GETFONT,0,0)!=font)
        SendMessageW(hwnd,WM_SETFONT,(WPARAM)font,TRUE);
}
void suggestedBounds(HWND hwnd, LPARAM lp) {
    auto& r = *reinterpret_cast<const RECT*>(lp);
    SetWindowPos(hwnd, nullptr, r.left, r.top, r.right-r.left, r.bottom-r.top, SWP_NOZORDER | SWP_NOACTIVATE);
}
HBRUSH backgroundBrush, paperBrush, libraryPanelBrush;
HINSTANCE instance;

static constexpr Palette palettes[ThemeCount]={
    { RGB(242,247,253), RGB(249,251,254), RGB(255,255,255),
      RGB(28,43,65), RGB(31,61,91), RGB(118,124,132), RGB(72,111,151),
      RGB(232,242,252), RGB(246,250,254), RGB(218,230,241), RGB(239,246,252), RGB(211,225,238),
      RGB(218,234,249), RGB(205,227,249), RGB(41,103,164), RGB(255,255,255) },
    { RGB(242,249,246), RGB(249,252,250), RGB(255,255,255),
      RGB(31,52,43), RGB(31,66,53), RGB(112,126,120), RGB(65,111,92),
      RGB(232,245,237), RGB(246,251,248), RGB(218,234,224), RGB(239,248,242), RGB(210,230,220),
      RGB(218,240,227), RGB(205,235,219), RGB(38,107,76), RGB(255,255,255) },
    { RGB(239,240,242), RGB(247,248,249), RGB(255,255,255),
      RGB(52,53,56), RGB(52,53,56), RGB(104,109,117), RGB(85,93,106),
      RGB(226,229,233), RGB(241,243,245), RGB(211,215,221), RGB(234,237,240), RGB(210,215,221),
      RGB(224,226,230), RGB(207,212,219), RGB(68,76,91), RGB(255,255,255) },
    { RGB(28,29,33), RGB(34,36,40), RGB(41,43,48),
      RGB(233,236,241), RGB(242,245,249), RGB(172,178,187), RGB(179,200,225),
      RGB(43,47,55), RGB(32,34,39), RGB(68,74,83), RGB(34,37,43), RGB(74,81,94),
      RGB(58,63,73), RGB(65,78,96), RGB(54,94,150), RGB(242,245,249) },
    { RGB(25,30,39), RGB(31,37,47), RGB(37,44,55),
      RGB(230,236,244), RGB(240,245,251), RGB(166,178,193), RGB(167,201,239),
      RGB(36,48,66), RGB(29,35,45), RGB(61,75,93), RGB(30,38,50), RGB(64,80,102),
      RGB(51,64,83), RGB(55,79,109), RGB(119,175,238), RGB(18,27,41) }
};
static Theme currentTheme=Theme::Blue;
const Palette& palette() { return palettes[static_cast<int>(currentTheme)]; }
COLORREF pageCardColor() { return blend(palette().background,palette().panel,65); }
Theme activeTheme() { return currentTheme; }
void setUiTheme(Theme theme) {
    currentTheme=theme;
    DeleteObject(backgroundBrush);
    DeleteObject(paperBrush);
    DeleteObject(libraryPanelBrush);
    backgroundBrush=CreateSolidBrush(palette().background);
    paperBrush=CreateSolidBrush(palette().paper);
    libraryPanelBrush=CreateSolidBrush(palette().panel);
}
COLORREF blend(COLORREF base,COLORREF other,int percent) {
    auto part=[&](int a,int b) { return (a*(100-percent)+b*percent)/100; };
    return RGB(part(GetRValue(base),GetRValue(other)),part(GetGValue(base),GetGValue(other)),part(GetBValue(base),GetBValue(other)));
}

void applyTitleBar(HWND window) {
    HIGHCONTRASTW contrast{sizeof(HIGHCONTRASTW), 0, nullptr};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
        (contrast.dwFlags & HCF_HIGHCONTRASTON)) return;
    BOOL dark=isDarkTheme();
    DwmSetWindowAttribute(window,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    DwmSetWindowAttribute(window, DWMWA_CAPTION_COLOR, &palette().background, sizeof(palette().background));
    DwmSetWindowAttribute(window, DWMWA_TEXT_COLOR, &palette().ink, sizeof(palette().ink));
}

LRESULT CALLBACK buttonInteraction(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    // Owner-drawn buttons report a double-click instead of the second click.
    if (msg==WM_LBUTTONDBLCLK) msg=WM_LBUTTONDOWN;
    if (msg==WM_TIMER && wp==1 && GetDlgCtrlID(hwnd)==DifficultyToggle) {
        auto frames=reinterpret_cast<UINT_PTR>(GetPropW(hwnd,L"LJSwitchFrames"));
        if (frames>1) SetPropW(hwnd,L"LJSwitchFrames",reinterpret_cast<HANDLE>(frames-1));
        else {
            RemovePropW(hwnd,L"LJSwitchFrames");
            KillTimer(hwnd,1);
        }
        InvalidateRect(hwnd,nullptr,FALSE);
        return 0;
    }
    if (msg==WM_NCDESTROY && GetDlgCtrlID(hwnd)==DifficultyToggle)
        RemovePropW(hwnd,L"LJSwitchFrames");
    if (msg==WM_ERASEBKGND) return 1; // The owner draws the whole button.
    if (msg==WM_SETCURSOR && LOWORD(lp)==HTCLIENT && GetDlgCtrlID(hwnd)==ProblemStar) {
        SetCursor(LoadCursorW(nullptr,IDC_HAND));
        return TRUE;
    }
    const int id=GetDlgCtrlID(hwnd);
    const bool hasHint=id==Settings || id==LibraryTools || id==EditList || id==RecycleBin || id==AllNotebooks ||
                       id==SaveVersion || id==ProblemNotebook || id==NotebookRemark || id==Stopwatch ||
                       id==CreateCollection || id==CancelCollection || id==ImportCollection;
    auto hint=[&](bool visible) {
        if (hasHint) SendMessageW(GetParent(hwnd),ToolsHover,reinterpret_cast<WPARAM>(hwnd),visible);
    };
    const bool previous=GetPropW(hwnd,L"LJHover")!=nullptr;
    if (msg==WM_SETTEXT && previous && hasHint) {
        const auto result=DefSubclassProc(hwnd,msg,wp,lp);
        hint(true);
        return result;
    }
    const bool moving=msg==WM_WINDOWPOSCHANGED && previous &&
        ((reinterpret_cast<const WINDOWPOS*>(lp)->flags&(SWP_NOMOVE|SWP_NOSIZE))!=(SWP_NOMOVE|SWP_NOSIZE));
    const bool clear=msg==WM_MOUSELEAVE || msg==WM_CANCELMODE || msg==WM_NCDESTROY ||
                     (!wp && (msg==WM_ENABLE || msg==WM_SHOWWINDOW));
    if (msg==WM_MOUSEMOVE || moving || clear) {
        POINT pointer{};
        const bool hot=!clear && IsWindowVisible(hwnd) && IsWindowEnabled(hwnd) &&
                       GetCursorPos(&pointer) && WindowFromPoint(pointer)==hwnd;
        if (hot!=previous) {
            if (hot) {
                SetPropW(hwnd,L"LJHover",(HANDLE)1);
                TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
                TrackMouseEvent(&tracking);
            } else RemovePropW(hwnd,L"LJHover");
            if (msg!=WM_NCDESTROY) InvalidateRect(hwnd,nullptr,FALSE);
            hint(hot);
        } else if (hot && moving) hint(true);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}
static LRESULT CALLBACK outputSplitter(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR) {
    if (msg==WM_GETDLGCODE) return DefSubclassProc(hwnd,msg,wp,lp)|DLGC_WANTARROWS;
    if (msg==WM_KEYDOWN && (wp==VK_UP || wp==VK_DOWN)) {
        RECT area{};
        GetClientRect(hwnd,&area);
        int delta=pixels(12,GetDpiForWindow(hwnd));
        POINT divider{0,area.bottom+(wp==VK_UP ? -delta : delta)};
        MapWindowPoints(hwnd,GetParent(hwnd),&divider,1);
        SendMessageW(GetParent(hwnd),ResizeOutput,0,divider.y);
        return 0;
    }
    if (msg==WM_SETCURSOR && LOWORD(lp)==HTCLIENT) {
        SetCursor(LoadCursorW(nullptr,IDC_SIZENS));
        return TRUE;
    }
    if (msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK) {
        RECT area{};
        GetClientRect(hwnd,&area);
        SetFocus(hwnd);
        SetPropW(hwnd,L"LJSplitInset",(HANDLE)(INT_PTR)(area.bottom-GET_Y_LPARAM(lp)));
        SetCapture(hwnd);
        if (GetCapture()==hwnd) SendMessageW(GetParent(hwnd),OutputDragState,TRUE,0);
        return 0;
    }
    int inset=(int)(INT_PTR)GetPropW(hwnd,L"LJSplitInset");
    if (msg==WM_MOUSEMOVE && inset && GetCapture()==hwnd) {
        int y=GET_Y_LPARAM(lp);
        POINT divider{0,y+inset};
        MapWindowPoints(hwnd,GetParent(hwnd),&divider,1);
        SendMessageW(GetParent(hwnd),ResizeOutput,0,divider.y);
        return 0;
    }
    if (msg==WM_LBUTTONUP && inset) {
        ReleaseCapture();
        return 0;
    }
    if (msg==WM_CAPTURECHANGED || msg==WM_NCDESTROY) {
        if (RemovePropW(hwnd,L"LJSplitInset") && msg==WM_CAPTURECHANGED)
            SendMessageW(GetParent(hwnd),OutputDragState,FALSE,0);
    }
    return DefSubclassProc(hwnd,msg,wp,lp);
}
static LRESULT CALLBACK outputTextProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR) {
    if (msg==WM_ERASEBKGND) return 1;
    if (msg==WM_PAINT && !wp) {
        paintBufferedClient(hwnd,[&](HDC dc) {
            RECT area{};
            GetClientRect(hwnd,&area);
            FillRect(dc,&area,GetDlgCtrlID(hwnd)==OutputText ? paperBrush : backgroundBrush);
            DefSubclassProc(hwnd,WM_PRINTCLIENT,(WPARAM)dc,PRF_CLIENT|PRF_ERASEBKGND);
        });
        return 0;
    }
    return DefSubclassProc(hwnd,msg,wp,lp);
}

HWND control(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int id, DWORD ex) {
    if (lstrcmpW(cls, L"BUTTON") == 0 && (style & BS_TYPEMASK) != BS_AUTOCHECKBOX) style = (style & ~BS_TYPEMASK) | BS_OWNERDRAW;
    HWND hwnd = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | style, 0, 0, 0, 0, parent,
                                reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
    if (!hwnd) throw std::runtime_error("Cannot create window control");
    if (lstrcmpW(cls, L"BUTTON") == 0 && (style & BS_TYPEMASK) == BS_OWNERDRAW)
        SetWindowSubclass(hwnd, buttonInteraction, 1, 0);
    if (id==OutputSplitter) SetWindowSubclass(hwnd,outputSplitter,2,0);
    if (id==OutputText || id==VerdictTitle) SetWindowSubclass(hwnd,outputTextProc,1,0);
    setFont(hwnd, FontRole::Normal);
    return hwnd;
}
LRESULT CALLBACK textInsets(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    auto reply = DefSubclassProc(hwnd,msg,wp,lp);
    if (msg == WM_SIZE) {
        RECT r{};
        GetClientRect(hwnd,&r);
        int inset = pixels(10,GetDpiForWindow(hwnd));
        if (r.right > inset*2 && r.bottom > inset*2) {
            InflateRect(&r,-inset,-inset);
            SendMessageW(hwnd,EM_SETRECT,0,(LPARAM)&r);
            InvalidateRect(hwnd,nullptr,TRUE);
        }
    }
    return reply;
}
static int wheelSteps(HWND hwnd,SUBCLASSPROC subclass,UINT_PTR id,DWORD_PTR remainder,WPARAM wp) {
    int delta=(int)(INT_PTR)remainder+GET_WHEEL_DELTA_WPARAM(wp);
    SetWindowSubclass(hwnd,subclass,id,(DWORD_PTR)(INT_PTR)(delta%WHEEL_DELTA));
    return delta/WHEEL_DELTA;
}
static LRESULT CALLBACK documentScroll(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                      UINT_PTR id, DWORD_PTR data) {
    if (msg==WM_SIZE) {
        auto result=DefSubclassProc(hwnd,msg,wp,lp);
        InvalidateRect(hwnd,nullptr,TRUE);
        return result;
    }
    if (msg!=WM_MOUSEWHEEL) return DefSubclassProc(hwnd,msg,wp,lp);
    int steps=wheelSteps(hwnd,documentScroll,id,data,wp);
    if (steps) SendMessageW(hwnd,EM_LINESCROLL,0,-steps);
    return 0;
}
HWND edit(HWND parent, int id, bool readOnly) {
    const bool horizontal=id==Editor || id==NotebookText;
    HWND hwnd = control(parent, MSFTEDIT_CLASS, L"", WS_TABSTOP | WS_VSCROLL | ES_MULTILINE |
                        ES_AUTOVSCROLL | ES_NOHIDESEL | (horizontal ? WS_HSCROLL | ES_AUTOHSCROLL : 0) | (readOnly ? ES_READONLY : ES_WANTRETURN), id);
    SendMessageW(hwnd, EM_EXLIMITTEXT, 0, 8 * 1024 * 1024);
    SendMessageW(hwnd, EM_SETBKGNDCOLOR, 0, palette().paper);
    CHARFORMATW text{};
    text.cbSize=sizeof(text);
    text.dwMask=CFM_COLOR;
    text.crTextColor=palette().ink;
    SendMessageW(hwnd,EM_SETCHARFORMAT,SCF_DEFAULT,(LPARAM)&text);
    // Documents use the full native scrollable area. Their containers provide the padding.
    if (id==Statement || id==UsageGuideText || id==NotebookText) SetWindowSubclass(hwnd,documentScroll,1,0);
    else if (id!=Editor) SetWindowSubclass(hwnd,textInsets,1,0);
    if (id==Statement) decorateStatement(hwnd);
    return hwnd;
}
std::wstring getText(HWND hwnd) {
    int n = GetWindowTextLengthW(hwnd);
    std::wstring value(n + 1, 0);
    value.resize(GetWindowTextW(hwnd, value.data(), n + 1));
    return value;
}
void put(HWND hwnd, const std::wstring& value) { SetWindowTextW(hwnd, value.c_str()); }
void place(HWND hwnd,int x,int y,int w,int h,UINT flags) {
    UINT dpi=GetDpiForWindow(hwnd);
    x=pixels(x,dpi); y=pixels(y,dpi); w=pixels(std::max(w,0),dpi); h=pixels(std::max(h,0),dpi);
    RECT previous{};
    GetWindowRect(hwnd,&previous);
    MapWindowPoints(nullptr,GetParent(hwnd),(POINT*)&previous,2);
    if (previous.left==x && previous.top==y && previous.right==x+w && previous.bottom==y+h) return;
    SetWindowPos(hwnd,nullptr,x,y,w,h,
                 SWP_NOZORDER|SWP_NOACTIVATE|flags);
}
void show(HWND hwnd, bool visible) {
    if (visible!=bool(GetWindowLongPtrW(hwnd,GWL_STYLE)&WS_VISIBLE))
        ShowWindow(hwnd,visible ? SW_SHOW : SW_HIDE);
}
void drawBuffered(HDC target,const RECT& bounds,const std::function<void(HDC)>& draw) {
    int width=bounds.right-bounds.left,height=bounds.bottom-bounds.top;
    if (width<=0 || height<=0) return;
    HDC buffer=CreateCompatibleDC(target);
    HBITMAP bitmap=buffer ? CreateCompatibleBitmap(target,width,height) : nullptr;
    if (bitmap) {
        auto previous=SelectObject(buffer,bitmap);
        SetWindowOrgEx(buffer,bounds.left,bounds.top,nullptr);
        draw(buffer);
        BitBlt(target,bounds.left,bounds.top,width,height,buffer,bounds.left,bounds.top,SRCCOPY);
        SelectObject(buffer,previous);
        DeleteObject(bitmap);
    } else draw(target);
    if (buffer) DeleteDC(buffer);
}
void paintBufferedClient(HWND hwnd,const std::function<void(HDC)>& draw,bool dirtyOnly) {
    PAINTSTRUCT paint{};
    HDC dc=BeginPaint(hwnd,&paint);
    if (!IsRectEmpty(&paint.rcPaint)) {
        RECT bounds=paint.rcPaint;
        if (!dirtyOnly) GetClientRect(hwnd,&bounds);
        drawBuffered(dc,bounds,draw);
    }
    EndPaint(hwnd,&paint);
}

Gdiplus::Color paintColor(COLORREF c) {
    return Gdiplus::Color(255,GetRValue(c),GetGValue(c),GetBValue(c));
}
void paintCurve(HDC dc,Gdiplus::GraphicsPath& path) {
    Gdiplus::Graphics graphics(dc);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    HGDIOBJ brush=GetCurrentObject(dc,OBJ_BRUSH);
    LOGBRUSH fill{};
    GetObjectW(brush,sizeof(fill),&fill);
    Gdiplus::SolidBrush color(paintColor(brush==GetStockObject(DC_BRUSH)?GetDCBrushColor(dc):fill.lbColor));
    graphics.FillPath(&color,&path);
    LOGPEN outline{};
    GetObjectW(GetCurrentObject(dc,OBJ_PEN),sizeof(outline),&outline);
    if (outline.lopnStyle!=PS_NULL) {
        Gdiplus::Pen pen(paintColor(outline.lopnColor),(float)std::max(1L,outline.lopnWidth.x));
        graphics.DrawPath(&pen,&path);
    }
}
bool roundRectPath(Gdiplus::GraphicsPath& path,int l,int t,int r,int b,int diameter) {
    float x=l+0.5f,y=t+0.5f,w=(float)(r-l-1),h=(float)(b-t-1);
    float d=std::min({(float)diameter,w,h});
    if (d<=0) return false;
    path.AddArc(x,y,d,d,180,90);
    path.AddArc(x+w-d,y,d,d,270,90);
    path.AddArc(x+w-d,y+h-d,d,d,0,90);
    path.AddArc(x,y+h-d,d,d,90,90);
    path.CloseFigure();
    return true;
}
void drawRoundRect(HDC dc,int l,int t,int r,int b,int diameter,int) {
    Gdiplus::GraphicsPath path;
    if (roundRectPath(path,l,t,r,b,diameter)) paintCurve(dc,path);
}
void drawTabbedPanel(HDC dc,const RECT& panel,int tabTop,int tabRight,UINT dpi) {
    float left=(float)panel.left, top=(float)panel.top;
    float right=(float)panel.right, bottom=(float)panel.bottom;
    float cap=(float)pixels(20,dpi), corner=(float)pixels(28,dpi), join=(float)pixels(15,dpi);
    float edge=(float)tabRight;
    Gdiplus::GraphicsPath path;
    path.AddArc(left,(float)tabTop,cap,cap,180,90);
    path.AddArc(edge-cap,(float)tabTop,cap,cap,270,90);
    path.AddBezier(edge,top-join,edge,top-join*.45f,edge+join*.45f,top,edge+join,top);
    path.AddArc(right-corner,top,corner,corner,270,90);
    path.AddArc(right-corner,bottom-corner,corner,corner,0,90);
    path.AddArc(left,bottom-corner,corner,corner,90,90);
    path.CloseFigure();
    paintCurve(dc,path);
}
void drawOval(HDC dc,int l,int t,int r,int b) {
    Gdiplus::GraphicsPath path;
    path.AddEllipse(l+0.5f,t+0.5f,(float)(r-l-1),(float)(b-t-1));
    paintCurve(dc,path);
}

} // namespace ljui
