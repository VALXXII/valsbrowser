// QA Adresse 3, review 10 / 11 / 12: a page taken out of history with « Annuler » (TookFromHistory).
//  10. the history file is written at once (a crash, or a card paused or queued, never brings the page back); undo
//      restores and writes again;
//  11. clearing the browsing data (all, or the history for a period from the Settings) drops the pending undo and its
//      card: « Annuler » never brings back erased pages;
//  12. the profile leaving the window (what SwitchWorkspace does before the swap: FinishHistoryRemoval then
//      DropHistoryUndo): the card goes, the site's icon is forgotten in that profile, « Annuler » does nothing after.
// The real src/main.cpp, an off-screen owner window that is never activated, a throwaway data folder (never a profile).
// Usage: history_undo_test.exe <repo root> <throwaway folder>
#ifndef BROWSER_MAIN_HOST_TESTS   // tests/main-host/main_host_tests.cpp includes src/main.cpp once for several tests
#include "../../src/main.cpp"
#endif
#include <cstdio>
#include <fstream>

static int failures=0;
static void Expect(bool ok,const char* what){if(!ok){std::fprintf(stderr,"FAIL: %s\n",what);++failures;}else std::printf("ok   %s\n",what);}
static std::string FileText(const std::wstring& path){std::ifstream in(std::filesystem::path(path),std::ios::binary);return std::string((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());}
static bool Has(const wchar_t* url){for(const auto& v:history.Items())if(v.url==url)return true;return false;}
static bool OnDisk(const char* url){return FileText(HistoryFile()).find(url)!=std::string::npos;}

int wmain(int argc,wchar_t** argv){setvbuf(stdout,nullptr,_IONBF,0);
    if(argc<3){std::fputs("usage: history_undo_test <root> <throwaway folder>\n",stderr);return 2;}
    base=argv[1];const std::wstring out=argv[2];
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);instance=GetModuleHandleW(nullptr);
    I18n::SetForProcess(I18n::Locale::Fr);
    namespace fs=std::filesystem;smoke=false;privateWindow=false;dataDir=out+L"\\history-undo-profile";std::error_code ec;fs::remove_all(dataDir,ec);fs::create_directories(dataDir);
    WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=instance;wc.lpszClassName=L"HistoryUndoTestOwner";RegisterClassW(&wc);
    window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,wc.lpszClassName,L"owner",WS_POPUP,-6000,-6000,1200,800,nullptr,nullptr,instance,nullptr);
    ShowWindow(window,SW_SHOWNOACTIVATE);
    if(!window||!contextToast.Create(instance,window,base,nullptr)){std::fputs("FAIL: window or toast stack\n",stderr);return 1;}
    const auto now=NativeChrome::DownloadsUI::UnixNowMs();
    history.Record(L"https://exemple.fr/a",L"A",now);history.Record(L"https://autre.fr/b",L"B",now);SaveHistory();
    Expect(OnDisk("exemple.fr/a")&&OnDisk("autre.fr/b"),"the history file holds both pages");
    // 10. Written at once; undo writes again.
    RemoveFromHistory(L"https://exemple.fr/a");
    Expect(historyUndo.active&&contextToast.Visible(L"HistoryUndoToast"),"the page removed, « Annuler » shown");
    Expect(!OnDisk("exemple.fr/a")&&OnDisk("autre.fr/b"),"review 10: the file no longer holds the page while the card is still there");
    UndoHistoryRemoval(historyUndo.gen);
    Expect(Has(L"https://exemple.fr/a")&&OnDisk("exemple.fr/a"),"review 10: « Annuler » puts the page back, on disk too");
    contextToast.HideNow();
    // 11. Clearing the browsing data: the pending undo and its card go.
    RemoveFromHistory(L"https://exemple.fr/a");const unsigned cleared=historyUndo.gen;
    ClearLocalTraces();
    Expect(!historyUndo.active&&!contextToast.Visible(L"HistoryUndoToast"),"review 11: clearing the data closes the « Annuler » card");
    UndoHistoryRemoval(cleared);
    Expect(!Has(L"https://exemple.fr/a")&&!OnDisk("exemple.fr/a"),"review 11: « Annuler » afterwards brings nothing back");
    contextToast.HideNow();
    // 11, from the Settings: the history erased for a period (ClearLocalTracesSelected): the same, the icon forgotten too.
    fs::create_directories(dataDir);history.Record(L"https://exemple.fr/a",L"A",now);SaveHistory();siteIconsMissing.clear();
    RemoveFromHistory(L"https://exemple.fr/a");const unsigned period=historyUndo.gen;
    ClearLocalTracesSelected({true,false,false,false,false},now-3600000);
    Expect(!historyUndo.active&&!contextToast.Visible(L"HistoryUndoToast")&&siteIconsMissing.count(AddressBar::SiteOf(L"https://exemple.fr/a")),"review 11: the history erased for a period: the card goes, the icon forgotten");
    UndoHistoryRemoval(period);Expect(!Has(L"https://exemple.fr/a"),"review 11: « Annuler » afterwards brings nothing back (period erase)");
    contextToast.HideNow();
    // 12. The profile leaves the window: the card goes, the icon is forgotten in that profile, « Annuler » does nothing.
    fs::create_directories(dataDir);history.Record(L"https://exemple.fr/a",L"A",now);SaveHistory();siteIconsMissing.clear();
    RemoveFromHistory(L"https://exemple.fr/a");const unsigned left=historyUndo.gen;const std::wstring site=AddressBar::SiteOf(L"https://exemple.fr/a");
    FinishHistoryRemoval();DropHistoryUndo();   // what SwitchWorkspace does before the swap (src/profile-workspace.h)
    Expect(!contextToast.Visible(L"HistoryUndoToast")&&siteIconsMissing.count(site),"review 12: switching profile closes the card, the icon forgotten in the profile it belongs to");
    UndoHistoryRemoval(left);Expect(!Has(L"https://exemple.fr/a"),"review 12: « Annuler » after the switch does nothing");
    contextToast.HideNow();contextToast.Dispose();DestroyWindow(window);fs::remove_all(dataDir,ec);
    if(failures){std::fprintf(stderr,"%d history undo check(s) failed\n",failures);return 1;}
    std::puts("PASS: history undo (file at once, cleared data, profile switch)");return 0;
}
