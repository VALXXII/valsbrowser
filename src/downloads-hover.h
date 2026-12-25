#pragma once
// The Downloads popover opens when the pointer rests on its icon (ticket 251): src/icon-hover.h with this popover. Nothing of
// the rules is here.
void AttachDownloadsHover(){
    IconHover icon;icon.id='D';icon.timer=DownloadsHoverTimerId;icon.log=L"DOWNLOADS";
    icon.shown=[](RECT& r){if(!downloadPanel.Visible())return false;r=downloadPanel.Bounds();return true;};
    icon.atHover=[]{return downloadPanel.AtHover();};
    icon.busy=[]{return downloadPanel.Busy();};
    icon.open=[]{ShowDownloads(true);};
    icon.close=[]{downloadPanel.Hide(false);};
    icon.leave=[]{return downloadPanel.Leave();};
    AttachIconHover(std::move(icon));
}
