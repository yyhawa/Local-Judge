#include "app.hpp"
#include <algorithm>
#include <commctrl.h>

namespace lj {

namespace {
constexpr ULONGLONG PanelDuration=140;

RECT childBounds(HWND parent,HWND child) {
    RECT rect{};
    GetWindowRect(child,&rect);
    MapWindowPoints(nullptr,parent,reinterpret_cast<POINT*>(&rect),2);
    return rect;
}
}

App::PanelImage::~PanelImage() { reset(); }
void App::PanelImage::reset() {
    if (previous) SelectObject(dc,previous);
    if (bitmap) DeleteObject(bitmap);
    if (dc) DeleteDC(dc);
    dc=nullptr;
    bitmap=nullptr;
    previous=nullptr;
    geometry={};
}
bool App::PanelImage::allocate(HWND owner,const PanelGeometry& newGeometry) {
    reset();
    const RECT& area=newGeometry.area;
    if (IsRectEmpty(&area)) return false;
    HDC target=GetDC(owner);
    if (!target) return false;
    dc=CreateCompatibleDC(target);
    if (dc) bitmap=CreateCompatibleBitmap(target,area.right-area.left,area.bottom-area.top);
    ReleaseDC(owner,target);
    if (!bitmap) {
        reset();
        return false;
    }
    previous=SelectObject(dc,bitmap);
    geometry=newGeometry;
    return true;
}
void App::PanelImage::swap(PanelImage& other) {
    std::swap(dc,other.dc);
    std::swap(bitmap,other.bitmap);
    std::swap(previous,other.previous);
    std::swap(geometry,other.geometry);
}

App::PanelGeometry App::panelGeometry() const {
    RECT area{};
    GetClientRect(window,&area);
    const auto dpi=GetDpiForWindow(window);
    PanelGeometry frame{};
    if (notebookPage) {
        frame=notebookPanelGeometry(dpi,area);
        frame.toggles={childBounds(window,notebookSetsToggle),childBounds(window,notebookProblemsToggle)};
    } else if (problem) {
        const int margin=pixels(28,dpi);
        frame.area={margin,pixels(WorkTop,dpi),area.right-margin,area.bottom-pixels(50,dpi)};
        const int width=frame.area.right-frame.area.left;
        const int statementEdge=editorVisible ? childBounds(window,gutter).left-frame.area.left : width;
        frame.edges={0,std::clamp(statementEdge,0,std::max(0,width)),width,0};
        frame.slices=2;
        frame.toggles[0]=childBounds(window,toggle);
    }
    for (auto& rect:frame.toggles)
        if (!IsRectEmpty(&rect)) OffsetRect(&rect,-frame.area.left,-frame.area.top);
    return frame;
}

void App::capturePanel(PanelImage& image) {
    const auto area=image.geometry.area;
    int saved=SaveDC(image.dc);
    SetViewportOrgEx(image.dc,-area.left,-area.top,nullptr);
    paintPage(image.dc);
    HWND first=GetWindow(window,GW_CHILD);
    for (HWND child=first ? GetWindow(first,GW_HWNDLAST) : nullptr;child;child=GetWindow(child,GW_HWNDPREV)) {
        if (child==panelOverlay || child==toggle || child==notebookSetsToggle || child==notebookProblemsToggle ||
            !IsWindowVisible(child)) continue;
        const auto bounds=childBounds(window,child);
        RECT visible{};
        if (!IntersectRect(&visible,&area,&bounds)) continue;
        const int layer=SaveDC(image.dc);
        IntersectClipRect(image.dc,visible.left,visible.top,visible.right,visible.bottom);
        SetViewportOrgEx(image.dc,bounds.left-area.left,bounds.top-area.top,nullptr);
        wchar_t cls[24]{};
        GetClassNameW(child,cls,(int)std::size(cls));
        const auto style=GetWindowLongPtrW(child,GWL_STYLE);
        const bool ownerButton=lstrcmpiW(cls,L"Button")==0 && (style&BS_TYPEMASK)==BS_OWNERDRAW;
        const bool ownerStatic=lstrcmpiW(cls,L"Static")==0 && (style&SS_TYPEMASK)==SS_OWNERDRAW;
        if (ownerButton || ownerStatic) {
            DRAWITEMSTRUCT item{};
            item.CtlType=ownerButton ? ODT_BUTTON : ODT_STATIC;
            item.CtlID=GetDlgCtrlID(child);
            item.hwndItem=child;
            item.hDC=image.dc;
            item.itemState=IsWindowEnabled(child) ? 0 : ODS_DISABLED;
            GetClientRect(child,&item.rcItem);
            draw(item);
        } else {
            SendMessageW(child,WM_PRINT,reinterpret_cast<WPARAM>(image.dc),PRF_CLIENT|PRF_NONCLIENT|PRF_ERASEBKGND);
        }
        RestoreDC(image.dc,layer);
    }
    RestoreDC(image.dc,saved);
}

App::PanelGeometry App::displayedPanelGeometry(ULONGLONG now) const {
    PanelGeometry frame=panelFrom.geometry;
    if (!panelStarted || !panelTo.bitmap) return frame;
    const int remaining=(int)(PanelDuration-std::min(PanelDuration,now-panelStarted));
    const int span=(int)(PanelDuration*PanelDuration);
    auto tween=[&](int a,int b) { return b+MulDiv(a-b,remaining*remaining,span); };
    for (int i=1;i<frame.slices;++i) frame.edges[i]=tween(frame.edges[i],panelTo.geometry.edges[i]);
    for (size_t i=0;i<frame.toggles.size();++i) {
        auto& r=frame.toggles[i];
        const auto& to=panelTo.geometry.toggles[i];
        r={tween(r.left,to.left),tween(r.top,to.top),tween(r.right,to.right),tween(r.bottom,to.bottom)};
    }
    return frame;
}

void App::drawPanelFrame(HDC dc,const PanelGeometry& frame) const {
    if (!panelFrom.bitmap) return;
    const int height=frame.area.bottom-frame.area.top;
    if (panelTo.bitmap && frame.edges==panelTo.geometry.edges) {
        BitBlt(dc,0,0,frame.area.right-frame.area.left,height,panelTo.dc,0,0,SRCCOPY);
        return;
    }
    for (int i=0;i<frame.slices;++i) {
        const int width=frame.edges[i+1]-frame.edges[i];
        if (width<=0) continue;
        const int fromWidth=panelFrom.geometry.edges[i+1]-panelFrom.geometry.edges[i];
        const int toWidth=panelTo.geometry.edges[i+1]-panelTo.geometry.edges[i];
        // A slice keeps its original scale and reveals only as much as currently fits.
        const auto& source=panelTo.bitmap && toWidth>fromWidth && width>fromWidth ? panelTo : panelFrom;
        BitBlt(dc,frame.edges[i],0,width,height,source.dc,source.geometry.edges[i],0,SRCCOPY);
    }
}
void App::drawPanelToggles(HDC dc,const PanelGeometry& frame) const {
    const std::array<HWND,2> controls=notebookPage ? std::array<HWND,2>{notebookSetsToggle,notebookProblemsToggle} :
                                                    std::array<HWND,2>{toggle,nullptr};
    for (size_t i=0;i<controls.size();++i) {
        if (!controls[i] || IsRectEmpty(&frame.toggles[i])) continue;
        DRAWITEMSTRUCT item{};
        item.CtlType=ODT_BUTTON;
        item.CtlID=GetDlgCtrlID(controls[i]);
        item.hwndItem=controls[i];
        item.hDC=dc;
        item.rcItem=frame.toggles[i];
        draw(item);
    }
}

LRESULT CALLBACK App::panelOverlayProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR ref) {
    auto& app=*reinterpret_cast<App*>(ref);
    if (msg==WM_NCHITTEST) return HTCLIENT;
    if (msg==WM_ERASEBKGND) return 1;
    if (msg==WM_PAINT || (msg==WM_PRINTCLIENT && wp)) {
        const auto frame=app.displayedPanelGeometry(GetTickCount64());
        auto paint=[&](HDC dc) {
            app.drawPanelFrame(dc,frame);
            app.drawPanelToggles(dc,frame);
        };
        if (msg==WM_PRINTCLIENT) paint(reinterpret_cast<HDC>(wp));
        else paintBufferedClient(hwnd,paint);
        return 0;
    }
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(hwnd,panelOverlayProc,id);
    return DefSubclassProc(hwnd,msg,wp,lp);
}

