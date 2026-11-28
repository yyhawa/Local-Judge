#include "ui_internal.hpp"
#include "problem.hpp"
#include <commctrl.h>
#include <richedit.h>
#include <algorithm>
#include <memory>
#include <string_view>
#include <vector>

namespace ljui {

static constexpr wchar_t StatementHeadingsProperty[]=L"LJStatementHeadings";
static constexpr int headingSpaceBefore(bool first) { return first ? 120 : 180; } // RTF twips
static void drawStatementHeadings(HWND view,HDC dc,const std::vector<CHARRANGE>& headings);

static LRESULT CALLBACK statementHeadingsProc(HWND view,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR) {
    if (msg==WM_SETTEXT || msg==WM_NCDESTROY)
        delete reinterpret_cast<std::vector<CHARRANGE>*>(RemovePropW(view,StatementHeadingsProperty));
    auto* headings=reinterpret_cast<const std::vector<CHARRANGE>*>(GetPropW(view,StatementHeadingsProperty));
    if (headings && msg==WM_ERASEBKGND) return 1;
    if (headings && msg==WM_PAINT && !wp) {
        paintBufferedClient(view,[&](HDC dc) {
            RECT client{};
            GetClientRect(view,&client);
            FillRect(dc,&client,paperBrush);
            DefSubclassProc(view,WM_PRINTCLIENT,(WPARAM)dc,PRF_CLIENT|PRF_ERASEBKGND);
            drawStatementHeadings(view,dc,*headings);
        });
        return 0;
    }
    auto result=DefSubclassProc(view,msg,wp,lp);
    if (headings && msg==WM_PRINTCLIENT && wp) drawStatementHeadings(view,(HDC)wp,*headings);
    return result;
}

void decorateStatement(HWND view) { SetWindowSubclass(view,statementHeadingsProc,2,0); }

void renderStatement(HWND view, const Problem& p) {
    auto headings=std::make_unique<std::vector<CHARRANGE>>();
    LONG offset=0;
    std::string rtf=R"({\rtf1\ansi\deff0{\fonttbl{\f0 Microsoft YaHei UI;}}{\colortbl;)";
    for (auto color : {palette().border,palette().heading,palette().ink}) {
        rtf+="\\red"+std::to_string(GetRValue(color))+"\\green"+std::to_string(GetGValue(color))+
             "\\blue"+std::to_string(GetBValue(color))+";";
    }
    rtf+=R"(}\uc1\f0\fs22 )";
    auto append = [&](const std::string& text) {
        auto value = wide(text);
        for (size_t i=0; i<value.size(); ++i) {
            wchar_t c=value[i];
            ++offset;
            if (c==L'\r' || c==L'\n') {
                if (c==L'\r' && i+1<value.size() && value[i+1]==L'\n') ++i;
                rtf += "\\line ";
            } else if (c==L'\t') rtf += "\\tab ";
            else if (c>=32 && c<127) {
                if (c==L'{' || c==L'}' || c==L'\\') rtf+='\\';
                rtf+=(char)c;
            } else rtf+="\\u"+std::to_string((int)(short)c)+"?";
        }
    };
    auto section = [&](const std::string& heading, const std::string& body, bool first=false) {
        rtf += first ? R"(\pard\li240\ri150)" :
                       R"(\par\pard\li150\fi90\ri150\brdrt\brdrs\brdrw12\brsp60\brdrcf1)";
        rtf += "\\sb"+std::to_string(headingSpaceBefore(first))+R"(\sa70\b\cf2 )";
        if (!first) ++offset;
        LONG start=offset;
        append(heading);
        headings->push_back({start,offset});
        rtf += R"(\par\pard\li240\ri150\b0\cf3 )";
        ++offset;
        append(body);
    };
    section(englishUi() ? "Problem Description" : "题目描述",p.description,true);
    section(englishUi() ? "Input Format" : "输入格式",p.input);
    section(englishUi() ? "Output Format" : "输出格式",p.output);
    for (size_t i=0; i<p.samples.size(); ++i)
        section((englishUi() ? "Sample " : "样例 ")+std::to_string(i+1),
                (englishUi() ? "Input\n" : "输入\n")+p.samples[i].input+
                (englishUi() ? "\nOutput\n" : "\n输出\n")+p.samples[i].output);
    section(englishUi() ? "Base Time Limit" : "基础时间限制","CPU "+std::to_string(p.timeMs)+"ms/case");
    section(englishUi() ? "Base Memory Limit" : "基础内存限制",std::to_string(p.memoryMiB)+" MiB");
    rtf += '}';
    std::string_view remaining(rtf);
    EDITSTREAM stream{};
    stream.dwCookie=(DWORD_PTR)&remaining;
    stream.pfnCallback=[](DWORD_PTR cookie, LPBYTE dest, LONG capacity, LONG* count)->DWORD {
        auto& data=*reinterpret_cast<std::string_view*>(cookie);
        *count=(LONG)std::min(data.size(),(size_t)capacity);
        std::copy_n(data.data(),*count,dest);
        data.remove_prefix(*count);
        return 0;
    };
    SendMessageW(view,EM_STREAMIN,SF_RTF,(LPARAM)&stream);
    delete reinterpret_cast<std::vector<CHARRANGE>*>(RemovePropW(view,StatementHeadingsProperty));
    if (!stream.dwError && SetPropW(view,StatementHeadingsProperty,(HANDLE)headings.get())) headings.release();
    SendMessageW(view,EM_SETSEL,0,0);
    InvalidateRect(view,nullptr,FALSE);
}
static void drawStatementHeadings(HWND view,HDC dc,const std::vector<CHARRANGE>& headings) {
    UINT dpi=GetDpiForWindow(view);
    RECT client{};
    GetClientRect(view,&client);
    TEXTMETRICW metrics{};
    auto old=SelectObject(dc,fontAt(dpi,FontRole::Normal));
    GetTextMetricsW(dc,&metrics);
    SelectObject(dc,old);
    LONG visible=(LONG)SendMessageW(view,EM_LINEINDEX,SendMessageW(view,EM_GETFIRSTVISIBLELINE,0,0),0);
    auto first=std::lower_bound(headings.begin(),headings.end(),visible,
                                [](const CHARRANGE& range,LONG index) { return range.cpMax<index; });
    auto accent=palette().primary;
    Gdiplus::SolidBrush shade(Gdiplus::Color(25,GetRValue(accent),GetGValue(accent),GetBValue(accent)));
    Gdiplus::Graphics graphics(dc);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    int horizontal=pixels(6,dpi),vertical=pixels(1,dpi);
    for (auto item=first;item!=headings.end();++item) {
        POINTL from{},to{};
        SendMessageW(view,EM_POSFROMCHAR,(WPARAM)&from,item->cpMin);
        SendMessageW(view,EM_POSFROMCHAR,(WPARAM)&to,item->cpMax);
        if (from.y>=client.bottom) break;
        int down=MulDiv(headingSpaceBefore(item==headings.begin()),dpi,1440);
        if (from.y!=to.y || to.x<=from.x || from.y+down+metrics.tmHeight+vertical<0) continue;
        Gdiplus::GraphicsPath path;
        if (roundRectPath(path,from.x-horizontal,from.y-vertical+down,to.x+horizontal,
                          from.y+metrics.tmHeight+vertical+down,pixels(10,dpi))) graphics.FillPath(&shade,&path);
    }
}

} // namespace ljui
