// QA Adresse 3, review 10 / 11 / 12: a page taken out of history with « Annuler » (TookFromHistory).
//  10. the history file is written at once (a crash, or a card paused or queued, never brings the page back); undo
//      restores and writes again;
//  11. clearing the browsing data (all, or the history for a period from the Settings) drops the pending undo and its
//      card: « Annuler » never brings back erased pages;
//  12. the profile leaving the window (what SwitchWorkspace does before the swap: FinishHistoryRemoval then
//      DropHistoryUndo): the card goes, the site's icon is forgotten in that profile, « Annuler » does nothing after.
//  Ticket 255: a damaged or held file through the browser's own start, removal, erase and message.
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
    contextToast.HideNow();
    // Ticket 255. Read, removed and erased by the browser's own functions; the message in both languages.
    auto put=[](const std::string& bytes){ProfileStore::WriteAtomic(HistoryFile(),bytes);};
    auto start=[]{history.Clear();historyBase.Clear();historySeen={};historyWrite={};tabsToastShown={};tabsToastCleared.clear();LoadHistory();};
    auto copies=[]{int n=0;for(const auto& e:fs::directory_iterator(dataDir))n+=e.path().filename().wstring().rfind(L"history.damaged-",0)==0;return n;};
    auto anywhere=[](const char* text){for(const auto& e:fs::directory_iterator(dataDir))if(e.is_regular_file()&&FileText(e.path().wstring()).find(text)!=std::string::npos)return true;return false;};
    const std::string page="\t"+std::to_string(now)+"\thttps://",old="\t"+std::to_string(now-86400000)+"\thttps://",damaged="#rowser-history 1\n1"+page+"exemple.fr/a\tA\n2"+page+"autre.fr/b\tB\n1"+old+"ancien.fr/c\tC\n1"+page+"coupe.fr/illisible";
    put(damaged);start();
    Expect(Has(L"https://exemple.fr/a")&&Has(L"https://autre.fr/b")&&copies()==1&&OnDisk("autre.fr/b"),"255: the start repairs the file, its copy set aside");
    RemoveFromHistory(L"https://exemple.fr/a");Expect(!anywhere("exemple.fr/a")&&copies()==0,"255: a page removed leaves the copies too");
    UndoHistoryRemoval(historyUndo.gen);Expect(OnDisk("exemple.fr/a"),"255: « Annuler » puts the page back");contextToast.HideNow();
    put(damaged);start();Expect(ClearLocalTracesSelected({true,false,false,false,false},now-3600000)==S_OK&&!anywhere("exemple.fr")&&!anywhere("illisible")&&OnDisk("ancien.fr/c"),"255: the last hour erased from a damaged file and its copy");
    put(damaged);start();Expect(ClearLocalTracesSelected({true,false,false,false,false},0)==S_OK&&!anywhere("https://"),"255: everything erased from the Settings");
    put(damaged);start();ClearLocalTraces();Expect(!anywhere("https://"),"255: everything erased at the close");
    const std::string healthy="browser-history 1\n2"+old+"ancien.fr/c\tC\n";put(healthy);start();
    auto hold=[]{return CreateFileW(HistoryFile().c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);};
    HANDLE held=hold();history.Record(L"https://exemple.fr/a",L"A",now);SaveHistory();Expect(tabsToastShown.id.empty()&&historySaveArmed,"255: held for a moment: nothing said, tried again");
    Expect(FAILED(ClearLocalTracesSelected({true,false,false,false,false},0))&&Has(L"https://ancien.fr/c"),"255: erasing while it is held is a failure, nothing half done");
    for(auto locale:{I18n::Locale::Fr,I18n::Locale::En}){I18n::SetForProcess(locale);historyWrite.said=-1;historyTicksForTest+=30000;SaveHistory();
        Expect(tabsToastShown.id==L"HistoryNotSavedToast"&&contextToast.Visible(L"HistoryNotSavedToast")&&tabsToastShown.detail==TR(not_saved_busy)&&tabsToastShown.help==TR(not_saved_busy_help),"255: held for 30 s: the card, its reason and what to do");}
    I18n::SetForProcess(I18n::Locale::Fr);CloseHandle(held);tabsToastShown.done(true);
    Expect(OnDisk("exemple.fr/a")&&OnDisk("ancien.fr/c")&&tabsToastCleared==L"HistoryNotSavedToast"&&!historyWrite.pending,"255: « Réessayer » once it is free: saved, the card goes");
    held=hold();ClearLocalTraces();HistoryFlush();CloseHandle(held);start();Expect(history.Items().empty()&&!anywhere("https://"),"255: « Effacer en quittant » while it is held: done at the next start, before anything is shown");
    put("browser-history 2\nx\n");start();history.Record(L"https://exemple.fr/a",L"A",now);SaveHistory();Expect(tabsToastShown.id==L"HistoryNotSavedToast"&&tabsToastShown.detail==TR(bookmark_save_newer)&&FileText(HistoryFile())=="browser-history 2\nx\n","255: a newer version's file: said, left as it is");
    historyTicksForTest=0;historyWrite={};
    contextToast.HideNow();contextToast.Dispose();DestroyWindow(window);fs::remove_all(dataDir,ec);
    if(failures){std::fprintf(stderr,"%d history undo check(s) failed\n",failures);return 1;}
    std::puts("PASS: history undo (file at once, cleared data, profile switch)");return 0;
}
