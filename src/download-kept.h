#pragma once
// QA 16/12 Téléchargements N1 (included by src/main.cpp after src/download-retry.h): a « Conserver » whose file could not
// be placed. Its bytes are never dropped: the row says « Gardé à part · nom pris » (KEEP_NAME_TAKEN: another file took
// the name and no other name could be made) or « Gardé à part · retiré » (KEEP_REMOVED: a program removed the file
// without a verdict and it could not be put back), and « Enregistrer sous… » moves the hidden copy where the person
// wants. Nothing here bypasses a verdict: the engine's and Windows' passes ran before, and a file saved without its
// zone mark goes through attachment services again. A copy that could not even be made is an ordinary failure,
// « Non conservé · copie ratée » (KEEP_COPY_FAILED, with the Windows code).
void AskModal(NativeChrome::Modal::Spec spec,const std::shared_ptr<Tab>& tab,std::function<void(const NativeChrome::Modal::Result&)> done);
void DownloadNotice(const std::wstring& message,const std::wstring& detail,const wchar_t* automationId,std::function<void()> retry=nullptr);   // src/main.cpp, after elements-integration.h
void DownloadAction(int id,DL::Action action);
// The row a later answer acts on (review: per profile, the same copy): its target now, then the row only if it still is.
DL::KeptTarget KeptTargetOf(const DL::Item& item){return {item.id,dataDir,item.kept};}
DL::Item* KeptTargetRow(const DL::KeptTarget& t,const wchar_t* when){
    auto* row=DL::FindKeptTarget(downloads,dataDir,t);
    if(!row)Log(std::wstring(L"DOWNLOAD kept aside: ")+when+L": another profile or another copy now, nothing done");   // i18n-exempt: log text
    return row;
}

