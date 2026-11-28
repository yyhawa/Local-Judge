#include "app.hpp"
#include "ui_dialogs.hpp"
#include "ui_internal.hpp"
#include <windowsx.h>
#include <commctrl.h>
#include <richedit.h>
#include <gdiplus.h>
#include <algorithm>

namespace lj {

static constexpr int FirstLanguageChoice=400;

App::~App() { if (worker.joinable()) worker.join(); }

static LRESULT CALLBACK toolsHintProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR) {
    if (msg==WM_NCHITTEST) return HTTRANSPARENT;
    return DefSubclassProc(hwnd,msg,wp,lp);
}

void App::create(HWND hwnd) {
    window = hwnd;
    restoreTheme();
    auto locale=db.sql("SELECT value FROM settings WHERE key='ui_language'");
    setEnglishUi(!locale.empty() && locale[0][0]=="en");
    lastResult=uiText(L"运行结果将显示在这里");
    auto label = [&](const wchar_t* text) { return control(hwnd, L"STATIC", text, SS_LEFTNOWORDWRAP); };
    auto button = [&](const wchar_t* text, int id) { return control(hwnd, L"BUTTON", text, WS_TABSTOP, id); };
    DWORD listStyle = WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS;
    back = button(uiText(L"‹\u2009返回"), Back);
    taskStar=button(uiText(L"添加星标"),ProblemStar);
    taskDifficulty=control(hwnd,L"STATIC",L"",SS_OWNERDRAW|SS_NOTIFY,TaskDifficulty);
    SetWindowSubclass(taskDifficulty,difficultyHoverProc,1,0);
    brand = label(L"Local Judge");
    setsLabel=control(hwnd,L"STATIC",uiText(L"我的题库"),SS_LEFTNOWORDWRAP|SS_CENTERIMAGE|SS_NOPREFIX|SS_ENDELLIPSIS);
    problemsLabel=control(hwnd,L"STATIC",uiText(L"题目"),SS_OWNERDRAW,ProblemsLabel);
    sets = control(hwnd, L"LISTBOX", L"", listStyle, Sets);
    problems = control(hwnd, L"LISTBOX", L"", listStyle, Problems);
    for (auto list : {sets,problems}) SetWindowSubclass(list,listActions,1,0);
    editList = button(uiText(L"编辑"), EditList);
    allNotebooks=button(englishUi() ? L"All notebooks" : L"所有笔记",AllNotebooks);
    createNotebookPage(listStyle);
    toolsButton=button(englishUi() ? L"Tools" : L"工具",LibraryTools);
    recycleButton=button(englishUi() ? L"Recycle Bin" : L"回收站",RecycleBin);
    toolsCapsule=control(hwnd,L"BUTTON",L"",WS_DISABLED,ToolsCapsule);
    recycleList=control(hwnd,L"LISTBOX",L"",listStyle,RecycleList);
    SetWindowSubclass(recycleList,listActions,1,0);
    themeScrollBars(recycleList);
    recycleRestore=button(L"",RecycleRestore);
    recycleDelete=button(L"",RecycleDelete);
    recycleSelect=button(L"",RecycleSelect);
    recycleEmpty=control(hwnd,L"STATIC",L"",SS_CENTER|SS_CENTERIMAGE,905);
    SetWindowPos(toolsCapsule,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    add = button(uiText(L"新建题集"), AddSet);
    collectionActions=button(uiText(L"关闭"),AddCollectionCapsule);
    createCollection=button(englishUi() ? L"Create" : L"自建",CreateCollection);
    cancelCollection=button(uiText(L"取消"),CancelCollection);
    importCollectionButton=button(englishUi() ? L"Import" : L"导入",ImportCollection);
    SetWindowPos(collectionActions,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    import = button(uiText(L"导入题目"), Import);
    settings = button(uiText(L"设置"), Settings);
    toolsTooltip=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|WS_EX_LAYERED,
                                L"STATIC",L"",WS_POPUP,0,0,0,0,hwnd,nullptr,instance,nullptr);
    if (toolsTooltip && !SetWindowSubclass(toolsTooltip,toolsHintProc,1,0)) {
        DestroyWindow(toolsTooltip);
        toolsTooltip=nullptr;
    }
    auto difficulty=db.sql("SELECT value FROM settings WHERE key='show_difficulty'");
    showDifficulty=difficulty.empty() || difficulty[0][0]!="0";
    if (!showDifficulty) SetPropW(problems,L"LJHideDifficulty",(HANDLE)1);
    createSettingsControls();
    notebook=button(englishUi() ? L"Notebook" : L"笔记",ProblemNotebook);
    history = button(uiText(L"提交记录"), History);
    collectionTimerToggle=button(L"",CollectionTimerToggle);
    stopwatch=button(englishUi() ? L"Timer" : L"计时",Stopwatch);
    stopwatchPause=button(englishUi() ? L"Pause timer" : L"暂停计时",StopwatchPause);
    stopwatchStop=button(englishUi() ? L"Stop timer" : L"结束计时",StopwatchStop);
    stopwatchCapsule=control(hwnd,L"BUTTON",L"",WS_DISABLED,StopwatchCapsule);
    SetWindowPos(stopwatchCapsule,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    title = control(hwnd,L"STATIC",uiText(L"题库"),SS_LEFTNOWORDWRAP | SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS);
    statement = edit(hwnd, Statement, true);
    editor = edit(hwnd, Editor, false);
    SendMessageW(editor,EM_SETLANGOPTIONS,0,SendMessageW(editor,EM_GETLANGOPTIONS,0,0) & ~IMF_AUTOFONT);
    gutter = control(hwnd,L"STATIC",L"",0);
    SetPropW(editor,L"LJFolding",(HANDLE)&folding);
    SetWindowSubclass(gutter,editor_ui::gutterProc,1,(DWORD_PTR)editor);
    SetWindowSubclass(editor,editor_ui::editorProc,1,(DWORD_PTR)gutter);
    SendMessageW(editor,EM_SETTARGETDEVICE,0,1);
    SendMessageW(editor,EM_SETUNDOLIMIT,200,0);
    SendMessageW(editor, EM_SETEVENTMASK, 0, ENM_CHANGE | ENM_SCROLL | ENM_SELCHANGE);
    outputSurface=control(hwnd,L"STATIC",L"",SS_OWNERDRAW,OutputSurface);
    result = control(hwnd,L"EDIT",L"",WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,OutputText);
    SendMessageW(result,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(pixels(10,GetDpiForWindow(hwnd)),pixels(10,GetDpiForWindow(hwnd))));
    outputSplitter=button(uiText(L"调整输出区高度"),OutputSplitter);
    verdictTitle=control(hwnd,L"STATIC",L"",SS_LEFTNOWORDWRAP,VerdictTitle);
    setFont(verdictTitle,FontRole::Verdict);
    for (auto overlay : {outputSurface,result,verdictTitle,outputSplitter})
        SetWindowPos(overlay,HWND_TOP,0,0,0,0,SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE);
    for (HWND view : {sets,problems,statement,editor,result}) themeScrollBars(view);
    setFont(brand, FontRole::Heading);
    setFont(title, FontRole::Heading);
    setFont(editor, FontRole::Code);
    CHARFORMAT2W codeStyle{};
    codeStyle.cbSize=sizeof(codeStyle);
    codeStyle.dwMask=CFM_FACE|CFM_SIZE|CFM_SPACING;
    codeStyle.yHeight=240;
    codeStyle.bPitchAndFamily=FIXED_PITCH|FF_MODERN;
    wcscpy_s(codeStyle.szFaceName,L"Consolas");
    SendMessageW(editor,EM_SETCHARFORMAT,SCF_DEFAULT,(LPARAM)&codeStyle);
    auto loadFontPoints=[&](const char* key,int& destination) {
        auto rows=db.sql("SELECT value FROM settings WHERE key="+literal(key));
        if (rows.empty()) return;
        const auto& points=rows[0][0];
        if (!points.empty() && points.size()<=2 && points.find_first_not_of("0123456789")==std::string::npos)
            destination=std::clamp(std::stoi(points),MinEditorPoints,MaxEditorPoints);
    };
    loadFontPoints("editor_font_points",editorPoints);
    loadFontPoints("notebook_font_points",notebookPoints);
    applyEditorFont(GetDpiForWindow(hwnd));
    refreshNotebookFontSetting();
    setFont(result, FontRole::Code);
    language = button(languages[languageIndex].label, LanguageBox);
    toggle = button(uiText(L"收起编辑器"), Toggle);
    custom = button(uiText(L"自定义运行"), Custom);
    samples = button(uiText(L"样例测试"), Samples);
    runMore = button(L"\u2026",RunMore);
    submit = button(uiText(L"正式提交"), Submit);
    undoEdit=button(uiText(L"撤销"),UndoEdit);
    redoEdit=button(uiText(L"重做"),RedoEdit);
    saveVersion=button(englishUi() ? L"Save as Version" : L"存为历史版本",SaveVersion);
    versions=button(englishUi() ? L"Versions" : L"历史版本",ShowVersions);
    refreshSets();
}

void App::enable() {
    for (auto ctrl : {back, sets, add, problems, settings, language}) EnableWindow(ctrl, !running);
    SendMessageW(editor,EM_SETREADONLY,running,0);
    SendMessageW(editor,EM_SETBKGNDCOLOR,0,palette().paper);
    EnableWindow(import, !running && !setId.empty());
    for (auto ctrl : {custom, samples, submit, runMore}) EnableWindow(ctrl, !running && problem.has_value());
    updateEditHistory();
}

void App::updateDpi(UINT dpi) {
    for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (child==notebookField) continue;
        FontRole role = child == verdictTitle ? FontRole::Verdict : child == brand || child == title ? FontRole::Heading :
                        child == editor || child == result ? FontRole::Code : FontRole::Normal;
        SendMessageW(child, WM_SETFONT, (WPARAM)fontAt(dpi, role), TRUE);
    }
    SendMessageW(sets,LB_SETITEMHEIGHT,0,pixels(64,dpi));
    SendMessageW(problems,LB_SETITEMHEIGHT,0,pixels(54,dpi));
    SendMessageW(notebookSets,LB_SETITEMHEIGHT,0,pixels(NotebookRowHeight,dpi));
    SendMessageW(notebookProblems,LB_SETITEMHEIGHT,0,pixels(NotebookRowHeight,dpi));
    applyEditorFont(dpi);
}

void App::paintBackground(HDC dc,const RECT& dirty) const {
    int saved=SaveDC(dc);
    if (!hintText.empty()) ExcludeClipRect(dc,hintBounds.left,hintBounds.top,hintBounds.right,hintBounds.bottom);
    FillRect(dc,&dirty,backgroundBrush);
    RestoreDC(dc,saved);
}

void App::paintPage(HDC dc) {
    RECT area{};
    GetClientRect(window,&area);
    paintBackground(dc,area);
    paintMasthead(dc);
    paintTaskHeader(dc);
    paintLibraryDetails(dc);
    paintPageCard(dc);
    paintSettings(dc);
    paintRecyclePanel(dc);
    paintNotebookPage(dc);
    paintHint(dc);
}

void App::layout() {
    if (!statement) return;
    RECT area{};
    GetClientRect(window, &area);
    UINT dpi = GetDpiForWindow(window);
    const int w = MulDiv(area.right,96,dpi), h = MulDiv(area.bottom,96,dpi);
    const bool task = problem.has_value();
    const bool library = !settingsVisible && !recycleVisible && !notebookPage && !problem;
    const bool ide = task && editorVisible;
    const int margin=task || notebookPage ? 28 : (settingsVisible || recycleVisible) ? SidePageMargin : std::max(32,(w-900)/2);
    const int width = w - 2 * margin;
    layoutLibrary(w,h,library);
    layoutNotebookPage(w,h);
    if (task) layoutTaskStar(dpi,area);
    show(taskStar,task);
    show(taskDifficulty,task);
    show(back, !library);
    hintText.clear();
    layoutSettings(w,margin,width);
    show(history, task);
    show(notebook,task);
    show(toggle,task);
    show(statement, task);
    if (!ide) {
        for (auto ctrl : {gutter,editor,outputSplitter,outputSurface,verdictTitle}) show(ctrl,false);
        show(result,false);
    }
    for (auto ctrl : {undoEdit,redoEdit,saveVersion,versions,language,submit}) show(ctrl,ide);
    if (!ide) for (auto ctrl : {custom,samples,runMore}) show(ctrl,false);
    show(brand,!library && !task && !settingsVisible && !recycleVisible && !notebookPage);
    place(brand, margin, 20, 190, 36);
    constexpr int sidePageTitleTop=27;
    const int headerTop=task ? 13 : (settingsVisible || recycleVisible || notebookPage) ? sidePageTitleTop : 73;
    const int headerHeight=task ? 28 : 34;
    const bool onPageCard=settingsVisible || recycleVisible;
    if (onPageCard) SetPropW(back,L"LJPageCard",(HANDLE)1);
    else RemovePropW(back,L"LJPageCard");
    for (auto child : {title,usageGuide,recycleSelect,recycleRestore,recycleDelete})
        SetPropW(child,L"LJPageCard",(HANDLE)1);
    pageCard=onPageCard ? RECT{pixels(margin-16,dpi),pixels(headerTop-12,dpi),
                              pixels(w-margin+16,dpi),pixels(h-6,dpi)} : RECT{};
    place(back,margin,headerTop,task ? 62 : 80,headerHeight);
    constexpr int pageTitleInset=92;
    const int toolbarY=h-50;
    place(notebook,margin,toolbarY,34,34);
    place(history,margin+42,toolbarY,105,34);
    if (!library || setId.empty()) layoutStopwatch(margin+ProblemTimerOffset,toolbarY,task);
    show(title,!task && !library && !notebookPage);
    if (recycleVisible) {
        put(title,englishUi() ? L"Recycle Bin" : L"回收站");
        place(title,margin+pageTitleInset,headerTop,width-pageTitleInset,headerHeight);
        int panelTop=headerTop+52, panelBottom=h-62;
        recyclePanel={pixels(margin,dpi),pixels(panelTop,dpi),pixels(w-margin,dpi),pixels(panelBottom,dpi)};
        place(recycleSelect,w-margin-100,headerTop,100,34);
        place(recycleList,margin+12,panelTop+10,width-24,panelBottom-panelTop-20);
        place(recycleEmpty,margin+12,panelTop+10,width-24,panelBottom-panelTop-20);
        place(recycleRestore,w-margin-300,h-50,120,34);
        place(recycleDelete,w-margin-168,h-50,168,34);
    }
    bool hasDeleted=SendMessageW(recycleList,LB_GETCOUNT,0,0)>0;
    show(recycleList,recycleVisible && hasDeleted);
    show(recycleEmpty,recycleVisible && !hasDeleted);
    show(recycleSelect,recycleVisible && hasDeleted);
    show(recycleRestore,recycleVisible && hasDeleted && recycleSelecting);
    show(recycleDelete,recycleVisible && hasDeleted && recycleSelecting);
    if (settingsVisible) {
        put(title,uiText(L"设置"));
        place(title,margin+pageTitleInset,headerTop,width-pageTitleInset,headerHeight);
    }
    if (editorVisible) SetPropW(toggle,L"LJExpanded",(HANDLE)1);
    else RemovePropW(toggle,L"LJExpanded");
    put(toggle, editorVisible ? uiText(L"收起编辑器") : uiText(L"展开编辑器"));
    constexpr int workTop=WorkTop;
    if (ide) {
        int left=width*26/100, contentEnd=h-OutputBottomInset;
        place(statement,margin,workTop,left,contentEnd-workTop,SWP_NOCOPYBITS);
        place(toggle,margin+left,(workTop+contentEnd)/2-24,24,48);
        layoutProblemToolbar(margin,w-margin,toolbarY);
        layoutOutput(w,h,dpi);
    } else if (task) {
        place(statement,margin,workTop,width-24,toolbarY-workTop-14,SWP_NOCOPYBITS);
        place(toggle,margin+width-24,(workTop+toolbarY-14)/2-24,24,48);
    }
    InvalidateRect(window,nullptr,FALSE);

}

bool App::busy() const { return running; }

void App::showToolsHint(HWND button,bool visible,const RECT* rowAnchor,const wchar_t* rowLabel) {
    if (!toolsTooltip) return;
    if (!visible) {
        if (!button || GetPropW(toolsTooltip,L"LJHintAnchor")==button) {
            ShowWindow(toolsTooltip,SW_HIDE);
            auto anchor=reinterpret_cast<HWND>(RemovePropW(toolsTooltip,L"LJHintAnchor"));
            if (!button && anchor) {
                const bool wasHot=RemovePropW(anchor,L"LJHover")!=nullptr;
                const bool hadRow=RemovePropW(anchor,L"LJHoverRow")!=nullptr;
                if (wasHot || hadRow) InvalidateRect(anchor,nullptr,FALSE);
                RemovePropW(anchor,L"LJDifficultyHot");
            }
        }
        return;
    }
    RECT anchor{};
    if (rowAnchor) anchor=*rowAnchor;
    else if (!GetWindowRect(button,&anchor)) return;
    auto label=rowLabel ? std::wstring(rowLabel) :
               button==stopwatch ? std::wstring(englishUi() ? L"Timer" : problem ? L"计时" : L"题集计时") :
               getText(button);
    const UINT dpi=GetDpiForWindow(button);
    const bool reuse=toolsHintDpi==dpi && toolsHintTheme==activeTheme() && toolsHintLabel==label;
    int width=toolsHintSize.cx, height=toolsHintSize.cy;
    if (!reuse) {
        HDC dc=GetDC(button);
        if (!dc) return;
        auto font=SelectObject(dc,fontAt(dpi,FontRole::Difficulty));
        SIZE text{};
        GetTextExtentPoint32W(dc,label.c_str(),(int)label.size(),&text);
        SelectObject(dc,font);
        ReleaseDC(button,dc);
        width=text.cx+pixels(24,dpi);
        height=pixels(26,dpi);
    }
    MONITORINFO monitor{};
    monitor.cbSize=sizeof(monitor);
    if (!GetMonitorInfoW(MonitorFromWindow(button,MONITOR_DEFAULTTONEAREST),&monitor)) return;
    int x=std::max((int)monitor.rcWork.left,std::min((int)anchor.right-3-pixels(6,dpi),(int)monitor.rcWork.right-width));
    RECT toolsAnchor{};
    const int id=GetDlgCtrlID(button);
    const bool inLibraryTools=id==Settings || id==LibraryTools || id==EditList || id==RecycleBin || id==AllNotebooks;
    LONG anchorTop=!rowAnchor && inLibraryTools && GetWindowRect(toolsButton,&toolsAnchor) ? toolsAnchor.top : anchor.top;
    int y=std::max((int)monitor.rcWork.top,(int)anchorTop-height-pixels(1,dpi));
    if (reuse) {
        RECT current{};
        GetWindowRect(toolsTooltip,&current);
        if (!IsWindowVisible(toolsTooltip) || current.left!=x || current.top!=y)
            SetWindowPos(toolsTooltip,HWND_TOPMOST,x,y,0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
        SetPropW(toolsTooltip,L"LJHintAnchor",button);
        return;
    }
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=width;
    info.bmiHeader.biHeight=-height;
    info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;
    HDC surface=CreateCompatibleDC(nullptr);
    void* bits=nullptr;
    HBITMAP bitmap=surface ? CreateDIBSection(surface,&info,DIB_RGB_COLORS,&bits,nullptr,0) : nullptr;
    if (bitmap && bits) {
        {
            Gdiplus::Bitmap image(width,height,width*4,PixelFormat32bppPARGB,static_cast<BYTE*>(bits));
            Gdiplus::Graphics graphics(&image);
            graphics.Clear(Gdiplus::Color(0,0,0,0));
            graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
            Gdiplus::GraphicsPath shape;
            Gdiplus::SolidBrush background(paintColor(palette().selected));
            if (roundRectPath(shape,0,0,width,height,height)) graphics.FillPath(&background,&shape);
            Gdiplus::SolidBrush ink(paintColor(palette().heading));
            Gdiplus::Font font(L"Microsoft YaHei UI",(float)pixels(14,dpi),Gdiplus::FontStyleBold,Gdiplus::UnitPixel);
            Gdiplus::StringFormat format;
            format.SetAlignment(Gdiplus::StringAlignmentCenter);
            format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            Gdiplus::RectF area(0,0,(float)width,(float)height);
            graphics.DrawString(label.c_str(),(INT)label.size(),&font,area,&format,&ink);
        }
        auto oldBitmap=SelectObject(surface,bitmap);
        POINT position{x,y}, origin{};
        SIZE size{width,height};
        BLENDFUNCTION blendFunction{AC_SRC_OVER,0,179,AC_SRC_ALPHA};
        if (UpdateLayeredWindow(toolsTooltip,nullptr,&position,&size,surface,&origin,0,&blendFunction,ULW_ALPHA)) {
            toolsHintLabel=std::move(label);
            toolsHintSize=size;
            toolsHintDpi=dpi;
            toolsHintTheme=activeTheme();
            SetPropW(toolsTooltip,L"LJHintAnchor",button);
            if (!IsWindowVisible(toolsTooltip))
                SetWindowPos(toolsTooltip,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
        }
        SelectObject(surface,oldBitmap);
    }
    if (bitmap) DeleteObject(bitmap);
    if (surface) DeleteDC(surface);
}

void App::command(int id, int code) {
    if (id==Back && code==BN_CLICKED) finishPanelAnimation();
    if (notebookPage) {
        notebookCommand(id,code);
        return;
    }
    if (recycleVisible) {
        if (id==Back && code==BN_CLICKED) {
            recycleVisible=false;
            toolsExpanded=false;
            setRecycleSelecting(false);
            refreshSets(setId);
            SetFocus(toolsButton);
        } else if (id==RecycleSelect && code==BN_CLICKED) {
            setRecycleSelecting(!recycleSelecting);
            layout();
        }
        else if (code==BN_CLICKED && (id==RecycleRestore || id==RecycleDelete)) recycleAction(id==RecycleDelete);
        return;
    }
    if (code==BN_CLICKED && id==CollectionTimerToggle && !problem && !settingsVisible && !setId.empty()) {
        collectionTimerVisible=!collectionTimerVisible;
        if (collectionTimerVisible) collectionTimerOrder=++expansionOrder;
        if (collectionTimerVisible) SetPropW(collectionTimerToggle,L"LJExpanded",(HANDLE)1);
        else RemovePropW(collectionTimerToggle,L"LJExpanded");
        if (!collectionTimerVisible) {
            stopwatchExpanded=false;
            stopwatchControlsMotion={};
        }
        InvalidateRect(collectionTimerToggle,nullptr,FALSE);
        updateStopwatch();
        layout();
        return;
    }
    if (code==BN_CLICKED && !stopwatchKey().empty() && (id==Stopwatch || id==StopwatchPause || id==StopwatchStop)) {
        stopwatchCommand(id);
        return;
    }
    if (id == Editor && code == EN_VSCROLL) {
        InvalidateRect(gutter,nullptr,FALSE);
        SetTimer(window,editor_ui::PaintTimer,70,nullptr);
        return;
    }
    if (id == Editor && code == EN_CHANGE && !loading && problem) {
        updateEditHistory();
        InvalidateRect(gutter,nullptr,FALSE);
        SetTimer(window, editor_ui::PaintTimer,70,nullptr);
        foldingDirty=true;
        dirty = true;
        SetTimer(window, 1, 400, nullptr);
        return;
    }
    if (code==BN_CLICKED && !running && !problem && !settingsVisible) {
        if (id==LibraryTools) {
            setActionCapsule(toolsExpanded,toolsMotion,!toolsExpanded);
            if (toolsExpanded) toolsOrder=++expansionOrder;
            layoutLibraryHeaderFrame();
            return;
        }
        if (id==AllNotebooks && toolsExpanded) {
            openNotebookPage();
            return;
        }
        if (id==RecycleBin && toolsExpanded) {
            if (libraryEditing) {
                finishLibraryEditing(true);
            } else showRecycleBin();
            return;
        }
    }
    if (id==EditList && toolsExpanded && !running && !problem && !settingsVisible &&
        (libraryEditing || !collectionProgress.empty())) {
        if (libraryEditing) finishLibraryEditing(false);
        else { setLibraryEditing(true); layout(); }
        return;
    }
    if (id==ProblemStar && code==BN_CLICKED && problem) {
        auto row=std::find_if(problemRows.begin(),problemRows.end(),[&](const ProblemRow& item) {return item.id==problemId;});
        if (row!=problemRows.end()) toggleProblemStar(problems,(int)(row-problemRows.begin()));
        return;
    }
    if (id == Back && !running) {
        if (settingsVisible) { settingsVisible=false; updateStopwatch(); layout(); SetFocus(window); return; }
        if (problem) refreshSets(setId);
        return;
    }
    if (id==ProblemNotebook && code==BN_CLICKED && problem) { editNotebook(problemId); return; }
    if (id==History && problem) { showHistory(); return; }
    if (id==Toggle && code==BN_CLICKED && problem) {
        transitionPanel(id);
        return;
    }
    if (running) return;
    if (code==BN_CLICKED && problem && editorVisible) {
        if (id==SaveVersion) { saveCodeVersion(); return; }
        if (id==ShowVersions) { showCodeVersions(); return; }
    }
    if ((id==UndoEdit || id==RedoEdit) && problem && editorVisible) {
        SetFocus(editor);
        if (SendMessageW(editor,id==UndoEdit ? EM_UNDO : EM_REDO,0,0)) {
            loading=true;
            folding.sync(editor,true);
            foldingDirty=false;
            loading=false;
            dirty=true;
            SetTimer(window,1,400,nullptr);
            SetTimer(window,editor_ui::PaintTimer,70,nullptr);
            InvalidateRect(gutter,nullptr,FALSE);
        }
        updateEditHistory();
        return;
    }
    if (id==Sets && code==LBN_SELCHANGE && !problem && !settingsVisible && selected(sets)!=setId)
        selectSet(selected(sets));
    if (id==Problems && code==LBN_SELCHANGE && !libraryEditing && !settingsVisible && !problem)
        openProblem(selected(problems));
    if (id==LanguageBox && code==BN_CLICKED && problem && editorVisible) {
        std::vector<PopupItem> items;
        for (int i=0;i<(int)LanguageCount;++i)
            items.push_back({FirstLanguageChoice+i,languages[i].label,true,i==languageIndex});
        RECT anchor{};
        GetWindowRect(language,&anchor);
        showPopupMenu(language,anchor,std::move(items),[this](int choice) {
            SendMessageW(window,WM_COMMAND,MAKEWPARAM(choice,BN_CLICKED),0);
        });
        return;
    }
    if (id>=FirstLanguageChoice && id<FirstLanguageChoice+(int)LanguageCount && problem && editorVisible) {
        const int choice=id-FirstLanguageChoice;
        if (choice!=languageIndex) {
            saveDraft();
            languageIndex=choice;
            put(language,languages[languageIndex].label);
            loadDraft();
        }
        return;
    }
    if (code==BN_CLICKED && !problem && !settingsVisible && !libraryEditing) {
        if (id==AddSet) {
            collectionActionsExpanded=true;
            collectionActionsClosing=false;
            collectionActionsFrom=collectionActionsShown=0;
            collectionActionsStart=GetTickCount64();
            if (!SetTimer(window,CollectionActionsTimer,15,nullptr)) collectionActionsStart=0;
            layout();
            SetFocus(createCollection);
            return;
        }
        if (collectionActionsExpanded && (id==AddCollectionCapsule || id==CancelCollection || id==CreateCollection ||
                                           id==ImportCollection || id==IDCANCEL)) {
            if (collectionActionsClosing) return;
            if (id==AddCollectionCapsule || id==CancelCollection || id==IDCANCEL) {
                collectionActionsFrom=collectionActionsShown;
                collectionActionsStart=GetTickCount64();
                collectionActionsClosing=true;
                if (!SetTimer(window,CollectionActionsTimer,15,nullptr)) collectionActionsStart=0;
                layoutCollectionActions();
                return;
            }
            collectionActionsExpanded=false;
            KillTimer(window,CollectionActionsTimer);
            layout();
            SetFocus(add);
            if (id==CreateCollection) {
                if (auto created=saveCollectionName(uiText(L"新建题集"))) refreshSets(*created);
            } else if (id==ImportCollection) importCollection();
            return;
        }
    }
    if (id==Import && !setId.empty() && !problem && !settingsVisible && !libraryEditing) importProblem();
    if (id==RunMore && code==BN_CLICKED && problem && editorVisible) {
        showRunMenu();
        return;
    }
    if (id == Custom) run(Mode::Custom);
    if (id == Samples) run(Mode::Samples);
    if (id == Submit) run(Mode::Submit);
    if (id==Settings && !problem && !settingsVisible) {
        refreshTools();
        put(formatStatus,L"");
        settingsVisible=true;
        layout();
        SetFocus(back);
    }
    if (settingsVisible && id==AddFormatToDesktop && code==BN_CLICKED) copyFormatToDesktop();
    if (settingsVisible && id==UsageGuide && code==BN_CLICKED) showUsageGuide();
    if (settingsVisible && id==DifficultyToggle && code==BN_CLICKED) {
        db.sql(std::string("INSERT OR REPLACE INTO settings VALUES('show_difficulty','")+
               (showDifficulty ? "0')" : "1')"));
        showDifficulty=!showDifficulty;
        if (showDifficulty) RemovePropW(problems,L"LJHideDifficulty");
        else SetPropW(problems,L"LJHideDifficulty",(HANDLE)1);
        if (showDifficulty) SetPropW(difficultyToggle,L"LJOn",(HANDLE)1);
        else RemovePropW(difficultyToggle,L"LJOn");
        if (SetTimer(difficultyToggle,1,15,nullptr))
            SetPropW(difficultyToggle,L"LJSwitchFrames",(HANDLE)8);
        put(difficultyToggle,showDifficulty ? uiText(L"关闭主页题目难度显示") : uiText(L"开启主页题目难度显示"));
        InvalidateRect(difficultyToggle,nullptr,FALSE);
        InvalidateRect(problems,nullptr,FALSE);
    }
    if (settingsVisible && (id==ChineseUi || id==EnglishUi) && code==BN_CLICKED)
        chooseUiLanguage(id==EnglishUi);
    if (settingsVisible && isThemeOption(id) && code==BN_CLICKED) chooseTheme(static_cast<Theme>(id-ThemeOption));
    if (settingsVisible && id>=CompilerAction && id<CompilerAction+2*(int)std::size(languages)) {
        int action=id-CompilerAction;
        configureTool(action/2,action%2!=0);
    }
    if (settingsVisible && (id==SmallerNotebookFont || id==LargerNotebookFont) && code==BN_CLICKED) {
        int points=std::clamp(notebookPoints+(id==LargerNotebookFont ? 1 : -1),MinEditorPoints,MaxEditorPoints);
        if (points==notebookPoints) return;
        db.sql("INSERT OR REPLACE INTO settings(key,value) VALUES('notebook_font_points','"+std::to_string(points)+"')");
        notebookPoints=points;
        refreshNotebookFontSetting();
    }
    if (settingsVisible && (id==SmallerEditorFont || id==LargerEditorFont)) {
        int points=std::clamp(editorPoints+(id==LargerEditorFont ? 1 : -1),MinEditorPoints,MaxEditorPoints);
        if (points==editorPoints) return;
        db.sql("INSERT OR REPLACE INTO settings(key,value) VALUES('editor_font_points','"+std::to_string(points)+"')");
        editorPoints=points;
        applyEditorFont(GetDpiForWindow(window));
    }
}

namespace {
LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    try {
        switch (msg) {
            case WM_NCCREATE:
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
                return TRUE;
            case WM_CREATE: app->create(hwnd); return 0;
            case WM_DPICHANGED:
                app->showToolsHint(nullptr,false);
                app->finishPanelAnimation();
                app->updateDpi(HIWORD(wp));
                suggestedBounds(hwnd,lp);
                app->layout();
                return 0;
            case WM_MOVE:
                if (app) app->showToolsHint(nullptr,false);
                break;
            case WM_SIZE:
                if (app) {
                    app->showToolsHint(nullptr,false);
                    app->finishPanelAnimation();
                    if (wp!=SIZE_MINIMIZED) app->layout();
                }
                return 0;
            case ResizeOutput: if (app) app->resizeOutput((int)lp); return 0;
            case OutputDragState: if (app) app->setOutputDragging(wp!=0); return 0;
            case WM_GETMINMAXINFO: {
                auto* limits = reinterpret_cast<MINMAXINFO*>(lp);
                limits->ptMinTrackSize = {pixels(MinimumWindowWidth,GetDpiForWindow(hwnd)), pixels(720,GetDpiForWindow(hwnd))};
                return 0;
            }
            case SelectRecycleRow: if (app) app->toggleRecycleRow((int)wp); return 0;
            case ToolsHover:
                if (app) app->showToolsHint(reinterpret_cast<HWND>(wp),lp!=0);
                return 0;
            case OpenNotebookRow: if (app) app->openNotebookRow((int)lp); return 0;
            case NotebookHover:
                if (app) app->showToolsHint(reinterpret_cast<HWND>(wp),lp!=0,reinterpret_cast<const RECT*>(lp),
                                            englishUi() ? L"Notebook" : L"笔记");
                return 0;
            case DifficultyHover:
                if (app) app->showToolsHint(reinterpret_cast<HWND>(wp),lp!=0,reinterpret_cast<const RECT*>(lp),
                                            englishUi() ? L"Difficulty" : L"难度");
                return 0;
            case NoteHover:
                if (app) app->showToolsHint(reinterpret_cast<HWND>(wp),lp!=0,reinterpret_cast<const RECT*>(lp),englishUi() ? L"Note" : L"备注");
                return 0;
            case VersionHover: {
                auto* hint=reinterpret_cast<const VersionHint*>(lp);
                const wchar_t* label=hint && hint->load ? (englishUi() ? L"Load" : L"载入") : uiText(L"删除");
                if (app) app->showToolsHint(reinterpret_cast<HWND>(wp),hint!=nullptr,hint ? &hint->anchor : nullptr,label);
                return 0;
            }
            case WM_ACTIVATE:
                if (app && LOWORD(wp)==WA_INACTIVE) app->showToolsHint(nullptr,false);
                break;
            case WM_NOTIFY: {
                auto* header=reinterpret_cast<NMHDR*>(lp);
                if (app && header->code==EN_SELCHANGE) app->selectionChanged(header->hwndFrom);
                return 0;
            }
            case WM_DRAWITEM: app->draw(*reinterpret_cast<DRAWITEMSTRUCT*>(lp)); return TRUE;
            case WM_MEASUREITEM: {
                auto* item=reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
                item->itemHeight=pixels(item->CtlID==Sets ? 64 :
                                        (item->CtlID==NotebookSets || item->CtlID==NotebookProblems) ? NotebookRowHeight : 54,GetDpiForWindow(hwnd));
                return TRUE;
            }
            case WM_ERASEBKGND: return 1;
            case WM_PAINT: {
                paintBufferedClient(hwnd,[&](HDC dc) {
                    RECT area{};
                    GetClientRect(hwnd,&area);
                    if (app) app->paintPage(dc);
                    else FillRect(dc,&area,backgroundBrush);
                },true);
                return 0;
            }
            case WM_CTLCOLORSTATIC:
                if (GetPropW((HWND)lp,L"LJPageCard")) {
                    SetTextColor((HDC)wp,palette().heading);
                    SetBkColor((HDC)wp,pageCardColor());
                    SetDCBrushColor((HDC)wp,pageCardColor());
                    return (LRESULT)GetStockObject(DC_BRUSH);
                }
                if (GetDlgCtrlID((HWND)lp)==905) {
                    SetTextColor((HDC)wp,palette().muted);
                    SetBkColor((HDC)wp,palette().panel);
                    return (LRESULT)libraryPanelBrush;
                }
                if (GetDlgCtrlID((HWND)lp)==904) {
                    SetTextColor((HDC)wp,palette().heading);
                    SetBkColor((HDC)wp,palette().button);
                    SetDCBrushColor((HDC)wp,palette().button);
                    return (LRESULT)GetStockObject(DC_BRUSH);
                }
                if (GetDlgCtrlID((HWND)lp)==903) {
                    SetTextColor((HDC)wp,palette().muted);
                    SetBkColor((HDC)wp,palette().paper);
                    return (LRESULT)paperBrush;
                }
                if (GetDlgCtrlID((HWND)lp)==VerdictTitle) {
                    SetTextColor((HDC)wp,app->verdictColor());
                    SetBkColor((HDC)wp,palette().background);
                    return (LRESULT)backgroundBrush;
                }
                if (GetDlgCtrlID((HWND)lp)==OutputText) {
                    SetTextColor((HDC)wp,palette().ink);
                    SetBkColor((HDC)wp,palette().paper);
                    return (LRESULT)paperBrush;
                }
                if (GetDlgCtrlID((HWND)lp)>=900 && GetDlgCtrlID((HWND)lp)<=902) {
                    int id=GetDlgCtrlID((HWND)lp);
                    COLORREF fill=id==901 ? palette().button : id==902 ? palette().field : palette().paper;
                    SetTextColor((HDC)wp,id==902 ? palette().secondary : palette().heading);
                    SetBkColor((HDC)wp,fill);
                    SetDCBrushColor((HDC)wp,fill);
                    return (LRESULT)GetStockObject(DC_BRUSH);
                }
                SetTextColor((HDC)wp, palette().heading);
                SetBkColor((HDC)wp, palette().background);
                return (LRESULT)backgroundBrush;
            case WM_CTLCOLORLISTBOX: {
                int id=GetDlgCtrlID((HWND)lp);
                bool onPanel=id==Problems || id==NotebookProblems;
                SetTextColor((HDC)wp, palette().ink);
                SetBkColor((HDC)wp,onPanel ? palette().panel : palette().background);
                return (LRESULT)(onPanel ? libraryPanelBrush : backgroundBrush);
            }
            case DeleteRow: app->deleteRow((HWND)wp,(int)lp); return 0;
            case RenameRow: app->renameRow((HWND)wp,(int)lp); return 0;
            case HasProblemStopwatch: return !app->problemStopwatchText((int)wp).empty();
            case EditProblemNote: app->editProblemNote((HWND)wp,(int)lp); return 0;
            case ToggleRowStar: app->toggleProblemStar((HWND)wp,(int)lp); return 0;
            case WM_COMMAND: if (app) app->command(LOWORD(wp), HIWORD(wp)); return 0;
            case WM_TIMER:
                if (wp==StopwatchTimer) { app->updateStopwatch(); return 0; }
                if (wp==StopwatchAnimationTimer) { app->animateStopwatch(); return 0; }
                if (wp==CollectionActionsTimer) { app->animateCollectionActions(); return 0; }
                if (wp==ActionCapsulesTimer) { app->animateActionCapsules(); return 0; }
                if (wp==PanelTransitionTimer) { app->tickPanelAnimation(); return 0; }
                KillTimer(hwnd,wp);
                if (wp==editor_ui::PaintTimer) app->paintCode();
                else if (wp==1) app->saveDraft();
                return 0;
            case Finished: app->complete(); return 0;
            case WM_CLOSE:
                if (app->busy()) {
                    MessageBoxW(hwnd, uiText(L"评测正在运行，请等本次评测结束。"), L"Local Judge", MB_OK | MB_ICONINFORMATION);
                    return 0;
                }
                app->saveDraft();
                app->flushNotebook();
                DestroyWindow(hwnd);
                return 0;
            case WM_DESTROY: PostQuitMessage(0); return 0;
        }
    } catch (const std::exception& e) {
        MessageBoxW(hwnd, display(e.what()).c_str(), L"Local Judge", MB_OK | MB_ICONERROR);
        if (msg == WM_CREATE) return -1;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
} // namespace

} // namespace lj

int runLocalJudge(HINSTANCE current, int showCommand) {
    using namespace lj;
    using namespace ljui;
    const bool installed=fs::is_regular_file(executableDirectory()/L"LocalJudge.installation.ini");
    const wchar_t* instanceName=installed ? L"Local\\LocalJudge.Installed" : L"Local\\LocalJudge.Project";
    HANDLE singleton=CreateMutexW(nullptr,FALSE,instanceName);
    if (!singleton) return 1;
    if (GetLastError()==ERROR_ALREADY_EXISTS) {
        struct ExistingWindow { const wchar_t* property; HWND window; } existing{instanceName,nullptr};
        for (int attempt=0;attempt<20 && !existing.window;++attempt) {
            EnumWindows([](HWND hwnd,LPARAM data) -> BOOL {
                auto& existing=*reinterpret_cast<ExistingWindow*>(data);
                if (!GetPropW(hwnd,existing.property)) return TRUE;
                existing.window=hwnd;
                return FALSE;
            },reinterpret_cast<LPARAM>(&existing));
            if (!existing.window) Sleep(50);
        }
        if (existing.window) {
            if (IsIconic(existing.window)) ShowWindowAsync(existing.window,SW_RESTORE);
            SetForegroundWindow(GetLastActivePopup(existing.window));
        }
        CloseHandle(singleton);
        return 0;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Gdiplus::GdiplusStartupInput graphicsInput;
    ULONG_PTR graphicsToken{};
    if (Gdiplus::GdiplusStartup(&graphicsToken,&graphicsInput,nullptr)!=Gdiplus::Ok) { CloseHandle(singleton); return 1; }
    instance = current;
    INITCOMMONCONTROLSEX common{sizeof(common), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&common);
    HMODULE rich = LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!rich) { Gdiplus::GdiplusShutdown(graphicsToken); CloseHandle(singleton); return 1; }
    setUiTheme(Theme::Blue);
    int exitCode = 1;
    try {
        WNDCLASSW wc{};
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpfnWndProc = formProc;
        wc.lpszClassName = L"LJForm";
        if (!RegisterClassW(&wc)) throw std::runtime_error("Cannot register dialog class");
        wc.lpfnWndProc = importProc;
        wc.lpszClassName = L"LJImport";
        if (!RegisterClassW(&wc)) throw std::runtime_error("Cannot register import dialog class");
        wc.style=CS_HREDRAW|CS_VREDRAW;
        wc.lpfnWndProc = windowProc;
        wc.lpszClassName = L"LJMain";
        wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
        if (!RegisterClassW(&wc)) throw std::runtime_error("Cannot register main window class");
        App app;
        HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Local Judge", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                    CW_USEDEFAULT, CW_USEDEFAULT, pixels(1180,GetDpiForSystem()), pixels(760,GetDpiForSystem()), nullptr, nullptr, instance, &app);
        if (hwnd) {
            SetPropW(hwnd,instanceName,(HANDLE)1);
            applyTitleBar(hwnd);
            ShowWindow(hwnd, showCommand);
            MSG message{};
            while (GetMessageW(&message, nullptr, 0, 0) > 0) {
                // Rich Edit keeps Return for editing while the other controls support tab navigation.
                if (message.message==WM_KEYDOWN && message.wParam==VK_RETURN &&
                    GetDlgCtrlID(message.hwnd)==NotebookText) {
                    DispatchMessageW(&message);
                } else if (!IsDialogMessageW(hwnd, &message)) { TranslateMessage(&message); DispatchMessageW(&message); }
            }
            exitCode = (int)message.wParam;
        }
    } catch (const std::exception& error) {
        MessageBoxW(nullptr, display(error.what()).c_str(), L"Local Judge", MB_OK | MB_ICONERROR);
    }
    releaseFonts();
    DeleteObject(backgroundBrush);
    DeleteObject(paperBrush);
    DeleteObject(libraryPanelBrush);
    FreeLibrary(rich);
    Gdiplus::GdiplusShutdown(graphicsToken);
    CloseHandle(singleton);
    return exitCode;
}
