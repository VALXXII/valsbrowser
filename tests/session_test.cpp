#include "../src/session.h"
#include "../src/address.h"
#include <cassert>
#include <sstream>
int main(){
    using namespace BrowserSession;
    State original{{"https://example.org/a?x=1&y=2","","https://example.org/été","about:blank","https://example.org/\"quoted\""},2,{}};
    std::stringstream stream;Write(stream,original);auto restored=Read(stream);
    assert(restored.urls==original.urls&&restored.active==2);
    for(const auto* bad:{"","garbage","browser-session-1\n0\n129\n","browser-session-1\n-1\n1\n\"url\"","browser-session-1\n1\n1\n\"url\"","browser-session-1\n0\n2\n\"url\""}){std::istringstream input(bad);assert(Read(input).urls.empty());}
    State maximum;maximum.urls.resize(128,"https://example.org");maximum.active=127;
    std::stringstream full;Write(full,maximum);assert(Read(full).urls==maximum.urls);
    // Split view groups (format 2): orientation, panel order and weights survive.
    State split{{"https://a.test/","https://b.test/","","https://c.test/"},1,{{0,{1,0},{2.5f,1}},{1,{2,3},{1,1}}}};
    std::stringstream s2;Write(s2,split);auto back=Read(s2);
    assert(back.urls==split.urls&&back.active==1&&back.groups.size()==2);
    assert(back.groups[0].orientation==0&&back.groups[0].members==std::vector<int>({1,0})&&back.groups[0].weights[0]==2.5f);
    assert(back.groups[1].orientation==1&&back.groups[1].members==std::vector<int>({2,3}));
    // Format 1 files still restore their tabs (no groups).
    {std::istringstream v1("browser-session-1\n0\n2\n\"https://a.test/\"\n\"\"\n");auto old=Read(v1);assert(old.urls.size()==2&&old.groups.empty());}
    // A damaged group list drops the groups, never the tabs.
    for(const auto* bad:{"browser-session-2\n0\n2\n\"a\"\n\"b\"\n1\n0 2 0 1 0 1\n",   // same tab twice
                         "browser-session-2\n0\n2\n\"a\"\n\"b\"\n1\n0 2 0 1 5 1\n",   // index out of range
                         "browser-session-2\n0\n2\n\"a\"\n\"b\"\n1\n2 2 0 1 1 1\n",   // unknown orientation
                         "browser-session-2\n0\n2\n\"a\"\n\"b\"\n1\n0 1 0 1\n",       // a group of one
                         "browser-session-2\n0\n2\n\"a\"\n\"b\"\n1\n0 2 0 -1 1 1\n"}){ // negative weight
        std::istringstream input(bad);auto partial=Read(input);assert(partial.urls.size()==2&&partial.groups.empty());}
    // Quality review 16/12, « Onglets » 14: one address over 1 MB (a big `data:` image) never costs the other tabs. Written:
    // a new tab in its place; an older file holding one: read as a new tab, the rest kept (before: an empty session).
    {const std::string huge="data:image/png;base64,"+std::string(MaxUrlBytes,'A');
     State saved{{"https://a.test/",huge,"https://c.test/"},2,{{0,{0,2},{1,1}}}};std::stringstream file;Write(file,saved);
     assert(file.str().size()<4096);auto back=Read(file);
     assert(back.urls==std::vector<std::string>({"https://a.test/","","https://c.test/"})&&back.active==2&&back.groups.size()==1);
     std::stringstream old;old<<"browser-session-2\n1\n3\n"<<std::quoted(std::string("https://a.test/"))<<'\n'<<std::quoted(huge)<<'\n'<<std::quoted(std::string("https://c.test/"))<<"\n0\n";
     auto kept=Read(old);assert(kept.urls==std::vector<std::string>({"https://a.test/","","https://c.test/"})&&kept.active==1);
     const std::string edge(MaxUrlBytes,'b');State exact{{edge},0,{}};std::stringstream e;Write(e,exact);assert(Read(e).urls==exact.urls);}   // exactly 1 MB: kept
    // Restored tabs load at their first click: their titles are kept after the groups (quotes, accents, a line break).
    {State named{{"https://a.test/","","https://c.test/"},2,{{0,{0,2},{1,1}}},{"A « \"quoted\" » \\ é","","Line\nbreak"}};std::stringstream file;Write(file,named);auto back=Read(file);
     assert(back.urls==named.urls&&back.active==2&&back.groups.size()==1&&back.titles==named.titles);
     // Again and again without opening anything (several restarts): the same file.
     std::string first=file.str(),text=first;for(int i=0;i<5;++i){std::istringstream in(text);auto s=Read(in);std::ostringstream out;Write(out,s);text=out.str();}assert(text==first);
     // Going back to the published version: it reads the same lines and stops after the groups. The part it reads is
     // byte for byte what it would have written itself.
     State plain{named.urls,named.active,named.groups};std::ostringstream published;Write(published,plain);
     assert(first.rfind(published.str(),0)==0&&first.substr(published.str().size()).rfind("titles 3\n",0)==0);
     // A file of the published version: its tabs and groups, no title.
     std::istringstream old(published.str());auto kept=Read(old);assert(kept.urls==named.urls&&kept.groups.size()==1&&kept.titles.empty());}
    // No title known: the file is exactly the published version's (nothing rewritten for it). One title per tab, or none.
    {State bare{{"https://a.test/"},0,{},{""}};std::ostringstream one,two;Write(one,bare);Write(two,State{{"https://a.test/"},0,{}});assert(one.str()==two.str());
     State short_{{"https://a.test/","https://b.test/"},0,{},{"A"}};std::ostringstream three;Write(three,short_);assert(three.str().find("titles")==std::string::npos);}
    // Damaged titles drop the titles, never the tabs nor the groups.
    for(const auto* bad:{"titles 3\n\"a\"\n\"b\"\n\"c\"\n","titles 2\n\"a\"\n","titles -1\n","titles\n","tab 2\n\"a\"\n\"b\"\n","titles 2\n\"a\"\n\"b"}){
        std::istringstream input(std::string("browser-session-2\n1\n2\n\"a\"\n\"b\"\n1\n0 2 0 1 1 1\n")+bad);auto partial=Read(input);assert(partial.urls.size()==2&&partial.active==1&&partial.groups.size()==1&&partial.titles.empty());}
    // A huge title is cut on a whole character; 128 titled tabs come back.
    {std::string huge;while(huge.size()<3000)huge+="é";State big;big.urls.resize(128,"https://example.org/");big.titles.resize(128,"x"+huge);std::stringstream file;Write(file,big);auto back=Read(file);
     assert(back.urls.size()==128&&back.titles.size()==128&&back.titles[0].size()<=MaxTitleBytes&&back.titles[0]==("x"+huge).substr(0,511));}
    // A tab opened only for a download (#248) is left out: the others keep their titles, their groups and the active one.
    {const State four{{"a","b","c","d"},3,{{0,{0,2},{1,3}},{1,{1,3},{1,1}}},{"A","B","C","D"}};
     State s=four;LeaveOut(s,1);assert(s.urls==std::vector<std::string>({"a","c","d"})&&s.titles==std::vector<std::string>({"A","C","D"})&&s.active==2);
     assert(s.groups.size()==1&&s.groups[0].members==std::vector<int>({0,1})&&s.groups[0].weights==std::vector<float>({1,3}));   // a group of one is no group
     s=four;LeaveOut(s,3);assert(s.urls.size()==3&&s.active==2&&s.groups.size()==1&&s.groups[0].members==std::vector<int>({0,2}));   // the active one, last
     s=four;s.active=0;LeaveOut(s,0);assert(s.active==0&&s.urls[0]=="b");s=four;s.active=0;LeaveOut(s,3);assert(s.active==0);
     s=four;s.titles.clear();LeaveOut(s,3);LeaveOut(s,2);assert(s.urls==std::vector<std::string>({"a","b"})&&s.titles.empty()&&s.active==1);
     s=four;LeaveOut(s,-1);LeaveOut(s,4);assert(s.urls==four.urls&&s.active==3);
     State one{{"a"},0,{}};LeaveOut(one,0);assert(one.urls.size()==1&&one.active==0);}
    // SEC-21: a saved address the engine refuses is restored as a new tab (RestoreSession's filter), not replayed into
    // Navigate at every start; the other tabs and the tab count (so the split groups) are kept.
    {State saved{{"http://","https://ok.test/","https://a b/","https://1.2.3.4.5/",""},1,{}};std::stringstream file;Write(file,saved);auto back=Read(file);
     std::vector<std::wstring> restored;for(const auto& url:back.urls){std::wstring uri;NativeChrome::Downloads::FromUtf8(url,uri);if(!AddressBar::Navigable(uri))uri.clear();restored.push_back(uri);}
     assert(restored==std::vector<std::wstring>({L"",L"https://ok.test/",L"",L"",L""}));}
}
