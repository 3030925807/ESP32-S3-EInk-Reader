#include "library.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <memory>
#include <new>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace reader {
#ifdef _WIN32
static std::wstring wide(const string& s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.c_str(), -1, nullptr, 0);
    if (!n) return {};
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    w.resize(n-1);
    return w;
}
static string narrow(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (!n) return {};
    string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    s.resize(n-1);
    return s;
}
#endif
FILE* openFile(const string& path, const char* mode) {
#ifdef _WIN32
    return _wfopen(wide(path).c_str(), wide(mode).c_str());
#else
    return fopen(path.c_str(), mode);
#endif
}
bool finishFile(FILE* file) {
    bool ok = fflush(file) == 0;
#ifdef _WIN32
    ok = ok && _commit(_fileno(file)) == 0;
#else
    ok = ok && fsync(fileno(file)) == 0;
#endif
    return fclose(file) == 0 && ok;
}
static void addBook(const string& dir, const string& name, vector<Book>& entries) {
    if (name.size() < 5 || name.front() == '.') return;
    bool prepared=name.size()>6 && name.compare(name.size()-6,6,".rbook")==0;
    string logical=prepared ? name.substr(0,name.size()-6) : name;
    if (logical.size()<5) return;
    string ext = logical.substr(logical.size()-4);
    for (char& c : ext) if (c >= 'A' && c <= 'Z') c += 'a'-'A';
    if (ext != ".txt") return;
    string title = logical.substr(0, logical.size()-4);
    size_t author = title.find(" 作者：");
    if (author != string::npos && author > 0) title.resize(author);
    entries.push_back({dir + "/" + logical, title, prepared});
}
bool discover(const string& dir, vector<Book>& books) {
    vector<Book> entries;
#ifdef _WIN32
    WIN32_FIND_DATAW data;
    HANDLE h = FindFirstFileW(wide(dir+"/*").c_str(), &data);
    if (h == INVALID_HANDLE_VALUE) return false;
    do {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) addBook(dir, narrow(data.cFileName), entries);
    } while (FindNextFileW(h, &data));
    bool ok = GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(h);
#else
    DIR* d = opendir(dir.c_str());
    if (!d) return false;
    bool ok = true;
    for (;;) {
        errno = 0;
        dirent* entry = readdir(d);
        if (!entry) { ok = errno == 0; break; }
        if (entry->d_type == DT_REG) addBook(dir, entry->d_name, entries);
        else if (entry->d_type == DT_UNKNOWN) {
            struct stat s;
            if (!stat((dir+"/"+entry->d_name).c_str(), &s) && S_ISREG(s.st_mode))
                addBook(dir, entry->d_name, entries);
        }
    }
    closedir(d);
