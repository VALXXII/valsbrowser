#pragma once
#include <cmath>
#include <istream>
#include <ostream>
#include <set>
#include <string>
#include <vector>
#include <iomanip>

namespace BrowserSession {
// Split view groups (design/split-view.md): tab indices in panel order, their
// orientation (0 side by side, 1 stacked) and relative weights.
struct Group { int orientation=0; std::vector<int> members; std::vector<float> weights; };
// `titles`: one per tab, or none at all. A restored tab that is not on screen loads at its first click: its title is
// known from here until then.
struct State { std::vector<std::string> urls; int active=0; std::vector<Group> groups; std::vector<std::string> titles={}; };
// An address longer than this (a `data:` image or document of several megabytes) is never written and, in an older
// file, read as a new tab: the other tabs always come back (before: one such address cost the whole session).
inline constexpr size_t MaxUrlBytes=1024*1024;
// One tab left out of what is written, the others keep their places; when it was the active one, its neighbour is.
// Never the last one.
inline void LeaveOut(State& s,int index){
    const int count=(int)s.urls.size();if(index<0||index>=count||count<2)return;
    if(s.active>index||s.active==count-1)--s.active;
    s.urls.erase(s.urls.begin()+index);if((int)s.titles.size()==count)s.titles.erase(s.titles.begin()+index);
    for(auto& g:s.groups)for(size_t m=g.members.size();m-->0;){
        if(g.members[m]>index)--g.members[m];
        else if(g.members[m]==index){g.members.erase(g.members.begin()+m);if(m<g.weights.size())g.weights.erase(g.weights.begin()+m);}}
    for(size_t g=s.groups.size();g-->0;)if(s.groups[g].members.size()<2)s.groups.erase(s.groups.begin()+g);
}
inline constexpr size_t MaxTitleBytes=512;   // a longer title is cut, on a whole UTF-8 character
inline std::string CutTitle(const std::string& s){if(s.size()<=MaxTitleBytes)return s;size_t n=MaxTitleBytes;while(n>0&&(static_cast<unsigned char>(s[n])&0xC0)==0x80)--n;return s.substr(0,n);}
// Format 2 = format 1 + a trailing group list. Format 1 files are still read. The titles follow the groups: a version
// older than them stops reading before, so a file goes from one version to the other both ways.
inline void Write(std::ostream& out,const State& state){
    out << "browser-session-2\n" << state.active << '\n' << state.urls.size() << '\n';
    for(const auto& url:state.urls)out << std::quoted(url.size()>MaxUrlBytes?std::string():url) << '\n';
    out << state.groups.size() << '\n';
    for(const auto& g:state.groups){
        out << g.orientation << ' ' << g.members.size();
        for(size_t i=0;i<g.members.size();++i)out << ' ' << g.members[i] << ' ' << (i<g.weights.size()?g.weights[i]:1.f);
        out << '\n';
    }
    bool titled=false;for(const auto& t:state.titles)titled=titled||!t.empty();
    if(!titled||state.titles.size()!=state.urls.size())return;
    out << "titles " << state.titles.size() << '\n';
    for(const auto& t:state.titles)out << std::quoted(CutTitle(t)) << '\n';
}
inline State Read(std::istream& in){
    State state;std::string version;int count=0;
    if(!std::getline(in,version))return {};
    const bool v2=version=="browser-session-2";
    if((!v2&&version!="browser-session-1")||!(in>>state.active>>count)||count<1||count>128||state.active<0||state.active>=count)return {};
    for(int i=0;i<count;++i){std::string url;if(!(in>>std::quoted(url)))return {};if(url.size()>MaxUrlBytes)url.clear();state.urls.push_back(std::move(url));}
    if(!v2)return state;
    // A damaged group list never costs the tabs: the groups alone are dropped.
    int groups=0;if(!(in>>groups)||groups<0||groups>64)return state;
    std::set<int> used;std::vector<Group> parsed;
    for(int g=0;g<groups;++g){
        Group group;int n=0;if(!(in>>group.orientation>>n)||(group.orientation!=0&&group.orientation!=1)||n<2||n>count)return state;
        for(int i=0;i<n;++i){int m=0;float w=0;if(!(in>>m>>w)||m<0||m>=count||!std::isfinite(w)||w<=0||!used.insert(m).second)return state;group.members.push_back(m);group.weights.push_back(w);}
        parsed.push_back(std::move(group));
    }
    state.groups=std::move(parsed);
    // Damaged or incomplete titles never cost the tabs nor the groups: the titles alone are dropped.
    std::string tag;int n=0;if(!(in>>tag>>n)||tag!="titles"||n!=count)return state;
    std::vector<std::string> titles;for(int i=0;i<n;++i){std::string t;if(!(in>>std::quoted(t)))return state;titles.push_back(CutTitle(t));}
    state.titles=std::move(titles);return state;
}
}
