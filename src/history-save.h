// The history file, written (included by main.cpp after `history` and `historyBase`).
// A visit, a removal or an import is written at once (SaveHistory), as before. A title change alone is not (performance
// audit of 22 Dec 2026, point 7): a page that changes its title every second cost the interface thread one locked
// read-merge-write of the whole file each time. SaveHistorySoon marks the profile; HistorySaveMs after the first change
// one write on a worker thread saves them all. A crash loses those few seconds of titles at most.
//  - The worker runs the same transaction as SaveHistory (src/profile-store.h: the profile's lock, read, merge, atomic
//    replace) on copies. Its result comes back by HistoryWrittenMessage; what changed here meanwhile is merged onto it.
//  - Whoever touches the history file on the interface thread meanwhile (SaveHistory, clearing the data, an import) first
//    calls HistoryWriteStop, takes the profile's lock, then HistoryWriteTake: a write not begun is given up (no wait for
//    it), a write begun holds that lock, so it has ended once the lock is ours and its result is taken in before anything
//    else. No visit is counted twice, nothing cleared comes back, and the only wait is the lock's own, as before.
//  - The mark belongs to its profile (WorkspaceStash): a hidden profile writes its own file. The close, a profile leaving
//    the window and Windows ending the session save at once (HistoryFlush).
//  - A private window and a smoke run never write.
// Ticket 255: a damaged file is repaired when it is read (src/history-file.h). A save that fails (file held by another
// program, disk full) stays pending: tried again on the worker after 3, 9, 21 and 30 s, then every 30 s, at each window
// activation and at the close; no timer when nothing is pending. A full disk or a protected folder is said at once, a held
// file after HistoryHeldMs. Still held at the close: « history.waiting » beside it.
#pragma once
#include "history-file.h"
#define HISTORY_SAVE_GROUPED 1
#define HISTORY_REPAIRS 1
constexpr UINT_PTR HistorySaveTimerId=0x5447;constexpr UINT HistoryWrittenMessage=WM_APP+0x5E1,HistorySaveMs=3000,HistoryHeldMs=30000;
struct HistoryWriteJob{
    AddressBar::History start,base,next;std::wstring dir,file;   // the history as it started, its base (lent: HistoryWriteTake gives it back), what was written
    std::mutex m;bool cancelled=false,begun=false,done=false;    // begun: the profile's lock is held, it goes to its end
    ProfileStore::Result result=ProfileStore::Result::Busy;ProfileStore::Stamp stamp;
    std::vector<HistoryStore::Removal> removals;HistoryStore::Opened report;
};
struct HistoryWriteState{   // of the profile in the globals
    bool pending=false;std::shared_ptr<HistoryWriteJob> job;
    std::vector<HistoryStore::Removal> removals;std::vector<unsigned> undone;   // taken out and not yet saved; « Annuler » since
    ULONGLONG since=0,due=0;int tries=0,said=-1;   // saving fails since; the next try; the reason on screen (HistoryNotSaved)
} historyWrite;
ULONGLONG historyTicksForTest=0;ULONGLONG HistoryTicks(){return GetTickCount64()+historyTicksForTest;}
bool HistoryNotSaved(int why);void HistorySavedAgain();   // the toast (src/tabs-integration.h)
bool historySaveArmed=false;ULONGLONG historySaveAt=0;   // one timer for every profile of the window
std::function<void()> historyWriteHeldForTest;  // host tests: the worker, its lock taken, before it writes
void EachHistory(void(*f)());                   // in each profile's scope (src/profile-workspace.h)
bool HistorySaved(ProfileStore::Result r){return r==ProfileStore::Result::Written||r==ProfileStore::Result::Unchanged;}
// Interprocess transaction (src/profile-store.h): visits made here are added to the file's counts,
// removals here are applied there, and another window's removals are never undone.
ProfileStore::Result HistoryCommit(const std::wstring& dir,const std::wstring& file,AddressBar::History& from,AddressBar::History& mine,DWORD timeoutMs,const std::vector<HistoryStore::Removal>& removals={},HistoryStore::Opened* report=nullptr){
    return HistoryStore::Commit(dir,file,from,mine,removals,[](const AddressBar::History& b,const AddressBar::History& m,const AddressBar::History& t){return AddressBar::History::Merge(b,m,t);},timeoutMs,report);
}
void HistorySaveArm(){
    if(!window)return;const ULONGLONG now=HistoryTicks(),at=std::max(now+HistorySaveMs,historyWrite.due);
    if(historySaveArmed&&historySaveAt<=at)return;
    if(SetTimer(window,HistorySaveTimerId,(UINT)(at-now),nullptr)){historySaveArmed=true;historySaveAt=at;}
}
// Not saved, or something still waits beside the file: when to try again, and what to say.
void HistoryNotYet(ProfileStore::Result r,const HistoryStore::Opened& o){
    auto& w=historyWrite;const ULONGLONG now=HistoryTicks();const bool newer=r==ProfileStore::Result::UnknownFormat;
    if(!w.since){w.since=now;w.tries=0;}
    static const ULONGLONG waits[]={3000,6000,12000,9000,30000};
    w.due=now+waits[std::min(w.tries++,4)];if(now<w.since+HistoryHeldMs)w.due=std::min(w.due,w.since+HistoryHeldMs);
    w.pending=!newer;Log(newer?L"HISTORY file of a newer version: left as it is, not saved":L"HISTORY save failed ("+std::to_wstring(o.error)+L")");
    const int why=newer?4:o.error==ERROR_DISK_FULL||o.error==ERROR_HANDLE_DISK_FULL?1:o.error==ERROR_WRITE_PROTECT?2:o.error==ERROR_BUSY?3:0;
    if(why!=w.said&&(why==1||why==2||why==4||now>=w.since+HistoryHeldMs)&&HistoryNotSaved(why))w.said=why;
    if(w.pending)HistorySaveArm();
}
void HistoryTroubleOver(){auto& w=historyWrite;if(w.since){Log(L"HISTORY saved again");HistorySavedAgain();}w.since=w.due=0;w.tries=0;w.said=-1;}
void HistoryIsSaved(){historyWrite.pending=false;historyWrite.removals.clear();historyWrite.undone.clear();HistoryTroubleOver();}
void HistoryRepairedLog(const HistoryStore::Opened& o){if(o.repaired)Log(L"HISTORY file was damaged: its copy set aside, repaired with what can be read");}
// What the person takes out is kept until it is saved: the file may hold more than this window could read.
void HistoryRemoved(HistoryStore::Removal::Kind kind,const std::wstring& what,unsigned gen){
    if(smoke||privateWindow)return;if(kind==HistoryStore::Removal::Kind::All)historyWrite.removals.clear();
    historyWrite.removals.push_back({kind,what,NativeChrome::DownloadsUI::UnixNowMs(),gen});
}
void HistoryRemovalUndone(unsigned gen){if(!smoke&&!privateWindow)historyWrite.undone.push_back(gen);}
void HistoryRemovalsSettle(){auto& w=historyWrite;w.removals.erase(std::remove_if(w.removals.begin(),w.removals.end(),[&](const HistoryStore::Removal& r){return std::find(w.undone.begin(),w.undone.end(),r.gen)!=w.undone.end();}),w.removals.end());w.undone.clear();}
void LoadHistory(){
    LoadPopularSites();if(smoke||privateWindow)return;   // point 8: a private window shows no history, normal or private
    ProfileStore::Lock lock(dataDir);auto o=HistoryStore::Open(HistoryFile(),nullptr,lock.Held());
    history=std::move(o.pages);historyBase=history;historySeen={};HistoryRepairedLog(o);
    if(o.state!=HistoryStore::State::Fine||o.left)HistoryNotYet(o.state==HistoryStore::State::Newer?ProfileStore::Result::UnknownFormat:ProfileStore::Result::Failed,o);
}
void HistoryWriteStop(){if(auto job=historyWrite.job){std::lock_guard<std::mutex> guard(job->m);if(!job->begun&&!job->done)job->cancelled=true;}}
// The write that ended (or was given up) leaves; its result becomes the base, and what changed here since goes on top.
// True: it brought another window's pages.
bool HistoryWriteTake(){
    auto job=historyWrite.job;if(!job)return false;
    {std::lock_guard<std::mutex> guard(job->m);if(!job->cancelled&&!job->done)return false;}   // still writing
    historyWrite.job.reset();historyBase=std::move(job->base);   // as lent, or as written when it worked
    auto& kept=historyWrite.removals;const bool saved=!job->cancelled&&HistorySaved(job->result);
    if(!saved||job->report.left)kept.insert(kept.begin(),job->removals.begin(),job->removals.end());
    if(!job->cancelled)HistoryRepairedLog(job->report);
    if(!saved){historyWrite.pending=true;if(!job->cancelled)HistoryNotYet(job->result,job->report);return false;}   // kept here
    if(job->report.left)HistoryNotYet(job->result,job->report);else HistoryTroubleOver();
    const bool others=!(job->next==job->start);
    if(history==job->start)history=std::move(job->next);else history=AddressBar::History::Merge(job->start,history,job->next);
    historySeen=job->stamp;return others;
}
void SaveHistory(DWORD waitMs){
    if(smoke||privateWindow)return;
    // Nothing changed here since the file was last read and the file was not replaced since: the
    // transaction would read, merge and find nothing to do (e.g. every window activation).
    if(!historyWrite.job&&!historyWrite.since&&historyWrite.removals.empty()&&history==historyBase&&ProfileStore::StampOf(HistoryFile())==historySeen){historyWrite.pending=false;return;}
    HistoryWriteStop();
    ProfileStore::Lock lock(dataDir,waitMs); /* held through the stamp below (the commit re-enters it: same thread) */
    HistoryWriteTake();
    HistoryStore::Opened report;report.error=ERROR_BUSY;auto r=ProfileStore::Result::Busy;
    if(lock.Held()){HistoryRemovalsSettle();r=HistoryCommit(dataDir,HistoryFile(),historyBase,history,5000,historyWrite.removals,&report);}
    historySeen=r==ProfileStore::Result::Unchanged?ProfileStore::StampOf(HistoryFile()):ProfileStore::Stamp{};
    HistoryRepairedLog(report);
    if(HistorySaved(r)&&!report.left)HistoryIsSaved();else HistoryNotYet(r,report);
}
void HistoryTryAgain(){historyWrite.said=-1;SaveHistory();if(!WorkspaceParked())historyDrawer.Changed();}   // « Réessayer »
// Before the profile leaves the window or the process ends: a write that failed or found the profile busy is tried again.
// Still not saved and the folder takes files: what is new here waits beside the history (src/history-file.h).
void HistoryFlush(DWORD waitMs=2000){
    auto& w=historyWrite;if(w.pending||w.job)SaveHistory(waitMs);
    if(!w.pending||w.job||smoke||privateWindow)return;
    ProfileStore::Lock lock(dataDir,0);if(!lock.Held()){Log(L"HISTORY profile busy at the close: nothing kept beside the file");return;}
    HistoryRemovalsSettle();
    if(!HistoryStore::Keep(HistoryFile(),historyBase,history,w.removals)){Log(L"HISTORY not kept beside the file either: the new pages are lost");return;}
    historyBase=history;w.removals.clear();w.pending=false;Log(L"HISTORY file held at the close: the new pages wait beside it");
}
// Windows ends the session: every profile of the window, the one on screen first, 2 s of waiting in all.
ULONGLONG historyEndsAt=0;
void HistoryEndSession(){historyEndsAt=GetTickCount64()+2000;EachHistory([]{const ULONGLONG now=GetTickCount64();HistoryFlush(now<historyEndsAt?(DWORD)(historyEndsAt-now):0);});}
void HistoryWriteStart(){
    if(!historyWrite.pending||historyWrite.job||HistoryTicks()+20<historyWrite.due)return;   // 20: a timer may come a tick early
    HistoryRemovalsSettle();
    historyWrite.pending=false;if(history==historyBase&&historyWrite.removals.empty()&&!historyWrite.since)return;   // a title that came back to what is on disk
    auto job=std::make_shared<HistoryWriteJob>();job->start=history;job->base=std::move(historyBase);job->dir=dataDir;job->file=HistoryFile();job->removals=std::move(historyWrite.removals);historyWrite.removals.clear();historyWrite.job=job;
    auto run=[job,to=window]{
        {ProfileStore::Lock lock(job->dir);
         {std::lock_guard<std::mutex> guard(job->m);if(job->cancelled)return;if(lock.Held())job->begun=true;else{job->report.error=ERROR_BUSY;job->done=true;}}
         if(lock.Held()){
             if(historyWriteHeldForTest)historyWriteHeldForTest();
             job->next=job->start;job->result=HistoryCommit(job->dir,job->file,job->base,job->next,0,job->removals,&job->report);
             if(job->result==ProfileStore::Result::Unchanged)job->stamp=ProfileStore::StampOf(job->file);
             std::lock_guard<std::mutex> guard(job->m);job->done=true;}}   // done before the lock is given back
        PostMessageW(to,HistoryWrittenMessage,0,0);
    };
    try{std::thread(run).detach();}catch(...){run();}   // no thread to be had: written here
}
void SaveHistorySoon(){if(smoke||privateWindow)return;historyWrite.pending=true;HistorySaveArm();if(!historySaveArmed)SaveHistory();}
void HistorySaveTick(){if(window)KillTimer(window,HistorySaveTimerId);historySaveArmed=false;EachHistory([]{HistoryWriteStart();if(historyWrite.pending)HistorySaveArm();});}   // one still under way: the next turn
void HistoryWritten(){EachHistory([]{if(HistoryWriteTake()&&!WorkspaceParked())historyDrawer.Changed();});}
