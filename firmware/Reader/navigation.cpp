#include "navigation.h"
#include <algorithm>
#include <cstring>
#ifdef ESP_PLATFORM
#include "esp_rom_crc.h"
#endif

namespace reader {
namespace {
constexpr int Left=TXT_LAYOUT_32.margin_left, Right=TXT_LAYOUT_32.screen_width-TXT_LAYOUT_32.margin_right;
constexpr size_t GroupSize=10;
constexpr size_t VisibleRows=11;
// In reading views with group zero, last=0/1 selects the body face.
// In a menu, keep its displayed variant in the journal, including pre-font menus.
constexpr unsigned FontMenuFlag=2;
bool isList(Screen screen) {
    return screen==Screen::Shelf || screen==Screen::Menu || screen==Screen::JumpMenu ||
           screen==Screen::Contents || screen==Screen::ChapterDirectory;
}
constexpr char OpenError[]="无法打开本书或读取进度";
int width(const Font& font,const string& s) {
    int w=0; const char* p=s.data(); const char* end=p+s.size(); uint32_t cp;
    while (utf8(p,end,cp)) w+=font.glyph(cp).advance;
    return w;
}
string fit(const Font& font,const string& text,int limit) {
    if (width(font,text)<=limit) return text;
    int remaining=limit-width(font,"…");
    const char* p=text.data(); const char* end=p+text.size();
    const char* keep=p; uint32_t cp;
    while (utf8(p,end,cp)) {
        remaining-=font.glyph(cp).advance;
        if (remaining<0) break;
        keep=p;
    }
    return string(text.data(),keep-text.data())+"…";
}
string headingText(const string& raw) {
    string text;
    const char* p=raw.data(); const char* end=p+raw.size();
    bool space=false;
    while (p<end) {
        const char* start=p; uint32_t cp;
        if (!utf8(p,end,cp)) break;
        if (cp==0xfeff) continue;
        if (cp<=32 || cp==0x3000) { space=!text.empty(); continue; }
        if (space) text+=' ';
        space=false;
        text.append(start,p-start);
    }
    return text;
}
string number(size_t n) { char buf[24]; snprintf(buf,sizeof(buf),"%lu",(unsigned long)n); return buf; }
uint32_t rangeStart(uint32_t chapter,size_t span) {
    return chapter==UINT32_MAX ? chapter : chapter-(chapter-1)%span;
}
}
bool Reader::start(const string& card) {
    storage=card+"/reader";
    FILE* optional=openFile(storage+"/kai.bin","rb");
    if (optional) { kaiAvailable=true; fclose(optional); }
    return font.open(storage+"/font.bin") && discover(card+"/books",shelf);
}
bool Reader::loadKai() const {
    if (kai) return true;
    if (!kaiAvailable) return false;
    std::unique_ptr<Font> candidate(new Font);
    if (!candidate->open(storage+"/kai.bin")) return false;
    kai=std::move(candidate);
    return true;
}
bool Reader::setKai(bool enable) {
    if (enable && !loadKai()) return false;
    bodyKai=enable;
    if (!enable && !appearance) kai.reset();
    return true;
}
bool Reader::fontMenu() const {
    return (screen==Screen::Menu || screen==Screen::JumpMenu) && group==0 &&
           (lastChapter==FontMenuFlag || lastChapter==FontMenuFlag+1);
}
bool Reader::fail(const char* reason) { screen=Screen::Notice; message=reason; return true; }
size_t Reader::choices() const {
    if (screen==Screen::Shelf) return shelf.size();
    if (screen==Screen::Menu) return 3+fontMenu();
    if (screen==Screen::JumpMenu) return 4+fontMenu();
    if (screen==Screen::Contents) return 1+(lastChapter-firstChapter+group-1)/group;
    if (screen==Screen::ChapterDirectory) return 1+groups.size();
    return 0;
}
void Reader::contents(size_t first,size_t last,size_t target) {
    firstChapter=first; lastChapter=last; group=1;
    while ((last-first+group-1)/group>GroupSize) group*=GroupSize;
    cursor=first<last ? 1+(target-first)/group : 0;
    screen=Screen::Contents;
}
void Reader::directory(size_t first,size_t last,size_t span,size_t focus) {
    screen=Screen::ChapterDirectory;
    firstChapter=first; lastChapter=last; group=span;
    groups.clear(); cursor=first<last ? 1 : 0;
    const auto& entries=volume.directory;
    for (size_t i=first;i<last;++i) {
        if (span==1 || i==first || rangeStart(entries[i].number,span)!=rangeStart(entries[i-1].number,span))
            groups.push_back(i);
        if (entries[i].chapter==focus) cursor=groups.size();
    }
}
bool Reader::readAt(size_t target,uint32_t origin) {
    if (!volume.pageIntact(target)) return fail(OpenError);
    screen=Screen::Reading; page=target; returnOffset=origin;
    // Reading views with group zero carry the return point across the display transaction.
    group=0; firstChapter=origin; lastChapter=bodyKai?1:0; cursor=0;
    return true;
}
bool Reader::chooseDirectory() {
    const auto& entries=volume.directory;
    if (!cursor) {
        if (group==100) return readAt(page,returnOffset);
        size_t first=firstChapter,last=lastChapter;
        size_t focus=entries[first].chapter;
        if (group==10 || entries[first].number==UINT32_MAX) directory(0,entries.size(),100,focus);
        else {
            uint32_t hundred=rangeStart(entries[first].number,100);
            while (first && rangeStart(entries[first-1].number,100)==hundred) --first;
            while (last<entries.size() && rangeStart(entries[last].number,100)==hundred) ++last;
            directory(first,last,10,focus);
        }
        return true;
    }
    const size_t first=groups[cursor-1], last=cursor<groups.size()?groups[cursor]:lastChapter;
    if (group==1) {
        const size_t target=volume.pageAt(volume.chapters[entries[first].chapter].start);
        return readAt(target,target!=page ? volume.starts[page] : returnOffset);
    }
    size_t next=volume.nextChapter(page);
    directory(first,last,group==100 && entries[first].number!=UINT32_MAX ? 10 : 1,next?next-1:0);
    return true;
}
bool Reader::press(Key key) {
    if (key==Key::Back) {
        switch (screen) {
            case Screen::Notice:
            case Screen::Reading: home(); return true;
            case Screen::Menu:
            case Screen::JumpMenu:
            case Screen::Contents: return readAt(page,returnOffset);
            case Screen::ChapterDirectory:
                cursor=0;
                return chooseDirectory();
            default: return false;
        }
    }
    if (screen==Screen::Notice) {
        if (key!=Key::Select) return false;
        screen=Screen::Shelf; cursor=selected; return true;
    }
    if (screen==Screen::Reading) {
        if (key==Key::Select) {
            screen=returnOffset==NoOffset ? Screen::Menu : Screen::JumpMenu;
            group=0; lastChapter=bodyKai?1:0;
            if (!appearance && kaiAvailable) lastChapter=FontMenuFlag+(bodyKai?1:0);
            cursor=0; return true;
        }
        size_t target=page;
        if (key==Key::Up && page>0) --target;
        if (key==Key::Down && page+1<volume.starts.size()) ++target;
        if (target==page) return false;
        return readAt(target,returnOffset);
    }
    size_t count=choices();
    if (!count) return false;
    if (key==Key::Up || key==Key::Down) {
        if (count==1) return false;
        if (key==Key::Up) cursor=cursor==0 ? count-1 : cursor-1;
        else cursor=cursor+1==count ? 0 : cursor+1;
        if (screen==Screen::Shelf) selected=cursor;
        return true;
    }
    if (screen==Screen::Shelf) {
        selected=cursor;
        screen=Screen::Opening; return true;
    }
    if (screen==Screen::Menu || screen==Screen::JumpMenu) {
        if (fontMenu() && cursor==choices()-2) {
            if (!setKai(!bodyKai)) return fail("无法读取楷体字库");
            return readAt(page,returnOffset);
        }
        if (cursor==0) return readAt(page,returnOffset);
        if (screen==Screen::JumpMenu && cursor==2) return readAt(volume.pageAt(returnOffset),NoOffset);
        if (cursor==1) {
            // An older firmware may have left its three-item menu on the panel.
            if (screen==Screen::Menu && returnOffset!=NoOffset) return readAt(volume.pageAt(returnOffset),NoOffset);
            if (!volume.loadDirectory()) return fail(OpenError);
            size_t next=volume.nextChapter(page);
            directory(0,volume.directory.size(),100,next ? next-1 : 0);
        } else { screen=Screen::Shelf; cursor=selected; }
        return true;
    }
    if (screen==Screen::ChapterDirectory) return chooseDirectory();
    if (cursor==0) return readAt(page,returnOffset);
    size_t ch=firstChapter+(cursor-1)*group;
    if (group>1) contents(ch,std::min(lastChapter,ch+group),ch);
    else {
        size_t target=volume.pageAt(volume.chapters[ch].start);
        return readAt(target,target!=page ? volume.starts[page] : returnOffset);
    }
    return true;
}
bool Reader::finishOpening(bool isolatedIndex) {
    if (screen!=Screen::Opening || selected>=shelf.size()) return false;
    bool useKai=false;
    if (!volume.open(shelf[selected],storage,font,isolatedIndex) || !volume.resume(page,returnOffset,&useKai))
        return fail(OpenError);
    if (!setKai((appearance || useKai) && kaiAvailable)) setKai(false);
    return readAt(page,returnOffset);
}
bool Reader::presented() { return screen!=Screen::Reading || volume.remember(page,returnOffset,bodyKai); }
void Reader::drawBattery(uint8_t* frame) const {
    if (!appearance) return;
    // Portrait coordinates inside the top margin, above all text baselines.
    for (int y=0;y<27;++y) for (int x=0;x<68;++x) {
        bool ink=x<62 ? (x<3 || x>=59 || y<3 || y>=24) : (y>=8 && y<19);
        if (appearance==1) ink |= (x>=23 && x<39 && y>=12 && y<15);
        else if (x>=7 && x<55 && y>=6 && y<21)
            ink |= unsigned((x-7)/12)<appearance-2 && (x-7)%12<10;
        if (ink) {
            const int ly=38+y;
            frame[(1403-(Right-68+x))*936+ly/2] &= ly&1 ? 0x0f : 0xf0;
        }
    }
}
bool Reader::drawCurrent(uint8_t* frame) const {
    displayedRows.clear();
    vector<Row> content;
    if (!rows(content)) return false;
    const Font* ink=bodyInk();
    if (screen==Screen::Shelf) ink=loadKai() ? kai.get() : nullptr;
    if (!draw(font,content,frame,{},ink)) return false;
    drawBattery(frame);
    if (isList(screen)) {
        displayedAppearance=appearance; displayedList=view();
        displayedRows.swap(content);
    }
    return true;
}
bool Reader::restoreFrame(const View& saved,uint32_t expected,uint8_t* frame,
                          const std::function<bool()>& readCached) {
    if (!restore(saved,OpenError)) return false;
    const View current=view();
    if (memcmp(&current,&saved,sizeof(current))) return false;
    if (readCached && screen==Screen::Reading && volume.pageIntact(page) &&
        readCached() && crc32(frame,FrameBytes)==expected) return true;
    if (!drawCurrent(frame)) return false;
    if (crc32(frame,FrameBytes)==expected) return true;
    displayedRows.clear(); // Restored legacy frames may have different label positions.
    if (appearance || !isList(screen)) return false;
    vector<Row> legacy;
    // The previous shelf used the base font with an aligned title column.
    if (!appearance && screen==Screen::Shelf && kai && rows(legacy) && draw(font,legacy,frame) &&
        crc32(frame,FrameBytes)==expected) return true;
    // Earlier lists used the natural arrow advance.
    return rows(legacy,false) && draw(font,legacy,frame) && crc32(frame,FrameBytes)==expected;
}
uint32_t navigationFrameCrc(const uint8_t* frame,DisplayRequest request,const View& from,const View& to) {
#ifdef ESP_PLATFORM
    const bool menu=to.screen==uint32_t(Screen::Menu) || to.screen==uint32_t(Screen::JumpMenu);
    if (request==DisplayRequest::Navigate && menu && from.screen==to.screen && from.cursor!=to.cursor)
        return esp_rom_crc32_le(0,frame,FrameBytes);
#endif
    return crc32(frame,FrameBytes);
}

DisplayRequest Reader::navigationRequest(const View& from,const View& to,
                                        const uint8_t* source,const uint8_t* target) const {
    if (to.screen==uint32_t(Screen::Reading)) {
        if ((from.screen==uint32_t(Screen::Menu) || from.screen==uint32_t(Screen::JumpMenu)) &&
            from.group==0 && (from.last==FontMenuFlag || from.last==FontMenuFlag+1) &&
            from.offset==to.offset && (from.last-FontMenuFlag)!=to.last)
            return DisplayRequest::EnterReading;
        const bool directory=from.screen==uint32_t(Screen::ChapterDirectory) || from.screen==uint32_t(Screen::Contents);
        if (from.screen==uint32_t(Screen::Opening) || (directory && from.group==1 && from.cursor>0))
            return DisplayRequest::EnterReading;
    }
    if (!isList(Screen(from.screen)) || !isList(Screen(to.screen))) return DisplayRequest::Navigate;
    if (from.screen!=to.screen || from.cursor==to.cursor || from.cursor/VisibleRows!=to.cursor/VisibleRows ||
        from.book!=to.book || from.offset!=to.offset || from.group!=to.group ||
        from.first!=to.first || from.last!=to.last) return DisplayRequest::ListPage;

    // Logical x runs in reverse across physical rows. Check the actual frames, including
    // a source restored from firmware that had movable label columns.
    const Glyph& shelfArrow=((appearance || screen==Screen::Shelf) && kai) ? kai->glyph(0x203a) : font.glyph(0x203a);
    const Glyph& arrow=shelfArrow.code==0x203a ? shelfArrow : font.glyph(0x203a);
    const int left=std::max(0,Left+std::min(0,int(arrow.left)));
    const int right=std::min(1404,Left+std::max(0,arrow.left+arrow.width));
    const size_t begin=(1404-right)*936, end=(1404-left)*936;
    if (memcmp(source,target,begin) || memcmp(source+end,target+end,FrameBytes-end))
        return DisplayRequest::ListPage;
    unsigned changed=0;
    for (size_t i=begin;i<end;++i) {
        const uint8_t difference=source[i]^target[i];
        changed+=((difference&15)!=0)+((difference>>4)!=0);
        if (changed>MaxCursorPixels) return DisplayRequest::ListPage;
    }
    return changed ? DisplayRequest::Cursor : DisplayRequest::ListPage;
}
View Reader::view() const {
    bool hasBook=screen==Screen::Reading || screen==Screen::Menu || screen==Screen::JumpMenu || screen==Screen::Contents || screen==Screen::ChapterDirectory;
    uint32_t path=0;
    if (!shelf.empty()) path=crc32(shelf[selected].path.data(),shelf[selected].path.size());
    return {uint32_t(screen),path,hasBook?volume.identity:0,hasBook?volume.starts[page]:0,
            uint32_t(cursor),uint32_t(firstChapter),uint32_t(lastChapter),uint32_t(group)};
}
bool Reader::restore(const View& v,const string& noticeText) {
    if (v.screen>uint32_t(Screen::JumpMenu)) return false;
    screen=Screen(v.screen); selected=0;
    if (!shelf.empty()) {
        while (selected<shelf.size() && crc32(shelf[selected].path.data(),shelf[selected].path.size())!=v.selectedPath) ++selected;
        if (selected==shelf.size()) return false;
    } else if (v.selectedPath || screen!=Screen::Shelf) return false;
    if (screen==Screen::Reading || screen==Screen::Menu || screen==Screen::JumpMenu || screen==Screen::Contents || screen==Screen::ChapterDirectory) {
        if (!volume.open(shelf[selected],storage,font) || volume.identity!=v.book || v.offset>=volume.size) return false;
        page=volume.pageAt(v.offset);
        if (volume.starts[page]!=v.offset) return false;
        if (screen==Screen::Reading && !v.group) {
            if ((v.first!=NoOffset && v.first>=volume.size) || v.last>1 || !setKai(v.last==1)) return false;
            returnOffset=v.first;
        } else {
            size_t resumed=0;
            bool useKai=false;
            if (!volume.resume(resumed,returnOffset,&useKai)) return false;
            if (screen==Screen::Menu || screen==Screen::JumpMenu)
                useKai=v.group==0 && (v.last==FontMenuFlag+1 || (appearance && v.last==1));
            if (!setKai((appearance || useKai) && kaiAvailable)) return false;
        }
    }
    if (screen==Screen::ChapterDirectory) {
        if ((v.group!=100 && v.group!=10 && v.group!=1) || !volume.loadDirectory() ||
            v.first>v.last || v.last>volume.directory.size() ||
            (v.group!=100 && v.first==v.last)) return false;
        directory(v.first,v.last,v.group,SIZE_MAX);
    }
    cursor=v.cursor; firstChapter=v.first; lastChapter=v.last; group=v.group;
    if (screen==Screen::JumpMenu && returnOffset==NoOffset) return false;
    if (screen==Screen::Contents && (!group || firstChapter>lastChapter || lastChapter>volume.chapters.size())) return false;
    if (screen==Screen::Shelf) cursor=selected;
    if (screen==Screen::Opening) return cursor==selected;
    if (screen==Screen::Notice) message=noticeText;
    return screen==Screen::Reading || screen==Screen::Notice || cursor<std::max<size_t>(1,choices());
}
bool Reader::suspendCard() {
    if (!font.file) return false;
    if (kai && kai->file) {
        const int result=fclose(kai->file); kai->file=nullptr;
        if (result) return false;
    }
    int result=fclose(font.file); font.file=nullptr; return result==0;
}
bool Reader::resumeCard() {
    if (font.file) return false;
    font.file=openFile(storage+"/font.bin","rb");
    if (kai) kai->file=openFile(storage+"/kai.bin","rb");
    return font.file && (!kai || kai->file);
}
bool Reader::readingRows(size_t targetPage,vector<Row>& out) const {
    out.clear();
    vector<string> body;
    if (!volume.lines(targetPage,font,body)) return false;
    for (size_t i=0;i<body.size();++i)
        out.push_back({Left, int(TXT_LAYOUT_32.margin_top+TXT_LAYOUT_32.baseline_offset+i*TXT_LAYOUT_32.line_height), 1,body[i],Right,0,true});
    const size_t next=volume.nextChapter(targetPage);
    const size_t first=next ? volume.pageAt(volume.chapters[next-1].start) : 0;
    const size_t end=next<volume.chapters.size() ? volume.pageAt(volume.chapters[next].start) : volume.starts.size();
    string heading=volume.chapters.empty() ? "正文" : "卷首";
    if (next) {
        string raw;
        if (!volume.chapterName(next-1,raw)) return false;
        heading=headingText(raw);
    }
    const string separator=" · ";
    const string progress=number(targetPage-first+1)+"/"+number(end-first)+" 页"+separator+percent(targetPage,volume.starts.size());
    const int rightX=Right-width(font,progress)/2;
    const int budget=(rightX-40-Left)*2-width(font,separator);
    const string title=fit(font,volume.book.title,std::max(budget/3,budget-width(font,heading)));
    const string label=title+separator+fit(font,heading,budget-width(font,title));
    out.push_back({Left,1800,2,label,rightX-40,0,appearance!=0});
    out.push_back({rightX,1800,2,progress,Right,0,appearance!=0});
    return true;
}
bool Reader::rows(vector<Row>& out,bool fixedCursor) const {
    out.clear();
    auto row=[&](int y,const string& text,int scale=1){out.push_back({Left,y,scale,text,Right,0,appearance!=0 || screen==Screen::Shelf});};
    if (screen==Screen::Opening) {
        row(206,"正在打开…");
        row(400,shelf[selected].title);
        return true;
    }
    if (screen==Screen::Reading) return readingRows(page,out);
    if (screen==Screen::Notice) { row(206,message); row(1800,"中键返回书架",2); return true; }
    const bool books=screen==Screen::Shelf, menu=screen==Screen::Menu || screen==Screen::JumpMenu;
    row(206,books?"书架":menu?"阅读菜单":"目录");
    if (books && shelf.empty()) row(420,"将 UTF-8 TXT 书籍放入 SD 卡的 books 文件夹",2);
    if ((screen==Screen::Contents || screen==Screen::ChapterDirectory) && volume.chapters.empty())
        row(625,"本书未识别到章节",2);
    size_t top=cursor/VisibleRows*VisibleRows;
    for (size_t i=top;i<std::min(choices(),top+VisibleRows);++i) {
        string label;
        const string prefix=i==cursor?"›  ":"    ";
        int scale=1;
        if (books) label=shelf[i].title;
        else if (menu) {
            static const char* options[]={"继续阅读","章节目录","返回上次阅读位置","返回书架"};
            if (fontMenu() && i==choices()-2) label=bodyKai?"正文换黑体":"正文换楷体";
            else if (i==choices()-1) label=options[3];
            else if (screen==Screen::JumpMenu) label=options[i];
            else if (i==2) label=options[3];
            else label=i==1 && returnOffset!=NoOffset ? options[2] : options[i];
        }
        else if (screen==Screen::ChapterDirectory) {
            if (i==0) label=group==100 ? "返回原页" : "返回上一级";
            else {
                const auto& entry=volume.directory[groups[i-1]];
                if (group==1) {
                    if (!volume.chapterName(entry.chapter,label)) return false;
                    label=headingText(label);
                } else if (entry.number==UINT32_MAX) label="其他章节";
                else {
                    uint32_t first=rangeStart(entry.number,group);
                    label="第 "+number(first)+"–"+number(std::min<uint64_t>(UINT32_MAX-1,uint64_t(first)+group-1))+" 章";
                }
            }
            const int indent=fixedCursor ? 4*font.glyph(' ').advance : width(font,prefix);
            scale=width(font,label)+indent>Right-Left ? 2 : 1;
            label=fit(font,label,scale*(Right-Left)-indent);
        }
        else if (!i) label="返回原页";
        else {
            size_t f=firstChapter+(i-1)*group, stop=std::min(lastChapter,f+group);
            if (group==1) { if (!volume.chapterName(f,label)) return false; }
            else label="目录 "+number(f+1)+" – "+number(stop);
        }
        row(400+(i-top)*115,prefix+label,scale);
        if (fixedCursor && i==cursor)
            out.back().afterCursor=2*font.glyph(' ').advance-font.glyph(0x203a).advance;
    }
    row(1800,"上 / 下选择    中键确认",2);
    return true;
}
static bool drawColumns(const Font& font,const vector<Row>& rows,uint8_t* frame,const ContinueWork& keepGoing,
                        const Font* alternateInk,int left,int right) {
    memset(frame+(1404-right)*936,0xff,(right-left)*936);
    vector<uint8_t> bits;
    for (const Row& row:rows) {
        const char* p=row.text.data(); const char* end=p+row.text.size();
        int advance=0;
        int afterFirst=row.afterCursor;
        while (p<end) {
            if (keepGoing && !keepGoing()) return false;
            uint32_t cp;
            if (!utf8(p,end,cp)) return false;
            const Glyph& base=font.glyph(cp);
            const Font* ink=row.alternateInk && alternateInk ? alternateInk : &font;
            const Glyph* glyph=ink==&font ? &base : &ink->glyph(cp);
            if (glyph->code!=cp) { ink=&font; glyph=&base; }
            const Glyph& g=*glyph;
            if (row.x+(advance+base.advance)/row.scale>row.right) break;
            if ((left || right!=1404) && (!g.width || !g.height ||
                row.x+(advance+g.left)/row.scale>=right ||
                row.x+(advance+g.left+g.width-1)/row.scale<left)) {
                advance+=base.advance+afterFirst;
                afterFirst=0;
                continue;
            }
            if (!ink->bitmap(g,bits)) return false;
            for (int y=0;y<g.height;y+=row.scale) for (int x=0;x<g.width;x+=row.scale) {
                if (!(bits[(g.width+7)/8*y+x/8] & (128>>(x%8)))) continue;
                int lx=row.x+(advance+g.left+x)/row.scale, ly=row.y+(y-g.top)/row.scale;
                if (lx<left || lx>=row.right || lx>=right || ly<0 || ly>=1872) continue;
                frame[(1403-lx)*936+ly/2] &= (ly&1) ? 0x0f : 0xf0;
            }
            advance+=base.advance+afterFirst;
            afterFirst=0;
        }
    }
    return true;
}
bool draw(const Font& font,const vector<Row>& rows,uint8_t* frame,const ContinueWork& keepGoing,const Font* alternateInk) {
    return drawColumns(font,rows,frame,keepGoing,alternateInk,0,1404);
}

// Find the columns occupied by this prefix using the same bearings, advances
// and alternate-face fallback as drawColumns. The label must start at the same x.
static int prefixColumns(const Font& font,const Font* alternate,const Row& row,const char* prefix,
                         int& left,int& right) {
    const char* p=prefix;
    const char* end=p+strlen(prefix);
    int advance=0, extra=row.afterCursor;
    while (p<end) {
        uint32_t cp;
        if (!utf8(p,end,cp)) return -1;
        const auto& base=font.glyph(cp);
        const auto& other=alternate && row.alternateInk ? alternate->glyph(cp) : base;
        const auto& g=other.code==cp ? other : base;
        if (row.x+(advance+base.advance)/row.scale>row.right) return -1;
        if (g.width && g.height) {
            left=std::min(left,row.x+(advance+g.left)/row.scale);
            right=std::max(right,1+row.x+(advance+g.left+g.width-1)/row.scale);
        }
        advance+=base.advance+extra;
        extra=0;
    }
    return advance;
}
bool Reader::drawCursor(const View& from,const uint8_t* source,uint8_t* target,CursorBand& band) const {
    band={};
    if (!source || !target || source==target || displayedRows.empty() || displayedAppearance!=appearance ||
        memcmp(&from,&displayedList,sizeof(from)) || from.screen!=uint32_t(screen) ||
        from.cursor==cursor || from.cursor/VisibleRows!=cursor/VisibleRows) return false;
    vector<Row> dest;
    if (!rows(dest) || dest.size()!=displayedRows.size()) return false;
    const Font* alternate=(appearance || screen==Screen::Shelf) ? kai.get() : nullptr;
    int left=1404,right=0;
    unsigned changes=0;
    for (size_t i=0;i<dest.size();++i) {
        const Row &a=displayedRows[i], &b=dest[i];
        if (a.x!=b.x || a.y!=b.y || a.scale!=b.scale || a.right!=b.right || a.alternateInk!=b.alternateInk) return false;
        if (a.text==b.text && a.afterCursor==b.afterCursor) continue;
        const char* oldPrefix=i==1+from.cursor%VisibleRows ? "›  " : "    ";
        const char* newPrefix=i==1+cursor%VisibleRows ? "›  " : "    ";
        const size_t oldLen=strlen(oldPrefix),newLen=strlen(newPrefix);
        if (!strcmp(oldPrefix,newPrefix)) return false;
        if (a.text.compare(0,oldLen,oldPrefix) || b.text.compare(0,newLen,newPrefix) ||
            a.text.compare(oldLen,string::npos,b.text,newLen,string::npos)) return false;
        const int advance=prefixColumns(font,alternate,a,oldPrefix,left,right);
        if (advance<0 || advance!=prefixColumns(font,alternate,b,newPrefix,left,right)) return false;
        ++changes;
    }
    left=std::max(0,left); right=std::min(1404,right);
    if (changes!=2 || left>=right) return false;
    memcpy(target,source,FrameBytes);
    if (!drawColumns(font,dest,target,{},alternate,left,right)) return false;
    displayedRows.swap(dest);
    displayedList=view();
    band.first=1404-right;
    band.end=1404-left;
    return true;
}
}
