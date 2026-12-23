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
#pragma once
#define HISTORY_SAVE_GROUPED 1
constexpr UINT_PTR HistorySaveTimerId=0x5447;constexpr UINT HistoryWrittenMessage=WM_APP+0x5E1,HistorySaveMs=3000;
struct HistoryWriteJob{
    AddressBar::History start,base,next;std::wstring dir,file;   // the history as it started, its base (lent: HistoryWriteTake gives it back), what was written
    std::mutex m;bool cancelled=false,begun=false,done=false;    // begun: the profile's lock is held, it goes to its end
    ProfileStore::Result result=ProfileStore::Result::Busy;ProfileStore::Stamp stamp;
};
struct HistoryWriteState{bool pending=false;std::shared_ptr<HistoryWriteJob> job;} historyWrite;   // of the profile in the globals
bool historySaveArmed=false;                    // one timer for every profile of the window
std::function<void()> historyWriteHeldForTest;  // host tests: the worker, its lock taken, before it writes
void EachHistory(void(*f)());                   // in each profile's scope (src/profile-workspace.h)
bool HistorySaved(ProfileStore::Result r){return r==ProfileStore::Result::Written||r==ProfileStore::Result::Unchanged;}
// Interprocess transaction (src/profile-store.h): visits made here are added to the file's counts,
// removals here are applied there, and another window's removals are never undone.
ProfileStore::Result HistoryCommit(const std::wstring& dir,const std::wstring& file,AddressBar::History& from,AddressBar::History& mine,DWORD timeoutMs){
    return ProfileStore::CommitWith<AddressBar::History>(dir,file,from,mine,
        [](std::istream& in,bool* damaged){std::string b((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());std::istringstream i2(b);auto h=AddressBar::History::Read(i2);if(damaged)*damaged=!b.empty()&&ProfileStore::RecordLines(b)!=h.Items().size();return h;},[](std::ostream& out,const AddressBar::History& h){h.Write(out);},
        [](const AddressBar::History& b,const AddressBar::History& m,const AddressBar::History& t){return AddressBar::History::Merge(b,m,t);},timeoutMs,{"browser-history 1"},false); /* damaged: backed up, never rewritten */
}
void HistoryWriteStop(){if(auto job=historyWrite.job){std::lock_guard<std::mutex> guard(job->m);if(!job->begun&&!job->done)job->cancelled=true;}}
// The write that ended (or was given up) leaves; its result becomes the base, and what changed here since goes on top.
// True: it brought another window's pages.
bool HistoryWriteTake(){
    auto job=historyWrite.job;if(!job)return false;
    {std::lock_guard<std::mutex> guard(job->m);if(!job->cancelled&&!job->done)return false;}   // still writing
    historyWrite.job.reset();historyBase=std::move(job->base);   // as lent, or as written when it worked
    if(job->cancelled||!HistorySaved(job->result)){historyWrite.pending=true;if(!job->cancelled)Log(L"HISTORY save failed");return false;}   // kept here: the next change, visit or close saves it
    const bool others=!(job->next==job->start);
    if(history==job->start)history=std::move(job->next);else history=AddressBar::History::Merge(job->start,history,job->next);
    historySeen=job->stamp;return others;
}
void SaveHistory(DWORD waitMs){
    if(smoke||privateWindow)return;
    // Nothing changed here since the file was last read and the file was not replaced since: the
    // transaction would read, merge and find nothing to do (e.g. every window activation).
    if(!historyWrite.job&&history==historyBase&&ProfileStore::StampOf(HistoryFile())==historySeen){historyWrite.pending=false;return;}
    HistoryWriteStop();
    ProfileStore::Lock lock(dataDir,waitMs); /* held through the stamp below (the commit re-enters it: same thread) */
    HistoryWriteTake();
    const auto r=lock.Held()?HistoryCommit(dataDir,HistoryFile(),historyBase,history,5000):ProfileStore::Result::Busy;
    historySeen=r==ProfileStore::Result::Unchanged?ProfileStore::StampOf(HistoryFile()):ProfileStore::Stamp{};
    if(HistorySaved(r))historyWrite.pending=false;
    if(r==ProfileStore::Result::Failed||r==ProfileStore::Result::Busy)Log(L"HISTORY save failed");
}
// Before the profile leaves the window or the process ends: a write that failed or found the profile busy is tried again.
void HistoryFlush(DWORD waitMs=2000){if(historyWrite.pending||historyWrite.job)SaveHistory(waitMs);}
// Windows ends the session: every profile of the window, the one on screen first, 2 s of waiting in all.
ULONGLONG historyEndsAt=0;
void HistoryEndSession(){historyEndsAt=GetTickCount64()+2000;EachHistory([]{const ULONGLONG now=GetTickCount64();HistoryFlush(now<historyEndsAt?(DWORD)(historyEndsAt-now):0);});}
void HistoryWriteStart(){
    if(!historyWrite.pending||historyWrite.job)return;
    historyWrite.pending=false;if(history==historyBase)return;   // a title that came back to what is on disk
    auto job=std::make_shared<HistoryWriteJob>();job->start=history;job->base=std::move(historyBase);job->dir=dataDir;job->file=HistoryFile();historyWrite.job=job;
    auto run=[job,to=window]{
        {ProfileStore::Lock lock(job->dir);
         {std::lock_guard<std::mutex> guard(job->m);if(job->cancelled)return;if(lock.Held())job->begun=true;else job->done=true;}
         if(lock.Held()){
             if(historyWriteHeldForTest)historyWriteHeldForTest();
             job->next=job->start;job->result=HistoryCommit(job->dir,job->file,job->base,job->next,0);
             if(job->result==ProfileStore::Result::Unchanged)job->stamp=ProfileStore::StampOf(job->file);
             std::lock_guard<std::mutex> guard(job->m);job->done=true;}}   // done before the lock is given back
        PostMessageW(to,HistoryWrittenMessage,0,0);
    };
    try{std::thread(run).detach();}catch(...){run();}   // no thread to be had: written here
}
void HistorySaveArm(){if(!historySaveArmed&&window&&SetTimer(window,HistorySaveTimerId,HistorySaveMs,nullptr))historySaveArmed=true;}
void SaveHistorySoon(){if(smoke||privateWindow)return;historyWrite.pending=true;HistorySaveArm();if(!historySaveArmed)SaveHistory();}
void HistorySaveTick(){if(window)KillTimer(window,HistorySaveTimerId);historySaveArmed=false;EachHistory([]{HistoryWriteStart();if(historyWrite.pending)HistorySaveArm();});}   // one still under way: the next turn
void HistoryWritten(){EachHistory([]{if(HistoryWriteTake()&&!WorkspaceParked())historyDrawer.Changed();});}
