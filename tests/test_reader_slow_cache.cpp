// Run on a temporary card containing the real font and two prepared books.
#include "read_ahead.h"
#include "slow_page_cache.h"
#include <cassert>
#include <cstring>
using namespace reader;
namespace cache=slow_page_cache;

int main(int argc,char** argv) {
    assert(argc==2);
    const string card=argv[1],file=card+"/reader/NEXTPG.C01";
    const auto idle=[](){ return true; };
    Reader ui;
    assert(ui.start(card) && ui.shelf.size()==2);
    vector<uint8_t> pixels(FrameBytes), actual(FrameBytes), original(FrameBytes);
    cache::Key prior={};
    for (unsigned book=0;book<2;++book) {
        ui.home();
        if (book) assert(ui.press(Key::Down));
        assert(ui.press(Key::Select) && ui.finishOpening());
        const View from=ui.view();
        assert(ui.drawCurrent(original.data()));
        NextPage next;
        next.sequence=410+book*8;
        next.sourceCrc=crc32(original.data(),FrameBytes);
        assert(next.renderNext(ui,pixels.data(),idle));
        next.ready=true;
        assert(chooseRefresh(DisplayRequest::Navigate,false,true,2)==Refresh::Q38);
        assert(chooseRefresh(DisplayRequest::Navigate,false,true,3)==Refresh::Slow);
        assert(ui.press(Key::Down));
        const View to=ui.view();
        const cache::Key key={next.sequence+1,1234+book,to.book,to.selectedPath,to.offset,
                              ui.font.signature,next.targetCrc};
        assert(next.matches(next.sequence,next.sourceCrc,from,to));
        assert(!next.matches(next.sequence,next.sourceCrc,to,from));
        if (book) assert(!cache::readPixels(file.c_str(),key,actual.data()));
        assert(!cache::store(file.c_str(),key,pixels.data(),[](){return false;}));
        unsigned blocks=0;
        assert(!cache::store(file.c_str(),key,pixels.data(),[&](){return ++blocks<4;}));
        auto read=[&](){return cache::readPixels(file.c_str(),key,actual.data());};
        assert(ui.restoreFrame(to,key.frame,actual.data(),read) && actual==pixels);
        assert(cache::store(file.c_str(),key,pixels.data(),idle));
        assert(!cache::readPixels(file.c_str(),prior,actual.data()));
        for (auto field : {&cache::Key::targetSequence,&cache::Key::sourceNonce,&cache::Key::book,
                           &cache::Key::path,&cache::Key::offset,&cache::Key::font,&cache::Key::frame}) {
            cache::Key wrong=key;
            wrong.*field^=1;
            assert(!cache::readPixels(file.c_str(),wrong,actual.data()));
        }
        bool readHit=false;
        assert(ui.restoreFrame(to,key.frame,actual.data(),[&](){return readHit=read();}));
        assert(readHit && actual==pixels);
        FILE* f=fopen(file.c_str(),"r+b");
        assert(f && !fseek(f,0,SEEK_END) && ftell(f)==long(cache::FileBytes));
        assert(!fseek(f,sizeof(cache::Header)+100,SEEK_SET));
        const int byte=fgetc(f);
        assert(byte!=EOF && !fseek(f,-1,SEEK_CUR) && fputc(byte^1,f)!=EOF && !fclose(f));
        assert(read() && actual!=pixels);
        assert(ui.restoreFrame(to,key.frame,actual.data(),read) && actual==pixels);
        f=fopen(file.c_str(),"ab");
        assert(f && fputc(0,f)!=EOF && !fclose(f) && !read());
        assert(cache::store(file.c_str(),key,pixels.data(),idle) && read() && actual==pixels);
        f=fopen(file.c_str(),"wb");
        assert(f && fwrite(cache::FileTag,1,sizeof(cache::FileTag),f)==sizeof(cache::FileTag) && !fclose(f));
        assert(!read() && ui.restoreFrame(to,key.frame,actual.data(),read) && actual==pixels);
        assert(cache::store(file.c_str(),key,pixels.data(),idle));
        // An upward turn or a menu uses the ordinary source, even when an SD slot exists.
        assert(ui.press(Key::Up) && ui.drawCurrent(actual.data()) && actual==original);
        assert(ui.press(Key::Select) && !next.renderNext(ui,actual.data(),idle));
        prior=key;
    }
    // Existing zero-length private slot left by fdopen failing on first creation.
    FILE* f=fopen(file.c_str(),"wb");
    assert(f && !fclose(f) && !cache::readPixels(file.c_str(),prior,actual.data()));
    assert(cache::store(file.c_str(),prior,pixels.data(),idle));
    assert(cache::readPixels(file.c_str(),prior,actual.data()) && actual==pixels);
    // A nonempty file without our full tag is kept, even if it is very short.
    f=fopen(file.c_str(),"wb");
    assert(f && fputs("user data",f)>=0 && !fclose(f));
    assert(!cache::store(file.c_str(),prior,pixels.data(),idle));
    char user[10]={};
    f=fopen(file.c_str(),"rb");
    assert(f && fread(user,1,9,f)==9 && !strcmp(user,"user data") && !fclose(f));
    puts("PASS: two books, full pixels, new and empty slot, early input, stale identity, corrupt/truncated/oversized cache, fallback, up/menu and foreign file");
}
