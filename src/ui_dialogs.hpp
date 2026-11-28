#pragma once
#include "ui.hpp"
#include <vector>

namespace ljui {

class NotebookEditor;

struct Form {
    std::wstring first, second;
    const wchar_t *firstLabel, *secondLabel;
    bool multiline, optional, accepted = false, checked = false, closed = false;
    HWND a{}, b{}, check{};
    UINT dpi = 96;
    std::wstring confirmation{};
    const wchar_t* confirmationAction{};
    std::function<const wchar_t*(std::wstring&)> validateFirst{};
    std::function<const wchar_t*(const std::wstring&)> saveFirst{};
    HWND error{}, heading{};
    bool readOnly=false, notebookEditor=false, notebookPython=false;
    int notebookPoints=12;
    std::wstring notebookTitle{};
    std::string notebookLayout{};
    NotebookEditor* notebook{};
    bool versionList=false;
    std::vector<std::wstring> versionNames{};
    std::function<bool(HWND,int,bool)> versionAction{};
    bool submissionHistory=false;
    bool emptyHistory=false;
};
LRESULT CALLBACK formProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
bool ask(HWND owner, const wchar_t* caption, Form& form);
bool confirmRemoval(HWND owner, const wchar_t* caption, const std::wstring& prompt);
bool confirmAction(HWND owner,const wchar_t* caption,const std::wstring& prompt,const wchar_t* action);
LRESULT CALLBACK importProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
bool askProblemImport(HWND owner, const std::function<void(const std::wstring&)>& importFile);
bool askCollectionImport(HWND owner,const std::function<void(const std::wstring&)>& importFolder);

} // namespace ljui
