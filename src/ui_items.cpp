#include "ui_internal.hpp"
#include <windowsx.h>
#include <commctrl.h>
#include <algorithm>
#include <cmath>
#include <new>

namespace ljui {

RECT deleteBounds(RECT row, UINT dpi) {
    row.right -= pixels(12,dpi);
    row.left = row.right - pixels(36,dpi);
    row.top += pixels(7,dpi);
    row.bottom -= pixels(7,dpi);
    return row;
}
static RECT renameBounds(RECT remove,UINT dpi) {
    remove.right=remove.left;
    remove.left-=pixels(36,dpi);
    return remove;
}
static RECT problemDeleteBounds(RECT row,UINT dpi) {
    auto bounds=deleteBounds(row,dpi);
    OffsetRect(&bounds,pixels(20,dpi),0);
    return bounds;
}
static RECT collectionDeleteBounds(RECT row,UINT dpi) {
    auto bounds=deleteBounds(row,dpi);
    int height=pixels(30,dpi);
    int center=(bounds.top+bounds.bottom)/2-pixels(9,dpi);
    bounds.top=center-height/2;
    bounds.bottom=bounds.top+height;
    return bounds;
}
constexpr int CollectionRowPadding=16, CollectionFolderColumn=47, CollectionRowTrailing=12;
constexpr int ProblemNumberPoints=11, ProblemStatusColumn=22;
static RECT problemContentBounds(RECT row,UINT dpi) {
    row.left+=pixels(10,dpi);
    row.right-=pixels(16,dpi);
    return row;
}
static int problemStatusLeft(HDC dc,HWND list,const RECT& content,UINT dpi) {
    int digits=1;
    for (auto count=SendMessageW(list,LB_GETCOUNT,0,0);count>=10;count/=10) ++digits;
    auto font=SelectObject(dc,fontAt(dpi,FontRole::Code,ProblemNumberPoints));
    SIZE digit{};
    GetTextExtentPoint32W(dc,L"0",1,&digit);
    SelectObject(dc,font);
    return content.left+1+digits*digit.cx+pixels(9,dpi);
}
static std::wstring listLabel(HWND list,UINT index) {
    auto length=SendMessageW(list,LB_GETTEXTLEN,index,0);
    if (length==LB_ERR) return {};
    std::wstring text(length+1,0);
    SendMessageW(list,LB_GETTEXT,index,(LPARAM)text.data());
    text.resize(length);
    return text;
}
static RECT problemRatingBounds(const RECT& row,UINT dpi,bool hideDifficulty,bool compact=false) {
    int right=row.right-pixels(compact ? 8 : 28,dpi);
    if (hideDifficulty) return {right,row.top,right,row.bottom};
    int height=pixels(DifficultyHeight,dpi);
    int top=(row.top+row.bottom-height)/2;
    return {right-pixels(DifficultyWidth,dpi),top,right,top+height};
}
static RECT difficultyIconBounds(const RECT& capsule,UINT dpi) {
    int size=pixels(22,dpi);
    int left=capsule.left+pixels(4,dpi);
    int top=(capsule.top+capsule.bottom-size)/2;
    return {left,top,left+size,top+size};
}
namespace {
constexpr ULONGLONG CollectionScrollDuration=115;
struct CollectionScroll {
    bool ownsViewport=false;
    bool draggingThumb=false;
    int wheelRemainder=0;
    double from=0,position=0,target=0;
    ULONGLONG started=0;