#endif
    if (!ok) return false;
    std::sort(entries.begin(), entries.end(), [](const Book& a, const Book& b) {
        if (a.path==b.path) return a.prepared<b.prepared;
        return a.title == b.title ? a.path < b.path : a.title < b.title;
    });
    // An explicitly copied TXT takes priority, even with identical size and timestamps.
    entries.erase(std::unique(entries.begin(),entries.end(),[](const Book& a,const Book& b) {
        return a.path==b.path;
    }),entries.end());
    books.swap(entries);
    return true;
}
uint32_t crc32(const void* bytes, size_t count, uint32_t previous) {
    static uint32_t table[256];
    if (!table[1]) for (unsigned i=0; i<256; ++i) {
        uint32_t v = i;
        for (unsigned bit=0; bit<8; ++bit) v = (v >> 1) ^ ((v&1) ? 0xedb88320u : 0);
        table[i] = v;
    }
    uint32_t v = ~previous;
    const uint8_t* data = static_cast<const uint8_t*>(bytes);
    while (count--) v = (v>>8) ^ table[(v ^ *data++) & 255];
    return ~v;
}
bool utf8(const char*& p, const char* end, uint32_t& cp) {
    if (p == end) return false;
    unsigned c = static_cast<uint8_t>(*p++);
    if (c < 128) { cp = c; return true; }
    unsigned n = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
    if (c < 0xc2 || c > 0xf4 || end-p < int(n)) return false;
    cp = c & (0x7f >> (n+1));
    for (unsigned i=0; i<n; ++i) {
        unsigned next = static_cast<uint8_t>(*p++);
        if ((next & 0xc0) != 0x80) return false;
        cp = (cp<<6) | (next&63);
    }
    return !(n==2 && cp<0x800) && !(n==3 && cp<0x10000) &&
           !(cp>=0xd800 && cp<=0xdfff) && cp<=0x10ffff;
}
Font::~Font() { if (file) fclose(file); }
// RFI1 stores codepoint runs, explicit offset exceptions, a six-byte metrics
// dictionary and one (metrics index, bitmap CRC16) pair per glyph, little endian.
static uint32_t read32(const uint8_t* bytes) {
    uint32_t value;
    memcpy(&value,bytes,sizeof(value));
    return value;
}
static bool unpackIndex(FILE* f,const uint32_t* font,Glyph* glyphs) {
    uint32_t h[7];
    if (fread(h,sizeof(h),1,f)!=1 || memcmp(h,"RFI1",4) || memcmp(h+1,font+1,12)) return false;
    const uint32_t count=h[1], runs=h[4], metrics=h[5], exceptions=h[6];
    if (!runs || runs>count || !metrics || metrics>count || metrics>65536 || exceptions>count) return false;
    const size_t size=8*(runs+exceptions)+6*metrics+4*count;
    if (sizeof(h)+size>512*1024 || fseek(f,0,SEEK_END) || ftell(f)!=long(sizeof(h)+size) ||
        fseek(f,sizeof(h),SEEK_SET)) return false;
    std::unique_ptr<uint8_t[]> data(new(std::nothrow) uint8_t[size]);
    if (!data || fread(data.get(),1,size,f)!=size) return false;
    const uint8_t* run=data.get();
    const uint8_t* exception=run+8*runs;
    const uint8_t* dictionary=exception+8*exceptions;
    const uint8_t* record=dictionary+6*metrics;
    uint32_t remaining=0, code=0, offset=0, ri=0, ei=0;
    for (uint32_t i=0;i<count;++i,record+=4) {
        if (!remaining) {
            if (ri==runs) return false;
            code=read32(run); remaining=read32(run+4); run+=8; ++ri;
            if (!remaining || remaining>count-i || uint64_t(code)+remaining>0x110000) return false;
        }
        if (ei<exceptions && read32(exception)==i) {
            offset=read32(exception+4); exception+=8; ++ei;
        }
        const unsigned metric=record[0] | (unsigned(record[1])<<8);
        if (metric>=metrics) return false;
        Glyph& g=glyphs[i];
        g.code=code++; g.offset=offset; --remaining;
        memcpy(&g.width,dictionary+metric*6,6);
        memcpy(&g.bitmapChecksum,record+2,2);
        const unsigned bytes=((g.width+7)/8)*g.height;
        if (offset>h[2] || bytes>h[2]-offset) return false;
        offset+=bytes;
    }
    return ri==runs && ei==exceptions && !remaining;
}
bool Font::open(const string& path) {
    const bool ok=openWithIndex(path,path+".rfi");
#ifdef ESP_PLATFORM
    if (ok) printf("[FONT INDEX] %s %s\n",path.c_str(),compactIndex?"RFI1":"RF02");
#endif
    return ok;
}
bool Font::openWithIndex(const string& path,const string& indexPath) {
    if (file) return false;
    file = openFile(path, "rb");
    uint32_t h[4];
    if (!file || fread(h, sizeof(h), 1, file)!=1 || memcmp(h,"RF02",4) ||
        !h[1] || h[1]>0x110000 || fseek(file,0,SEEK_END)) return false;
    dataStart = sizeof(h) + h[1]*sizeof(Glyph);
    if (ftell(file) != long(uint64_t(dataStart)+h[2]) || fseek(file,sizeof(h),SEEK_SET)) return false;
    glyphs.resize(h[1]);
    if (!indexPath.empty()) {
        FILE* index=openFile(indexPath,"rb");
        if (index) {
            compactIndex=unpackIndex(index,h,glyphs.data()) && crc32(glyphs.data(),h[1]*sizeof(Glyph))==h[3];
            fclose(index);
        }
    }
    if (!compactIndex && (fread(glyphs.data(),sizeof(Glyph),glyphs.size(),file)!=glyphs.size() ||
                          crc32(glyphs.data(),h[1]*sizeof(Glyph))!=h[3])) return false;
    signature = h[3];
    for (size_t i=0; i<glyphs.size(); ++i) {
        const Glyph& g=glyphs[i];
        if ((i && glyphs[i-1].code>=g.code) || uint64_t(g.offset)+(g.width+7)/8*g.height>h[2]) return false;
        if (g.code == 0x25a1) replacement = g;
    }
    return replacement.advance != 0;
}
const Glyph& Font::glyph(uint32_t cp) const {
    auto it=std::lower_bound(glyphs.begin(),glyphs.end(),cp,
                            [](const Glyph& g,uint32_t c){return g.code<c;});
    return it!=glyphs.end() && it->code==cp ? *it : replacement;
}
bool Font::bitmap(const Glyph& g, vector<uint8_t>& buffer) const {
    buffer.resize((g.width+7)/8*g.height);
    return buffer.empty() || (!fseek(file,dataStart+g.offset,SEEK_SET) &&
                              fread(buffer.data(),1,buffer.size(),file)==buffer.size() &&
                              uint16_t(crc32(buffer.data(),buffer.size()))==g.bitmapChecksum);
}
}
