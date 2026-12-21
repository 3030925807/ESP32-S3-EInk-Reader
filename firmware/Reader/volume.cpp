#include "library.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <limits>
#ifdef ESP_PLATFORM
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#else
#include <chrono>
#endif

namespace reader {
namespace {
constexpr uint32_t LayoutVersion = 2;
constexpr size_t MaxTitle = 320;
constexpr unsigned PageWidth = TXT_LAYOUT_32.screen_width - TXT_LAYOUT_32.margin_left - TXT_LAYOUT_32.margin_right;
uint32_t nowMs() {
#ifdef ESP_PLATFORM
    return uint32_t(esp_timer_get_time()/1000);
#else
    using namespace std::chrono;
    return uint32_t(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
#endif
}
void yieldWhileIndexing() {
#ifdef ESP_PLATFORM
    static int64_t next=0;
    int64_t now=esp_timer_get_time();
    if (now>=next) { vTaskDelay(1); next=now+100000; }
#endif
}

// Bounded source cursor. UTF-8, CRLF and long unbroken lines can cross any SD block.
class Cursor {
    FILE* file;
    uint32_t left;
    std::array<char,4096> buf;
    unsigned pos=0, used=0;
public:
    uint32_t offset;
    bool ok;
    Cursor(FILE* f, uint32_t first, uint32_t end)
        : file(f),left(end-first),offset(first),ok(fseek(f,first,SEEK_SET)==0) {}
    int byte() {
        if (!ok || !left) return -1;
        if (pos==used) {
            yieldWhileIndexing();
            unsigned want=std::min<uint32_t>(left,buf.size());
            used=fread(buf.data(),1,want,file);
            if (used!=want) { ok=false; return -1; }
            pos=0;
        }
        --left; ++offset;
        return static_cast<uint8_t>(buf[pos++]);
    }
};
struct Token { uint32_t cp,start; char raw[4]; unsigned n; };
bool next(Cursor& r, Token& t) {
    t.start=r.offset;
    int first=r.byte();
    if (first<0) return false;
    t.raw[0]=char(first);
    t.n=first<128 ? 1 : first<224 ? 2 : first<240 ? 3 : 4;
    for (unsigned i=1;i<t.n;++i) {
        int b=r.byte();
        if (b<0) { r.ok=false; return false; }
        t.raw[i]=char(b);
    }
    const char* p=t.raw;
    if (!utf8(p,t.raw+t.n,t.cp)) { r.ok=false; return false; }
    return true;
}
bool word(uint32_t c) {
    return c<128 && (std::isalnum(int(c)) || c=='_' || c=='-' || c=='\'' || c=='.');
}
// The same layout pass builds offsets on import and rebuilds a single displayed page.
bool layout(FILE* file, uint32_t start, uint32_t end, const Font& font,
            vector<uint32_t>* pages, vector<string>* output) {
    if (start>=end) return false;
    Cursor input(file,start,end);
    Token t;
    unsigned width=0, rows=0;
    string line;
    bool occupied=false, current=next(input,t);
    auto emit = [&]() {
        if (output) { output->push_back(line); line.clear(); }
        width=0; occupied=false; ++rows;
    };
    auto beginRow = [&](uint32_t at) {
        if (rows==Lines) { if (pages) pages->push_back(at); rows=0; }
    };
    while (current) {
        if (t.start==0 && t.cp==0xfeff) { current=next(input,t); continue; }
        if (t.cp=='\r' || t.cp=='\n') {
            beginRow(t.start);
            bool cr=t.cp=='\r';
            emit();
            current=next(input,t);
            if (cr && current && t.cp=='\n') current=next(input,t);
            continue;
        }
        Token run[64];
        const bool ascii=word(t.cp);
        size_t n=0;
        unsigned groupWidth=0;
        do {
            run[n++]=t;
            groupWidth+=font.glyph(t.cp).advance;
            current=next(input,t);
        } while (ascii && current && n<64 && word(t.cp));
        if (occupied && width+groupWidth>PageWidth) emit();
        for (size_t i=0;i<n;++i) {
            unsigned advance=font.glyph(run[i].cp).advance;
            if (occupied && width+advance>PageWidth) emit();
            beginRow(run[i].start);
            if (output) line.append(run[i].raw,run[i].n);
            width+=advance; occupied=true;
        }
    }
    if (occupied || (!rows && output && output->empty())) emit();
    return input.ok && (!output || output->size()<=Lines);
}
bool isHeading(const string& raw) {
    const char* p=raw.data();
    const char* end=p+raw.size();
    uint32_t c=0;
    while (utf8(p,end,c) && (c==0xfeff || c==' ' || c=='\t' || c==0x3000)) {}
    if (c!=0x7b2c) {
        size_t pos=raw.find_first_not_of(" \t");
        if (pos==string::npos) return false;
        while (raw.compare(pos,3,"　")==0 || raw.compare(pos,3,"\xef\xbb\xbf")==0) pos+=3;
        for (const char* title:{"序章","楔子","尾声","后记","番外"}) {
            size_t n=strlen(title);
            if (!raw.compare(pos,n,title) && (raw.size()==pos+n ||
                std::strchr(" \t:",raw[pos+n]) || raw.compare(pos+n,3,"：")==0 ||
                raw.compare(pos+n,3,"　")==0)) return true;
        }
        return false;
    }
    unsigned digits=0;
    while (utf8(p,end,c)) {
        if (c==0x7ae0 || c==0x56de || c==0x8282 || c==0x5377) {
            // “第一回合” in prose is a round, not a chapter heading.
            return digits!=0 && !(c==0x56de && end-p>=3 && !memcmp(p,"合",3));
        }
        static const string numerals="零〇一二三四五六七八九十百千万两壹贰叁肆伍陆柒捌玖拾佰仟";
        if (c==' ' || c==0x3000) continue;
        if (!(c>='0' && c<='9') && !(c>=0xff10 && c<=0xff19)) {
            const char* q=numerals.data(); const char* limit=q+numerals.size();
            uint32_t numeral=0;
            while (utf8(q,limit,numeral) && numeral!=c) {}
            if (numeral!=c) return false;
        }
        if (++digits>18) return false;
    }
    return false;
}
bool findChapters(FILE* file, uint32_t size, vector<Chapter>& chapters) {
    Cursor r(file,0,size);
    string prefix;
    uint32_t start=0;
    bool previousCR=false, afterPlainHeading=false;
    auto finish = [&](uint32_t end) {
        bool indented=prefix.find_first_of(" \t")==0 || !prefix.compare(0,3,"　");
        if (end-start<=MaxTitle && isHeading(prefix)) {
            if (!(indented && afterPlainHeading)) chapters.push_back({start,end});
            afterPlainHeading=!indented;
        } else if (end>start && prefix.find_first_not_of(" \t")!=string::npos) {
            afterPlainHeading=false;
        }
        prefix.clear();
    };
    for (int b=r.byte(); b>=0; b=r.byte()) {
        if (previousCR && b=='\n') { start=r.offset; previousCR=false; continue; }
        previousCR=b=='\r';
        if (previousCR || b=='\n') { finish(r.offset-1); start=r.offset; }
        else if (prefix.size()<MaxTitle) prefix.push_back(char(b));
    }
    finish(size);
    return r.ok;
}
string hexId(uint32_t n) { char s[10]; snprintf(s,sizeof(s),"%08lx",(unsigned long)n); return s; }
uint32_t layoutKey(const Font& font) {
    const uint32_t params[]={LayoutVersion,font.signature,PageWidth,Lines,TXT_LAYOUT_32.line_height};
    return crc32(params,sizeof(params));
}
}

string computerTocPath(const string& storage,uint32_t identity,const string& name) {
    return storage+"/"+hexId(identity)+"-"+hexId(crc32(name.data(),name.size()))+".pc.toc";
}
bool preparedFooter(FILE* f,PreparedFooter& p,uint32_t* tocStart,uint32_t* tocBytes) {
    static_assert(sizeof(p)==24,"RB01 footer");
    if (fseek(f,0,SEEK_END)) return false;
    long length=ftell(f);
    if (length<long(sizeof(p)) || fseek(f,-16,SEEK_END)) return false;
    uint32_t tail[4];
    if (fread(tail,sizeof(tail),1,f)!=1) return false;
    // RB02 appends a TOC1 table and a checked descriptor to a complete, unchanged RB01 file.
    bool extended=!memcmp(tail,"RB02",4) && tail[1]>=sizeof(p) && tail[2]>=16 &&
        uint64_t(tail[1])+tail[2]+16==uint64_t(length) && tail[3]==crc32(tail,12);
    if (extended) length=tail[1];
    if (tocStart) *tocStart=extended?tail[1]:0;
    if (tocBytes) *tocBytes=extended?tail[2]:0;
    if (fseek(f,length-long(sizeof(p)),SEEK_SET) || fread(&p,sizeof(p),1,f)!=1) return false;
    const uint64_t count=(uint64_t(p.textSize)+BookBlock-1)/BookBlock;
    return !memcmp(&p.magic,"RB01",4) && p.textSize && p.indexBytes>=32 &&
        uint64_t(p.textSize)+p.indexBytes+count*4+sizeof(p)==uint64_t(length) &&
        p.checksum==crc32(&p,sizeof(p)-4);
}

bool Volume::readPrepared(FILE* f,PreparedFooter& p) {
    if (!preparedFooter(f,p,&tocStart,&tocBytes)) return false;
    size=p.textSize; identity=p.identity;
    blocks.resize((size+BookBlock-1)/BookBlock);
    return !fseek(f,size+p.indexBytes,SEEK_SET) && fread(blocks.data(),4,blocks.size(),f)==blocks.size() &&
           crc32(blocks.data(),4*blocks.size())==p.blocksCrc && !fseek(f,size,SEEK_SET);
}
bool Volume::checkPrepared(FILE* f,const Font& font) {
    PreparedFooter p;
    return readPrepared(f,p) && loadIndex(f,layoutKey(font),p.indexBytes);
}
bool Volume::open(const Book& entry, const string& storage, const Font& font,bool isolatedIndex) {
    times=OpenTimes();
    uint32_t start=nowMs();
    starts.clear(); chapters.clear(); blocks.clear(); directory.clear(); cached=false; embedded=false; book=entry;
    tocStart=tocBytes=0; directorySource="empty";
    FILE* f=openFile(book.source(),"rb");
    if (!f) return false;
    long length=fseek(f,0,SEEK_END) ? -1 : ftell(f);
    if (length<=0 || uint64_t(length)>0x7fffffffu || fseek(f,0,SEEK_SET)) { fclose(f); return false; }
    size=uint32_t(length);
    const string name=entry.path.substr(entry.path.find_last_of("/\\")+1);
    // Progress is bound to original text; pagination additionally depends on the font and layout.
    uint32_t key=layoutKey(font);
    PreparedFooter footer;
    if (book.prepared) {
        if (!readPrepared(f,footer)) { fclose(f); return false; }
    } else {
        vector<char> chunk(16384);
        identity=0;
        for (uint32_t left=size;left;) {
            yieldWhileIndexing();
            size_t n=std::min<size_t>(left,chunk.size());
            if (fread(chunk.data(),1,n,f)!=n) { fclose(f); return false; }
            identity=crc32(chunk.data(),n,identity); left-=n;
        }
    }
    base=storage+"/"+hexId(identity)+"-"+hexId(crc32(name.data(),name.size()));
    string index=base+"-"+hexId(key)+".idx";
    times.identityMs=nowMs()-start;
    // The opt-in cold benchmark exercises the normal index miss on a separate SD file.
    // Never overwrite a stale probe or the reader's regular index.
    if (isolatedIndex) {
        index+=".probe";
        errno=0;
        FILE* prior=openFile(index,"rb");
        if (prior || errno!=ENOENT) { if (prior) fclose(prior); fclose(f); return false; }
    }
    start=nowMs();
    if (book.prepared && !isolatedIndex && !fseek(f,size,SEEK_SET))
        embedded=loadIndex(f,key,footer.indexBytes);
    cached=embedded || loadIndex(index,key);
    times.indexMs=nowMs()-start;
    bool ok=cached;
    if (!cached) {
        chapters.clear(); starts.clear();
        ok=verifyRange(f,0,size) && scan(f,font);
        if (ok) {
            start=nowMs();
            ok=writeIndex(index,key);
            times.writeMs=nowMs()-start;
            if (isolatedIndex && ok) ok=std::remove(index.c_str())==0;
        }
    }
    fclose(f);
    return ok;
}
bool Volume::scan(FILE* f,const Font& font) {
    uint32_t start=nowMs();
    if (!findChapters(f,size,chapters)) return false;
    times.chaptersMs=nowMs()-start;
    start=nowMs();
    uint32_t first=0;
    auto section=[&](uint32_t end) {
        if (first==end) return true;
        starts.push_back(first);
        bool ok=layout(f,first,end,font,&starts,nullptr);
        first=end;
        return ok;
    };
    for (const Chapter& ch:chapters) if (!section(ch.start)) return false;
    bool ok=section(size) && !starts.empty();
    times.pagesMs=nowMs()-start;
    return ok;
}
bool Volume::loadIndex(const string& path,uint32_t key) {
    FILE* f=openFile(path,"rb");
    if (!f) return false;
    long length=fseek(f,0,SEEK_END) ? -1 : ftell(f);
    bool ok=length>=32 && !fseek(f,0,SEEK_SET) && loadIndex(f,key,uint32_t(length));
    fclose(f);
    return ok;
}
bool Volume::loadIndex(FILE* f,uint32_t key,uint32_t length) {
    uint32_t h[8]={};
    bool ok=fread(h,sizeof(h),1,f)==1 && !memcmp(h,"RI01",4) && h[1]==identity &&
        h[2]==size && h[3]==key && h[4]>0 && h[4]<=size && h[5]<=h[4] && h[7]==crc32(h,7*4);
    uint64_t bytes=sizeof(h)+uint64_t(h[4])*4+uint64_t(h[5])*8;
    ok=ok && bytes==length;
    if (ok) {
        starts.resize(h[4]); chapters.resize(h[5]);
        ok=fread(starts.data(),4,h[4],f)==h[4] && (!h[5] || fread(chapters.data(),8,h[5],f)==h[5]);
        uint32_t sum=crc32(starts.data(),starts.size()*4);
        ok=ok && crc32(chapters.data(),chapters.size()*8,sum)==h[6] && starts.front()==0 && starts.back()<size;
        for (size_t i=1;ok && i<starts.size();++i) ok=starts[i-1]<starts[i];
        for (size_t i=0;ok && i<chapters.size();++i) {
            const Chapter& c=chapters[i];
            ok=c.start<c.titleEnd && c.titleEnd<=size && c.titleEnd-c.start<=MaxTitle &&
               (!i || chapters[i-1].start<c.start) && starts[pageAt(c.start)]==c.start;
        }
    }
    return ok;
}
bool Volume::writeIndex(const string& path,uint32_t key) const {
    FILE* f=openFile(path,"wb");
    if (!f) return false;
    uint32_t h[]={0,identity,size,key,uint32_t(starts.size()),uint32_t(chapters.size()),0,0};
    memcpy(h,"RI01",4);
    h[6]=crc32(chapters.data(),chapters.size()*8,crc32(starts.data(),starts.size()*4));
    h[7]=crc32(h,7*4);
    bool ok=fwrite(h,sizeof(h),1,f)==1 && fwrite(starts.data(),4,h[4],f)==h[4] &&
            (!h[5] || fwrite(chapters.data(),8,h[5],f)==h[5]);
    return finishFile(f) && ok;
}
size_t Volume::pageAt(uint32_t offset) const {
    return std::upper_bound(starts.begin(),starts.end(),offset)-starts.begin()-1;
}
size_t Volume::nextChapter(size_t page) const {
    return std::upper_bound(chapters.begin(),chapters.end(),starts[page],
        [](uint32_t offset,const Chapter& ch){return offset<ch.start;})-chapters.begin();
}
bool Volume::verifyRange(FILE* f,uint32_t first,uint32_t end) const {
    if (!book.prepared) return true;
    if (first>=end || end>size) return false;
    const uint32_t from=first/BookBlock, to=(end-1)/BookBlock;
    if (to>=blocks.size() || fseek(f,from*BookBlock,SEEK_SET)) return false;
    vector<uint8_t> buf(BookBlock);
    for (uint32_t i=from;i<=to;++i) {
        yieldWhileIndexing();
        size_t n=std::min<uint32_t>(BookBlock,size-i*BookBlock);
        if (fread(buf.data(),1,n,f)!=n || crc32(buf.data(),n)!=blocks[i]) return false;
    }
    return true;
}
bool Volume::pageIntact(size_t page) const {
    if (page>=starts.size()) return false;
    if (!book.prepared) return true;
    FILE* f=openFile(book.source(),"rb");
    if (!f) return false;
    bool ok=verifyRange(f,starts[page],page+1<starts.size()?starts[page+1]:size);
    fclose(f); return ok;
}
bool Volume::lines(size_t page,const Font& font,vector<string>& output) const {
    if (page>=starts.size()) return false;
    FILE* f=openFile(book.source(),"rb"); if (!f) return false;
    output.clear();
    uint32_t end=page+1<starts.size()?starts[page+1]:size;
    bool ok=verifyRange(f,starts[page],end) && layout(f,starts[page],end,font,nullptr,&output);
    fclose(f); return ok;
}
bool Volume::chapterName(size_t i,string& name) const {
    if (i>=chapters.size()) return false;
    auto ch=chapters[i];
    FILE* f=openFile(book.source(),"rb"); if (!f) return false;
    name.resize(ch.titleEnd-ch.start);
    bool ok=verifyRange(f,ch.start,ch.titleEnd) && !fseek(f,ch.start,SEEK_SET) && fread(&name[0],1,name.size(),f)==name.size();
    fclose(f); return ok;
}

namespace {
// Non-numeric headings have their own group, after all numbered chapters.
uint32_t headingNumber(const string& name) {
    const char* p=name.data(); const char* end=p+name.size();
    uint32_t cp=0;
    while (utf8(p,end,cp) && (cp==0xfeff || cp==0x3000 || cp==' ' || cp=='\t')) {}
    if (cp!=U'第') return UINT32_MAX;
    uint64_t total=0,section=0,digit=0;
    while (utf8(p,end,cp)) {
        if (cp==U'章' || cp==U'回' || cp==U'卷' || cp==U'节') {
            uint64_t result=total+section+digit;
            return result>0 && result<UINT32_MAX ? uint32_t(result) : UINT32_MAX;
        }
        if (cp==0x3000 || cp==' ' || cp=='\t') continue;
        static const char32_t simple[]=U"零一二三四五六七八九", formal[]=U"零壹贰叁肆伍陆柒捌玖";
        if (cp==U'〇') cp=U'零';
        if (cp==U'两') cp=U'二';
        if (cp>=0xff10 && cp<=0xff19) cp=cp-0xff10+'0';
        if (cp>='0' && cp<='9') digit=digit*10+cp-'0';
        else if (cp==U'十' || cp==U'拾') { section+=10*(digit?digit:1); digit=0; }
        else if (cp==U'百' || cp==U'佰') { section+=100*(digit?digit:1); digit=0; }
        else if (cp==U'千' || cp==U'仟') { section+=1000*(digit?digit:1); digit=0; }
        else if (cp==U'万') { total+=(section+digit ? section+digit : 1)*10000; section=digit=0; }
        else {
            unsigned i=0;
            while (i<10 && simple[i]!=cp && formal[i]!=cp) ++i;
            if (i==10) return UINT32_MAX;
            digit=digit*10+i;
        }
        if (total+section+digit>=UINT32_MAX) return UINT32_MAX;
    }
    return UINT32_MAX;
}
}

bool Volume::readNumbers(FILE* f,vector<uint32_t>& numbers) const {
    uint32_t h[4];
    const size_t bytes=numbers.size()*sizeof(uint32_t);
    return fread(h,sizeof(h),1,f)==1 && h[0]==0x31434f54 && h[1]==identity &&
        h[2]==crc32(chapters.data(),chapters.size()*sizeof(Chapter)) &&
        (!bytes || fread(numbers.data(),1,bytes,f)==bytes) && h[3]==crc32(numbers.data(),bytes);
}
bool Volume::checkNumberFile(FILE* f) const {
    vector<uint32_t> numbers(chapters.size());
    return !fseek(f,0,SEEK_SET) && readNumbers(f,numbers) && fgetc(f)==EOF && !ferror(f);
}
bool Volume::loadDirectory() {
    if (directory.size()==chapters.size()) return true;
    vector<uint32_t> numbers(chapters.size());
    const size_t bytes=numbers.size()*sizeof(uint32_t);
    const uint32_t titles=crc32(chapters.data(),chapters.size()*sizeof(Chapter));
    const string path=base+".toc";
    auto fromFile=[&](const string& file) {
        FILE* f=openFile(file,"rb");
        if (!f) return false;
        bool ok=readNumbers(f,numbers) && fgetc(f)==EOF && !ferror(f);
        fclose(f);
        return ok;
    };
    bool cachedNumbers=false;
    if (tocStart && tocBytes==16+bytes) {
        FILE* f=openFile(book.source(),"rb");
        if (f) {
            cachedNumbers=!fseek(f,tocStart,SEEK_SET) && readNumbers(f,numbers);
            fclose(f);
        }
        if (cachedNumbers) directorySource="embedded";
    }
    if (!cachedNumbers && fromFile(base+".pc.toc")) { cachedNumbers=true; directorySource="computer"; }
    if (!cachedNumbers && fromFile(path)) { cachedNumbers=true; directorySource="card-cache"; }
    if (!cachedNumbers) {
        directorySource="headings";
        FILE* f=openFile(book.source(),"rb");
        if (!f) return false;
        string raw;
        for (size_t i=0;i<chapters.size();++i) {
            const Chapter& ch=chapters[i];
            raw.resize(ch.titleEnd-ch.start);
            if (!verifyRange(f,ch.start,ch.titleEnd) || fseek(f,ch.start,SEEK_SET) ||
                fread(&raw[0],1,raw.size(),f)!=raw.size()) { fclose(f); return false; }
            numbers[i]=headingNumber(raw);
        }
        fclose(f);
        f=openFile(path,"wb");
        if (f) {
            uint32_t fields[]={0x31434f54,identity,titles,crc32(numbers.data(),bytes)};
            if (fwrite(fields,sizeof(fields),1,f)==1) fwrite(numbers.data(),1,bytes,f);
            finishFile(f); // Optional cache. A partial file is rebuilt on the next load.
        }
    }
    directory.reserve(numbers.size());
    for (size_t i=0;i<numbers.size();++i) directory.push_back({numbers[i],uint32_t(i)});
    std::sort(directory.begin(),directory.end(),[](const DirectoryEntry& a,const DirectoryEntry& b) {
        return a.number!=b.number ? a.number<b.number : a.chapter<b.chapter;
    });
    return true;
}

namespace {
struct Position { uint32_t magic,book,size,sequence,offset,origin,sum; };
constexpr uint32_t KaiPosition=0x4b534f50; // POSK uses the POS2 fields and records the Kai face.
bool position(const string& path, uint32_t id, uint32_t bytes, Position& p, bool& exists) {
    errno=0;
    FILE* f=openFile(path,"rb");
    exists=f!=nullptr || errno!=ENOENT;
    if (!f) return false;
    size_t n=fread(&p,1,sizeof(p),f);
    bool ok=fgetc(f)==EOF && !ferror(f);
    if (n==24 && p.magic==0x31534f50) {
        ok=ok && p.origin==crc32(&p,20); // POS1 has the CRC in the sixth word.
        p.origin=NoOffset;
    } else {
        ok=ok && n==sizeof(p) && (p.magic==0x32534f50 || p.magic==KaiPosition) && p.sum==crc32(&p,sizeof(p)-4) &&
            (p.origin==NoOffset || p.origin<bytes);
    }
    ok=ok && p.book==id && p.size==bytes && p.offset<bytes && p.sequence;
    fclose(f); return ok;
}
int newest(const string& base,uint32_t id,uint32_t bytes,Position (&p)[2]) {
    bool a,b;
    bool x=position(base+".p0",id,bytes,p[0],a), y=position(base+".p1",id,bytes,p[1],b);
    // A torn first record in slot 0 has the implicit first page as its predecessor.
    if (!x && !y) return b ? -2 : -1;
    return x && (!y || p[0].sequence>p[1].sequence) ? 0 : 1;
}
}
bool Volume::resume(size_t& page,uint32_t& returnOffset,bool* kai) const {
    Position p[2]={}; int slot=newest(base,identity,size,p);
    if (slot==-2) return false;
    page=slot<0 ? 0 : pageAt(p[slot].offset);
    returnOffset=slot<0 ? NoOffset : p[slot].origin;
    if (kai) *kai=slot>=0 && p[slot].magic==KaiPosition;
    return true;
}
bool Volume::remember(size_t page,uint32_t returnOffset,bool kai) const {
    if (page>=starts.size() || (returnOffset!=NoOffset && returnOffset>=size)) return false;
    Position p[2]={}; int slot=newest(base,identity,size,p);
    if (slot==-2) return false;
    if (slot>=0 && p[slot].offset==starts[page] && p[slot].origin==returnOffset &&
        (p[slot].magic==KaiPosition)==kai) return true;
    uint32_t seq=slot>=0?p[slot].sequence:0;
    if (seq==UINT32_MAX) return false;
    // First page is also the default if first boot loses power before any write.
    if (slot<0 && page==0 && returnOffset==NoOffset && !kai) return true;
    Position record={kai?KaiPosition:0x32534f50u,identity,size,seq+1,starts[page],returnOffset,0};
    size_t length=sizeof(record);
    if (returnOffset==NoOffset && !kai) {
        // Keep ordinary resume records readable by the preceding firmware.
        record.magic=0x31534f50;
        record.origin=crc32(&record,20);
        length=24;
    } else record.sum=crc32(&record,sizeof(record)-4);
    string path=base+(slot==0?".p1":".p0");
    FILE* f=openFile(path,"wb"); if (!f) return false;
    bool ok=fwrite(&record,1,length,f)==length;
    bool exists=false; Position check;
    return finishFile(f) && ok && position(path,identity,size,check,exists) &&
           check.sequence==record.sequence && check.offset==record.offset && check.origin==returnOffset &&
           check.magic==record.magic;
}
string percent(size_t page,size_t total) {
    if (!total || page>=total) return {};
    unsigned n=uint64_t(page+1)*10000/total;
    if (n==0) return "<0.01%";
    char s[16];
    if (n%100==0) snprintf(s,sizeof(s),"%u%%",n/100);
    else snprintf(s,sizeof(s),"%u.%02u%%",n/100,n%100);
    return s;
}
}
