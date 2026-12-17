// Tabs: the host behaviours fixed by the quality review of 16/12/2026, zone « Onglets » (points 2, 7, 8, 9, 10, 15, 20;
// Fenêtres 26 with point 10). Included at the end of src/main.cpp, after src/profile-workspace.h: every global it uses
// exists there; src/main.cpp only calls in (its declarations: the « Onglets » line near the layout's).
#pragma once

// ---- What the zone said and showed last --------------------------------------------------------------------------------
// Host tests have no screen-reader listener and no toast window: they read these (one record each, nothing else kept).
struct TabsSaid { std::wstring text, activity; } tabsSaid;
struct TabsToastShown { std::wstring id; std::function<void(bool)> done; } tabsToastShown;
void TabsAnnounce(long long key,const std::wstring& text,const wchar_t* activity){tabsSaid={text,activity};accessibility.Notify(key,text.c_str(),activity);}
void TabsToast(NativeChrome::ContextToast::Spec spec,std::function<void(bool)> done){tabsToastShown={spec.automationId,done};contextToast.Show(std::move(spec),PageScreenRect(),std::move(done));}

