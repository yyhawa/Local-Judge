#include "ui_internal.hpp"
#include <commctrl.h>
#include <richedit.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <algorithm>
#include <optional>

namespace ljui {

static bool visibleScrollBar(HWND hwnd,LONG object,SCROLLBARINFO& bar) {
    bar.cbSize=sizeof(bar);
    return GetScrollBarInfo(hwnd,object,&bar) && !IsRectEmpty(&bar.rcScrollBar) &&
           !(bar.rgstate[0]&(STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_OFFSCREEN));
}


static void paintDarkScrollBar(HDC dc,const SCROLLBARINFO& bar,bool vertical) {
    RECT track{0,0,bar.rcScrollBar.right-bar.rcScrollBar.left,bar.rcScrollBar.bottom-bar.rcScrollBar.top};
    HBRUSH brush=(HBRUSH)GetStockObject(DC_BRUSH);
    SelectObject(dc,brush);
    SelectObject(dc,GetStockObject(NULL_PEN));
    SetDCBrushColor(dc,palette().field);
    FillRect(dc,&track,brush);

    int width=vertical ? track.right-track.left : track.bottom-track.top;
    int length=vertical ? track.bottom-track.top : track.right-track.left;
    if (!(bar.rgstate[3]&(STATE_SYSTEM_UNAVAILABLE|STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_OFFSCREEN)) &&
        bar.xyThumbBottom>bar.xyThumbTop) {
        int inset=std::max(1,width/4);
        RECT thumb=vertical ? RECT{track.left+inset,track.top+bar.xyThumbTop,track.right-inset,track.top+bar.xyThumbBottom}
                            : RECT{track.left+bar.xyThumbTop,track.top+inset,track.left+bar.xyThumbBottom,track.bottom-inset};
        SetDCBrushColor(dc,blend(palette().border,palette().muted,24));
        FillRect(dc,&thumb,brush);
    }

    if (!bar.dxyLineButton) return;
    auto arrow=[&](int position,int direction,DWORD state) {
        int half=std::max(1,width/5);
        auto facing=vertical ? (direction<0 ? TriangleDirection::Up : TriangleDirection::Down)
                             : (direction<0 ? TriangleDirection::Left : TriangleDirection::Right);
        drawTriangle(dc,vertical ? width/2 : position,vertical ? position : width/2,half,facing,
                     state&STATE_SYSTEM_UNAVAILABLE ? palette().border : palette().muted);
    };
    arrow(bar.dxyLineButton/2,-1,bar.rgstate[1]);
    arrow(length-bar.dxyLineButton/2,1,bar.rgstate[5]);
}

struct ScrollBarFace {
    explicit ScrollBarFace(bool isVertical) : vertical(isVertical) {}
    HWND window{};
    bool vertical;
    SCROLLBARINFO bar{};
    bool corner{};
    RECT bounds{};
    std::optional<SCROLLINFO> drag;
};

static void placeScrollThumb(SCROLLBARINFO& bar,const SCROLLINFO& info,int index,bool vertical) {
    int extent=vertical ? bar.rcScrollBar.bottom-bar.rcScrollBar.top : bar.rcScrollBar.right-bar.rcScrollBar.left;
    int thumb=bar.xyThumbBottom-bar.xyThumbTop;
    int travel=extent-2*bar.dxyLineButton-thumb;
    int range=info.nMax-info.nMin-std::max(0,(int)info.nPage-1);
    if (thumb<=0 || travel<=0 || range<=0) return;
    int position=std::clamp(index-info.nMin,0,range);
    bar.xyThumbTop=bar.dxyLineButton+MulDiv(travel,position,range);
    bar.xyThumbBottom=bar.xyThumbTop+thumb;
}

static bool paintNativeScrollBar(HWND hwnd,HDC target,const ScrollBarFace& face) {
    RECT client{};
    GetClientRect(hwnd,&client);
    if (IsRectEmpty(&client)) return true;
    HTHEME theme=OpenThemeData(hwnd,L"ScrollBar");
    if (!theme) return false;
    BITMAPINFO image{};
    image.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    image.bmiHeader.biWidth=client.right;
    image.bmiHeader.biHeight=-client.bottom;
    image.bmiHeader.biPlanes=1;
    image.bmiHeader.biBitCount=32;
    void* pixels=nullptr;
    HDC dc=CreateCompatibleDC(target);
    HBITMAP bitmap=dc ? CreateDIBSection(dc,&image,DIB_RGB_COLORS,&pixels,nullptr,0) : nullptr;
    if (bitmap) {
        auto old=SelectObject(dc,bitmap);
        FillRect(dc,&client,(HBRUSH)GetStockObject(WHITE_BRUSH));
        const auto& bar=face.bar;
        bool vertical=face.vertical;
        int width=bar.rcScrollBar.right-bar.rcScrollBar.left;
        int height=bar.rcScrollBar.bottom-bar.rcScrollBar.top;
        int length=vertical ? height : width;
        int button=bar.dxyLineButton;
        auto part=[&](int id,int state,int a,int b) {
            RECT box=vertical ? RECT{0,a,width,b} : RECT{a,0,b,height};
            if (!IsRectEmpty(&box)) DrawThemeBackground(theme,dc,id,state,&box,nullptr);
        };
        auto state=[&](int segment) {
            DWORD flags=bar.rgstate[segment];
            if (flags&STATE_SYSTEM_UNAVAILABLE) return SCRBS_DISABLED;
            if ((flags&STATE_SYSTEM_PRESSED) || (segment==3 && face.drag)) return SCRBS_PRESSED;
            return (flags&STATE_SYSTEM_HOTTRACKED) ? SCRBS_HOT : SCRBS_NORMAL;
        };
        bool hasThumb=bar.xyThumbBottom>bar.xyThumbTop &&
            !(bar.rgstate[3]&(STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_OFFSCREEN|STATE_SYSTEM_UNAVAILABLE));
        part(vertical ? SBP_UPPERTRACKVERT : SBP_UPPERTRACKHORZ,state(2),button,hasThumb ? bar.xyThumbTop : length-button);
        part(vertical ? SBP_LOWERTRACKVERT : SBP_LOWERTRACKHORZ,state(4),hasThumb ? bar.xyThumbBottom : length-button,length-button);
        if (hasThumb) {
            part(vertical ? SBP_THUMBBTNVERT : SBP_THUMBBTNHORZ,state(3),bar.xyThumbTop,bar.xyThumbBottom);
            part(vertical ? SBP_GRIPPERVERT : SBP_GRIPPERHORZ,state(3),bar.xyThumbTop,bar.xyThumbBottom);
        }
        part(SBP_ARROWBTN,(vertical ? ABS_UPNORMAL : ABS_LEFTNORMAL)+state(1)-1,0,button);
        part(SBP_ARROWBTN,(vertical ? ABS_DOWNNORMAL : ABS_RIGHTNORMAL)+state(5)-1,length-button,length);
        if (face.corner) {
            RECT corner{width,0,client.right,client.bottom};
            DrawThemeBackground(theme,dc,SBP_SIZEBOX,SZB_RIGHTALIGN,&corner,nullptr);
        }
        // Recolor the system artwork while retaining its geometry and antialiasing.
        GdiFlush();
        auto* color=static_cast<RGBQUAD*>(pixels);
        for (size_t i=0,n=(size_t)client.right*client.bottom;i<n;++i) {
            auto& pixel=color[i];
            int light=(77*pixel.rgbRed+150*pixel.rgbGreen+29*pixel.rgbBlue)/256;
            auto tint=blend(palette().field,palette().muted,(255-light)*100/255);
            pixel={GetBValue(tint),GetGValue(tint),GetRValue(tint),0};
        }
        BitBlt(target,0,0,client.right,client.bottom,dc,0,0,SRCCOPY);
        SelectObject(dc,old);
        DeleteObject(bitmap);
    }
    if (dc) DeleteDC(dc);
    CloseThemeData(theme);
    return bitmap!=nullptr;
}

static LRESULT CALLBACK scrollBarFaceProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
    const auto& face=*reinterpret_cast<const ScrollBarFace*>(data);
    if (msg==WM_NCHITTEST) return HTTRANSPARENT;
    if (msg==WM_ERASEBKGND) return 1;
    if (msg==WM_THEMECHANGED) InvalidateRect(hwnd,nullptr,FALSE);
    if (msg==WM_PAINT || msg==WM_PRINTCLIENT) {
        auto draw=[&](HDC dc) {
            if (paintNativeScrollBar(hwnd,dc,face)) return;
            if (face.corner) {
                RECT client{};
                GetClientRect(hwnd,&client);
                SetDCBrushColor(dc,palette().field);
                FillRect(dc,&client,(HBRUSH)GetStockObject(DC_BRUSH));
            }
            paintDarkScrollBar(dc,face.bar,face.vertical);
        };
        if (wp) draw((HDC)wp);
        else {
            PAINTSTRUCT paint{};
            HDC dc=BeginPaint(hwnd,&paint);
            if (!IsRectEmpty(&paint.rcPaint)) draw(dc);
            EndPaint(hwnd,&paint);
        }
        return 0;
    }
    return DefSubclassProc(hwnd,msg,wp,lp);
}