    void advance(ULONGLONG now) {
        double time=std::clamp(double(now-started)/CollectionScrollDuration,0.0,1.0);
        double rest=1-time;
        position=target+(from-target)*rest*rest*rest;
    }
};
CollectionScroll* collectionScroll(HWND list) {
    return reinterpret_cast<CollectionScroll*>(GetPropW(list,L"LJCollectionScroll"));
}
void releaseCollectionViewport(HWND list,CollectionScroll& scroll) {
    if (!scroll.ownsViewport) return;
    scroll.ownsViewport=false;
    scroll.draggingThumb=false;
    KillTimer(list,CollectionScrollTimer);
    int rowHeight=(int)SendMessageW(list,LB_GETITEMHEIGHT,0,0);
    if (rowHeight>0) {
        bool visible=(GetWindowLongPtrW(list,GWL_STYLE)&WS_VISIBLE)!=0;
        if (visible) SendMessageW(list,WM_SETREDRAW,FALSE,0);
        SendMessageW(list,LB_SETTOPINDEX,(WPARAM)(scroll.position/rowHeight+0.5),0);
        if (visible) SendMessageW(list,WM_SETREDRAW,TRUE,0);
        SetScrollPos(list,SB_VERT,(int)SendMessageW(list,LB_GETTOPINDEX,0,0),TRUE);
    }
    InvalidateRect(list,nullptr,FALSE);
}
void paintCollectionViewport(HWND list,const CollectionScroll* scroll,HDC target=nullptr) {
    auto draw=[&](HDC dc) {
        RECT area{};
        GetClientRect(list,&area);
        int id=GetDlgCtrlID(list);
        FillRect(dc,&area,id==VersionRows ? paperBrush : (id==Problems || id==NotebookProblems || id==RecycleList) ? libraryPanelBrush : backgroundBrush);
        int rowHeight=(int)SendMessageW(list,LB_GETITEMHEIGHT,0,0);
        int count=(int)SendMessageW(list,LB_GETCOUNT,0,0);
        if (rowHeight<=0 || count<=0) return;
        int pixel=scroll && scroll->ownsViewport ? (int)std::round(scroll->position)
                  : rowHeight*(int)SendMessageW(list,LB_GETTOPINDEX,0,0);
        int first=pixel/rowHeight;
        auto selected=SendMessageW(list,LB_GETCURSEL,0,0);
        auto focused=GetFocus()==list ? SendMessageW(list,LB_GETCARETINDEX,0,0) : LB_ERR;
        bool hideFocus=(SendMessageW(list,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)!=0;
        for (int row=first, y=first*rowHeight-pixel;row<count && y<area.bottom;++row,y+=rowHeight) {
            DRAWITEMSTRUCT item{};
            item.CtlType=ODT_LISTBOX;
            item.CtlID=id;
            item.itemID=row;
            item.itemAction=ODA_DRAWENTIRE;
            item.itemState=(row==selected ? ODS_SELECTED : 0)|(row==focused ? ODS_FOCUS : 0)|
                           (hideFocus ? ODS_NOFOCUSRECT : 0)|(!IsWindowEnabled(list) ? ODS_DISABLED : 0);
            item.hwndItem=list;
            item.hDC=dc;
            item.rcItem={0,y,area.right,y+rowHeight};
            item.itemData=(ULONG_PTR)SendMessageW(list,LB_GETITEMDATA,row,0);
            SendMessageW(GetParent(list),WM_DRAWITEM,id,(LPARAM)&item);
        }
    };
    if (target) draw(target);
    else paintBufferedClient(list,draw);
}
int listRowAt(HWND list,LPARAM position,RECT& row) {
    auto* scroll=collectionScroll(list);
    if (scroll && scroll->ownsViewport) {
        GetClientRect(list,&row);
        POINT cursor{GET_X_LPARAM(position),GET_Y_LPARAM(position)};
        if (!PtInRect(&row,cursor)) return -1;
        int height=(int)SendMessageW(list,LB_GETITEMHEIGHT,0,0);
        if (height<=0) return -1;
        int offset=(int)std::round(scroll->position);
        int index=(cursor.y+offset)/height;
        if (index>=SendMessageW(list,LB_GETCOUNT,0,0)) return -1;
        row.top=index*height-offset;
        row.bottom=row.top+height;
        return index;
    }
    auto hit=SendMessageW(list,LB_ITEMFROMPOINT,0,position);
    if (HIWORD(hit) || SendMessageW(list,LB_GETITEMRECT,LOWORD(hit),(LPARAM)&row)==LB_ERR) return -1;
    return LOWORD(hit);
}
}
static RECT noteButtonBounds(const RECT& rating,UINT dpi,bool notebook=false) {
    int shift=notebook ? 0 : pixels(32,dpi);
    return {rating.left-pixels(36,dpi)-shift,rating.top,rating.left-pixels(6,dpi)-shift,rating.bottom};
}

static int noteStart(HDC dc,const RECT& row,UINT dpi) {
    SIZE characters{};
    GetTextExtentPoint32W(dc,L"备",1,&characters);
    return row.left+(row.right-row.left)/2-characters.cx-pixels(32,dpi);
}

RECT recycleSelectionBounds(RECT row,UINT dpi) {
    int size=pixels(26,dpi);
    int right=row.right-pixels(16,dpi);
    int top=(row.top+row.bottom-size)/2;
    return {right-size,top,right,top+size};
}

static RECT versionActionBounds(RECT row,UINT dpi,bool load) {
    int size=pixels(30,dpi);
    int right=row.right-pixels(load ? 14 : 52,dpi);
    int top=(row.top+row.bottom-size)/2;
    return {right-size,top,right,top+size};
}

static DWORD rowActionHit(HWND list, LPARAM position,RECT* noteAnchor=nullptr) {
    bool editing=GetPropW(list,L"LJEditing")!=nullptr;
    bool compact=GetDlgCtrlID(list)==NotebookProblems;
    bool problems=GetDlgCtrlID(list)==Problems || compact;
    bool recycle=GetDlgCtrlID(list)==RecycleList;
    bool versions=GetDlgCtrlID(list)==VersionRows;
    if (!editing && !problems && !recycle && !versions) return 0;
    RECT row{};
    int index=listRowAt(list,position,row);
    if (index<0) return 0;
    UINT dpi=GetDpiForWindow(list);
    if (problems) row=problemContentBounds(row,dpi);
    POINT cursor{GET_X_LPARAM(position),GET_Y_LPARAM(position)};
    if (versions) {
        auto load=versionActionBounds(row,dpi,true);
        auto remove=versionActionBounds(row,dpi,false);
        if (PtInRect(&load,cursor)) return MAKELONG(index+1,LoadVersionRow);
        if (PtInRect(&remove,cursor)) return MAKELONG(index+1,DeleteVersionRow);
        return 0;
    }
    if (recycle) {
        auto circle=recycleSelectionBounds(row,dpi);
        return GetPropW(list,L"LJRecycleSelecting") && PtInRect(&circle,cursor)
             ? MAKELONG(index+1,SelectRecycleRow) : 0;
    }
    if (editing) {
        RECT remove=problems ? problemDeleteBounds(row,dpi) : collectionDeleteBounds(row,dpi);
        if (PtInRect(&remove,cursor)) return MAKELONG(index+1,DeleteRow);
        RECT rename=renameBounds(remove,dpi);
        if (!problems && PtInRect(&rename,cursor)) return MAKELONG(index+1,RenameRow);
    }
    if (problems) {
        HDC dc=GetDC(list);
        if (!dc) return 0;
        auto old=SelectObject(dc,fontAt(dpi,FontRole::Normal));
        auto rating=problemRatingBounds(row,dpi,GetPropW(list,L"LJHideDifficulty")!=nullptr,compact);
        RECT title{problemStatusLeft(dc,list,row,dpi)+pixels(ProblemStatusColumn,dpi),row.top,
                   rating.left-pixels(12,dpi),row.bottom};
        if (!compact) {
            title.right=std::min<LONG>(title.right,noteStart(dc,row,dpi)+(GetPropW(list,L"LJHideDifficulty") ? pixels(42,dpi) : 0));
            if (SendMessageW(GetParent(list),HasProblemStopwatch,index,0)) title.right-=pixels(82,dpi);
        }
        auto star=problemStarBounds(dc,title,listLabel(list,index),dpi);
        SelectObject(dc,old);
        ReleaseDC(list,dc);
        if (noteAnchor && PtInRect(&rating,cursor)) {
            *noteAnchor=rating;
            return MAKELONG(index+1,DifficultyHover);
        }
        auto noteButton=noteButtonBounds({rating.left,row.top,rating.right,row.bottom},dpi);
        auto notebook=noteButtonBounds({rating.left,row.top,rating.right,row.bottom},dpi,true);
        bool openNotebook=!editing && PtInRect(&notebook,cursor);
        if (openNotebook) noteButton=notebook;
        if (!compact && !editing && (openNotebook || PtInRect(&noteButton,cursor))) {
            if (noteAnchor) {
                int size=pixels(ActionCircleSize,dpi);
                int left=(noteButton.left+noteButton.right-size)/2;
                int top=(noteButton.top+noteButton.bottom-size)/2;
                *noteAnchor={left,top,left+size,top+size};
            }
            return MAKELONG(index+1,openNotebook ? OpenNotebookRow : EditProblemNote);
        }
        if (PtInRect(&star,cursor)) return MAKELONG(index+1,ToggleRowStar);
    }
    return 0;
}
LRESULT CALLBACK listActions(HWND list,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR) {
    auto* scroll=collectionScroll(list);
    if (msg==WM_MOUSEMOVE && GetDlgCtrlID(list)!=RecycleList) {
        RECT bounds{};
        int row=listRowAt(list,lp,bounds);
        RECT noteAnchor{};
        DWORD action=rowActionHit(list,lp,&noteAnchor);
        auto hovered=reinterpret_cast<HANDLE>((UINT_PTR)(action ? action : (DWORD)(row+1)));
        if (hovered!=GetPropW(list,L"LJHoverRow")) {
            if (hovered) SetPropW(list,L"LJHoverRow",hovered);
            else RemovePropW(list,L"LJHoverRow");
            TRACKMOUSEEVENT leave{sizeof(leave),TME_LEAVE,list,0};
            TrackMouseEvent(&leave);
            InvalidateRect(list,nullptr,FALSE);
            if (GetDlgCtrlID(list)==Problems) {
                const auto command=HIWORD(action);
                const bool showHint=command==OpenNotebookRow || command==EditProblemNote || command==DifficultyHover;
                if (showHint) MapWindowPoints(list,nullptr,reinterpret_cast<POINT*>(&noteAnchor),2);
                const UINT hint=command==DifficultyHover ? DifficultyHover : command==OpenNotebookRow ? NotebookHover : NoteHover;
                SendMessageW(GetParent(list),hint,reinterpret_cast<WPARAM>(list),
                             showHint ? reinterpret_cast<LPARAM>(&noteAnchor) : 0);
            } else if (GetDlgCtrlID(list)==VersionRows) {
                auto command=HIWORD(action);
                bool load=command==LoadVersionRow;
                VersionHint hint{versionActionBounds(bounds,GetDpiForWindow(list),load),load};
                MapWindowPoints(list,nullptr,reinterpret_cast<POINT*>(&hint.anchor),2);
                SendMessageW(GetParent(list),VersionHover,reinterpret_cast<WPARAM>(list),
                             (load || command==DeleteVersionRow) ? reinterpret_cast<LPARAM>(&hint) : 0);
            }
        }
    } else if (msg==WM_MOUSELEAVE || msg==WM_CANCELMODE || msg==WM_SHOWWINDOW ||
               msg==WM_ENABLE || msg==LB_RESETCONTENT || msg==WM_NCDESTROY ||
               msg==WM_MOUSEWHEEL || msg==WM_VSCROLL || msg==LB_DELETESTRING ||
               (msg==WM_TIMER && wp==CollectionScrollTimer)) {
        if (RemovePropW(list,L"LJHoverRow") && msg!=WM_NCDESTROY)
            InvalidateRect(list,nullptr,FALSE);
        if (GetDlgCtrlID(list)==Problems) SendMessageW(GetParent(list),NoteHover,reinterpret_cast<WPARAM>(list),0);
        if (GetDlgCtrlID(list)==VersionRows) SendMessageW(GetParent(list),VersionHover,reinterpret_cast<WPARAM>(list),0);
    }
    if (msg==WM_ERASEBKGND) return 1;
    if (msg==WM_PAINT && !wp) { paintCollectionViewport(list,scroll); return 0; }
    if (msg==WM_PRINTCLIENT && wp) { paintCollectionViewport(list,scroll,(HDC)wp); return 0; }
    if (msg==WM_SETCURSOR && LOWORD(lp)==HTCLIENT && (GetDlgCtrlID(list)==Problems || GetDlgCtrlID(list)==Sets || GetDlgCtrlID(list)==NotebookProblems || GetDlgCtrlID(list)==RecycleList || GetDlgCtrlID(list)==VersionRows)) {
        POINT cursor{};
        if (GetCursorPos(&cursor) && ScreenToClient(list,&cursor)) {
            auto action=HIWORD(rowActionHit(list,MAKELPARAM(cursor.x,cursor.y)));
            if (action==ToggleRowStar || action==EditProblemNote || action==OpenNotebookRow || action==DeleteRow || action==RenameRow || action==SelectRecycleRow || action==LoadVersionRow || action==DeleteVersionRow) {
                SetCursor(LoadCursorW(nullptr,IDC_HAND));
                return TRUE;
            }
        }
    }
    if (msg==WM_VSCROLL && LOWORD(wp)==SB_THUMBTRACK) {
        if (!scroll) {
            scroll=new(std::nothrow) CollectionScroll;
            if (!scroll) return DefSubclassProc(list,msg,wp,lp);
            if (!SetPropW(list,L"LJCollectionScroll",(HANDLE)scroll)) {
                delete scroll;
                return DefSubclassProc(list,msg,wp,lp);
            }
        }
        SCROLLINFO info{};
        info.cbSize=sizeof(info);
        info.fMask=SIF_TRACKPOS;
        if (!GetScrollInfo(list,SB_VERT,&info)) return DefSubclassProc(list,msg,wp,lp);
        int rowHeight=(int)SendMessageW(list,LB_GETITEMHEIGHT,0,0);
        if (rowHeight<=0) return DefSubclassProc(list,msg,wp,lp);
        KillTimer(list,CollectionScrollTimer);
        bool starting=!scroll->draggingThumb;
        scroll->draggingThumb=true;
        scroll->ownsViewport=true;
        double position=info.nTrackPos*(double)rowHeight;
        if (starting || scroll->position!=position) {
            scroll->position=position;
            InvalidateRect(list,nullptr,FALSE);
            UpdateWindow(list);
        }
        return 0;
    }
    if (scroll && scroll->draggingThumb &&
        ((msg==WM_VSCROLL && (LOWORD(wp)==SB_ENDSCROLL || LOWORD(wp)==SB_THUMBPOSITION)) ||
         msg==WM_CAPTURECHANGED || msg==WM_CANCELMODE)) {
        releaseCollectionViewport(list,*scroll);
        return 0;
    }
    if (msg==WM_MOUSEWHEEL) {
        if (GetCapture()==list) return 0;
        if (!scroll) {
            scroll=new(std::nothrow) CollectionScroll;
            if (!scroll) return DefSubclassProc(list,msg,wp,lp);
            if (!SetPropW(list,L"LJCollectionScroll",(HANDLE)scroll)) {
                delete scroll;
                return DefSubclassProc(list,msg,wp,lp);
            }
        }
        RECT area{};
        GetClientRect(list,&area);
        int height=(int)SendMessageW(list,LB_GETITEMHEIGHT,0,0);
        int count=(int)SendMessageW(list,LB_GETCOUNT,0,0);
        if (height<=0 || count<=0) return 0;
        int delta=GET_WHEEL_DELTA_WPARAM(wp)+scroll->wheelRemainder;
        int rows=-delta/WHEEL_DELTA;
        scroll->wheelRemainder=delta%WHEEL_DELTA;
        if (!rows) return 0;
        if (!scroll->ownsViewport)
            scroll->from=scroll->position=scroll->target=height*(double)SendMessageW(list,LB_GETTOPINDEX,0,0);
        // The native list scrolls to the last full page of rows, even with a partial row of space.
        int page=std::max(1,(int)area.bottom/height);
        double limit=std::max(0,count-page)*(double)height;
        double target=std::clamp(scroll->target+rows*(double)height,0.0,limit);
        if (target==scroll->target) return 0;
        scroll->from=scroll->position;
        scroll->target=target;
        scroll->started=GetTickCount64();
        scroll->ownsViewport=true;
        if (!SetTimer(list,CollectionScrollTimer,15,nullptr)) {
            scroll->position=target;
            releaseCollectionViewport(list,*scroll);
        }
        return 0;
    }
    if (msg==WM_TIMER && wp==CollectionScrollTimer && scroll && scroll->ownsViewport) {
        auto now=GetTickCount64();
        scroll->advance(now);
        if (now-scroll->started>=CollectionScrollDuration) {
            releaseCollectionViewport(list,*scroll);
        } else {
            int height=(int)SendMessageW(list,LB_GETITEMHEIGHT,0,0);
            if (height>0) {
                int top=(int)(scroll->position/height+0.5);
                if (GetScrollPos(list,SB_VERT)!=top) SetScrollPos(list,SB_VERT,top,TRUE);
            }
            InvalidateRect(list,nullptr,FALSE);
        }
        return 0;
    }
    if (scroll && scroll->ownsViewport) {
        if (msg==WM_SIZE || msg==WM_VSCROLL || msg==WM_NCLBUTTONDOWN || msg==WM_KEYDOWN ||
            msg==LB_RESETCONTENT || msg==LB_SETCURSEL || msg==LB_SETTOPINDEX || msg==LB_SETITEMHEIGHT ||
            (msg==WM_SHOWWINDOW && !wp))
            releaseCollectionViewport(list,*scroll);
    }
    if (msg==WM_NCDESTROY && scroll) {
        KillTimer(list,CollectionScrollTimer);
        RemovePropW(list,L"LJCollectionScroll");
        delete scroll;
    }
    if (msg==WM_SIZE) {
        auto result=DefSubclassProc(list,msg,wp,lp);
        // The chevron and edit action move even in the previously visible portion of each row.
        InvalidateRect(list,nullptr,FALSE);
        return result;
    }
    if (msg==WM_KEYDOWN && GetPropW(list,L"LJEditing") &&
        (wp==VK_DELETE || (wp==VK_F2 && GetDlgCtrlID(list)==Sets))) {
        auto index=SendMessageW(list,LB_GETCURSEL,0,0);
        if (index!=LB_ERR) SendMessageW(GetParent(list),wp==VK_F2 ? RenameRow : DeleteRow,(WPARAM)list,index);
        return 0;
    }
    if (msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK) {
        DWORD action=rowActionHit(list,lp);
        if (action) {
            if (scroll && scroll->ownsViewport) {
                KillTimer(list,CollectionScrollTimer);
                scroll->from=scroll->target=scroll->position;
            }
            SetPropW(list,L"LJRowPress",(HANDLE)(UINT_PTR)action);
            SetCapture(list);
            return 0;
        }
        if (GetDlgCtrlID(list)==RecycleList || GetDlgCtrlID(list)==VersionRows) return 0;
        if (scroll && scroll->ownsViewport) {
            RECT row{};
            int index=listRowAt(list,lp,row);
            auto previous=SendMessageW(list,LB_GETCURSEL,0,0);
            releaseCollectionViewport(list,*scroll);
            if (index>=0) SetFocus(list);
            if (index>=0 && (index!=previous || GetDlgCtrlID(list)==Problems)) {
                SendMessageW(list,LB_SETCURSEL,index,0);
                SendMessageW(GetParent(list),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(list),LBN_SELCHANGE),(LPARAM)list);
            }
            return 0;
        }
    }
    if (msg==WM_LBUTTONUP && GetPropW(list,L"LJRowPress")) {
        DWORD action=(DWORD)(UINT_PTR)RemovePropW(list,L"LJRowPress");
        ReleaseCapture();
        bool hit=action==rowActionHit(list,lp);
        if (scroll && scroll->ownsViewport) releaseCollectionViewport(list,*scroll);
        if (hit) {
            if (HIWORD(action)==SelectRecycleRow) SendMessageW(GetParent(list),SelectRecycleRow,LOWORD(action)-1,0);
            else SendMessageW(GetParent(list),HIWORD(action),(WPARAM)list,LOWORD(action)-1);
        }
        return 0;
    }
    if (msg==WM_CAPTURECHANGED) RemovePropW(list,L"LJRowPress");
    return DefSubclassProc(list,msg,wp,lp);
}
LRESULT CALLBACK difficultyHoverProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR) {
    if (msg==WM_MOUSEMOVE) {
        RECT bounds{};
        GetClientRect(hwnd,&bounds);
        POINT cursor{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        const bool hot=PtInRect(&bounds,cursor);
        if (hot!=bool(GetPropW(hwnd,L"LJDifficultyHot"))) {
            if (hot) {
                SetPropW(hwnd,L"LJDifficultyHot",(HANDLE)1);
                TRACKMOUSEEVENT leave{sizeof(leave),TME_LEAVE,hwnd,0};
                TrackMouseEvent(&leave);
                MapWindowPoints(hwnd,nullptr,reinterpret_cast<POINT*>(&bounds),2);
            } else RemovePropW(hwnd,L"LJDifficultyHot");
            SendMessageW(GetParent(hwnd),DifficultyHover,reinterpret_cast<WPARAM>(hwnd),
                         hot ? reinterpret_cast<LPARAM>(&bounds) : 0);
        }
    } else if (msg==WM_MOUSELEAVE || msg==WM_SHOWWINDOW || msg==WM_CANCELMODE || msg==WM_NCDESTROY) {
        if (RemovePropW(hwnd,L"LJDifficultyHot"))
            SendMessageW(GetParent(hwnd),DifficultyHover,reinterpret_cast<WPARAM>(hwnd),0);
        if (msg==WM_NCDESTROY) RemoveWindowSubclass(hwnd,difficultyHoverProc,id);
    }
    return DefSubclassProc(hwnd,msg,wp,lp);
}
void drawDifficulty(HDC dc,RECT bounds,UINT dpi,int hundredths) {
    if (IsRectEmpty(&bounds)) return;
    hundredths=std::clamp(hundredths,0,99);
    const auto x=[&](int units) { return pixels(units,dpi); };
    const auto icon=difficultyIconBounds(bounds,dpi);
    const int saved=SaveDC(dc);
    SelectObject(dc,GetStockObject(NULL_PEN));
    SelectObject(dc,GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc,palette().button);
    drawRoundRect(dc,bounds.left,bounds.top,bounds.right,bounds.bottom,bounds.bottom-bounds.top,0);
    SetDCBrushColor(dc,palette().selected);
    drawOval(dc,icon.left,icon.top,icon.right,icon.bottom);

    const int center=(icon.left+icon.right)/2;
    const int baseline=(icon.top+icon.bottom)/2+x(6);
    SetDCBrushColor(dc,palette().heading);
    constexpr int offsets[]={-5,0,5}, heights[]={7,13,9};
    for (int i=0;i<3;++i) {
        const int left=center+x(offsets[i])-x(1);
        drawRoundRect(dc,left,baseline-x(heights[i]),left+x(3),baseline,x(3),0);
    }

    RECT track{icon.right+x(6),bounds.bottom-x(7),bounds.right-x(8),bounds.bottom-x(4)};
    SetDCBrushColor(dc,blend(palette().button,palette().secondary,25));
    drawRoundRect(dc,track.left,track.top,track.right,track.bottom,x(3),0);
    int filled=MulDiv(track.right-track.left,hundredths,100);
    if (hundredths>0) {
        const bool dark=isDarkTheme();
        const COLORREF green=dark ? RGB(101,206,151) : RGB(37,150,100);
        const COLORREF yellow=dark ? RGB(242,204,92) : RGB(201,149,25);
        const COLORREF red=dark ? RGB(250,107,119) : RGB(222,67,78);
        const COLORREF difficultyColor=hundredths<=50 ? blend(green,yellow,hundredths*2) :
                                                       blend(yellow,red,(hundredths-50)*2);
        SetDCBrushColor(dc,difficultyColor);
        if (filled<=1) {
            RECT tip{track.left,track.top,track.left+1,track.bottom};
            FillRect(dc,&tip,(HBRUSH)GetStockObject(DC_BRUSH));
        } else drawRoundRect(dc,track.left,track.top,track.left+filled,track.bottom,x(3),0);
    }

    const auto score=L"0."+std::wstring(hundredths<10 ? L"0" : L"")+std::to_wstring(hundredths);
    RECT label{track.left,bounds.top+x(1),track.right,track.top};
    SelectObject(dc,fontAt(dpi,FontRole::Difficulty));
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,palette().heading);
    DrawTextW(dc,score.c_str(),-1,&label,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    RestoreDC(dc,saved);
}
RECT problemStarBounds(HDC dc,RECT& title,const std::wstring& name,UINT dpi) {
    RECT measured{};
    DrawTextW(dc,name.c_str(),(int)name.size(),&measured,DT_CALCRECT|DT_SINGLELINE|DT_NOPREFIX);
    int size=pixels(26,dpi), gap=pixels(3,dpi);
    int left=std::min(title.left+measured.right+gap,title.right-size);
    int top=(title.top+title.bottom-size)/2;
    title.right=left-gap;
    return {left,top,left+size,top+size};
}
void drawStar(HDC dc,const RECT& bounds,UINT dpi,bool starred,bool hot) {
    Gdiplus::Graphics graphics(dc);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    float x=(bounds.left+bounds.right)/2.0f, y=(bounds.top+bounds.bottom)/2.0f+pixels(1,dpi);
    Gdiplus::PointF points[10];
    for (int i=0;i<10;++i) {
        float angle=-1.5707963f+i*0.6283185f;
        float radius=pixels(9,dpi)*(i%2==0 ? 1.0f : 0.45f);
        points[i]={x+radius*std::cos(angle),y+radius*std::sin(angle)};
    }
    COLORREF color=starred ? RGB(224,164,24) : palette().muted;
    if (hot) color=blend(color,RGB(0,0,0),14);
    Gdiplus::SolidBrush brush(paintColor(color));
    graphics.FillPolygon(&brush,points,(INT)std::size(points));
}
enum class RowIcon { Delete, Rename, Note, Settings, Tools, Recycle, ExitEdit, FinishEdit, Notebook, SaveVersion, LoadVersion, RemoveVersion, CreateCollection, ImportCollection };

static void addRoundedIconRect(Gdiplus::GraphicsPath& icon,float x,float y,float w,float h,float radius) {
    const float d=radius*2;
    icon.StartFigure();
    icon.AddArc(x,y,d,d,180,90);
    icon.AddArc(x+w-d,y,d,d,270,90);
    icon.AddArc(x+w-d,y+h-d,d,d,0,90);
    icon.AddArc(x,y+h-d,d,d,90,90);
    icon.CloseFigure();
}

template <size_t N>
static void addRoundedIconPolygon(Gdiplus::GraphicsPath& icon,const Gdiplus::PointF (&points)[N],float radius) {
    auto toward=[](Gdiplus::PointF from,Gdiplus::PointF to,float distance) {
        const float dx=to.X-from.X, dy=to.Y-from.Y;
        const float length=std::hypot(dx,dy);
        const float t=std::min(distance/length,0.5f);
        return Gdiplus::PointF(from.X+t*dx,from.Y+t*dy);
    };
    icon.StartFigure();
    for (size_t i=0;i<N;++i) {
        const auto corner=points[i];
        const auto before=toward(corner,points[(i+N-1)%N],radius);
        const auto after=toward(corner,points[(i+1)%N],radius);
        icon.AddBezier(before,toward(before,corner,radius*0.6f),
                      toward(after,corner,radius*0.6f),after);
    }
    icon.CloseFigure();
}

static void drawRowIcon(HWND list,HDC dc,const RECT& bounds,UINT dpi,RowIcon type) {
    POINT cursor{};
    bool hot=IsWindowEnabled(list) && GetCursorPos(&cursor) && WindowFromPoint(cursor)==list &&
             ScreenToClient(list,&cursor) && PtInRect(&bounds,cursor);
    const int id=GetDlgCtrlID(list);
    const bool collectionAction=id==CreateCollection || id==CancelCollection || id==ImportCollection;
    float scale=dpi/96.0f;
    Gdiplus::Graphics graphics(dc);
    graphics.SetSmoothingMode(collectionAction ? Gdiplus::SmoothingModeAntiAlias8x8 :
                                                 Gdiplus::SmoothingModeAntiAlias);
    if (collectionAction) graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    graphics.TranslateTransform((bounds.left+bounds.right)/2.0f-10*scale,
                                (bounds.top+bounds.bottom)/2.0f-10*scale);
    graphics.ScaleTransform(scale,scale);
    bool topLevel=type==RowIcon::Tools || type==RowIcon::Settings || type==RowIcon::SaveVersion ||
                  (type==RowIcon::Notebook && GetDlgCtrlID(list)==ProblemNotebook);
    const bool inToolsCapsule=id==EditList || id==RecycleBin || id==AllNotebooks;
    Gdiplus::SolidBrush card(paintColor(hot ? palette().selected : inToolsCapsule ? palette().paper : palette().button));
    float diameter=topLevel ? ActionCapsuleHeight : ActionCircleSize;
    float edge=10-diameter/2;
    graphics.FillEllipse(&card,edge,edge,diameter,diameter);
    if (topLevel) {
        if (type==RowIcon::Tools) graphics.TranslateTransform(0,-1);
        graphics.TranslateTransform(10,10);
        float iconScale=type==RowIcon::Settings ? 1.2f*1.1f : 1.2f;
        graphics.ScaleTransform(iconScale,iconScale);
        graphics.TranslateTransform(-10,-10);
    }
    Gdiplus::SolidBrush ink(paintColor(type==RowIcon::FinishEdit ? successInk() :
                                     type==RowIcon::Delete || type==RowIcon::ExitEdit ? errorInk() :
                                     type==RowIcon::RemoveVersion ? palette().muted : palette().heading));
    Gdiplus::GraphicsPath icon(Gdiplus::FillModeAlternate);
    if (type==RowIcon::FinishEdit) {
        const Gdiplus::PointF check[]={{3,10},{5,8},{8.3f,11.3f},{15.3f,4.3f},
            {17.3f,6.3f},{8.3f,15.3f}};
        addRoundedIconPolygon(icon,check,1.25f);
    } else if (type==RowIcon::SaveVersion) {
        const Gdiplus::PointF page[]={{4,2.5f},{11.6f,2.5f},{16,6.9f},{16,17.5f},{4,17.5f}};
        addRoundedIconPolygon(icon,page,1.8f);
        const Gdiplus::PointF plus[]={{9.2f,8.1f},{10.8f,8.1f},{10.8f,10.4f},
            {13.1f,10.4f},{13.1f,12},{10.8f,12},{10.8f,14.3f},{9.2f,14.3f},
            {9.2f,12},{6.9f,12},{6.9f,10.4f},{9.2f,10.4f}};
        addRoundedIconPolygon(icon,plus,0.65f);
    } else if (type==RowIcon::CreateCollection) {
        const Gdiplus::PointF plus[]={{8.5f,3.5f},{11.5f,3.5f},{11.5f,8.5f},{16.5f,8.5f},
            {16.5f,11.5f},{11.5f,11.5f},{11.5f,16.5f},{8.5f,16.5f},
            {8.5f,11.5f},{3.5f,11.5f},{3.5f,8.5f},{8.5f,8.5f}};
        addRoundedIconPolygon(icon,plus,0.9f);
    } else if (type==RowIcon::ImportCollection) {
        const Gdiplus::PointF folder[]={{2.6f,4.0f},{8.0f,4.0f},{10.0f,6.2f},{17.4f,6.2f},
            {17.4f,16.4f},{2.6f,16.4f}};
        addRoundedIconPolygon(icon,folder,1.4f);
        const Gdiplus::PointF arrow[]={{9.2f,8.0f},{10.8f,8.0f},{10.8f,11.0f},{13.5f,11.0f},
            {10.0f,14.5f},{6.5f,11.0f},{9.2f,11.0f}};
        addRoundedIconPolygon(icon,arrow,0.5f);
    } else if (type==RowIcon::Notebook) {
        addRoundedIconRect(icon,4.0f,2.5f,12.5f,15.0f,2.1f);
        addRoundedIconRect(icon,6.2f,4.0f,1.1f,12.0f,0.55f);
        addRoundedIconRect(icon,9.0f,6.2f,5.1f,1.2f,0.6f);
        addRoundedIconRect(icon,9.0f,9.4f,5.1f,1.2f,0.6f);
    } else if (type==RowIcon::LoadVersion) {
        const Gdiplus::PointF arrow[]={{2.5f,8.8f},{10.6f,8.8f},{10.6f,5.2f},{17.5f,10},{10.6f,14.8f},{10.6f,11.2f},{2.5f,11.2f}};
        icon.AddPolygon(arrow,(INT)std::size(arrow));
    } else if (type==RowIcon::ExitEdit || type==RowIcon::RemoveVersion) {
        const Gdiplus::PointF cross[]={{5,3.5f},{10,8.5f},{15,3.5f},{16.5f,5},
            {11.5f,10},{16.5f,15},{15,16.5f},{10,11.5f},{5,16.5f},{3.5f,15},{8.5f,10},{3.5f,5}};
        if (type==RowIcon::ExitEdit) addRoundedIconPolygon(icon,cross,1.05f);
        else icon.AddPolygon(cross,(INT)std::size(cross));
    } else if (type==RowIcon::Rename) {
        const Gdiplus::PointF body[]={{3.5f,16.5f},{4.7f,12.0f},{13.7f,3.0f},{17.0f,6.3f},{8.0f,15.3f}};
        addRoundedIconPolygon(icon,body,1.2f);
        const Gdiplus::PointF seam[]={{11.6f,5.9f},{12.4f,5.1f},{14.9f,7.6f},{14.1f,8.4f}};
        addRoundedIconPolygon(icon,seam,0.42f);
    } else if (type==RowIcon::Delete || type==RowIcon::Recycle) {
        const Gdiplus::PointF bin[]={{4.6f,7.0f},{15.4f,7.0f},{14.5f,16.8f},{5.5f,16.8f}};
        addRoundedIconPolygon(icon,bin,1.35f);
        addRoundedIconRect(icon,7.6f,9.0f,1.2f,5.6f,0.6f);
        addRoundedIconRect(icon,11.2f,9.0f,1.2f,5.6f,0.6f);
        addRoundedIconRect(icon,3.0f,4.6f,14.0f,1.5f,0.75f);
        addRoundedIconRect(icon,8.0f,2.9f,4.0f,1.7f,0.85f);
    } else if (type==RowIcon::Settings) {
        Gdiplus::PointF gear[32]{};
        for (int i=0;i<32;++i) {
            float angle=(i+0.5f)*6.2831853f/32;
            float radius=i%4==1 || i%4==2 ? 8.0f : 6.1f;
            gear[i]={10+radius*std::cos(angle),10+radius*std::sin(angle)};
        }
        icon.AddPolygon(gear,(INT)std::size(gear));
        icon.AddEllipse(7.2f,7.2f,5.6f,5.6f);
    } else if (type==RowIcon::Tools) {
        icon.AddArc(1.8f,7.0f,3.6f,3.6f,180,90);
        icon.AddArc(14.6f,7.0f,3.6f,3.6f,270,90);
        icon.AddArc(14.6f,13.3f,3.6f,3.6f,0,90);
        icon.AddArc(1.8f,13.3f,3.6f,3.6f,90,90);
        icon.CloseFigure();
        icon.AddRectangle(Gdiplus::RectF(3.5f,10.0f,13.0f,1.0f));
        Gdiplus::Pen handle(paintColor(palette().heading),1.7f);
        handle.SetLineJoin(Gdiplus::LineJoinRound);
        Gdiplus::PointF grip[]={{5.2f,6.4f},{5.2f,4.0f},{14.8f,4.0f},{14.8f,6.4f}};
        graphics.DrawLines(&handle,grip,(INT)std::size(grip));
    } else {
        icon.AddArc(4.5f,2.8f,3.4f,3.4f,180,90);
        icon.AddLine(6.2f,2.8f,10.4f,2.8f);
        icon.AddBezier(10.4f,2.8f,11.0f,2.8f,11.3f,3.1f,11.7f,3.5f);
        icon.AddLine(11.7f,3.5f,14.8f,6.6f);
        icon.AddBezier(14.8f,6.6f,15.2f,7.0f,15.5f,7.3f,15.5f,7.9f);
        icon.AddArc(12.1f,13.8f,3.4f,3.4f,0,90);
        icon.AddArc(4.5f,13.8f,3.4f,3.4f,90,90);
        icon.CloseFigure();
        addRoundedIconRect(icon,7.0f,9.6f,6.0f,1.2f,0.6f);
        addRoundedIconRect(icon,7.0f,13.0f,4.7f,1.2f,0.6f);
    }
    graphics.FillPath(&ink,&icon);
}
static void drawHistoryArrow(HDC dc,const RECT& bounds,UINT dpi,bool redo,bool enabled) {
    Gdiplus::Graphics graphics(dc);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    float scale=dpi/96.0f;
    float centerX=(bounds.left+bounds.right)/2.0f, centerY=(bounds.top+bounds.bottom)/2.0f;
    auto point=[&](float x,float y) {
        return Gdiplus::PointF(centerX+(redo ? -x : x)*scale,centerY+y*scale);
    };
    Gdiplus::Pen pen(paintColor(enabled ? palette().ink : palette().muted),2.35f*scale);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    Gdiplus::GraphicsPath curve;
    curve.AddLine(point(-7,-3.5f),point(2,-3.5f));
    curve.AddBezier(point(2,-3.5f),point(4.75f,-3.5f),point(7,-1.25f),point(7,1.5f));
    curve.AddBezier(point(7,1.5f),point(7,4.25f),point(4.75f,6.5f),point(2,6.5f));
    curve.AddLine(point(2,6.5f),point(-5,6.5f));
    graphics.DrawPath(&pen,&curve);
    const Gdiplus::PointF head[]={point(-3.5f,-7),point(-7,-3.5f),point(-3.5f,0)};
    graphics.DrawLines(&pen,head,(INT)std::size(head));
}
static int collectionEditTitleRight(const RECT& rename,UINT dpi) {
    return rename.left-pixels(4,dpi);
}
int collectionTitleWidth(int listWidth,UINT dpi) {
    return pixels(listWidth,dpi)-GetSystemMetricsForDpi(SM_CXVSCROLL,dpi)
           -pixels(CollectionRowPadding+CollectionRowTrailing,dpi)-2;
}
static COLORREF completionColor(Completion status) {
    return status==Completion::Accepted ? RGB(47,154,104) :
           status==Completion::Failed ? RGB(205,76,75) : RGB(225,175,40);
}
static void drawCollectionProgress(HDC dc,RECT& title,UINT dpi,const CollectionProgress& progress) {
    int middle=(title.top+title.bottom)/2;
    title.right-=pixels(CollectionRowTrailing,dpi);
    RECT area{title.left,middle,title.right,title.bottom-pixels(4,dpi)};
    title.top+=pixels(8,dpi);
    title.bottom=middle+pixels(6,dpi);
    auto previous=SelectObject(dc,fontAt(dpi,FontRole::Difficulty));
    auto color=SetTextColor(dc,palette().muted);
    const wchar_t* progressLabel=uiText(L"进度");
    int labelLength=lstrlenW(progressLabel);
    DrawTextW(dc,progressLabel,labelLength,&area,DT_LEFT|DT_VCENTER|DT_SINGLELINE);
    SIZE label{};
    GetTextExtentPoint32W(dc,progressLabel,labelLength,&label);
    int left=area.left+label.cx+pixels(9,dpi);
    int width=area.right-left;
    if (width>0) {
        int height=pixels(3,dpi),top=(area.top+area.bottom-height)/2+pixels(2,dpi);
        int saved=SaveDC(dc);
        HRGN shape=CreateRoundRectRgn(left,top,area.right+1,top+height+1,height,height);
        if (saved && shape) ExtSelectClipRgn(dc,shape,RGN_AND);
        auto fill=[&](int start,int end,COLORREF shade) {
            RECT segment{start,top,end,top+height};
            SetDCBrushColor(dc,shade);
            FillRect(dc,&segment,(HBRUSH)GetStockObject(DC_BRUSH));
        };
        if (!progress.total) fill(left,area.right,palette().guide);
        else {
            int greenEnd=left+MulDiv(width,progress.passed,progress.total);
            int yellowEnd=left+MulDiv(width,progress.total-progress.failed,progress.total);
            fill(left,greenEnd,completionColor(Completion::Accepted));
            fill(greenEnd,yellowEnd,completionColor(Completion::Unsolved));
            fill(yellowEnd,area.right,completionColor(Completion::Failed));
        }
        if (shape) DeleteObject(shape);
        if (saved) RestoreDC(dc,saved);
    }
    SetTextColor(dc,color);
    SelectObject(dc,previous);
}
static void drawProblemNumber(HDC dc,RECT bounds,double center,UINT dpi,UINT number) {
    auto label=std::to_wstring(number);
    const MAT2 identity{{0,1},{0,0},{0,0},{0,1}};
    auto font=SelectObject(dc,fontAt(dpi,FontRole::Code,ProblemNumberPoints));
    auto color=SetTextColor(dc,palette().muted);
    int top=0,bottom=0;
    bool measured=false;
    for (wchar_t ch:label) {
        GLYPHMETRICS glyph{};
        if (GetGlyphOutlineW(dc,ch,GGO_METRICS,&glyph,0,nullptr,&identity)==GDI_ERROR) continue;
        int glyphTop=glyph.gmptGlyphOrigin.y;
        int glyphBottom=glyphTop-(int)glyph.gmBlackBoxY;
        top=measured ? std::max(top,glyphTop) : glyphTop;
        bottom=measured ? std::min(bottom,glyphBottom) : glyphBottom;
        measured=true;
    }
    if (measured) {
        auto align=SetTextAlign(dc,TA_LEFT|TA_BASELINE);
        int baseline=(int)std::lround(center+(top+bottom)/2.0);
        TextOutW(dc,bounds.left,baseline,label.c_str(),(int)label.size());
        SetTextAlign(dc,align);
    } else {
        DrawTextW(dc,label.c_str(),-1,&bounds,DT_LEFT|DT_VCENTER|DT_SINGLELINE);
    }
    SetTextColor(dc,color);
    SelectObject(dc,font);
}
static bool buttonHovered(HWND control) {
    POINT pointer{};
    return GetPropW(control,L"LJHover") && IsWindowEnabled(control) &&
           IsWindowVisible(control) && GetCursorPos(&pointer) && WindowFromPoint(pointer)==control;
}

static void drawItemContent(const DRAWITEMSTRUCT& d, Completion status, int difficulty,
                            const CollectionProgress* progress,bool starred,const std::wstring& note,const std::wstring& timer) {
    RECT r = d.rcItem;
    bool row = d.CtlType == ODT_LISTBOX;
    if (d.CtlType==ODT_BUTTON && d.CtlID==OutputSplitter) {
        FillRect(d.hDC,&r,backgroundBrush);
        bool active=buttonHovered(d.hwndItem) || GetCapture()==d.hwndItem;
        int y=(r.top+r.bottom)/2;
        int height=active ? pixels(2,GetDpiForWindow(d.hwndItem)) : 1;
        RECT line{r.left,y,r.right,y+height};
        SetDCBrushColor(d.hDC,active ? palette().primary : palette().border);
        FillRect(d.hDC,&line,(HBRUSH)GetStockObject(DC_BRUSH));
        return;
    }
    const bool collectionMenu=d.CtlID==AddCollectionCapsule || d.CtlID==CreateCollection ||
                              d.CtlID==CancelCollection || d.CtlID==ImportCollection;
    if (d.CtlType==ODT_BUTTON && (collectionMenu || d.CtlID==Settings || d.CtlID==LibraryTools ||
        d.CtlID==EditList || d.CtlID==RecycleBin || d.CtlID==AllNotebooks || d.CtlID==ToolsCapsule)) {
        FillRect(d.hDC,&r,backgroundBrush);
        RECT capsule{};
        const int shellId=collectionMenu ? AddCollectionCapsule : ToolsCapsule;
        HWND shell=GetDlgItem(GetParent(d.hwndItem),shellId);
        const bool inCapsule=collectionMenu || d.CtlID==EditList || d.CtlID==RecycleBin || d.CtlID==AllNotebooks;
        if (d.CtlID==(UINT)shellId) capsule=r;
        else if (inCapsule && IsWindowVisible(shell) && GetWindowRect(shell,&capsule))
            MapWindowPoints(nullptr,d.hwndItem,reinterpret_cast<POINT*>(&capsule),2);
        if (!IsRectEmpty(&capsule)) {
            auto brush=SelectObject(d.hDC,GetStockObject(DC_BRUSH));
            auto pen=SelectObject(d.hDC,GetStockObject(NULL_PEN));
            SetDCBrushColor(d.hDC,collectionMenu ? palette().primary : palette().button);
            if (collectionMenu) InflateRect(&capsule,-1,-1);
            const int diameter=collectionMenu ? pixels(30,GetDpiForWindow(d.hwndItem)) : capsule.bottom-capsule.top;
            drawRoundRect(d.hDC,capsule.left,capsule.top,capsule.right,capsule.bottom,diameter,0);
            SelectObject(d.hDC,pen);
            SelectObject(d.hDC,brush);
        }
        if (d.CtlID!=(UINT)shellId) {
            RowIcon icon=d.CtlID==CreateCollection ? RowIcon::CreateCollection : d.CtlID==ImportCollection ? RowIcon::ImportCollection :
                         d.CtlID==CancelCollection ? RowIcon::ExitEdit :
                         d.CtlID==Settings ? RowIcon::Settings : d.CtlID==LibraryTools ? RowIcon::Tools :
                         d.CtlID==AllNotebooks ? RowIcon::Notebook : d.CtlID==EditList ? (GetPropW(d.hwndItem,L"LJEditing") ? RowIcon::ExitEdit : RowIcon::Rename)
                                           : (GetPropW(d.hwndItem,L"LJEditing") ? RowIcon::FinishEdit : RowIcon::Recycle);
            drawRowIcon(d.hwndItem,d.hDC,r,GetDpiForWindow(d.hwndItem),icon);
        }
        return;
    }
    if (d.CtlType==ODT_BUTTON && (d.CtlID==SaveVersion || d.CtlID==ProblemNotebook || d.CtlID==NotebookRemark)) {
        FillRect(d.hDC,&r,d.CtlID==NotebookRemark ? paperBrush : backgroundBrush);
        drawRowIcon(d.hwndItem,d.hDC,r,GetDpiForWindow(d.hwndItem),
                    d.CtlID==NotebookRemark ? RowIcon::Note :
                    d.CtlID==ProblemNotebook ? RowIcon::Notebook : RowIcon::SaveVersion);
        return;
    }
    if (d.CtlType==ODT_LISTBOX && d.CtlID==VersionRows) {
        FillRect(d.hDC,&r,paperBrush);
        if (d.itemID==(UINT)-1) return;
        UINT dpi=GetDpiForWindow(d.hwndItem);
        auto label=listLabel(d.hwndItem,d.itemID);
        int saved=SaveDC(d.hDC);
        SetBkMode(d.hDC,TRANSPARENT);
        SelectObject(d.hDC,fontAt(dpi,FontRole::Normal));
        auto load=versionActionBounds(r,dpi,true);
        auto remove=versionActionBounds(r,dpi,false);
        SelectObject(d.hDC,GetStockObject(NULL_PEN));
        SelectObject(d.hDC,libraryPanelBrush);
        drawRoundRect(d.hDC,r.left+2,r.top+3,r.right-2,r.bottom-3,pixels(18,dpi),0);
        drawRowIcon(d.hwndItem,d.hDC,remove,dpi,RowIcon::RemoveVersion);
        drawRowIcon(d.hwndItem,d.hDC,load,dpi,RowIcon::LoadVersion);
        RECT text{r.left+pixels(14,dpi),r.top,remove.left-pixels(12,dpi),r.bottom};
        SetTextColor(d.hDC,palette().heading);
        DrawTextW(d.hDC,label.c_str(),-1,&text,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        RestoreDC(d.hDC,saved);
        return;
    }
    if (d.CtlType==ODT_BUTTON && (d.CtlID==NotebookSetsToggle || d.CtlID==NotebookProblemsToggle)) {
        FillRect(d.hDC,&r,backgroundBrush);
        auto brush=SelectObject(d.hDC,GetStockObject(DC_BRUSH));
        auto pen=SelectObject(d.hDC,GetStockObject(NULL_PEN));
        SetDCBrushColor(d.hDC,buttonHovered(d.hwndItem) ? palette().selected : palette().button);
        drawOval(d.hDC,r.left,r.top,r.right,r.bottom);
        SelectObject(d.hDC,pen);
        SelectObject(d.hDC,brush);
        drawTriangle(d.hDC,(r.left+r.right)/2.0f,(r.top+r.bottom)/2.0f,pixels(6,GetDpiForWindow(d.hwndItem)),
                     GetPropW(d.hwndItem,L"LJCollapsed") ? TriangleDirection::Right : TriangleDirection::Left,
                     palette().secondary,true);
        return;
    }
    if (d.CtlType==ODT_BUTTON && d.CtlID==CollectionTimerToggle) {
        FillRect(d.hDC,&r,libraryPanelBrush);
        bool expanded=GetPropW(d.hwndItem,L"LJExpanded")!=nullptr;
        drawTriangle(d.hDC,(r.left+r.right)/2,(r.top+r.bottom)/2,pixels(4,GetDpiForWindow(d.hwndItem)),
                     expanded ? TriangleDirection::Left : TriangleDirection::Right,
                     buttonHovered(d.hwndItem) ? palette().primary : palette().muted);
        return;
    }
    if (d.CtlType == ODT_BUTTON && d.CtlID == Toggle) {
        FillRect(d.hDC,&r,backgroundBrush);
        const bool active = buttonHovered(d.hwndItem);
        drawTriangle(d.hDC,(r.left+r.right)/2,(r.top+r.bottom)/2,pixels(5,GetDpiForWindow(d.hwndItem)),
                     GetPropW(d.hwndItem,L"LJExpanded") ? TriangleDirection::Right : TriangleDirection::Left,
                     active ? palette().primary : palette().muted);
        return;
    }
    if (d.CtlType==ODT_BUTTON && d.CtlID==Stopwatch) {
        FillRect(d.hDC,&r,GetPropW(d.hwndItem,L"LJLibraryTimer") ? libraryPanelBrush : backgroundBrush);
        const auto dpi=GetDpiForWindow(d.hwndItem);
        const bool running=GetPropW(d.hwndItem,L"LJTimerRunning")!=nullptr;
        const bool showTime=running && r.right-r.left>=pixels(70,dpi);
        int saved=SaveDC(d.hDC);
        SelectObject(d.hDC,GetStockObject(NULL_PEN));
        SelectObject(d.hDC,GetStockObject(DC_BRUSH));
        const int shade=(d.itemState&ODS_SELECTED) ? 20 : buttonHovered(d.hwndItem) ? 10 : 0;
        SetDCBrushColor(d.hDC,blend(palette().button,RGB(0,0,0),shade));
        if (r.right-r.left==r.bottom-r.top) drawOval(d.hDC,r.left,r.top,r.right,r.bottom);
        else {
            InflateRect(&r,-1,-1);
            drawRoundRect(d.hDC,r.left,r.top,r.right,r.bottom,r.bottom-r.top,0);
        }
        if (showTime) {
            auto label=getText(d.hwndItem);
            SetBkMode(d.hDC,TRANSPARENT);
            SetTextColor(d.hDC,palette().ink);
            SelectObject(d.hDC,fontAt(dpi,FontRole::Normal));
            DrawTextW(d.hDC,label.c_str(),-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
        } else {
            Gdiplus::Graphics graphics(d.hDC);
            graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            graphics.TranslateTransform((r.left+r.right)/2.0f,(r.top+r.bottom)/2.0f);
            const float scale=1.26f*dpi/96.0f;
            graphics.ScaleTransform(scale,scale);
            graphics.TranslateTransform(0,0.525f);
            const auto color=paintColor(palette().heading);
            Gdiplus::Pen details(color,1.9f);
            details.SetStartCap(Gdiplus::LineCapRound);
            details.SetEndCap(Gdiplus::LineCapRound);
            graphics.DrawLine(&details,-2.1f,-7.7f,2.1f,-7.7f);
            graphics.DrawLine(&details,0.0f,-7.7f,0.0f,-5.2f);
            // The two pushers sit 36 degrees above the horizontal, mirrored about the dial.
            constexpr float along=0.809017f, rise=0.587785f;
            constexpr float dialY=0.9f, pusherStart=6.7f, pusherEnd=7.35f;
            for (float side:{-1.0f,1.0f})
                graphics.DrawLine(&details,side*pusherStart*along,dialY-pusherStart*rise,
                                  side*pusherEnd*along,dialY-pusherEnd*rise);
            Gdiplus::GraphicsPath clock(Gdiplus::FillModeAlternate);
            clock.AddEllipse(-6.7f,-5.8f,13.4f,13.4f);
            const Gdiplus::PointF hands[]={{-0.9f,-3.8f},{0.9f,-3.8f},{0.9f,-0.1f},
                {3.3f,1.4f},{2.4f,2.9f},{-0.9f,1.0f}};
            addRoundedIconPolygon(clock,hands,0.65f);
            Gdiplus::SolidBrush ink(color);
            graphics.FillPath(&ink,&clock);
        }
        RestoreDC(d.hDC,saved);
        return;
    }
    if (d.CtlType==ODT_BUTTON &&
        (d.CtlID==StopwatchCapsule || d.CtlID==StopwatchPause || d.CtlID==StopwatchStop)) {
        const bool capsule=d.CtlID==StopwatchCapsule;
        FillRect(d.hDC,&r,GetPropW(d.hwndItem,L"LJLibraryTimer") ? libraryPanelBrush : backgroundBrush);
        auto brush=SelectObject(d.hDC,GetStockObject(DC_BRUSH));
        auto pen=SelectObject(d.hDC,GetStockObject(NULL_PEN));
        SetDCBrushColor(d.hDC,palette().button);
        if (capsule) {
            int height=r.bottom-r.top;
            drawRoundRect(d.hDC,r.left,r.top,r.right,r.bottom,height,0);
        } else {
            RECT shell{};
            HWND outline=GetDlgItem(GetParent(d.hwndItem),StopwatchCapsule);
            if (GetWindowRect(outline,&shell)) {
                MapWindowPoints(nullptr,d.hwndItem,reinterpret_cast<POINT*>(&shell),2);
                drawRoundRect(d.hDC,shell.left,shell.top,shell.right,shell.bottom,shell.bottom-shell.top,0);
            }
            SetDCBrushColor(d.hDC,buttonHovered(d.hwndItem) ? palette().selected : palette().paper);
            drawOval(d.hDC,r.left,r.top,r.right,r.bottom);
            UINT dpi=GetDpiForWindow(d.hwndItem);
            float cx=(r.left+r.right)/2.0f,cy=(r.top+r.bottom)/2.0f;
            float half=pixels(4,dpi)*1.2f,gap=pixels(1,dpi)*1.2f;
            Gdiplus::Graphics graphics(d.hDC);
            graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            Gdiplus::SolidBrush icon(paintColor(palette().heading));
            if (d.CtlID==StopwatchStop) {
                graphics.FillRectangle(&icon,cx-half,cy-half,2*half,2*half);
            } else if (GetPropW(d.hwndItem,L"LJPaused")) {
                float depth=half*1.7320508f/2;
                Gdiplus::PointF vertices[]={{cx-depth,cy-half},{cx+depth,cy},{cx-depth,cy+half}};
                graphics.FillPolygon(&icon,vertices,3);
            } else {
                graphics.FillRectangle(&icon,cx-half,cy-half,half-gap,2*half);
                graphics.FillRectangle(&icon,cx+gap,cy-half,half-gap,2*half);
            }
        }
        SelectObject(d.hDC,pen);
        SelectObject(d.hDC,brush);
        return;
    }
    if (d.CtlType==ODT_BUTTON && (d.CtlID==99 || d.CtlID==DifficultyToggle)) {
        bool on=GetPropW(d.hwndItem,L"LJOn")!=nullptr;
        bool hot=buttonHovered(d.hwndItem);
        FillRect(d.hDC,&r,d.CtlID==DifficultyToggle ? paperBrush : backgroundBrush);
        UINT dpi=GetDpiForWindow(d.hwndItem);
        int pad=pixels(3,dpi), radius=(r.bottom-r.top)/2;
        auto oldPen=SelectObject(d.hDC,GetStockObject(NULL_PEN));
        auto oldBrush=SelectObject(d.hDC,GetStockObject(DC_BRUSH));
        auto fill=on ? palette().primary : palette().selected;
        SetDCBrushColor(d.hDC,hot ? blend(fill,RGB(0,0,0),14) : fill);
        drawRoundRect(d.hDC,r.left,r.top,r.right,r.bottom,2*radius,2*radius);
        auto frames=reinterpret_cast<UINT_PTR>(GetPropW(d.hwndItem,L"LJSwitchFrames"));
        int travel=r.right-r.left-2*radius;
        int offset=MulDiv(travel,(int)frames,8);
        int left=r.left+pad+(on ? travel-offset : offset);
        auto knob=isDarkTheme() ? palette().primary : palette().secondary;
        auto activeKnob=isDarkTheme() ? RGB(18,31,51) : palette().onPrimary;
        SetDCBrushColor(d.hDC,on ? activeKnob : knob);
        drawOval(d.hDC,left,r.top+pad,left+2*(radius-pad),r.bottom-pad);
        SelectObject(d.hDC,oldBrush);
        SelectObject(d.hDC,oldPen);
        return;
    }
    bool destructive=d.CtlType==ODT_BUTTON && d.CtlID==ConfirmRemoval;
    bool themeOption=d.CtlType==ODT_BUTTON && isThemeOption(d.CtlID);
    bool primary = d.CtlID == Submit || d.CtlID == AddSet || d.CtlID == Import || d.CtlID == IDOK || d.CtlID==SaveNotebook ||
                   (themeOption && d.CtlID==ThemeOption+(UINT)activeTheme()) ||
                   d.CtlID==(englishUi() ? EnglishUi : ChineseUi);
    bool selected = d.itemState & ODS_SELECTED;
    COLORREF fill=primary ? palette().primary : selected ? palette().selected : row ? palette().paper : palette().button;
    if (row && !selected && IsWindowEnabled(d.hwndItem)) {
        POINT cursor{};
        if (GetCursorPos(&cursor) && WindowFromPoint(cursor)==d.hwndItem &&
            ScreenToClient(d.hwndItem,&cursor) && PtInRect(&r,cursor))
            fill=blend(fill,palette().selected,42);
    }
    bool keyboardFocus = (d.itemState & ODS_FOCUS) && !(d.itemState & ODS_NOFOCUSRECT);
    if (!row && !(d.itemState & ODS_DISABLED)) {
        if (selected) fill=blend(fill,RGB(0,0,0),20);
        else if (buttonHovered(d.hwndItem))
            fill=blend(fill,RGB(0,0,0),10);
    }
    if (destructive) {
        bool highlighted=buttonHovered(d.hwndItem);
        fill=selected ? RGB(126,31,43) : highlighted ? RGB(147,39,52) : RGB(168,48,61);
    }
    if (row && keyboardFocus && !selected) fill=blend(palette().paper,palette().selected,62);
    bool roundFontButton=d.CtlType==ODT_BUTTON && (d.CtlID==SmallerEditorFont || d.CtlID==LargerEditorFont ||
                            d.CtlID==SmallerNotebookFont || d.CtlID==LargerNotebookFont);
    bool onLibraryPanel=(row && (d.CtlID==Problems || d.CtlID==NotebookProblems)) || (d.CtlType==ODT_BUTTON && d.CtlID==Import);
    HBRUSH backdrop=GetPropW(d.hwndItem,L"LJNotebookPanel") ? paperBrush : (onLibraryPanel || GetPropW(d.hwndItem,L"LJLibraryTimer")) ? libraryPanelBrush :
                    (roundFontButton || (d.CtlType==ODT_BUTTON && d.CtlID>=ThemeOption)) ? paperBrush : backgroundBrush;
    if (GetPropW(d.hwndItem,L"LJPageCard")) {
        SetDCBrushColor(d.hDC,pageCardColor());
        backdrop=(HBRUSH)GetStockObject(DC_BRUSH);
    }
    FillRect(d.hDC,&r,backdrop);
    InflateRect(&r, -1, row ? -3 : -1);
    auto brush = CreateSolidBrush(fill);
    auto oldBrush = SelectObject(d.hDC, brush);
    auto oldPen = SelectObject(d.hDC,GetStockObject(NULL_PEN));
    bool roundHistoryButton=d.CtlType==ODT_BUTTON && (d.CtlID==UndoEdit || d.CtlID==RedoEdit);
    if (roundFontButton || roundHistoryButton) drawOval(d.hDC,r.left,r.top,r.right,r.bottom);
    else drawRoundRect(d.hDC,r.left,r.top,r.right,r.bottom,pixels(row ? 18 : 30,GetDpiForWindow(d.hwndItem)),0);
    SelectObject(d.hDC, oldPen);
    SelectObject(d.hDC, oldBrush);
    DeleteObject(brush);
    if (d.CtlType==ODT_BUTTON && (d.CtlID==UndoEdit || d.CtlID==RedoEdit)) {
        drawHistoryArrow(d.hDC,r,GetDpiForWindow(d.hwndItem),d.CtlID==RedoEdit,!(d.itemState&ODS_DISABLED));
        return;
    }
    if (d.CtlType==ODT_BUTTON && d.CtlID==RunMore) {
        UINT dpi=GetDpiForWindow(d.hwndItem);
        const float step=pixels(7,dpi), diameter=pixels(4,dpi);
        const float left=(r.left+r.right-diameter)/2, top=(r.top+r.bottom-diameter)/2;
        Gdiplus::Graphics graphics(d.hDC);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Gdiplus::SolidBrush ink(paintColor(d.itemState&ODS_DISABLED ? palette().muted : palette().ink));
        for (int i=-1;i<=1;++i) graphics.FillEllipse(&ink,left+i*step,top,diameter,diameter);
        return;
    }
    SetBkMode(d.hDC, TRANSPARENT);
    bool collection=row && (d.CtlID==Sets || d.CtlID==NotebookSets);
    bool compact=d.CtlID==NotebookProblems;
    const bool blackCollectionTitle=collection && !isDarkTheme() && activeTheme()!=Theme::Gray;
    SetTextColor(d.hDC,d.itemState & ODS_DISABLED ? palette().muted : destructive ? RGB(255,255,255) :
                 primary ? palette().onPrimary : blackCollectionTitle ? RGB(0,0,0) : palette().ink);
    auto font = SelectObject(d.hDC,fontAt(GetDpiForWindow(d.hwndItem),
                             collection ? FontRole::CollectionTitle : FontRole::Normal));
    int collectionTextRight=-1;
    std::wstring label;
    if (row && d.itemID != UINT(-1)) {
        label=listLabel(d.hwndItem,d.itemID);
        UINT rowDpi=GetDpiForWindow(d.hwndItem);
        RECT content=(d.CtlID==Problems || compact) ? problemContentBounds(d.rcItem,rowDpi) : d.rcItem;
        bool editing=GetPropW(d.hwndItem,L"LJEditing")!=nullptr;
        if (collection) {
            r.left+=pixels(CollectionRowPadding,rowDpi);
            int center=(r.top+r.bottom)/2;
            auto x=[&](int offset){return r.left+pixels(offset,rowDpi);};
            auto y=[&](int offset){return center+pixels(offset,rowDpi);};
            auto tile=CreateSolidBrush(palette().button);
            auto originalBrush=SelectObject(d.hDC,tile);
            auto originalPen=SelectObject(d.hDC,GetStockObject(NULL_PEN));
            drawRoundRect(d.hDC,x(0),y(-17),x(34),y(17),pixels(10,rowDpi),pixels(10,rowDpi));
            SetDCBrushColor(d.hDC,palette().primary);
            SelectObject(d.hDC,GetStockObject(DC_BRUSH));
            POINT folder[]={{x(8),y(-6)},{x(15),y(-6)},{x(18),y(-3)},{x(26),y(-3)},{x(26),y(7)},{x(8),y(7)}};
            Polygon(d.hDC,folder,6);
            SelectObject(d.hDC,originalPen);
            SelectObject(d.hDC,originalBrush);
            DeleteObject(tile);
            r.left=x(CollectionFolderColumn);
        } else if (d.CtlID==Problems || compact) {
            int statusLeft=problemStatusLeft(d.hDC,d.hwndItem,content,rowDpi);
            int diameter=pixels(10,rowDpi);
            int top=(r.top+r.bottom-diameter)/2;
            drawProblemNumber(d.hDC,{content.left+1,r.top,statusLeft,r.bottom},top+diameter/2.0,rowDpi,d.itemID+1);
            r.left=statusLeft;
            COLORREF color=completionColor(status);
            auto prevBrush=SelectObject(d.hDC,GetStockObject(DC_BRUSH));
            auto prevPen=SelectObject(d.hDC,GetStockObject(NULL_PEN));
            SetDCBrushColor(d.hDC,color);
            drawOval(d.hDC,r.left,top,r.left+diameter,top+diameter);
            SelectObject(d.hDC,prevPen);
            SelectObject(d.hDC,prevBrush);
            r.left+=pixels(ProblemStatusColumn,rowDpi);
        }
        if (editing) {
            RECT action=d.CtlID==Problems ? problemDeleteBounds(content,rowDpi) : collectionDeleteBounds(content,rowDpi);
            drawRowIcon(d.hwndItem,d.hDC,action,rowDpi,RowIcon::Delete);
            if (d.CtlID==Sets) {
                RECT rename=renameBounds(action,rowDpi);
                drawRowIcon(d.hwndItem,d.hDC,rename,rowDpi,RowIcon::Rename);
                collectionTextRight=collectionEditTitleRight(rename,rowDpi);
            } else r.right=action.left;
        } else if (!collection && !compact) {
            r.right=content.right-20;
            DrawTextW(d.hDC,L"›",-1,&r,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
        }
    } else if (!row) label = getText(d.hwndItem);
    if (progress)
        drawCollectionProgress(d.hDC,r,GetDpiForWindow(d.hwndItem),*progress);
    if (collectionTextRight>=0) r.right=std::min<LONG>(r.right,collectionTextRight);
    if (difficulty) {
        UINT dpi=GetDpiForWindow(d.hwndItem);
        bool hideDifficulty=GetPropW(d.hwndItem,L"LJHideDifficulty")!=nullptr;
        auto rating=problemRatingBounds(problemContentBounds(d.rcItem,dpi),dpi,hideDifficulty,compact);
        auto content=problemContentBounds(d.rcItem,dpi);
        bool editing=GetPropW(d.hwndItem,L"LJEditing")!=nullptr;
        r.right=rating.left-pixels(12,dpi);
        int start=noteStart(d.hDC,content,dpi)+(hideDifficulty ? pixels(42,dpi) : 0);
        if (!compact) r.right=std::min<LONG>(r.right,start);
        if (!timer.empty()) {
            int right=start+pixels(3,dpi), left=right-pixels(78,dpi);
            r.right=std::min<LONG>(r.right,left-pixels(7,dpi));
            int center=(content.top+content.bottom)/2, half=pixels(15,dpi);
            auto brush=SelectObject(d.hDC,GetStockObject(DC_BRUSH));
            auto pen=SelectObject(d.hDC,GetStockObject(NULL_PEN));
            SetDCBrushColor(d.hDC,blend(palette().paper,palette().selected,24));
            drawRoundRect(d.hDC,left,center-half,right,center+half,pixels(12,dpi),0);
            SelectObject(d.hDC,pen);
            SelectObject(d.hDC,brush);
            RECT timerBounds{left,center-half,right,center+half};
            auto font=SelectObject(d.hDC,fontAt(dpi,FontRole::ProblemNote));
            auto color=SetTextColor(d.hDC,palette().secondary);
            DrawTextW(d.hDC,timer.c_str(),-1,&timerBounds,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            SetTextColor(d.hDC,color);
            SelectObject(d.hDC,font);
        }
        const RECT actions{rating.left,content.top,rating.right,content.bottom};
        auto button=noteButtonBounds(actions,dpi);
        int y=(button.top+button.bottom)/2;
        if (!compact && !editing) {
            drawRowIcon(d.hwndItem,d.hDC,button,dpi,RowIcon::Note);
            drawRowIcon(d.hwndItem,d.hDC,noteButtonBounds(actions,dpi,true),dpi,RowIcon::Notebook);
        }
        if (!note.empty()) {
            auto previousFont=SelectObject(d.hDC,fontAt(dpi,FontRole::ProblemNote));
            int padding=pixels(8,dpi);
            RECT measured{};
            DrawTextW(d.hDC,note.c_str(),-1,&measured,DT_CALCRECT|DT_SINGLELINE|DT_NOPREFIX);
            int height=pixels(30,dpi);
            RECT badge{start+padding,y-height/2,
                std::min<LONG>(start+padding*3+measured.right,(editing ? rating.left : button.left)-padding),y+(height+1)/2};
            if (badge.right-badge.left>padding*2) {
                auto brush=SelectObject(d.hDC,GetStockObject(DC_BRUSH));
                auto oldPen=SelectObject(d.hDC,GetStockObject(NULL_PEN));
                SetDCBrushColor(d.hDC,blend(palette().paper,palette().selected,24));
                drawRoundRect(d.hDC,badge.left,badge.top,badge.right,badge.bottom,pixels(12,dpi),0);
                SelectObject(d.hDC,oldPen);
                SelectObject(d.hDC,brush);
                InflateRect(&badge,-padding,0);
                auto color=SetTextColor(d.hDC,palette().secondary);
                DrawTextW(d.hDC,note.c_str(),-1,&badge,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
                SetTextColor(d.hDC,color);
            }
            SelectObject(d.hDC,previousFont);
        }
        auto star=problemStarBounds(d.hDC,r,label,dpi);
        drawStar(d.hDC,star,dpi,starred);
        if (!hideDifficulty) drawDifficulty(d.hDC,rating,dpi,difficulty);
    }
    if (!row && d.CtlID==LanguageBox) {
        SIZE size{};
        GetTextExtentPoint32W(d.hDC,label.c_str(),(int)label.size(),&size);
        UINT dpi=GetDpiForWindow(d.hwndItem);
        int half=pixels(4,dpi),gap=pixels(8,dpi);
        r.right-=2*half+gap;
        drawTriangle(d.hDC,(r.left+r.right+size.cx)/2+gap+half,(r.top+r.bottom)/2,
                     half,TriangleDirection::Down,GetTextColor(d.hDC));
    }
    DrawTextW(d.hDC, label.c_str(), -1, &r, (row ? DT_LEFT : DT_CENTER) | DT_END_ELLIPSIS | DT_NOPREFIX | DT_VCENTER | DT_SINGLELINE);
    
    SelectObject(d.hDC, font);
}
void drawItem(const DRAWITEMSTRUCT& item,Completion status,int difficulty,const CollectionProgress* progress,bool starred,const std::wstring& note,const std::wstring& timer) {
    if (item.CtlType!=ODT_BUTTON) {
        drawItemContent(item,status,difficulty,progress,starred,note,timer);
        return;
    }
    const RECT& bounds=item.rcItem;
    int width=bounds.right-bounds.left, height=bounds.bottom-bounds.top;
    HDC buffer=CreateCompatibleDC(item.hDC);
    HBITMAP bitmap=buffer && width>0 && height>0 ? CreateCompatibleBitmap(item.hDC,width,height) : nullptr;
    if (bitmap) {
        auto previous=SelectObject(buffer,bitmap);
        DRAWITEMSTRUCT drawing=item;
        drawing.hDC=buffer;
        drawing.rcItem={0,0,width,height};
        drawItemContent(drawing,status,difficulty,progress,starred,note,timer);
        BitBlt(item.hDC,bounds.left,bounds.top,width,height,buffer,0,0,SRCCOPY);
        SelectObject(buffer,previous);
        DeleteObject(bitmap);
    } else drawItemContent(item,status,difficulty,progress,starred,note,timer);
    if (buffer) DeleteDC(buffer);
}

} // namespace ljui
