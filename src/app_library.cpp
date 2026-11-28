#include <cstdio>
#include "app.hpp"
#include "problem_import.hpp"
#include "ui_dialogs.hpp"
#include "ui_internal.hpp"
#include <algorithm>

namespace lj {

namespace {
struct LibraryColumns { int left, divider, right; };
LibraryColumns libraryColumns(int width) {
    const int contentMax=std::max(1680,MulDiv(width,90,100));
    int margin=std::max(std::clamp(width/40,22,48),(width-contentMax+1)/2);
    return {margin,margin+(width-2*margin)*2/7,width-margin};
}
constexpr int LibraryHeaderTop=112, LibraryGap=12, LibraryFooter=72;
constexpr int CollectionDividerTop=154, CollectionListTop=164;
constexpr int LibraryPanelInset=16;
constexpr int LibraryTabPadding=14;
}

std::string App::selected(HWND list) {
    auto index = SendMessageW(list, LB_GETCURSEL, 0, 0);
    if (index == LB_ERR) return {};
    return std::to_string(SendMessageW(list, LB_GETITEMDATA, index, 0));
}

std::wstring App::selectedName(HWND list) {
    auto index=SendMessageW(list,LB_GETCURSEL,0,0);
    if (index==LB_ERR) return {};
    auto length=SendMessageW(list,LB_GETTEXTLEN,index,0);
    if (length==LB_ERR) return {};
    std::wstring name(length+1,0);
    SendMessageW(list,LB_GETTEXT,index,(LPARAM)name.data());
    name.resize(length);
    return name;
}

void App::fill(HWND list, const std::vector<std::vector<std::string>>& rows, const std::string& selection) {
    const bool visible=bool(GetWindowLongPtrW(list,GWL_STYLE)&WS_VISIBLE);
    if (visible) SendMessageW(list,WM_SETREDRAW,FALSE,0);
    try {
        SendMessageW(list,LB_RESETCONTENT,0,0);
        for (const auto& row : rows) {
            auto index=SendMessageW(list,LB_ADDSTRING,0,(LPARAM)wide(row[1]).c_str());
            if (index<0) throw std::runtime_error("Cannot fill library list");
            SendMessageW(list,LB_SETITEMDATA,index,(LPARAM)std::stoll(row[0]));
            if (row[0]==selection) SendMessageW(list,LB_SETCURSEL,index,0);
        }
    } catch (...) {
        if (visible) {
            SendMessageW(list,WM_SETREDRAW,TRUE,0);
            RedrawWindow(list,nullptr,nullptr,RDW_INVALIDATE|RDW_FRAME);
        }
        throw;
    }
    if (visible) {
        SendMessageW(list,WM_SETREDRAW,TRUE,0);
        RedrawWindow(list,nullptr,nullptr,RDW_INVALIDATE|RDW_FRAME);
    }
}

void App::loadCollections(const std::string& selectedId) {
    std::string excluded;
    for (const auto& id:pendingProblems) {
        if (!excluded.empty()) excluded+=',';
        excluded+=id;
    }
    if (!excluded.empty()) excluded=" AND p.id NOT IN ("+excluded+")";
    auto rows=db.sql("SELECT c.id,c.name,COUNT(p.id),"
                           "SUM(CASE WHEN EXISTS(SELECT 1 FROM submissions s WHERE s.problem=p.id AND s.verdict='AC') "
                           "THEN 1 ELSE 0 END), "
                           "SUM(CASE WHEN NOT EXISTS(SELECT 1 FROM submissions s WHERE s.problem=p.id AND s.verdict='AC') "
                           "AND EXISTS(SELECT 1 FROM submissions s WHERE s.problem=p.id AND s.verdict IN ('WA','TLE','RE','CE','OLE','EO','MLE')) "
                           "THEN 1 ELSE 0 END) FROM collections c LEFT JOIN problems p "
                           "ON p.collection=c.id AND p.deleted=0 AND p.difficulty IS NOT NULL"+excluded+" WHERE c.hidden=0 GROUP BY c.id ORDER BY c.id");
    rows.erase(std::remove_if(rows.begin(),rows.end(),[&](const auto& row) { return pendingCollections.count(row[0])!=0; }),rows.end());
    for (auto& row:rows) if (auto it=pendingNames.find(row[0]);it!=pendingNames.end()) row[1]=it->second;
    collectionProgress.clear();
    for (const auto& row:rows) collectionProgress.push_back({std::stoi(row[3]),std::stoi(row[2]),std::stoi(row[4])});
    fill(sets,rows,selectedId);
}

void App::refreshSets(const std::string& id) {
    loadCollections(id);
    selectSet(selected(sets));
}

void App::setLibraryEditing(bool editing) {
    if (editing && !libraryEditing) originalEditSet=setId;
    if (libraryEditing && !editing && toolsExpanded) setActionCapsule(toolsExpanded,toolsMotion,false);
    libraryEditing=editing;
    if (editing) SetPropW(editList,L"LJEditing",(HANDLE)1);
    else RemovePropW(editList,L"LJEditing");
    if (editing) SetPropW(recycleButton,L"LJEditing",(HANDLE)1);
    else RemovePropW(recycleButton,L"LJEditing");
    put(recycleButton,editing ? uiText(L"完成") : (englishUi() ? L"Recycle Bin" : L"回收站"));
    InvalidateRect(editList,nullptr,FALSE);
    InvalidateRect(recycleButton,nullptr,FALSE);
    for (auto list : {sets,problems}) {
        if (editing) SetPropW(list,L"LJEditing",(HANDLE)1);
        else RemovePropW(list,L"LJEditing");
        InvalidateRect(list,nullptr,FALSE);
    }
    if (!editing) SendMessageW(problems,LB_SETCURSEL,(WPARAM)-1,0);
}

void App::selectSet(const std::string& id) {
    if (setId!=id) {
        stopwatchExpanded=false;
        stopwatchControlsMotion={};
        stopwatchShown=~0u;
    }
    setId = id;
    if (!problem) updateStopwatch();
    refreshProblems();
}

std::vector<std::vector<std::string>> App::queryProblems(const std::string& collection) {
    if (collection.empty()) return {};
    return
        db.sql("SELECT p.id,p.title,MAX(CASE WHEN s.verdict='AC' THEN 2 "
               "WHEN s.verdict IN ('WA','TLE','RE','CE','OLE','EO','MLE') THEN 1 ELSE 0 END),p.difficulty,p.starred,p.note "
               "FROM problems p LEFT JOIN submissions s ON s.problem=p.id "
               "WHERE p.collection="+collection+" AND p.deleted=0 AND p.difficulty IS NOT NULL GROUP BY p.id ORDER BY p.difficulty,p.id");
}
std::vector<App::ProblemRow> App::describeProblems(const std::vector<std::vector<std::string>>& rows) {
    std::vector<ProblemRow> described;
    described.reserve(rows.size());
    for (const auto& row:rows)
        described.push_back({row[0],row[2]=="2" ? Completion::Accepted : row[2]=="1" ? Completion::Failed : Completion::Unsolved,
                             std::stoi(row[3]),row[4]=="1",wide(row[5])});
    return described;
}
void App::refreshProblems() {
    auto rows=queryProblems(setId);
    rows.erase(std::remove_if(rows.begin(),rows.end(),[&](const auto& row) { return pendingProblems.count(row[0])!=0; }),rows.end());
    problemRows=describeProblems(rows);
    fill(problems,rows,{});
    if (problem) openProblem({});
    else {
        layout();
        enable();
    }
}

namespace {
void insertImportedProblem(Database& db,const std::string& collection,const Problem& item) {
    db.sql("INSERT INTO problems(collection,title,document,difficulty) VALUES("+collection+","+literal(item.title)+
           ","+literal(problemHeader(item))+","+std::to_string(item.difficulty)+")");
    db.storeCases(db.sql("SELECT last_insert_rowid()").front().front(),item);
}
}

void App::importProblem() {
    const bool imported=askProblemImport(window,[&](const std::wstring& path) {
        const auto problem=readProblemFile(path);
        db.sql("BEGIN IMMEDIATE");
        try {
            insertImportedProblem(db,setId,problem);
            db.sql("COMMIT");
        } catch (...) {
            db.sql("ROLLBACK");
            throw;
        }
    });
    if (imported) refreshSets(setId);
}

std::string App::importCollectionFolder(const fs::path& folder) {
    auto path=folder.lexically_normal();
    if (!path.has_filename() && path!=path.root_path()) path=path.parent_path();
    if (!fs::is_directory(path) || !path.has_filename())
        throw std::runtime_error(englishUi() ? "Choose a named folder" : "请选择一个有名称的文件夹");
    const auto name=path.filename().wstring();
    if (!fitsCollectionName(name))
        throw std::runtime_error(englishUi() ? "The folder name is too long for a collection" : "文件夹名称过长，无法用作题集名称");

    std::vector<fs::path> files;
    for (const auto& entry:fs::directory_iterator(path)) {
        if (!fs::is_regular_file(entry.symlink_status()) || !isProblemFile(entry.path()))
            throw std::runtime_error(std::string(englishUi() ? "The folder must contain only ZIP or JSON problem files: " :
                                                             "文件夹内只能包含 ZIP 或 JSON 题目文件：")+
                                     utf8(entry.path().filename().wstring()));
        files.push_back(entry.path());
    }
    if (files.empty())
        throw std::runtime_error(englishUi() ? "The folder has no problem files" : "文件夹内没有题目文件");

    std::sort(files.begin(),files.end());
    const auto value=literal(utf8(name));
    db.sql("BEGIN IMMEDIATE");
    try {
        if (!db.sql("SELECT 1 FROM collections WHERE name="+value).empty())
            throw std::runtime_error(englishUi() ? "A collection with this name already exists" : "已有同名题集");
        const auto rows=db.sql("INSERT INTO collections(name) VALUES("+value+"); SELECT last_insert_rowid()");
        const auto id=rows.front().front();
        for (const auto& file:files) {
            try { insertImportedProblem(db,id,readProblemFile(file)); }
            catch (const std::exception& error) {
                throw std::runtime_error(utf8(file.filename().wstring())+": "+error.what());
            }
        }
        db.sql("COMMIT");
        return id;
    } catch (...) {
        db.sql("ROLLBACK");
        throw;
    }
}
void App::importCollection() {
    std::string id;
    if (askCollectionImport(window,[&](const std::wstring& folder) { id=importCollectionFolder(folder); }))
        refreshSets(id);
}

void App::paintMasthead(HDC dc) {
    if (settingsVisible || recycleVisible || notebookPage || problem) return;
    UINT dpi=GetDpiForWindow(window);
    RECT bounds{};
    GetClientRect(window,&bounds);
    bounds.top=pixels(17,dpi);
    bounds.bottom=pixels(89,dpi);
    int saved=SaveDC(dc);
    auto columns=libraryColumns(MulDiv(bounds.right,96,dpi));
    SelectObject(dc,GetStockObject(NULL_PEN));
    SelectObject(dc,GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc,palette().banner);
    drawRoundRect(dc,pixels(columns.left,dpi),pixels(8,dpi),pixels(columns.right,dpi),pixels(98,dpi),pixels(20,dpi),0);
    SelectObject(dc,fontAt(dpi,FontRole::Masthead));
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,palette().heading);
    DrawTextW(dc,L"Local Judge",-1,&bounds,DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    RestoreDC(dc,saved);
}

void App::paintLibraryDetails(HDC dc) const {
    if (recycleVisible || notebookPage || problem || settingsVisible) return;
    RECT client{};
    GetClientRect(window,&client);
    UINT dpi=GetDpiForWindow(window);
    int width=MulDiv(client.right,96,dpi),height=MulDiv(client.bottom,96,dpi);
    auto columns=libraryColumns(width);
    auto rectangle=[&](int left,int top,int right,int bottom) {
        return RECT{pixels(left,dpi),pixels(top,dpi),pixels(right,dpi),pixels(bottom,dpi)};
    };
    int saved=SaveDC(dc);
    auto panel=rectangle(columns.divider,libraryPanelTop,columns.right,height-12);
    SelectObject(dc,libraryPanelBrush);
    SelectObject(dc,GetStockObject(NULL_PEN));
    RECT caption{};
    GetWindowRect(problemsLabel,&caption);
    MapWindowPoints(nullptr,window,(POINT*)&caption,2);
    drawTabbedPanel(dc,panel,pixels(LibraryHeaderTop,dpi),caption.right+pixels(LibraryTabPadding+libraryTabTimerWidth,dpi),dpi);
    SetDCBrushColor(dc,palette().border);
    auto leftDivider=rectangle(columns.left,CollectionDividerTop,columns.divider-LibraryGap,CollectionDividerTop+1);
    FillRect(dc,&leftDivider,(HBRUSH)GetStockObject(DC_BRUSH));
    int rightStart=columns.divider+LibraryPanelInset, rightEnd=columns.right-LibraryPanelInset;
    SetBkMode(dc,TRANSPARENT);
    auto drawEmpty=[&](const wchar_t* text,RECT bounds) {
        SelectObject(dc,fontAt(dpi,FontRole::Normal));
        SetTextColor(dc,palette().muted);
        DrawTextW(dc,text,-1,&bounds,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    };
    bool emptyLibrary=collectionProgress.empty();
    int hintTop=libraryPanelTop+LibraryPanelInset;
    int hintBottom=height-(emptyLibrary ? 24 : LibraryFooter);
    if (emptyLibrary)
        drawEmpty(uiText(L"暂无题集"),rectangle(columns.left,hintTop,columns.divider-LibraryGap,hintBottom));
    if (setId.empty() || problemRows.empty())
        drawEmpty(setId.empty() ? uiText(L"选择左侧题集查看题目") :
                  libraryEditing ? uiText(L"暂无题目") : uiText(L"暂无题目，可从右下角导入"),
                  rectangle(rightStart,hintTop,rightEnd,hintBottom));
    RestoreDC(dc,saved);
}

void App::layoutLibrary(int width,int height,bool visible) {
    bool hasCollections=!collectionProgress.empty();
    bool hasSelection=!setId.empty();
    show(setsLabel,visible);
    show(problemsLabel,visible);
    show(collectionTimerToggle,visible && hasSelection);
    show(sets,visible && hasCollections);
    show(problems,visible && hasSelection && !problemRows.empty());
    if (!visible) toolsMotion={};
    if (!visible || libraryEditing) {
        collectionActionsExpanded=false;
        collectionActionsClosing=false;
        KillTimer(window,CollectionActionsTimer);
    }
    show(add,visible && !libraryEditing && !collectionActionsExpanded);
    for (auto child:{collectionActions,createCollection,cancelCollection,importCollectionButton})
        show(child,visible && !libraryEditing && collectionActionsExpanded);
    show(settings,visible);
    show(toolsButton,visible);
    if (!visible) show(toolsCapsule,false);
    if (!visible) show(editList,false);
    if (!visible) show(recycleButton,false);
    if (!visible) show(allNotebooks,false);
    EnableWindow(editList,hasCollections || libraryEditing);
    show(import,visible && hasSelection && !libraryEditing);
    if (!visible) {
        libraryHeader.valid=false;
        return;
    }
    const auto columns=libraryColumns(width);
    const int leftEnd=columns.divider-LibraryGap;
    const int rightStart=columns.divider+LibraryPanelInset, rightEnd=columns.right-LibraryPanelInset;
    constexpr int gap=8, addWidth=102, buttonWidth=ActionCapsuleHeight;
    constexpr int headingTop=LibraryHeaderTop+8, headingHeight=30;
    const int addX=leftEnd-addWidth;
    const int editX=rightEnd-2*buttonWidth-gap;
    const int toolbarTop=headingTop+(headingHeight-ActionCapsuleHeight)/2;
    const UINT dpi=GetDpiForWindow(window);
    const auto heading=hasSelection ? selectedName(sets) : std::wstring(uiText(L"题目"));
    setFont(setsLabel,FontRole::LibraryHeading);
    auto dc=GetDC(window);
    auto old=SelectObject(dc,fontAt(dpi,FontRole::LibraryTab));
    RECT measured{};
    DrawTextW(dc,heading.c_str(),(int)heading.size(),&measured,DT_CALCRECT|DT_SINGLELINE|DT_NOPREFIX);
    SelectObject(dc,old);
    ReleaseDC(window,dc);
    int desiredWidth=std::max(80,MulDiv(measured.right,96,dpi)+2*LibraryTabPadding+8);
    libraryHeader={columns.divider,editX,desiredWidth,toolbarTop,0,hasSelection,true};
    libraryPanelTop=std::max(LibraryPanelTop,headingTop+headingHeight+6);
    const bool titleChanged=libraryTabTitle!=heading;
    libraryTabTitle=heading;
    put(editList,libraryEditing ? uiText(L"取消") : uiText(L"编辑"));
    place(setsLabel,columns.left,LibraryHeaderTop,addX-columns.left-gap,34);
    place(add,addX,LibraryHeaderTop,addWidth,ActionCapsuleHeight);
    collectionActionsAnchor={addX,addWidth};
    if (collectionActionsExpanded) layoutCollectionActions();
    place(toolsButton,editX,toolbarTop,buttonWidth,ActionCapsuleHeight);
    place(settings,rightEnd-buttonWidth,toolbarTop,buttonWidth,ActionCapsuleHeight);
    layoutLibraryActions();
    if (titleChanged) {
        put(problemsLabel,heading);
        InvalidateRect(problemsLabel,nullptr,FALSE);
    }
    place(sets,columns.left,CollectionListTop,leftEnd-columns.left,height-CollectionListTop-24);
    const int listTop=libraryPanelTop+LibraryPanelInset;
    place(problems,rightStart,listTop,rightEnd-rightStart,height-listTop-LibraryFooter);
    place(import,rightEnd-112,height-53,112,34);
}

void App::layoutLibraryActions() {
    if (!libraryHeader.valid) return;
    const int divider=libraryHeader.divider, editX=libraryHeader.toolsButtonLeft;
    const int desiredWidth=libraryHeader.desiredTabWidth, toolbarTop=libraryHeader.toolbarTop;
    const bool hasSelection=libraryHeader.hasSelection;
    constexpr int gap=8, timerToggleWidth=24;
    constexpr int headingTop=LibraryHeaderTop+8, headingHeight=30;
    const int toolsRight=editX-gap;
    auto timerSpace=[&](bool reserveFullWidth) {
        if (!collectionTimerVisible) return 0;
        int controls=0;
        const bool visible=reserveFullWidth ? stopwatchExpanded : stopwatchControlsMotion.visible(stopwatchExpanded);
        if (visible) {
            const int width=reserveFullWidth ? ActionCapsuleWidth : actionCapsuleWidth(ActionCapsuleWidth,stopwatchControlsMotion);
            controls=width+StopwatchGap;
        }
        return stopwatchWidth+StopwatchGap+controls;
    };
    auto available=[&](bool includeClosing=false) {
        int toolsLimit=editX;
        if (toolsExpanded) toolsLimit=toolsRight-LibraryToolsWidth;
        else if (includeClosing && toolsMotion.visible(false))
            toolsLimit=toolsRight-actionCapsuleWidth(LibraryToolsWidth,toolsMotion);
        const int timerWidth=timerSpace(true);
        const int visibleTimerWidth=includeClosing ? std::max(timerWidth,timerSpace(false)) : timerWidth;
        return toolsLimit-divider-gap-(hasSelection ? timerToggleWidth+visibleTimerWidth : 0);
    };
    while (available()<desiredWidth) {
        struct Expansion { bool* open; unsigned order; };
        Expansion candidates[]={{&toolsExpanded,toolsOrder},{&collectionTimerVisible,collectionTimerOrder},
                                {&stopwatchExpanded,stopwatchOrder}};
        Expansion* oldest=nullptr;
        int count=0;
        for (auto& candidate:candidates) {
            if (candidate.open==&collectionTimerVisible && stopwatchExpanded) continue;
            if (*candidate.open && (candidate.open==&toolsExpanded || hasSelection)) {
                ++count;
                if (!oldest || candidate.order<oldest->order) oldest=&candidate;
            }
        }
        if (!oldest || (count==1 && available()>=80)) break;
        *oldest->open=false;
        if (oldest->open==&toolsExpanded) toolsMotion={};
        if (oldest->open==&stopwatchExpanded) stopwatchControlsMotion={};
        if (oldest->open==&collectionTimerVisible) {
            stopwatchExpanded=false;
            stopwatchControlsMotion={};
            RemovePropW(collectionTimerToggle,L"LJExpanded");
            InvalidateRect(collectionTimerToggle,nullptr,FALSE);
        }
    }
    if (available(true)<80) {
        if (!toolsExpanded) toolsMotion={};
        if (!stopwatchExpanded) stopwatchControlsMotion={};
    }
    int timerWidth=timerSpace(false);
    libraryTabTimerWidth=hasSelection ? timerWidth+timerToggleWidth : 0;
    const int tabWidth=std::min(desiredWidth,std::max(80,available(true)));
    libraryHeader.tabRight=divider+tabWidth+libraryTabTimerWidth;
    // A different width also changes where DrawText places the ellipsis.
    place(problemsLabel,divider+LibraryTabPadding,headingTop,tabWidth-2*LibraryTabPadding,headingHeight,SWP_NOCOPYBITS);
    if (hasSelection) {
        int timerLeft=divider+tabWidth-LibraryTabPadding+8;
        layoutStopwatch(timerLeft,toolbarTop,collectionTimerVisible);
        place(collectionTimerToggle,timerLeft+timerWidth-4,toolbarTop,timerToggleWidth,ActionCapsuleHeight);
    }
    const bool toolsVisible=toolsMotion.visible(toolsExpanded);
    if (toolsVisible) {
        const int width=actionCapsuleWidth(LibraryToolsWidth,toolsMotion);
        layoutActionCapsule(toolsCapsule,toolsRight-width,toolbarTop,width,{recycleButton,editList,allNotebooks});
    }
    for (auto control : {toolsCapsule,editList,recycleButton,allNotebooks}) show(control,toolsVisible);
}

namespace {
void placeRoundAction(HWND button,int left,int top,int edgePadding=1) {
    RECT before{};
    GetClientRect(button,&before);
    const int size=pixels(ActionCircleSize,GetDpiForWindow(button));
    place(button,left,top,ActionCircleSize,ActionCircleSize,SWP_NOCOPYBITS);
    if (before.right!=size || before.bottom!=size) {
        // Leave the antialiased edge visible while clipping the native button's corners.
        auto region=CreateEllipticRgn(-edgePadding,-edgePadding,size+edgePadding,size+edgePadding);
        if (region && !SetWindowRgn(button,region,TRUE)) DeleteObject(region);
    }
}
}

int App::CapsuleMotion::phase(ULONGLONG now) const {
    const int elapsed=(int)std::min<ULONGLONG>(ActionCapsuleDuration,now-started);
    return std::clamp(from+direction*elapsed,0,ActionCapsuleDuration);
}
void App::setActionCapsule(bool& expanded,CapsuleMotion& motion,bool open) {
    if (expanded==open) return;
    const int from=motion.started ? motion.shown : expanded ? ActionCapsuleDuration : 0;
    expanded=open;
    const int target=open ? ActionCapsuleDuration : 0;
    if (from!=target && SetTimer(window,ActionCapsulesTimer,15,nullptr))
        motion={GetTickCount64(),from,open ? 1 : -1,from};
    else motion={};
}
int App::animatedCapsuleTravel(int distance,int phase) {
    const int left=ActionCapsuleDuration-phase;
    const int square=ActionCapsuleDuration*ActionCapsuleDuration;
    // Keep a linear component so the first frame of a reversal moves visibly.
    return MulDiv(distance,phase*ActionCapsuleDuration+square-left*left,2*square);
}
int App::actionCapsuleWidth(int full,const CapsuleMotion& motion) {
    if (!motion.started) return full;
    return ActionCapsuleHeight+animatedCapsuleTravel(full-ActionCapsuleHeight,motion.shown);
}
void App::layoutActionCapsule(HWND shell,int x,int y,int width,std::initializer_list<HWND> actions) {
    place(shell,x,y,width,ActionCapsuleHeight,SWP_NOCOPYBITS);
    const int travel=width-2*ActionCircleInset-ActionCircleSize;
    const int gaps=(int)actions.size()-1;
    int index=0;
    for (HWND action:actions)
        placeRoundAction(action,x+ActionCircleInset+index++*travel/gaps,y+ActionCircleInset);
}
void App::layoutLibraryHeaderFrame() {
    const int previousRight=libraryHeader.tabRight;
    layoutLibraryActions();
    const int nextRight=libraryHeader.tabRight;
    if (previousRight==nextRight) return;
    const auto dpi=GetDpiForWindow(window);
    RECT dirty{pixels(std::min(previousRight,nextRight)-20,dpi),pixels(LibraryHeaderTop-2,dpi),
               pixels(std::max(previousRight,nextRight)+20,dpi),pixels(libraryPanelTop+2,dpi)};
    InvalidateRect(window,&dirty,FALSE);
}
void App::animateActionCapsules() {
    const bool library=!problem && !settingsVisible && !recycleVisible && !notebookPage;
    const bool toolsFrame=toolsMotion.started && library;
    const bool timerFrame=stopwatchControlsMotion.started && IsWindowVisible(stopwatchCapsule);
    const auto now=GetTickCount64();
    auto step=[&](CapsuleMotion& motion,bool active,bool expanded) {
        if (active) {
            motion.shown=motion.phase(now);
            if (motion.shown!=(expanded ? ActionCapsuleDuration : 0)) return;
        }
        motion={};
    };
    step(toolsMotion,toolsFrame,toolsExpanded);
    step(stopwatchControlsMotion,timerFrame,stopwatchExpanded);
    if (library && (toolsFrame || timerFrame)) layoutLibraryHeaderFrame();
    else if (problem && timerFrame) layoutStopwatch(stopwatchAnchor.x,stopwatchAnchor.y,true);
    if (!toolsMotion.started && !stopwatchControlsMotion.started) KillTimer(window,ActionCapsulesTimer);
}

void App::layoutCollectionActions() {
    constexpr int duration=ActionCapsuleDuration;
    const int elapsed=collectionActionsStart ?
        (int)std::min<ULONGLONG>(duration,GetTickCount64()-collectionActionsStart) : duration;
    const int phase=std::clamp(collectionActionsFrom+(collectionActionsClosing ? -elapsed : elapsed),0,duration);
    collectionActionsShown=phase;
    if (collectionActionsClosing && phase==0) {
        const auto focus=GetFocus();
        bool restoreFocus=false;
        for (auto control:{collectionActions,createCollection,cancelCollection,importCollectionButton}) {
            restoreFocus=restoreFocus || focus==control;
            show(control,false);
        }
        collectionActionsExpanded=collectionActionsClosing=false;
        KillTimer(window,CollectionActionsTimer);
        show(add,true);
        if (restoreFocus) SetFocus(add);
        return;
    }
    const int x=collectionActionsAnchor.x, width=collectionActionsAnchor.y;
    const int travel=(width-ActionCircleSize)/2-ActionCircleInset;
    const int offset=animatedCapsuleTravel(travel,phase);
    const int center=x+(width-ActionCircleSize)/2;
    const int top=LibraryHeaderTop+ActionCircleInset;
    place(collectionActions,x,LibraryHeaderTop,width,ActionCapsuleHeight);
    constexpr int edgePadding=3;
    placeRoundAction(createCollection,center-offset,top,edgePadding);
    placeRoundAction(cancelCollection,center,top,edgePadding);
    placeRoundAction(importCollectionButton,center+offset,top,edgePadding);
    if (phase==duration && !collectionActionsClosing) {
        collectionActionsStart=0;
        KillTimer(window,CollectionActionsTimer);
    }
}
void App::animateCollectionActions() {
    if (collectionActionsExpanded) layoutCollectionActions();
    else KillTimer(window,CollectionActionsTimer);
}

bool App::fitsCollectionName(const std::wstring& name,int widthMultiplier) const {
    UINT dpi=GetDpiForWindow(window);
    RECT frame{};
    AdjustWindowRectExForDpi(&frame,WS_OVERLAPPEDWINDOW,FALSE,0,dpi);
    int smallestClient=MulDiv(pixels(MinimumWindowWidth,dpi)-(frame.right-frame.left),96,dpi);
    auto columns=libraryColumns(smallestClient);
    int available=collectionTitleWidth(columns.divider-LibraryGap-columns.left,dpi);
    HDC dc=GetDC(window);
    auto old=SelectObject(dc,fontAt(dpi,FontRole::CollectionTitle));
    RECT measured{};
    DrawTextW(dc,name.c_str(),(int)name.size(),&measured,DT_CALCRECT|DT_SINGLELINE|DT_NOPREFIX);
    SelectObject(dc,old);
    ReleaseDC(window,dc);
    return measured.right<=available*widthMultiplier;
}

std::optional<std::string> App::saveCollectionName(const wchar_t* caption,const std::wstring& initial,std::string id) {
    Form form{initial,L"",uiText(L"题集名称"),nullptr,false,false};
    form.validateFirst=[this](std::wstring& name)->const wchar_t* {
        auto start=name.find_first_not_of(L" \t");
        if (start==std::wstring::npos) return uiText(L"请输入题集名称");
        name=name.substr(start,name.find_last_not_of(L" \t")-start+1);
        return fitsCollectionName(name) ? nullptr : uiText(L"名称过长");
    };
    form.saveFirst=[this,&id](const std::wstring& name)->const wchar_t* {
        try {
            auto value=literal(utf8(name));
            auto duplicate="SELECT 1 FROM collections WHERE name="+value;
            if (id.empty()) {
                auto rows=db.sql("INSERT INTO collections(name) SELECT "+value+" WHERE NOT EXISTS("+duplicate+");"
                                 "SELECT changes(),last_insert_rowid()");
                if (rows[0][0]=="0") return uiText(L"已有同名题集");
                id=rows[0][1];
            } else {
                for (const auto& entry:pendingNames)
                    if (entry.first!=id && entry.second==utf8(name)) return uiText(L"已有同名题集");
                if (!db.sql(duplicate+" AND id<>"+id).empty()) return uiText(L"已有同名题集");
                pendingNames[id]=utf8(name);
            }
            return nullptr;
        } catch (const std::exception&) {
            return uiText(L"无法保存题集名称，请重试");
        }
    };
    if (!ask(window,caption,form)) return {};
    return id;
}

void App::renameRow(HWND list,int index) {
    if (list!=sets || !libraryEditing || settingsVisible || problem || running) return;
    auto key=SendMessageW(list,LB_GETITEMDATA,index,0);
    if (key==LB_ERR) return;
    auto rows=db.sql("SELECT name FROM collections WHERE id="+std::to_string(key));
    if (rows.empty()) return;
    auto id=std::to_string(key);
    auto pending=pendingNames.find(id);
    if (!saveCollectionName(uiText(L"重命名题集"),wide(pending==pendingNames.end() ? rows[0][0] : pending->second),id)) return;
    auto top=SendMessageW(list,LB_GETTOPINDEX,0,0);
    loadCollections(setId);
    SendMessageW(list,LB_SETTOPINDEX,top,0);
    layout();
}

void App::editProblemNote(HWND list,int index) {
    if (list!=problems || libraryEditing || problem || settingsVisible || running ||
        index<0 || (size_t)index>=problemRows.size()) return;
    auto& row=problemRows[index];
    auto note=editNote(row.id,row.note);
    if (!note) return;
    row.note=std::move(*note);
    RECT bounds{};
    if (SendMessageW(list,LB_GETITEMRECT,index,(LPARAM)&bounds)!=LB_ERR)
        InvalidateRect(list,&bounds,FALSE);
}

std::optional<std::wstring> App::editNote(const std::string& id,const std::wstring& initial) {
    Form form{initial,L"",uiText(L"题目备注"),nullptr,false,false};
    form.validateFirst=[this](std::wstring& note)->const wchar_t* {
        auto start=note.find_first_not_of(L" \t");
        note=start==std::wstring::npos ? L"" : note.substr(start,note.find_last_not_of(L" \t")-start+1);
        return fitsCollectionName(note,2) ? nullptr : uiText(L"备注过长");
    };
    form.saveFirst=[this,&id](const std::wstring& note)->const wchar_t* {
        try {
            db.sql("UPDATE problems SET note="+literal(utf8(note))+" WHERE deleted=0 AND id="+id);
            return nullptr;
        } catch (const std::exception&) {
            return uiText(L"无法保存备注，请重试");
        }
    };
    if (!ask(window,uiText(L"题目备注"),form)) return std::nullopt;
    return std::move(form.first);
}

void App::toggleProblemStar(HWND list,int index) {
    if (list!=problems && list!=notebookProblems) return;
    auto& rows=list==notebookProblems ? notebookRows : problemRows;
    if (index<0 || (size_t)index>=rows.size() || settingsVisible) return;
    auto& row=rows[index];
    auto result=db.sql("UPDATE problems SET starred=1-starred WHERE id="+row.id+
                       "; SELECT starred FROM problems WHERE id="+row.id);
    if (result.empty()) return;
    row.starred=result[0][0]=="1";
    RECT bounds{};
    if (SendMessageW(list,LB_GETITEMRECT,index,(LPARAM)&bounds)!=LB_ERR)
        InvalidateRect(list,&bounds,FALSE);
    if (row.id==problemId) {
        taskStarred=row.starred;
        put(taskStar,taskStarred ? uiText(L"取消星标") : uiText(L"添加星标"));
        InvalidateRect(taskStar,nullptr,FALSE);
    }
}

void App::deleteRow(HWND list,int index) {
    bool collection = list==sets;
    if (!libraryEditing || running || problem || settingsVisible ||
        (!collection && (list!=problems || setId.empty()))) return;
    auto key=SendMessageW(list,LB_GETITEMDATA,index,0);
    if (key==LB_ERR) return;
    auto n=SendMessageW(list,LB_GETTEXTLEN,index,0);
    if (n<0) return;
    std::wstring name(n+1,0);
    SendMessageW(list,LB_GETTEXT,index,(LPARAM)name.data());
    name.resize(n);
    bool en=englishUi();
    auto prompt=collection ? (en ? L"Delete “"+name+L"” and move all of its problems to the Recycle Bin?"
                                 : L"删除题集「"+name+L"」，并将其中所有题目移入回收站？")
                           : (en ? L"Move “"+name+L"” to the Recycle Bin?" : L"将「"+name+L"」移入回收站？");
    if (!confirmRemoval(window,collection ? uiText(L"删除题集") : uiText(L"删除题目"),prompt)) return;
    (collection ? pendingCollections : pendingProblems).insert(std::to_string(key));
    refreshSets(setId);
}

void App::finishLibraryEditing(bool commit) {
    if (!libraryEditing) return;
    if (commit) {
        SYSTEMTIME now{};
        GetLocalTime(&now);
        char date[16]{};
        std::snprintf(date,sizeof(date),"%04u-%02u-%02u",(unsigned)now.wYear,(unsigned)now.wMonth,(unsigned)now.wDay);
        auto mark="UPDATE problems SET deleted=1, deleted_date="+literal(date)+" WHERE deleted=0 AND ";
        db.sql("BEGIN IMMEDIATE");
        try {
            for (const auto& entry:pendingNames)
                db.sql("UPDATE collections SET name="+literal(entry.second)+" WHERE id="+entry.first);
            for (const auto& id:pendingProblems) db.sql(mark+"id="+id);
            for (const auto& id:pendingCollections) {
                db.sql(mark+"collection="+id);
                db.sql("UPDATE collections SET hidden=1 WHERE id="+id);
            }
            db.sql("DELETE FROM collections WHERE hidden=1 AND NOT EXISTS "
                   "(SELECT 1 FROM problems WHERE collection=collections.id)");
            db.sql("COMMIT");
        } catch (...) {
            db.sql("ROLLBACK");
            throw;
        }
    }
    pendingNames.clear();
    pendingCollections.clear();
    pendingProblems.clear();
    setLibraryEditing(false);
    refreshSets(commit ? setId : originalEditSet);
    SetFocus(toolsButton);
}

void App::refreshRecycleActions() {
    bool selected=recycleSelecting && !recycleSelected.empty();
    EnableWindow(recycleRestore,selected);
    EnableWindow(recycleDelete,selected);
}

void App::setRecycleSelecting(bool selecting) {
    recycleSelecting=selecting;
    recycleSelected.clear();
    if (selecting) SetPropW(recycleList,L"LJRecycleSelecting",(HANDLE)1);
    else RemovePropW(recycleList,L"LJRecycleSelecting");
    put(recycleSelect,selecting ? uiText(L"取消") : (englishUi() ? L"Select" : L"选择"));
    refreshRecycleActions();
    InvalidateRect(recycleList,nullptr,FALSE);
}

void App::toggleRecycleRow(int index) {
    if (!recycleVisible || !recycleSelecting || index<0 || (size_t)index>=recycleEntries.size()) return;
    const auto& id=recycleEntries[index][0];
    if (!recycleSelected.erase(id)) recycleSelected.insert(id);
    refreshRecycleActions();
    InvalidateRect(recycleList,nullptr,FALSE);
}

void App::paintPageCard(HDC dc) const {
    if (IsRectEmpty(&pageCard)) return;
    int saved=SaveDC(dc);
    SelectObject(dc,GetStockObject(DC_BRUSH));
    SelectObject(dc,GetStockObject(NULL_PEN));
    SetDCBrushColor(dc,pageCardColor());
    drawRoundRect(dc,pageCard.left,pageCard.top,pageCard.right,pageCard.bottom,
                  pixels(26,GetDpiForWindow(window)),0);
    RestoreDC(dc,saved);
}

void App::paintRecyclePanel(HDC dc) const {
    if (!recycleVisible) return;
    int saved=SaveDC(dc);
    SelectObject(dc,libraryPanelBrush);
    SelectObject(dc,GetStockObject(NULL_PEN));
    drawRoundRect(dc,recyclePanel.left,recyclePanel.top,recyclePanel.right,recyclePanel.bottom,
                  pixels(24,GetDpiForWindow(window)),0);
    RestoreDC(dc,saved);
}

void App::showRecycleBin() {
    recycleEntries=db.sql("SELECT p.id,p.title,c.name,p.deleted_date FROM problems p JOIN collections c ON c.id=p.collection "
                          "WHERE p.deleted=1 ORDER BY p.deleted_date DESC,c.id,p.id");
    fill(recycleList,recycleEntries,{});
    bool en=englishUi();
    put(recycleEmpty,en ? L"The Recycle Bin is empty." : L"回收站为空");
    put(recycleRestore,en ? L"Restore" : L"恢复");
    put(recycleDelete,en ? L"Delete Permanently" : L"彻底删除");
    setRecycleSelecting(false);
    recycleVisible=true;
    layout();
    SetFocus(recycleEntries.empty() ? back : recycleList);
}

void App::recycleAction(bool permanent) {
    if (recycleSelected.empty()) return;
    std::string ids;
    for (const auto& id:recycleSelected) {
        if (!ids.empty()) ids+=',';
        ids+=id;
    }
    auto where=" WHERE deleted=1 AND id IN ("+ids+")";
    if (permanent) {
        bool en=englishUi();
        auto prompt=en ? L"Permanently delete the selected problems and their drafts and submissions?"
                       : L"彻底删除选中的题目及其草稿和提交记录？";
        if (!confirmRemoval(window,en ? L"Delete Permanently" : L"彻底删除",prompt)) return;
    }
    db.sql("BEGIN IMMEDIATE");
    try {
        if (permanent) {
            db.sql("DELETE FROM problems"+where);
            db.sql("DELETE FROM collections WHERE hidden=1 AND NOT EXISTS "
                   "(SELECT 1 FROM problems WHERE collection=collections.id)");
        } else {
            db.sql("UPDATE collections SET hidden=0 WHERE id IN (SELECT collection FROM problems"+where+")");
            db.sql("UPDATE problems SET deleted=0, deleted_date=''"+where);
        }
        db.sql("COMMIT");
    } catch (...) {
        db.sql("ROLLBACK");
        throw;
    }
    if (permanent)
        for (const auto& id:recycleSelected) stopwatches.erase(id);
    showRecycleBin();
}

void App::draw(const DRAWITEMSTRUCT& item) const {
    if (item.hwndItem==notebookProblems && item.itemID<notebookRows.size()) {
        const auto& row=notebookRows[item.itemID];
        drawItem(item,row.completion,row.difficulty,nullptr,row.starred);
        return;
    }
    if (item.hwndItem==recycleList) {
        FillRect(item.hDC,&item.rcItem,libraryPanelBrush);
        if (item.itemID>=recycleEntries.size()) return;
        const auto& row=recycleEntries[item.itemID];
        UINT dpi=GetDpiForWindow(recycleList);
        RECT card=item.rcItem;
        InflateRect(&card,-pixels(2,dpi),-pixels(3,dpi));
        int saved=SaveDC(item.hDC);
        SelectObject(item.hDC,GetStockObject(NULL_PEN));
        SelectObject(item.hDC,GetStockObject(DC_BRUSH));
        bool chosen=recycleSelected.count(row[0])!=0;
        SetDCBrushColor(item.hDC,chosen ? palette().selected : palette().paper);
        drawRoundRect(item.hDC,card.left,card.top,card.right,card.bottom,pixels(18,dpi),0);
        InflateRect(&card,-pixels(14,dpi),0);
        if (recycleSelecting) {
            auto circle=recycleSelectionBounds(item.rcItem,dpi);
            SetDCBrushColor(item.hDC,chosen ? palette().primary : palette().button);
            drawOval(item.hDC,circle.left,circle.top,circle.right,circle.bottom);
            if (chosen) {
                int cx=(circle.left+circle.right)/2,cy=(circle.top+circle.bottom)/2;
                int d=pixels(8,dpi);
                SetDCBrushColor(item.hDC,palette().onPrimary);
                RECT dot{cx-d/2,cy-d/2,cx+(d+1)/2,cy+(d+1)/2};
                drawOval(item.hDC,dot.left,dot.top,dot.right,dot.bottom);
            }
            card.right=circle.left-pixels(12,dpi);
        }
        int rightColumn=std::min((int)(card.right-card.left)/2,pixels(280,dpi));
        int split=card.right-rightColumn;
        RECT name{card.left,card.top,split-pixels(12,dpi),card.bottom};
        int middle=(card.top+card.bottom)/2;
        RECT date{split,card.top+pixels(3,dpi),card.right,middle+pixels(1,dpi)};
        RECT source{split,middle,card.right,card.bottom-pixels(3,dpi)};
        constexpr UINT textFlags=DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX;
        SetBkMode(item.hDC,TRANSPARENT);
        SelectObject(item.hDC,fontAt(dpi,FontRole::Normal));
        SetTextColor(item.hDC,palette().heading);
        auto titleText=wide(row[1]);
        DrawTextW(item.hDC,titleText.c_str(),-1,&name,textFlags|DT_LEFT);
        auto dateText=row[3].empty() ? std::wstring(L"—") : wide(row[3]);
        SelectObject(item.hDC,fontAt(dpi,FontRole::RecycleDate));
        SetTextColor(item.hDC,palette().muted);
        DrawTextW(item.hDC,dateText.c_str(),-1,&date,textFlags|DT_RIGHT);
        SelectObject(item.hDC,fontAt(dpi,FontRole::Difficulty));
        SetTextColor(item.hDC,palette().muted);
        auto sourceText=(englishUi() ? L"From: " : L"来自：")+wide(row[2]);
        DrawTextW(item.hDC,sourceText.c_str(),-1,&source,textFlags|DT_RIGHT);
        RestoreDC(item.hDC,saved);
    } else if (item.hwndItem==problemsLabel) {
        drawBuffered(item.hDC,item.rcItem,[&](HDC dc) {
            FillRect(dc,&item.rcItem,libraryPanelBrush);
            auto old=SelectObject(dc,fontAt(GetDpiForWindow(problemsLabel),FontRole::LibraryTab));
            SetBkMode(dc,TRANSPARENT);
            SetTextColor(dc,palette().heading);
            RECT bounds=item.rcItem;
            DrawTextW(dc,libraryTabTitle.c_str(),-1,&bounds,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
            SelectObject(dc,old);
        });
    } else if (item.hwndItem==taskDifficulty && problem) {
        drawBuffered(item.hDC,item.rcItem,[&](HDC dc) {
            FillRect(dc,&item.rcItem,backgroundBrush);
            drawDifficulty(dc,item.rcItem,GetDpiForWindow(taskDifficulty),problem->difficulty);
        });
    } else if (item.hwndItem==taskStar) {
        drawBuffered(item.hDC,item.rcItem,[&](HDC dc) {
            FillRect(dc,&item.rcItem,backgroundBrush);
            bool hot=GetPropW(taskStar,L"LJHover") || ((item.itemState&ODS_FOCUS) && !(item.itemState&ODS_NOFOCUSRECT));
            drawStar(dc,item.rcItem,GetDpiForWindow(taskStar),taskStarred,hot);
        });
    } else if (item.hwndItem==outputSurface) {
        drawBuffered(item.hDC,item.rcItem,[&](HDC dc) {
            RECT bounds=item.rcItem;
            FillRect(dc,&bounds,paperBrush);
            if (waitingForOutput()) {
                int saved=SaveDC(dc);
                SelectObject(dc,fontAt(GetDpiForWindow(outputSurface),FontRole::Normal));
                SetBkMode(dc,TRANSPARENT);
                SetTextColor(dc,palette().muted);
                DrawTextW(dc,lastResult.c_str(),-1,&bounds,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
                RestoreDC(dc,saved);
            } else {
                bounds.bottom=std::min(bounds.bottom,bounds.top+pixels(34,GetDpiForWindow(outputSurface)));
                FillRect(dc,&bounds,backgroundBrush);
            }
        });
    } else if (item.hwndItem==sets && item.itemID<collectionProgress.size()) {
        drawItem(item,Completion::Unsolved,0,&collectionProgress[item.itemID]);
    } else if (item.hwndItem==problems && item.itemID<problemRows.size()) {
        const auto& row=problemRows[item.itemID];
        drawItem(item,row.completion,row.difficulty,nullptr,row.starred,row.note,problemStopwatchText((int)item.itemID));
    } else drawItem(item);
}

} // namespace lj