static void syncScrollBarFace(HWND owner,ScrollBarFace& face,SCROLLBARINFO* bar,
                              const SCROLLBARINFO* verticalBar,bool tracking,bool listBox) {
    if (!bar) {
        if (face.window && (GetWindowLongPtrW(face.window,GWL_STYLE)&WS_VISIBLE))
            ShowWindow(face.window,SW_HIDE);
        return;
    }
    if (face.drag) {
        placeScrollThumb(*bar,*face.drag,face.drag->nTrackPos,face.vertical);
        bar->rgstate[3]|=STATE_SYSTEM_PRESSED;
    } else if (face.vertical && listBox) {
        SCROLLINFO info{sizeof(info),SIF_POS|SIF_RANGE|SIF_PAGE,0,0,0,0,0};
        if (GetScrollInfo(owner,SB_VERT,&info)) placeScrollThumb(*bar,info,info.nPos,true);
    }
    HWND parent=GetParent(owner);
    if (!face.window) {
        face.window=CreateWindowExW(0,L"STATIC",nullptr,WS_CHILD|WS_CLIPSIBLINGS,
                                   0,0,0,0,parent,nullptr,instance,nullptr);
        if (!face.window) return;
        if (!SetWindowSubclass(face.window,scrollBarFaceProc,1,(DWORD_PTR)&face)) {
            DestroyWindow(face.window);
            face.window=nullptr;
            return;
        }
        // Clip native painting while leaving hit testing and thumb capture with the edit control.
        SetWindowPos(face.window,GetWindow(owner,GW_HWNDPREV),0,0,0,0,
                     SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    }
    RECT bounds=bar->rcScrollBar;
    if (verticalBar) bounds.right=verticalBar->rcScrollBar.right;
    MapWindowPoints(nullptr,parent,reinterpret_cast<POINT*>(&bounds),2);
    int width=bar->rcScrollBar.right-bar->rcScrollBar.left;
    int height=bar->rcScrollBar.bottom-bar->rcScrollBar.top;
    bool changed=face.bar.xyThumbTop!=bar->xyThumbTop || face.bar.xyThumbBottom!=bar->xyThumbBottom ||
                 face.bar.dxyLineButton!=bar->dxyLineButton || face.corner!=(verticalBar!=nullptr) ||
                 face.bar.rcScrollBar.right-face.bar.rcScrollBar.left!=width ||
                 face.bar.rcScrollBar.bottom-face.bar.rcScrollBar.top!=height ||
                 !std::equal(face.bar.rgstate,face.bar.rgstate+6,bar->rgstate);
    face.bar=*bar;
    face.corner=verticalBar!=nullptr;
    if (!EqualRect(&face.bounds,&bounds) || !(GetWindowLongPtrW(face.window,GWL_STYLE)&WS_VISIBLE)) {
        face.bounds=bounds;
        SetWindowPos(face.window,nullptr,bounds.left,bounds.top,bounds.right-bounds.left,bounds.bottom-bounds.top,
                     SWP_NOACTIVATE|SWP_NOZORDER|SWP_SHOWWINDOW);
    }
    if (changed) {
        InvalidateRect(face.window,nullptr,FALSE);
        if (tracking) UpdateWindow(face.window);
    }
}

struct ThemedScrollBars {
    bool listBox=false;
    ScrollBarFace vertical{true},horizontal{false};
};

static bool syncScrollBarFaces(HWND hwnd,ThemedScrollBars& faces,UINT msg,WPARAM wp,bool tracking) {
    SCROLLBARINFO vertical{},horizontal{};
    const bool dark=isDarkTheme() && IsWindowVisible(hwnd) && !(msg==WM_SHOWWINDOW && !wp);
    const bool hasVertical=dark && visibleScrollBar(hwnd,OBJID_VSCROLL,vertical);
    const bool hasHorizontal=dark && visibleScrollBar(hwnd,OBJID_HSCROLL,horizontal);
    syncScrollBarFace(hwnd,faces.vertical,hasVertical ? &vertical : nullptr,nullptr,tracking && msg==WM_VSCROLL,faces.listBox);
    syncScrollBarFace(hwnd,faces.horizontal,hasHorizontal ? &horizontal : nullptr,
                      hasVertical ? &vertical : nullptr,tracking && msg==WM_HSCROLL,faces.listBox);
    return (!hasVertical || (faces.vertical.window && IsWindowVisible(faces.vertical.window))) &&
           (!hasHorizontal || (faces.horizontal.window && IsWindowVisible(faces.horizontal.window)));
}

static LRESULT CALLBACK themedScrollBars(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
    auto& faces=*reinterpret_cast<ThemedScrollBars*>(data);
    if (msg==WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd,themedScrollBars,id);
        for (HWND face : {faces.vertical.window,faces.horizontal.window})
            if (face) DestroyWindow(face);
        delete &faces;
        return DefSubclassProc(hwnd,msg,wp,lp);
    }
    if (msg==WM_WINDOWPOSCHANGING && isDarkTheme()) {
        auto result=DefSubclassProc(hwnd,msg,wp,lp);
        auto& position=*reinterpret_cast<WINDOWPOS*>(lp);
        // Queue the first paint after the dark faces have been positioned.
        if (position.flags&SWP_SHOWWINDOW) position.flags|=SWP_NOREDRAW;
        return result;
    }
    if (msg==WM_NCPAINT && isDarkTheme()) {
        const auto style=GetWindowLongPtrW(hwnd,GWL_STYLE);
        const auto extended=GetWindowLongPtrW(hwnd,GWL_EXSTYLE);
        const bool covered=syncScrollBarFaces(hwnd,faces,msg,wp,false);
        // These controls only need native nonclient painting when they have a frame
        // or when creating a themed scrollbar failed.
        if (covered && !(style&(WS_BORDER|WS_DLGFRAME|WS_THICKFRAME)) &&
            !(extended&(WS_EX_CLIENTEDGE|WS_EX_STATICEDGE|WS_EX_WINDOWEDGE))) return 0;
        return DefSubclassProc(hwnd,msg,wp,lp);
    }
    bool tracking=isDarkTheme() && (msg==WM_VSCROLL || msg==WM_HSCROLL) && LOWORD(wp)==SB_THUMBTRACK;
    if (tracking) {
        // Native tracking can move the thumb before the committed scroll position changes.
        SCROLLINFO info{sizeof(info),SIF_TRACKPOS|SIF_RANGE|SIF_PAGE,0,0,0,0,0};
        if (GetScrollInfo(hwnd,msg==WM_VSCROLL ? SB_VERT : SB_HORZ,&info))
            (msg==WM_VSCROLL ? faces.vertical : faces.horizontal).drag=info;
    }
    auto result=DefSubclassProc(hwnd,msg,wp,lp);
    if (msg==WM_CAPTURECHANGED || msg==WM_NCLBUTTONDOWN ||
        ((msg==WM_VSCROLL || msg==WM_HSCROLL) && LOWORD(wp)==SB_ENDSCROLL)) {
        faces.vertical.drag.reset();
        faces.horizontal.drag.reset();
    }
    switch (msg) {
    case WM_NCPAINT: case WM_PAINT: case WM_WINDOWPOSCHANGED: case WM_SHOWWINDOW:
    case WM_VSCROLL: case WM_HSCROLL: case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
    case WM_NCLBUTTONDOWN: case WM_CAPTURECHANGED: case WM_ENABLE:
    case WM_NCMOUSELEAVE: case LB_SETTOPINDEX:
    case EM_LINESCROLL: case EM_SETSCROLLPOS: case EM_SCROLLCARET:
        break;
    case WM_TIMER:
        if (wp!=CollectionScrollTimer) return result;
        break;
    case WM_NCMOUSEMOVE:
        if (wp!=HTVSCROLL && wp!=HTHSCROLL) return result;
        break;
    default:
        return result;
    }
    syncScrollBarFaces(hwnd,faces,msg,wp,tracking);
    if (msg==WM_WINDOWPOSCHANGED && isDarkTheme()) {
        const auto flags=reinterpret_cast<const WINDOWPOS*>(lp)->flags;
        if ((flags&(SWP_SHOWWINDOW|SWP_NOREDRAW))==(SWP_SHOWWINDOW|SWP_NOREDRAW))
            RedrawWindow(hwnd,nullptr,nullptr,RDW_INVALIDATE|RDW_FRAME|RDW_NOERASE);
    }
    return result;
}

void themeScrollBars(HWND hwnd) {
    auto* faces=new ThemedScrollBars;
    wchar_t className[32]{};
    GetClassNameW(hwnd,className,(int)std::size(className));
    faces->listBox=lstrcmpiW(className,L"ListBox")==0;
    if (!SetWindowSubclass(hwnd,themedScrollBars,1,(DWORD_PTR)faces)) delete faces;
}

} // namespace ljui
