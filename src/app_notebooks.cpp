#include "app.hpp"
#include <algorithm>
#include <commctrl.h>
#include <richedit.h>

namespace lj {

namespace {
constexpr int Margin=28, Gap=12, Top=104, TabTop=66, Bottom=14, PanelPadding=12;
struct Columns {
    int setsRight, problemsLeft, problemsRight, editorLeft, right;
};
constexpr int ColumnToggleWidth=30;
Columns notebookColumns(int width,bool setsCollapsed,bool problemsCollapsed) {
    int available=width-2*Margin-2*Gap;
    const int originalSetsWidth=std::clamp(available*16/100,120,228);
    const int setsWidth=setsCollapsed ? ColumnToggleWidth : MulDiv(originalSetsWidth,NotebookRowHeight,46)+10;
    const int problemsWidth=problemsCollapsed ? ColumnToggleWidth : 2*originalSetsWidth-39;
    return {Margin+setsWidth,Margin+setsWidth+Gap,
            Margin+setsWidth+Gap+problemsWidth,Margin+setsWidth+2*Gap+problemsWidth,width-Margin};
}

constexpr int TabPadding=16, BadgePadding=9, RemarkButtonWidth=34, TabShoulder=32;
struct NotebookTab {
    int titleRight, badgeLeft, badgeRight, buttonLeft, right;
};
NotebookTab notebookTab(HDC dc,UINT dpi,const Columns& columns,
                        const std::wstring& title,const std::wstring& note) {
    auto width=[&](const std::wstring& value,FontRole role) -> int {
        SIZE measured{};
        if (dc) {
            auto previous=SelectObject(dc,fontAt(dpi,role));
            GetTextExtentPoint32W(dc,value.c_str(),(int)value.size(),&measured);
            SelectObject(dc,previous);
        }
        return (measured.cx*96+(int)dpi-1)/(int)dpi;
    };
    const int titleLeft=columns.editorLeft+TabPadding;
    const int remarkSpace=RemarkButtonWidth+Gap/2+Gap/2;
    const int badgeGap=note.empty() ? 0 : Gap/2;
    const int available=std::max(0,columns.right-TabShoulder-titleLeft-remarkSpace-badgeGap);
    int titleWidth=std::min(width(title,FontRole::LibraryTab)+2,available);
    int badgeWidth=0;
    if (!note.empty()) {
        const int desired=width(note,FontRole::ProblemNote)+BadgePadding*2+2;
        if (titleWidth+desired>available) titleWidth=std::min(titleWidth,available*55/100);
        badgeWidth=std::min(desired,available-titleWidth);
    }
    const int titleRight=titleLeft+titleWidth;
    const int badgeLeft=titleRight+badgeGap;
    const int badgeRight=badgeLeft+badgeWidth;
    const int buttonLeft=badgeRight+Gap/2;
    return {titleRight,badgeLeft,badgeRight,buttonLeft,buttonLeft+RemarkButtonWidth+Gap/2};
}
}

void App::createNotebookPage(DWORD listStyle) {
    notebookSets=control(window,L"LISTBOX",L"",listStyle,NotebookSets);
    notebookProblems=control(window,L"LISTBOX",L"",listStyle,NotebookProblems);
    SetPropW(notebookProblems,L"LJHideDifficulty",(HANDLE)1);
    for (auto list:{notebookSets,notebookProblems}) {
        SetWindowSubclass(list,listActions,1,0);
        themeScrollBars(list);
    }
    notebookSetsToggle=control(window,L"BUTTON",L"",WS_TABSTOP,NotebookSetsToggle);
    notebookProblemsToggle=control(window,L"BUTTON",L"",WS_TABSTOP,NotebookProblemsToggle);
    notebookRemark=control(window,L"BUTTON",L"",WS_TABSTOP,NotebookRemark);
    notebookInsert=control(window,L"BUTTON",L"",WS_TABSTOP,InsertNotebookCode);
    notebookDelete=control(window,L"BUTTON",L"",WS_TABSTOP,DeleteNotebookCode);
    notebookSave=control(window,L"BUTTON",L"",WS_TABSTOP,SaveNotebook);
    for (auto button:{notebookInsert,notebookDelete,notebookSave}) SetPropW(button,L"LJNotebookPanel",(HANDLE)1);
}

void App::writeNotebook(const std::string& id,const std::wstring& text,const std::string& layout) {
    db.sql("UPDATE problems SET notebook="+literal(utf8(text))+",notebook_code="+literal(layout)+
           " WHERE deleted=0 AND id="+id);
}
void App::flushNotebook() {
    if (!notebookField) return;
    notebookDocument.changed();
    const auto& text=notebookDocument.contents();
    const auto& format=notebookDocument.codeLayout();
    if (text==savedNotebookText && format==savedNotebookLayout) return;
    writeNotebook(notebookProblemId,text,format);
    savedNotebookText=text;
    savedNotebookLayout=format;
}
void App::closeNotebookField() {
    if (notebookField) DestroyWindow(notebookField);
    notebookField=nullptr;
    notebookDocument=NotebookEditor{};
    notebookProblemId.clear();
    notebookTitle.clear();
    notebookNote.clear();
}

void App::openNotebookPage() {
    auto collections=db.sql("SELECT id,name FROM collections WHERE hidden=0 ORDER BY id");
    auto preferred=notebookSetId.empty() ? setId : notebookSetId;
    if (std::none_of(collections.begin(),collections.end(),[&](const auto& row) { return row[0]==preferred; }))
        preferred=collections.empty() ? "" : collections.front()[0];
    fill(notebookSets,collections,preferred);
    put(allNotebooks,englishUi() ? L"All notebooks" : L"所有笔记");
    put(notebookRemark,englishUi() ? L"Remark" : L"备注");
    put(notebookInsert,englishUi() ? L"Insert code line" : L"插入代码行");
    put(notebookDelete,englishUi() ? L"Delete code line" : L"删除代码行");
    put(notebookSave,englishUi() ? L"Save" : L"保存");
    notebookPage=true;
    changeNotebookSet(preferred);
    SetFocus(preferred.empty() ? back : notebookSetsCollapsed ? notebookSetsToggle : notebookSets);
}

void App::changeNotebookSet(const std::string& id) {
    flushNotebook();
    auto rows=queryProblems(id);
    const auto preferred=id==notebookSetId ? notebookProblemId : std::string{};
    auto chosen=std::find_if(rows.begin(),rows.end(),[&](const auto& row) { return row[0]==preferred; });
    auto next=chosen!=rows.end() ? preferred : rows.empty() ? std::string{} : rows.front()[0];
    notebookSetId=id;
    notebookRows=describeProblems(rows);
    fill(notebookProblems,rows,next);
    changeNotebookProblem(next);
}

void App::changeNotebookProblem(const std::string& id) {
    finishPanelAnimation();
    flushNotebook();
    auto rows=id.empty() ? std::vector<std::vector<std::string>>{} :
        db.sql("SELECT title,note,notebook,notebook_code FROM problems WHERE deleted=0 AND id="+id);
    closeNotebookField();
    if (!rows.empty()) {
        const auto& row=rows.front();
        notebookProblemId=id;
        notebookTitle=wide(row[0]);
        notebookNote=wide(row[1]);
        notebookField=edit(window,NotebookText,false);
        themeScrollBars(notebookField);
        NotebookEditor::setText(notebookField,wide(row[2]),notebookPoints);
        SendMessageW(notebookField,EM_EMPTYUNDOBUFFER,0,0);
        notebookDocument.attach(notebookField,row[3],std::string_view(languages[languageIndex].id)=="python",notebookPoints);
        savedNotebookText=notebookDocument.contents();
        savedNotebookLayout=notebookDocument.codeLayout();
    }
    layout();
}
void App::notebookCommand(int id,int code) {
    if (id==NotebookText && code==EN_CHANGE) {
        if (notebookField) notebookDocument.changed();
        return;
    }
    if (code==LBN_SELCHANGE) {
        if (id==NotebookSets && selected(notebookSets)!=notebookSetId) changeNotebookSet(selected(notebookSets));
        if (id==NotebookProblems && selected(notebookProblems)!=notebookProblemId) changeNotebookProblem(selected(notebookProblems));
        return;
    }
    if (code!=BN_CLICKED) return;
    if (id==Back) {
        flushNotebook();
        closeNotebookField();
        notebookPage=false;
        toolsExpanded=false;
        refreshSets(setId);
        SetFocus(toolsButton);
        return;
    }
    if (id==NotebookSetsToggle || id==NotebookProblemsToggle) {
        transitionPanel(id);
        return;
    }
    if (!notebookField) return;
    if (id==SaveNotebook) flushNotebook();
    else if (id==InsertNotebookCode) notebookDocument.insertCodeLine();
    else if (id==DeleteNotebookCode) notebookDocument.deleteCodeLine();
    else if (id==NotebookRemark) {
        if (auto note=editNote(notebookProblemId,notebookNote)) {
            notebookNote=std::move(*note);
            layout();
        }
    }
}

void App::layoutNotebookPage(int width,int height) {
    const bool showSets=notebookPage && !notebookSetsCollapsed && SendMessageW(notebookSets,LB_GETCOUNT,0,0)>0;
    const bool showProblems=notebookPage && !notebookProblemsCollapsed && !notebookRows.empty();
    if (!showSets) show(notebookSets,false);
    if (!showProblems) show(notebookProblems,false);
    show(notebookSetsToggle,notebookPage);
    show(notebookProblemsToggle,notebookPage);
    for (auto child:{notebookRemark,notebookInsert,notebookDelete,notebookSave})
        show(child,notebookPage && notebookField);
    if (!notebookPage) return;
    const auto columns=notebookColumns(width,notebookSetsCollapsed,notebookProblemsCollapsed);
    auto toggle=[&](HWND button,bool collapsed,int right,const wchar_t* expand,const wchar_t* collapse) {
        if (collapsed) SetPropW(button,L"LJCollapsed",(HANDLE)1);
        else RemovePropW(button,L"LJCollapsed");
        put(button,collapsed ? expand : collapse);
        place(button,right-ColumnToggleWidth,TabTop+4,ColumnToggleWidth,ColumnToggleWidth);
        InvalidateRect(button,nullptr,FALSE);
    };
    toggle(notebookSetsToggle,notebookSetsCollapsed,columns.setsRight,
           englishUi() ? L"Show collections" : L"展开题集栏",englishUi() ? L"Hide collections" : L"收起题集栏");
    toggle(notebookProblemsToggle,notebookProblemsCollapsed,columns.problemsRight,
           englishUi() ? L"Show problems" : L"展开题目栏",englishUi() ? L"Hide problems" : L"收起题目栏");
    if (!notebookSetsCollapsed)
        place(notebookSets,Margin,Top+8,columns.setsRight-Margin,height-Top-Bottom-16);
    if (!notebookProblemsCollapsed)
        place(notebookProblems,columns.problemsLeft+8,Top+8,columns.problemsRight-columns.problemsLeft-16,height-Top-Bottom-16);
    if (showSets) show(notebookSets,true);
    if (showProblems) show(notebookProblems,true);
    if (!notebookField) return;
    HDC dc=GetDC(window);
    const auto tab=notebookTab(dc,GetDpiForWindow(window),columns,notebookTitle,notebookNote);
    if (dc) ReleaseDC(window,dc);
    place(notebookRemark,tab.buttonLeft,TabTop+4,RemarkButtonWidth,30);
    place(notebookField,columns.editorLeft+PanelPadding,Top+12,columns.right-columns.editorLeft-2*PanelPadding,height-Top-74);
    constexpr int codeButtonWidth=142, codeButtonGap=6;
    const int codeButtonLeft=columns.editorLeft+PanelPadding;
    place(notebookInsert,codeButtonLeft,height-52,codeButtonWidth,32);
    place(notebookDelete,codeButtonLeft+codeButtonWidth+codeButtonGap,height-52,codeButtonWidth,32);
    place(notebookSave,columns.right-90,height-52,78,32);
}

App::PanelGeometry App::notebookPanelGeometry(UINT dpi,const RECT& area) const {
    const auto columns=notebookColumns(MulDiv(area.right,96,dpi),notebookSetsCollapsed,notebookProblemsCollapsed);
    PanelGeometry scene{};
    scene.area={pixels(Margin,dpi),pixels(TabTop,dpi),pixels(columns.right,dpi),area.bottom};
    scene.edges={0,pixels(columns.problemsLeft,dpi)-scene.area.left,
                 pixels(columns.editorLeft,dpi)-scene.area.left,scene.area.right-scene.area.left};
    scene.slices=3;
    return scene;
}

void App::paintNotebookPage(HDC dc) const {
    if (!notebookPage) return;
    RECT area{};
    GetClientRect(window,&area);
    const auto dpi=GetDpiForWindow(window);
    const auto x=[&](int value) { return pixels(value,dpi); };
    const int w=MulDiv(area.right,96,dpi), h=MulDiv(area.bottom,96,dpi);
    const auto columns=notebookColumns(w,notebookSetsCollapsed,notebookProblemsCollapsed);
    const auto rect=[&](int l,int t,int r,int b) { return RECT{x(l),x(t),x(r),x(b)}; };
    int saved=SaveDC(dc);
    SelectObject(dc,GetStockObject(NULL_PEN));
    SelectObject(dc,GetStockObject(DC_BRUSH));
    SetBkMode(dc,TRANSPARENT);
    auto text=[&](RECT bounds,const std::wstring& value,FontRole role,COLORREF color,UINT extra=0) {
        SelectObject(dc,fontAt(dpi,role));
        SetTextColor(dc,color);
        DrawTextW(dc,value.c_str(),-1,&bounds,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS|extra);
    };
    text(rect(Margin+96,24,columns.right,59),englishUi() ? L"All notebooks" : L"所有笔记",FontRole::Heading,palette().heading);
    if (!notebookSetsCollapsed) {
        text(rect(Margin,TabTop,columns.setsRight-ColumnToggleWidth,Top),englishUi() ? L"Collections" : L"题集",FontRole::LibraryTab,palette().heading);
        SetDCBrushColor(dc,palette().border);
        RECT divider{x(Margin),x(Top),x(columns.setsRight),x(Top)+std::max(1,x(1))};
        FillRect(dc,&divider,(HBRUSH)GetStockObject(DC_BRUSH));
    }
    if (!notebookProblemsCollapsed) {
        const std::wstring problemsTitle=englishUi() ? L"Problems" : L"题目";
        SIZE titleSize{};
        SelectObject(dc,fontAt(dpi,FontRole::LibraryTab));
        GetTextExtentPoint32W(dc,problemsTitle.c_str(),(int)problemsTitle.size(),&titleSize);
        RECT problemsPanel=rect(columns.problemsLeft,Top,columns.problemsRight,h-Bottom);
        const int problemsTabRight=x(columns.problemsLeft+2*TabPadding)+titleSize.cx;
        SetDCBrushColor(dc,palette().panel);
        drawTabbedPanel(dc,problemsPanel,x(TabTop),problemsTabRight,dpi);
        text({x(columns.problemsLeft+TabPadding),x(TabTop),problemsTabRight-x(TabPadding/2),x(Top)},
             problemsTitle,FontRole::LibraryTab,palette().heading);
    }
    SetDCBrushColor(dc,palette().paper);
    RECT panel=rect(columns.editorLeft,Top,columns.right,h-Bottom);
    if (notebookField) {
        const auto tab=notebookTab(dc,dpi,columns,notebookTitle,notebookNote);
        drawTabbedPanel(dc,panel,x(TabTop),x(tab.right),dpi);
        text(rect(columns.editorLeft+TabPadding,TabTop,tab.titleRight,Top),
             notebookTitle,FontRole::LibraryTab,palette().heading);
        if (!notebookNote.empty()) {
            RECT badge=rect(tab.badgeLeft,TabTop+5,tab.badgeRight,Top-5);
            SetDCBrushColor(dc,blend(palette().paper,palette().selected,40));
            drawRoundRect(dc,badge.left,badge.top,badge.right,badge.bottom,x(14),0);
            InflateRect(&badge,-x(BadgePadding),0);
            text(badge,notebookNote,FontRole::ProblemNote,palette().secondary);
        }
    } else {
        drawRoundRect(dc,panel.left,panel.top,panel.right,panel.bottom,x(22),0);
        text(panel,englishUi() ? L"Select a problem" : L"选择题目查看笔记",FontRole::Normal,palette().muted,DT_CENTER);
    }
    if (!notebookProblemsCollapsed && notebookRows.empty())
        text(rect(columns.problemsLeft,Top,columns.problemsRight,h-Bottom),
             englishUi() ? L"No problems" : L"暂无题目",FontRole::Normal,palette().muted,DT_CENTER);
    RestoreDC(dc,saved);
}
} // namespace lj
