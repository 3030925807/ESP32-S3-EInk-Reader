#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include "TxtLayoutMetrics.h"

namespace reader {

using std::string;
using std::vector;
struct Book {
    string path, title; // Logical TXT name also keys saved views and reading position.
    bool prepared;
    string source() const { return prepared ? path+".rbook" : path; }
};
struct Chapter { uint32_t start, titleEnd; };
struct DirectoryEntry { uint32_t number, chapter; };
constexpr uint32_t NoOffset=UINT32_MAX;
struct Glyph {
    uint32_t code, offset;
    uint8_t width, height;
    int8_t left, top;
    uint16_t advance, bitmapChecksum;
};
static_assert(sizeof(Glyph) == 16 && sizeof(Chapter) == 8, "SD format");
constexpr unsigned Lines = (TXT_LAYOUT_32.screen_height - TXT_LAYOUT_32.margin_top -
                            TXT_LAYOUT_32.margin_bottom) / TXT_LAYOUT_32.line_height;

FILE* openFile(const string& path, const char* mode);
bool discover(const string& directory, vector<Book>& books);
uint32_t crc32(const void* bytes, size_t count, uint32_t previous = 0);
bool finishFile(FILE* file);
// TXT bytes, RI01 index, one CRC32 per 4096 source bytes, then this little-endian footer.
struct PreparedFooter { uint32_t magic, textSize, identity, indexBytes, blocksCrc, checksum; };
constexpr unsigned BookBlock=4096;
bool preparedFooter(FILE* file, PreparedFooter& footer,uint32_t* tocStart=nullptr,uint32_t* tocBytes=nullptr);
string computerTocPath(const string& storage,uint32_t identity,const string& name);
bool utf8(const char*& p, const char* end, uint32_t& code);
struct Font {
    FILE* file = nullptr;
    vector<Glyph> glyphs;
    uint32_t signature = 0, dataStart = 0;
    bool compactIndex = false;
    ~Font();
    bool open(const string& path);
    bool openWithIndex(const string& path, const string& indexPath); // Empty selects the raw RF02 table.
    const Glyph& glyph(uint32_t code) const;
    bool bitmap(const Glyph& glyph, vector<uint8_t>& buffer) const;
private:
    Glyph replacement = {0,0,0,0,0,0,0,0};
};

class Volume {
public:
    Book book;
    uint32_t size = 0, identity = 0;
    vector<uint32_t> starts;
    vector<Chapter> chapters;
    vector<DirectoryEntry> directory;
    bool cached = false;
    bool embedded = false;
    const char* directorySource="empty";
    struct OpenTimes { uint32_t identityMs, indexMs, chaptersMs, pagesMs, writeMs; };
    OpenTimes times{0,0,0,0,0};
    bool open(const Book& entry, const string& storage, const Font& font, bool isolatedIndex=false);
    bool checkPrepared(FILE* f,const Font& font);
    bool lines(size_t page, const Font& font, vector<string>& output) const;
    bool pageIntact(size_t page) const;
    bool chapterName(size_t index, string& name) const;
    bool loadDirectory();
    bool checkNumberFile(FILE* f) const;
    size_t pageAt(uint32_t offset) const;
    size_t nextChapter(size_t page) const;
    bool resume(size_t& page,uint32_t& returnOffset,bool* kai=nullptr) const;
    bool remember(size_t page,uint32_t returnOffset,bool kai=false) const;
private:
    string base;
    vector<uint32_t> blocks;
    uint32_t tocStart=0,tocBytes=0;
    bool readNumbers(FILE* f,vector<uint32_t>& numbers) const;
    bool verifyRange(FILE* f,uint32_t first,uint32_t end) const;
    bool readPrepared(FILE* f,PreparedFooter& p);
    bool scan(FILE* file, const Font& font);
    bool loadIndex(const string& path, uint32_t layout);
    bool loadIndex(FILE* file, uint32_t layout, uint32_t bytes);
    bool writeIndex(const string& path, uint32_t layout) const;
};
string percent(size_t page, size_t total);
}
