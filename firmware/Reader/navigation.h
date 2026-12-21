#pragma once
#include "library.h"
#include "refresh.h"
#include <functional>
#include <memory>

namespace reader {
enum class Screen { Shelf, Reading, Menu, Contents, Notice, Opening, ChapterDirectory, JumpMenu };
enum class Key { Up, Down, Select, Back };
struct Row { int x,y,scale; string text; int right; int afterCursor; bool alternateInk; };
struct View {
    uint32_t screen, selectedPath, book, offset, cursor, first, last, group;
};
// Half-open physical row interval. An empty interval selects full preparation.
struct CursorBand { int first=0, end=0; };
static_assert(sizeof(View)==8*sizeof(uint32_t),"Durable view layout");
uint32_t navigationFrameCrc(const uint8_t* frame,DisplayRequest request,const View& from,const View& to);
class Reader {
public:
    bool start(const string& card);
    bool press(Key key);   // true when the requested screen changed
    bool finishOpening(bool isolatedIndex=false);
    bool rows(vector<Row>& out,bool fixedCursor=true) const;
    DisplayRequest navigationRequest(const View& from,const View& to,
                                     const uint8_t* source,const uint8_t* target) const;
    bool drawCurrent(uint8_t* frame) const;
    bool drawCursor(const View& from,const uint8_t* source,uint8_t* target,CursorBand& band) const;
    // 0 reproduces pre-indicator frames, 1 is unknown, 2..6 encode 0..4 bars.
    unsigned appearance=0;
    void drawBattery(uint8_t* frame) const;
    const Font* bodyInk() const { return appearance ? (loadKai() ? kai.get() : nullptr) : (bodyKai ? kai.get() : nullptr); }
    uint32_t inkSignature() const { const Font* ink=bodyInk(); return ink ? ink->signature : font.signature; }
    bool readingRows(size_t targetPage,vector<Row>& out) const;
    bool restoreFrame(const View& saved,uint32_t expected,uint8_t* frame,
                      const std::function<bool()>& readCached={});
    bool presented();      // called only after the display backend confirms success
    View view() const;
    bool restore(const View& v,const string& notice={});
    const string& notice() const { return message; }
    bool suspendCard();
    bool resumeCard();
    void home() { screen=Screen::Shelf; cursor=selected; }
    Screen screen=Screen::Shelf;
    size_t selected=0, page=0;
    vector<Book> shelf;
    Volume volume;
    Font font;
private:
    mutable vector<Row> displayedRows;
    mutable View displayedList={};
    mutable unsigned displayedAppearance=0;
    string storage, message;
    bool kaiAvailable=false, bodyKai=false;
    mutable std::unique_ptr<Font> kai;
    bool loadKai() const;
    bool setKai(bool enable);
    bool fontMenu() const;
    size_t cursor=0, firstChapter=0, lastChapter=0, group=1;
    uint32_t returnOffset=NoOffset;
    vector<size_t> groups;
    bool fail(const char* reason);
    size_t choices() const;
    void contents(size_t first,size_t last,size_t target);
    void directory(size_t first,size_t last,size_t span,size_t focus);
    bool chooseDirectory();
    bool readAt(size_t target,uint32_t origin);
};
constexpr size_t FrameBytes=1872u*1404/2;
using ContinueWork = std::function<bool()>;
bool draw(const Font& font,const vector<Row>& rows,uint8_t* frame,const ContinueWork& keepGoing={},
          const Font* alternateInk=nullptr);
}