// The row of a keep: by its id, else (a leftover adopted at the start, ids 900000000+) the list's row for that file.
DL::Item* KeptRow(int id,const std::wstring& path){
    if(auto* item=FindDownload(id))return item;
    for(auto& d:downloads)if(!path.empty()&&_wcsicmp(d.path.c_str(),path.c_str())==0&&(d.state==DL::State::Completed||d.state==DL::State::Failed))return &d;
    return nullptr;
}
// The hidden copy leaves kept-downloads' own level for « aside » (the next start's sweep would hand it out again, under
// the row's feet), its note with it; then the row is kept aside and the change is said.
void KeepAside(int id,const std::wstring& path,const std::wstring& backup,bool removed){
    const auto aside=dataDir+L"\\kept-downloads\\aside";CreateDirectoryW(aside.c_str(),nullptr);
    std::wstring copy=backup;const auto to=aside+L"\\"+KeptDownloads::NameOf(backup);
    if(MoveFileExW(backup.c_str(),to.c_str(),0)){   // its note goes with it (where it belongs: AdoptKeptOrphans), or goes
        if(!MoveFileExW(KeptDownloads::SidecarOf(backup).c_str(),KeptDownloads::SidecarOf(to).c_str(),MOVEFILE_REPLACE_EXISTING))DeleteFileW(KeptDownloads::SidecarOf(backup).c_str());
        copy=to;}
    else Log(L"DOWNLOAD kept aside: the hidden copy could not be set apart ("+std::to_wstring(GetLastError())+L"), it stays with its note");
    auto* item=KeptRow(id,path);
    Log(std::wstring(L"DOWNLOAD kept aside (")+(removed?L"KEEP_REMOVED":L"KEEP_NAME_TAKEN")+L"): "+DL::FileName(path)+(item?L"":L", no row for it"));
    if(!item)return;
    item->held=false;item->checking=false;item->retrying=false;item->endTime=0;item->state=DL::State::Failed;item->canResume=false;item->missing=false;
    item->kept=copy;item->keptSaveFailed.clear();item->reason=DL::KeptReason(removed);
    const auto name=DL::FileName(item->path);
    SaveDownloads();DownloadsChanged();UpdateDownloadIcon(false);   // the list is merged: `item` is not used after this
    accessibility.Notify('D',TRF(download_kept_announce,name).c_str(),L"DownloadKeptAside");   // i18n-exempt: UIA activity id
}
// Review 5: the hidden copy's path as read from the list file is used only inside this profile's kept-downloads; any other
// path is ignored (logged, the row is no longer kept aside: KEEP_COPY_GONE), never moved nor deleted.
bool KeptCopyAccepted(const std::wstring& copy){return DL::KeptCopyPlace(copy,dataDir+L"\\kept-downloads");}
void VetKeptCopies(std::vector<DL::Item>& rows,const wchar_t* where){
    bool changed=false;
    for(auto& row:rows)if(!row.kept.empty()&&!KeptCopyAccepted(row.kept)){Log(std::wstring(L"DOWNLOAD kept aside: a copy path outside this profile's kept-downloads was ignored (")+where+L"): "+DL::FileName(row.path));DL::CopyGone(row);changed=true;}
    (void)changed;
}
// Review 2: the hidden copy is gone (an antivirus, or by hand) or is no longer a plain file: never « the save failed », the row
// says what happened (« Non conservé · copie ratée », KEEP_COPY_GONE: « Réessayer » from its address, « Retirer »), aloud too.
bool KeptCopyThere(const DL::Item& item){return KeptCopyAccepted(item.kept)&&KeptDownloads::RegularFile(item.kept);}
void KeptCopyGoneNow(DL::Item& item,const wchar_t* when){
    Log(std::wstring(L"DOWNLOAD kept aside: the hidden copy is gone (")+when+L"): "+DL::FileName(item.path));
    if(KeptCopyAccepted(item.kept))DeleteFileW(KeptDownloads::SidecarOf(item.kept).c_str());
    DL::CopyGone(item);const int id=item.id;
    SaveDownloads();DownloadsChanged();UpdateDownloadIcon(false);   // the list is merged: `item` is not used after this
    if(auto* row=FindDownload(id))accessibility.Notify('D',TRF(download_failed_row_name,DL::FileName(row->path),DL::FailureText(row->reason),DL::FailureTip(*row).sentence).c_str(),L"DownloadKeptGone");   // i18n-exempt: UIA activity id
}
// Review 1b (Val's decision): erasing data (WipeLocalTraceFiles, under the profile lock) keeps the kept-aside rows of the
// list file that `keep` lacks (another window's), without their address. A list that cannot be read gives none: the next
// start brings back a row for every copy left aside (AdoptKeptOrphans).
void KeepOthersKeptAside(std::vector<DL::Item>& keep){
    std::string bytes;if(!ProfileStore::ReadAll(downloadsFile,bytes)||bytes.empty())return;
    {const auto head=ProfileStore::FirstLine(bytes);if(head!="browser-downloads 2"&&head!="browser-downloads 1")return;}
    int ignored=0;std::istringstream in(bytes);
    for(auto& row:DL::ReadHistory(in,ignored)){
        if(!DL::KeptAside(row))continue;
        bool known=false;for(const auto& k:keep)known=known||_wcsicmp(k.kept.c_str(),row.kept.c_str())==0;
        if(known)continue;
        if(!KeptCopyAccepted(row.kept)){Log(L"DOWNLOAD kept aside: a copy path outside this profile's kept-downloads was ignored (erase)");continue;}
        row.id=nextDownloadId++;row.uri.clear();keep.push_back(std::move(row));
    }
}
// Review 1c: at the start, a copy in kept-downloads\aside that no row of this profile names gets its row back (« Gardé à
// part »): no copy stays hidden for ever. Its note (moved with it) says where it belongs; without one, the download folder
// under its own name; « nom pris » when a file holds that name now, else « retiré ». A copy whose process still runs is
// that window's (it is writing its row). A list file that cannot be read, or is damaged: nothing is touched. Two windows
// starting together build the same row (same file, start time from the copy, no address): the merge keeps one.
bool KeptOwnerLive(unsigned long pid){
    if(pid==GetCurrentProcessId())return false;   // ours from an earlier process with the same id: not running
    wchar_t own[MAX_PATH]{};GetModuleFileNameW(nullptr,own,MAX_PATH);
    HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);if(!h)return GetLastError()==ERROR_ACCESS_DENIED;   // a process we cannot look at: left alone
    wchar_t image[MAX_PATH]{};DWORD n=MAX_PATH;const bool ok=QueryFullProcessImageNameW(h,0,image,&n)!=FALSE;DWORD code=0;GetExitCodeProcess(h,&code);CloseHandle(h);
    return ok&&code==STILL_ACTIVE&&_wcsicmp(image,own)==0;
}
void AdoptKeptOrphans(){
    static std::set<std::wstring> done;
    if(smoke||privateWindow||!done.insert(dataDir).second)return;   // once per process and data folder
    const auto aside=dataDir+L"\\kept-downloads\\aside";
    std::vector<std::wstring> names;
    {WIN32_FIND_DATAW f{};HANDLE h=FindFirstFileW((aside+L"\\*").c_str(),&f);if(h==INVALID_HANDLE_VALUE)return;
     do{if(!(f.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))names.push_back(f.cFileName);}while(FindNextFileW(h,&f));FindClose(h);}
    std::vector<DL::Item> found;
    {   ProfileStore::Lock lock(dataDir);if(!lock.Held()){Log(L"DOWNLOAD kept aside: profile busy, copies without a row are looked at the next start");return;}
        std::string bytes;if(!ProfileStore::ReadAll(downloadsFile,bytes)){Log(L"DOWNLOAD kept aside: the list could not be read, copies left as they are");return;}
        {const auto head=ProfileStore::FirstLine(bytes);if(!bytes.empty()&&head!="browser-downloads 2"&&head!="browser-downloads 1"){Log(L"DOWNLOAD kept aside: unknown list format, copies left as they are");return;}}
        int ignored=0;std::istringstream in(bytes);const auto theirs=DL::ReadHistory(in,ignored);
        if(!bytes.empty()&&ProfileStore::RecordLines(bytes)!=theirs.size()){Log(L"DOWNLOAD kept aside: the list is damaged, copies left as they are");return;}
        auto named=[&](const std::wstring& copy){for(const auto& d:theirs)if(_wcsicmp(d.kept.c_str(),copy.c_str())==0)return true;for(const auto& d:downloads)if(_wcsicmp(d.kept.c_str(),copy.c_str())==0)return true;return false;};
        for(const auto& n:names){
            const std::wstring copy=aside+L"\\"+n;unsigned long pid=0;std::wstring file;
            if(!KeptDownloads::ParseName(n,pid,file)||!KeptCopyAccepted(copy)||named(copy)||KeptOwnerLive(pid))continue;   // a note, not ours, named, or its window runs
            std::wstring path;if(!KeptDownloads::ReadSidecar(copy,path))path=EffectiveDownloadFolder()+L"\\"+file;
            WIN32_FILE_ATTRIBUTE_DATA a{};if(!GetFileAttributesExW(copy.c_str(),GetFileExInfoStandard,&a))continue;
            DL::Item item;item.state=DL::State::Failed;item.path=path;item.kept=copy;item.reason=DL::KeptReason(!KeptDownloads::Exists(path));
            item.total=item.received=((long long)a.nFileSizeHigh<<32)|a.nFileSizeLow;item.started=FileTimeUnixMs(a.ftCreationTime);
            found.push_back(std::move(item));
        }
    }
    if(found.empty())return;
    for(auto& item:found){item.id=nextDownloadId++;Log(L"DOWNLOAD kept aside: a copy without a row got its row back: "+DL::FileName(item.path));downloads.push_back(std::move(item));}
    SaveDownloads();
}
// The copy could not be made: « Non conservé · copie ratée », « Réessayer » from its address when it has one.
void KeepNotKept(DL::Item* item,unsigned long error){
    if(!item)return;
    item->held=false;item->checking=false;item->endTime=0;item->state=DL::State::Failed;item->canResume=false;item->reason=DL::NotKeptReason(error);
}
// A file saved from its hidden copy: attachment services every time (review 4: for KEEP_REMOVED that very pass removed the
// original, so the saved copy must face it again); a removal with a virus verdict says it, another removal shows the file gone.
void CheckSavedKept(int id,std::wstring path,std::wstring profile,std::shared_ptr<std::atomic<int>> done,std::shared_ptr<std::atomic<long>> result,int tries){
    if(!done->load()){if(tries<600)DeferAfter(100,[=]{CheckSavedKept(id,path,profile,done,result,tries+1);});return;}
    if(done->load()==1||GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES)return;
    if(!DL::SamePathNoCase(dataDir,profile)){Log(L"DOWNLOAD kept aside, saved: the answer came in another profile, its row is marked at its next look");return;}   // RefreshMissing shows it gone
    auto* item=FindDownload(id);if(!item||item->path!=path||item->state!=DL::State::Completed)return;
    if(VirusVerdict(result->load())){item->state=DL::State::Failed;item->reason=DL::ReasonCode(I18n::Id::download_blocked_dangerous);Log(L"DOWNLOAD kept aside, saved: removed with a virus verdict");}
    else{item->missing=true;Log(L"DOWNLOAD kept aside, saved: removed by attachment services");}
    SaveDownloads();DownloadsChanged();UpdateDownloadIcon(false);
}
// « Enregistrer sous… »: the save dialog on the row's own folder with its name; the hidden copy moves to the chosen place,
// then attachment services check it, always (its address as the source; erased with the data: « about:internet »).
// Closed without a choice: nothing changes. The move failed: the row stays kept aside, its tooltip says where it failed.
std::wstring SavedKeptSource(const std::wstring& uri){return uri.empty()?L"about:internet":uri;}   // i18n-exempt: URL zone (an unknown source is the internet)
void SaveKeptAs(int id){
    auto* item=FindDownload(id);if(!item||!DL::KeptAside(*item))return;
    if(!KeptCopyAccepted(item->kept)){std::vector<DL::Item> one{*item};VetKeptCopies(one,L"Save as");*item=one[0];SaveDownloads();DownloadsChanged();return;}   // i18n-exempt: log text
    if(!KeptCopyThere(*item)){KeptCopyGoneNow(*item,L"before Save as");return;}   // review 2: checked before the dialog opens (i18n-exempt: log text)
    std::wstring path=item->path;bool chosen=false;const auto target=KeptTargetOf(*item);
    if(!AskDownloadPath(path,std::filesystem::path(item->path).parent_path().wstring(),&chosen)||!chosen)return;
    item=KeptTargetRow(target,L"Save as");if(!item||!KeptCopyAccepted(item->kept))return;   // i18n-exempt: log text   // the dialog pumps messages: the profile or the row may have changed
    if(!KeptCopyThere(*item)){KeptCopyGoneNow(*item,L"while the save dialog was open");return;}   // i18n-exempt: log text
    const auto copy=item->kept;
    if(!MoveFileExW(copy.c_str(),path.c_str(),MOVEFILE_COPY_ALLOWED|MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){   // the dialog asked before replacing
        const DWORD error=GetLastError();Log(L"DOWNLOAD kept aside: Save as failed ("+std::to_wstring(error)+L")");
        item->keptSaveFailed=DL::FolderOf(path);DownloadsChanged();
        accessibility.Notify('D',DL::SaveKeptFailedSaid(path,error).c_str(),L"DownloadKeptSaveFailed");   // review 3: said aloud too; i18n-exempt: UIA activity id
        return;
    }
    Log(L"DOWNLOAD kept aside, saved by the person: "+DL::FileName(path));
    DeleteFileW(KeptDownloads::SidecarOf(copy).c_str());   // its note, beside it in « aside »
    item->state=DL::State::Completed;item->path=path;item->kept.clear();item->keptSaveFailed.clear();item->reason.clear();item->missing=false;item->canResume=false;
    const auto uri=item->uri;
    SaveDownloads();DownloadsChanged();UpdateDownloadIcon(false);   // the list is merged: `item` is not used after this
    {   auto done=std::make_shared<std::atomic<int>>(0);auto result=std::make_shared<std::atomic<long>>(0);
        QuarantineKeptFile(path,SavedKeptSource(uri),done,result);CheckSavedKept(id,path,dataDir,done,result,0);
        Log(L"DOWNLOAD kept aside, saved: attachment services check it");
    }
}
// « Supprimer la copie… »: the A6 confirmation (420), « Annuler » focused, « Supprimer » neutral; then the hidden copy and
// the row go.
NativeChrome::Modal::Spec DeleteKeptCopySpec(const std::wstring& name){
    namespace MD=NativeChrome::Modal;
    MD::Spec s;s.kind=MD::Kind::Generic;s.scope=MD::Scope::Window;s.automationId=L"DeleteKeptCopy";s.width=420;
    s.title=TRF(download_delete_copy_title,name);s.body=TR(download_delete_copy_body);
    s.buttons={MD::Make(MD::CancelButton,TR(common_cancel),MD::Role::Secondary,false,true,true,L"DialogCancel"),MD::Make(MD::AcceptButton,TR(common_delete),MD::Role::Secondary,false,false,false,L"DialogDelete")};
    return s;
}
void RetryDeleteKeptCopy(const DL::KeptTarget& target);
void DeleteKeptCopy(const DL::KeptTarget& target){
    auto* item=KeptTargetRow(target,L"delete");if(!item)return;const int id=item->id;   // i18n-exempt: log text
    if(!KeptCopyAccepted(item->kept)){std::vector<DL::Item> one{*item};VetKeptCopies(one,L"delete");*item=one[0];SaveDownloads();DownloadsChanged();return;}
    const auto copy=item->kept;
    if(!DeleteFileW(copy.c_str())){const DWORD error=GetLastError();
        if(GetFileAttributesW(copy.c_str())!=INVALID_FILE_ATTRIBUTES){   // review 3: never a silent failure: the notice says why and what to do
            Log(L"DOWNLOAD kept aside: the copy could not be deleted ("+std::to_wstring(error)+L")");
            // a program holds it: « Réessayer » deletes again without asking again (the row of this profile with this very copy, checked again)
            DownloadNotice(TR(download_delete_copy_failed),DL::DeleteCopyFailedDetail(error),L"DownloadKeptDeleteFailed",DL::DeleteCopyHeld(error)?std::function<void()>([target]{RetryDeleteKeptCopy(target);}):nullptr);return;}}   // i18n-exempt: UIA id
    Log(L"DOWNLOAD kept aside: the copy deleted by the person: "+DL::FileName(item->path));
    DeleteFileW(KeptDownloads::SidecarOf(copy).c_str());
    DownloadAction(id,DL::Action::Remove);
}
// The notice's « Réessayer »: the row gone meanwhile, nothing; its copy gone, the row says it; else the delete again.
void RetryDeleteKeptCopy(const DL::KeptTarget& target){
    auto* item=KeptTargetRow(target,L"delete tried again");if(!item)return;   // i18n-exempt: log text
    Log(L"DOWNLOAD kept aside: delete tried again from the notice");
    if(!KeptCopyThere(*item)){KeptCopyGoneNow(*item,L"before the delete was tried again");return;}   // i18n-exempt: log text
    DeleteKeptCopy(target);
}
void AskDeleteKeptCopy(int id){
    auto* item=FindDownload(id);if(!item||!DL::KeptAside(*item))return;
    if(!KeptCopyThere(*item)){KeptCopyGoneNow(*item,L"before the delete question");return;}   // nothing to delete: the row says it, « Retirer » takes it away (i18n-exempt: log text)
    Log(L"DOWNLOAD kept aside: delete question asked");
    AskModal(DeleteKeptCopySpec(DL::FileName(item->path)),nullptr,[target=KeptTargetOf(*item)](const NativeChrome::Modal::Result& r){Log(std::wstring(L"DOWNLOAD kept aside: delete question answered ")+(r.button==NativeChrome::Modal::AcceptButton?L"Delete":L"Cancel"));if(r.button==NativeChrome::Modal::AcceptButton)DeleteKeptCopy(target);});
}
// The row's menu (right click, Shift+F10, the Menu key): « Enregistrer sous… », a separator, « Supprimer la copie… ».
DL::Action DownloadRowMenu(int,POINT at,const RECT* anchor,bool keyboard,NativeChrome::DownloadsUI::RowMenuEnd& end){
    namespace CM=NativeChrome::ContextMenu;
    const std::vector<CM::Item> items{CM::Command(1,TR(downloads_action_save_as)),CM::Separator(),CM::Command(2,TR(downloads_menu_delete_copy))};
    const int cmd=contextMenu.Track(items,at,anchor,keyboard,motion.ReducedMotion());
    end.outside=!cmd&&contextMenu.DismissedOutside();end.on=contextMenu.DismissedOn();
    Log(std::wstring(L"DOWNLOAD kept aside: row menu ")+(keyboard?L"(keyboard) ":L"")+(cmd==1?L"Save as":cmd==2?L"Delete copy":end.outside?L"dismissed elsewhere":L"dismissed"));
    return cmd==1?DL::Action::SaveAs:cmd==2?DL::Action::DeleteCopy:DL::Action::None;
}
