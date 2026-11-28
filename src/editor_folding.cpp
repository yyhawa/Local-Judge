#include "editor_folding.hpp"
#include "editor_document.hpp"
#include <algorithm>
#include <cwctype>

namespace editor_ui {

static std::wstring_view trimCode(std::wstring_view s) {
    auto start=s.find_first_not_of(L" \t");
    return start==s.npos ? std::wstring_view{} : s.substr(start,s.find_last_not_of(L" \t")-start+1);
}
static std::wstring structuralText(std::wstring_view source,bool python) {
    std::wstring clean(source);
    for (size_t i=0;i<source.size();) {
        size_t start=i, end=i+1;
        wchar_t c=source[i];
        wchar_t next=i+1<source.size() ? source[i+1] : 0;
        if ((python && c==L'#') || (!python && c==L'/' && next==L'/')) {
            end=source.find_first_of(L"\r\n",i+1);
        } else if (!python && c==L'/' && next==L'*') {
            end=source.find(L"*/",i+2);
            if (end!=source.npos) end+=2;
        } else if (!python && c==L'R' && next==L'"') {
            auto opener=source.find(L'(',i+2);
            if (opener==source.npos || opener-(i+2)>16) { ++i; continue; }
            auto terminator=L")"+std::wstring(source.substr(i+2,opener-i-2))+L"\"";
            end=source.find(terminator,opener+1);
            if (end!=source.npos) end+=terminator.size();
        } else if (c==L'"' || (c==L'\'' && (python || i==0 || !iswdigit(source[i-1])))) {
            end=quotedEnd(source,i,python);
        } else { ++i; continue; }
        if (end==source.npos) end=source.size();
        for (;start<end;++start)
            if (clean[start]!=L'\r' && clean[start]!=L'\n') clean[start]=L' ';
        i=end;
    }
    return clean;
}



long Folding::lineEnd(long line) const {
    return line+1<(long)starts.size() ? starts[line+1]-1 : (long)text.size();
}

std::wstring_view Folding::lineText(std::wstring_view code,long line) const {
    return code.substr(starts[line],lineEnd(line)-starts[line]);
}

void Folding::scanBraces(std::wstring_view code) {
    std::vector<long> openers;
    for (long line=0;line<(long)starts.size();++line) {
        auto content=lineText(code,line);
        for (wchar_t c:content) {
            if (c==L'{') openers.push_back(line);
            if (c!=L'}' || openers.empty()) continue;
            long opening=openers.back();
            openers.pop_back();
            if (line<=opening+1) continue;
            long marker=opening;
            if (opening>0 && trimCode(lineText(code,opening))==L"{") {
                auto prior=trimCode(lineText(code,opening-1));
                if (!prior.empty() && std::wstring_view(L";{}").find(prior.back())==std::wstring_view::npos)
                    marker=opening-1;
            }
            blocks.push_back({marker,lineEnd(opening),lineEnd(line-1)});
        }
    }
}

void Folding::scanPython(std::wstring_view code) {
    struct Definition { long line, headerEnd, indent; };
    std::vector<Definition> definitions;
    long lastBody=-1;
    long header=-1,headerIndent=0;
    int depth=0;
    auto finish=[&] {
        auto def=definitions.back();
        definitions.pop_back();
        if (lastBody>def.headerEnd)
            blocks.push_back({def.line,lineEnd(def.headerEnd),lineEnd(lastBody)});
    };
    for (long line=0;line<(long)starts.size();++line) {
        auto raw=lineText(code,line), content=trimCode(raw);
        if (content.empty()) {
            // A string literal can be an entire statement, including a docstring.
            auto original=trimCode(lineText(text,line));
            if (!original.empty() && original.front()!=L'#' && !definitions.empty()) lastBody=line;
            continue;
        }
        long indent=0;
        for (wchar_t c:raw) {
            if (c==L' ') ++indent;
            else if (c==L'\t') indent+=8-indent%8;
            else break;
        }
        if (!depth) {
            while (!definitions.empty() && indent<=definitions.back().indent) finish();
            if (content.substr(0,4)==L"def " || content.substr(0,6)==L"class " || content.substr(0,10)==L"async def ") {
                header=line;
                headerIndent=indent;
            }
        }
        bool headerDone=false;
        for (size_t i=0;i<content.size();++i) {
            wchar_t c=content[i];
            if (c==L'(' || c==L'[' || c==L'{') ++depth;
            else if ((c==L')' || c==L']' || c==L'}') && depth) --depth;
            else if (c==L':' && !depth && header>=0) {
                headerDone=true;
                if (trimCode(content.substr(i+1)).empty()) definitions.push_back({header,line,headerIndent});
                break;
            }
        }
        if (headerDone || !depth) header=-1;
        lastBody=line;
    }
    while (!definitions.empty()) finish();
}

void Folding::apply(HWND editor) const {
    Interface<ITextDocument> doc;
    if (!textDocument(editor,doc)) return;
    Interface<ITextRange> range;
    if (FAILED(doc.ptr->Range(0,0,&range.ptr))) return;
    auto eventMask=SendMessageW(editor,EM_GETEVENTMASK,0,0);
    SendMessageW(editor,EM_SETEVENTMASK,0,eventMask & ~ENM_CHANGE);
    long frozen{};
    doc.ptr->Freeze(&frozen);
    doc.ptr->Undo(tomSuspend,nullptr);
    auto hide=[&](long first,long last,long value) {
        if (first>=last || FAILED(range.ptr->SetRange(first,last))) return;
        Interface<ITextFont> font;
        if (SUCCEEDED(range.ptr->GetFont(&font.ptr))) font.ptr->SetHidden(value);
    };
    hide(0,(long)text.size(),tomFalse);
    for (const auto& block:blocks)
        if (block.collapsed) hide(block.first,block.last,tomTrue);
    doc.ptr->Undo(tomResume,nullptr);
    doc.ptr->Unfreeze(&frozen);
    SendMessageW(editor,EM_SETEVENTMASK,0,eventMask);
    InvalidateRect(editor,nullptr,FALSE);
}

void Folding::reset(HWND editor,bool pythonCode) {
    python=pythonCode;
    blocks.clear();
    text.clear();
    starts.assign(1,0);
    sync(editor,true);
}

void Folding::sync(HWND editor,bool restoreVisibility) {
    auto current=documentText(editor);
    if (current==text) {
        if (restoreVisibility) apply(editor);
        return;
    }
    std::vector<FoldBlock> kept;
    bool hadFold=false;
    for (const auto& fold:blocks) hadFold=hadFold || fold.collapsed;
    if (hadFold) {
        size_t prefix=0,suffix=0;
        auto shared=std::min(text.size(),current.size());
        while (prefix<shared && text[prefix]==current[prefix]) ++prefix;
        while (suffix<shared-prefix && text[text.size()-1-suffix]==current[current.size()-1-suffix]) ++suffix;
        long changedEnd=(long)(text.size()-suffix);
        long delta=(long)current.size()-(long)text.size();
        for (auto fold:blocks) {
            if (!fold.collapsed) continue;
            if (fold.last<(long)prefix) kept.push_back(fold);
            else if (fold.first>changedEnd) {
                fold.first+=delta;
                fold.last+=delta;
                kept.push_back(fold);
            }
        }
    }
    text=std::move(current);
    starts.assign(1,0);
    for (long i=0;i<(long)text.size();++i)
        if (text[i]==L'\r' || text[i]==L'\n') starts.push_back(i+1);
    blocks.clear();
    auto clean=structuralText(text,python);
    if (python) scanPython(clean);
    else scanBraces(clean);
    std::sort(blocks.begin(),blocks.end(),[](const FoldBlock& a,const FoldBlock& b) {
        return a.line!=b.line ? a.line<b.line : a.last>b.last;
    });
    blocks.erase(std::unique(blocks.begin(),blocks.end(),[](const FoldBlock& a,const FoldBlock& b) {
        return a.line==b.line;
    }),blocks.end());
    auto byStart=[](const FoldBlock& a,const FoldBlock& b) {
        return a.first!=b.first ? a.first<b.first : a.last<b.last;
    };
    std::sort(kept.begin(),kept.end(),byStart);
    for (auto& block:blocks) block.collapsed=std::binary_search(kept.begin(),kept.end(),block,byStart);
    if (hadFold || restoreVisibility) apply(editor);
}

long Folding::lineAt(long position) const {
    return (long)(std::upper_bound(starts.begin(),starts.end(),position)-starts.begin())-1;
}

const FoldBlock* Folding::blockAt(long line) const {
    auto it=std::lower_bound(blocks.begin(),blocks.end(),line,
                             [](const FoldBlock& block,long key){return block.line<key;});
    return it!=blocks.end() && it->line==line ? &*it : nullptr;
}

bool Folding::toggle(HWND editor,long line) {
    auto block=std::lower_bound(blocks.begin(),blocks.end(),line,
                                [](const FoldBlock& item,long key){return item.line<key;});
    if (block==blocks.end() || block->line!=line) return false;
    block->collapsed=!block->collapsed;
    if (block->collapsed) {
        CHARRANGE selection{};
        SendMessageW(editor,EM_EXGETSEL,0,(LPARAM)&selection);
        if (selection.cpMax>block->first && selection.cpMin<block->last)
            SendMessageW(editor,EM_SETSEL,block->first,block->first);
    }
    apply(editor);
    return true;
}

} // namespace editor_ui
