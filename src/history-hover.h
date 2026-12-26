#pragma once
// The small « Historique » window opens when the pointer rests on its icon (ticket 252), like the Downloads one:
// src/icon-hover.h with that window. Nothing of the rules is here.
void AttachHistoryHover(){
    IconHover icon;icon.id='Y';icon.timer=HistoryHoverTimerId;icon.log=L"HISTORY";
    icon.shown=[](RECT& r){if(!historyPopover.Visible())return false;r=historyPopover.Bounds();return true;};
    icon.atHover=[]{return historyPopover.AtHover();};
    icon.busy=[]{return false;};
    icon.open=[]{ShowLatestPages(true);};
    icon.close=[]{historyPopover.Hide(false);};
    icon.leave=[]{return historyPopover.Leave();};
    AttachIconHover(std::move(icon));
}
