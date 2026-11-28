#include "editor_ui.hpp"
#include "editor_document.hpp"
#include "ui.hpp"
#include <cwctype>
#include <unordered_set>

namespace editor_ui {

static constexpr COLORREF DefaultColor=RGB(39,48,58);

void highlight(HWND editor, bool python) {
    auto text=documentText(editor);
    highlightRange(editor,python,text,0);
}

void highlightRange(HWND editor,bool python,std::wstring_view s,long offset) {
    Interface<ITextDocument> doc;
    if (!textDocument(editor,doc)) return;
    if (s.empty()) return;
    static const std::unordered_set<std::wstring_view> words = {
        L"alignas",L"alignof",L"asm",L"auto",L"bool",L"break",L"case",L"catch",L"char",L"char16_t",L"char32_t",
        L"class",L"const",L"constexpr",L"const_cast",L"continue",L"decltype",L"default",L"delete",L"do",L"double",
        L"dynamic_cast",L"else",L"enum",L"explicit",L"export",L"extern",L"false",L"float",L"for",L"friend",L"goto",
        L"if",L"inline",L"int",L"long",L"mutable",L"namespace",L"new",L"noexcept",L"nullptr",L"operator",L"private",
        L"protected",L"public",L"register",L"reinterpret_cast",L"restrict",L"return",L"short",L"signed",L"sizeof",
        L"static",L"static_assert",L"static_cast",L"struct",L"switch",L"template",L"this",L"thread_local",L"throw",
        L"true",L"try",L"typedef",L"typeid",L"typename",L"union",L"unsigned",L"using",L"virtual",L"void",L"volatile",
        L"wchar_t",L"while",L"_Bool",L"_Atomic",L"_Generic",L"_Static_assert"};
    static const std::unordered_set<std::wstring_view> pythonWords = {
        L"False",L"None",L"True",L"and",L"as",L"assert",L"async",L"await",L"break",L"class",L"continue",
        L"def",L"del",L"elif",L"else",L"except",L"finally",L"for",L"from",L"global",L"if",L"import",L"in",
        L"is",L"lambda",L"nonlocal",L"not",L"or",L"pass",L"raise",L"return",L"try",L"while",L"with",L"yield"};
    static const std::unordered_set<std::wstring_view> cppTypes={
        L"auto",L"bool",L"char",L"char16_t",L"char32_t",L"double",L"float",L"int",L"long",
        L"short",L"signed",L"unsigned",L"void",L"wchar_t",L"_Bool",L"size_t",L"ptrdiff_t",
        L"int8_t",L"int16_t",L"int32_t",L"int64_t",L"uint8_t",L"uint16_t",L"uint32_t",L"uint64_t",
        L"string",L"string_view",L"vector",L"array",L"deque",L"list",L"pair",L"tuple",L"map",
        L"unordered_map",L"set",L"unordered_set",L"stack",L"queue",L"priority_queue",L"optional"};
    static const std::unordered_set<std::wstring_view> pythonTypes={
        L"bool",L"bytes",L"bytearray",L"complex",L"dict",L"float",L"frozenset",L"int",
        L"list",L"object",L"set",L"str",L"tuple",L"type"};
    static const std::unordered_set<std::wstring_view> pythonBuiltins={
        L"abs",L"all",L"any",L"enumerate",L"filter",L"input",L"isinstance",L"len",L"map",
        L"max",L"min",L"next",L"open",L"print",L"range",L"reversed",L"round",L"sorted",L"sum",L"zip"};
    static const std::unordered_set<std::wstring_view> literals={
        L"true",L"false",L"nullptr",L"NULL",L"True",L"False",L"None"};
    Interface<ITextRange> range;
    if (FAILED(doc.ptr->Range(0,0,&range.ptr))) return;
    RECT rect{};
    GetClientRect(editor,&rect);
    POINTL bottom{rect.right,rect.bottom};
    long begin = SendMessageW(editor, EM_LINEINDEX, SendMessageW(editor,EM_GETFIRSTVISIBLELINE,0,0),0);
    long lastLine = SendMessageW(editor, EM_EXLINEFROMCHAR,0,SendMessageW(editor,EM_CHARFROMPOS,0,(LPARAM)&bottom));
    long end = SendMessageW(editor, EM_LINEINDEX,lastLine+2,0);
    if (end < 0) end = offset+(long)s.size();
    begin=std::max(0L,begin-offset);
    end=std::min((long)s.size(),end-offset);
    if (end<=begin) return;
    auto paint = [&](long a, long b, COLORREF color) {
        a = std::max(a,begin); b = std::min(b,end);
        if (a >= b || FAILED(range.ptr->SetRange(a+offset,b+offset))) return;
        Interface<ITextFont> font;
        if (SUCCEEDED(range.ptr->GetFont(&font.ptr))) font.ptr->SetForeColor(color);
    };
    auto paintToken=[&](long a,long b,COLORREF color) {
        if (ljui::isDarkTheme()) {
            auto brighten=[](BYTE channel) { return std::min(255,128+channel*7/10); };
            color=RGB(brighten(GetRValue(color)),brighten(GetGValue(color)),brighten(GetBValue(color)));
        }
        paint(a,b,color);
    };
    long frozen{};
    doc.ptr->Freeze(&frozen);
    doc.ptr->Undo(tomSuspend,nullptr);
    paint(begin,end,ljui::isDarkTheme() ? ljui::palette().ink : DefaultColor);
    auto skipSpaces=[&](size_t at) {
        while (at<s.size() && (s[at]==L' ' || s[at]==L'\t')) ++at;
        return at;
    };
    bool typeNameNext=false;
    for (size_t i=0; i<s.size() && i<(size_t)end;) {
        size_t a=i++;
        wchar_t c=s[a];
        COLORREF color;
        if (!python && c==L'/' && i<s.size() && s[i]==L'*') {
            size_t close=s.find(L"*/",i+1);
            i=close==s.npos?s.size():close+2;
            color=RGB(96,119,105);
        } else if ((python && c==L'#') || (!python && c==L'/' && i<s.size() && s[i]==L'/')) {
            i=s.find_first_of(L"\r\n",i);
            if (i==s.npos) i=s.size();
            color=RGB(96,119,105);
        } else if (c==L'"' || c==L'\'') {
            i=quotedEnd(s,a,python);
            color=RGB(38,119,86);
        } else if (c==L'#') {
            i=skipSpaces(i);
            auto directive=i;
            while (i<s.size() && iswalpha(s[i])) ++i;
            color=RGB(137,78,142);
            if (std::wstring_view(s).substr(directive,i-directive)==L"include") {
                auto header=skipSpaces(i);
                if (header<s.size() && s[header]==L'<') {
                    auto close=s.find_first_of(L">\r\n",header+1);
                    if (close!=s.npos && s[close]==L'>') {
                        paintToken((long)a,(long)i,color);
                        a=header;
                        i=close+1;
                        color=RGB(38,119,86);
                    }
                }
            }
        } else if (python && c==L'@' && [&] {
            auto previous=s.find_last_not_of(L" \t",a ? a-1 : 0);
            return !a || previous==s.npos || s[previous]==L'\r' || s[previous]==L'\n';
        }()) {
            while (i<s.size() && (iswalnum(s[i]) || s[i]==L'_' || s[i]==L'.')) ++i;
            color=RGB(137,78,142);
        } else if (iswdigit(c)) {
            while (i<s.size() && (iswalnum(s[i]) || s[i]==L'.' ||
                   (python ? s[i]==L'_' : s[i]==L'\''))) ++i;
            color=RGB(165,86,35);
        } else if (iswalpha(c) || c==L'_') {
            while (i<s.size() && (iswalnum(s[i]) || s[i]==L'_')) ++i;
            auto token=std::wstring_view(s).substr(a,i-a);
            bool typeName=typeNameNext;
            typeNameNext=token==L"class" || (!python && (token==L"struct" || token==L"union" || token==L"enum"));
            auto next=skipSpaces(i);
            if (literals.count(token)) color=RGB(165,86,35);
            else if ((python ? pythonTypes : cppTypes).count(token)) color=RGB(27,111,120);
            else if ((python ? pythonWords : words).count(token)) color=RGB(96,65,158);
            else if (typeName) color=RGB(27,111,120);
            else if (python && pythonBuiltins.count(token)) color=RGB(38,102,142);
            else if (next<s.size() && s[next]==L'(') color=RGB(45,91,164);
            else if (!python && s.compare(next,2,L"::")==0) color=RGB(38,102,142);
            else continue;
        } else if (std::wstring_view(L"+-*/%=!<>^&|~?:.@").find(c)!=std::wstring_view::npos) {
            color=RGB(113,81,128);
        } else continue;
        paintToken((long)a,(long)i,color);
    }
    doc.ptr->Undo(tomResume,nullptr);
    doc.ptr->Unfreeze(&frozen);
}

} // namespace editor_ui