void App::transitionPanel(int id) {
    if (panelFrom.bitmap) return;
    auto change=[&] {
        if (id==Toggle) {
            editorVisible=!editorVisible;
        } else {
            auto& collapsed=id==NotebookSetsToggle ? notebookSetsCollapsed : notebookProblemsCollapsed;
            collapsed=!collapsed;
        }
        layout();
    };
    if (!IsWindowVisible(window) || IsIconic(window) || outputDragging ||
        (notebookPage && notebookField && notebookDocument.isComposing())) {
        finishPanelAnimation();
        change();
        return;
    }
    PanelImage start;
    const auto from=panelGeometry();
    if (!start.allocate(window,from)) {
        finishPanelAnimation();
        change();
        return;
    }
    capturePanel(start);

    if (!panelOverlay) {
        panelOverlay=CreateWindowExW(0,L"STATIC",nullptr,WS_CHILD|WS_CLIPSIBLINGS,0,0,0,0,
                                     window,nullptr,instance,nullptr);
        if (panelOverlay && !SetWindowSubclass(panelOverlay,panelOverlayProc,1,reinterpret_cast<DWORD_PTR>(this))) {
            DestroyWindow(panelOverlay);
            panelOverlay=nullptr;
        }
    }
    if (!panelOverlay) {
        change();
        return;
    }
    panelFrom.swap(start);
    panelTo.reset();
    panelStarted=0;
    const auto area=from.area;
    SetWindowPos(panelOverlay,HWND_TOP,area.left,area.top,area.right-area.left,area.bottom-area.top,
                 SWP_NOACTIVATE|SWP_SHOWWINDOW);
    InvalidateRect(panelOverlay,nullptr,FALSE);
    UpdateWindow(panelOverlay);
    change();

    const auto to=panelGeometry();
    if (!EqualRect(&area,&to.area) || to.slices!=from.slices || !panelTo.allocate(window,to)) {
        finishPanelAnimation();
        return;
    }
    capturePanel(panelTo);
    panelStarted=GetTickCount64();
    if (!SetTimer(window,PanelTransitionTimer,15,nullptr)) finishPanelAnimation();
}
void App::tickPanelAnimation() {
    if (!panelStarted || GetTickCount64()-panelStarted>=PanelDuration) finishPanelAnimation();
    else InvalidateRect(panelOverlay,nullptr,FALSE);
}
void App::finishPanelAnimation() {
    if (!panelFrom.bitmap) return;
    KillTimer(window,PanelTransitionTimer);
    const auto area=panelFrom.geometry.area;
    show(panelOverlay,false);
    panelStarted=0;
    panelFrom.reset();
    panelTo.reset();
    RedrawWindow(window,&area,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
}

} // namespace lj
