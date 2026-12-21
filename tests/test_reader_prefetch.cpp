// Run on a temporary card with the real font and a multi-page book.
#include "read_ahead.h"
#include <array>
#include <cassert>
#include <cstdio>

using namespace reader;

int main(int argc,char** argv) {
    assert(argc==2);
    Reader ui;
    assert(ui.start(argv[1]) && ui.press(Key::Select) && ui.finishOpening());
    vector<uint8_t> source(FrameBytes), target(FrameBytes), actual(FrameBytes);
    vector<uint8_t> delta(2*FrameBytes), oracleDelta(2*FrameBytes);
    std::array<bool,direct_b::kHeight> dirty{}, oracleDirty{};
    const auto go=[](){return true;};
    // Include chapter boundaries, page footers and multiple source images.
    for (unsigned i=0;i<5;++i) {
        const View from=ui.view();
        assert(ui.drawCurrent(source.data()));
        NextPage next;
        unsigned checks=0;
        assert(!next.renderNext(ui,target.data(),[&](){return ++checks<8;}));
        const View interrupted=ui.view();
        assert(!memcmp(&from,&interrupted,sizeof(from)));
        assert(next.renderNext(ui,target.data(),go));
        const View idle=ui.view();
        assert(!memcmp(&from,&idle,sizeof(from)));
        next.sequence=i+1;
        next.sourceCrc=crc32(source.data(),source.size());
        assert(ui.press(Key::Down) && ui.drawCurrent(actual.data()));
        assert(target==actual && next.targetCrc==crc32(actual.data(),actual.size()));
        checks=0;
        assert(!prepareTextDifference(source.data(),target.data(),delta.data(),dirty.data(),
                                      next.changed,[&](){return ++checks<4;}));
        assert(prepareTextDifference(source.data(),target.data(),delta.data(),dirty.data(),next.changed,go));
        auto original=direct_b::prepare(source.data(),actual.data(),oracleDelta.data(),oracleDirty.data());
        assert(original.valid && original.changed_pixels==next.changed && target==actual);
        assert(delta==oracleDelta && dirty==oracleDirty);
        next.ready=true;
        const View to=ui.view();
        assert(next.matches(i+1,next.sourceCrc,from,to));
        assert(!next.matches(i+2,next.sourceCrc,from,to) && !next.matches(i+1,next.sourceCrc^1,from,to));
        for (auto field : {&View::screen,&View::selectedPath,&View::book,&View::offset,&View::first}) {
            View different=to;
            different.*field^=1;
            assert(!next.matches(i+1,next.sourceCrc,from,different));
        }
        assert(ui.press(Key::Select) && !next.renderNext(ui,target.data(),go));
        assert(ui.press(Key::Select) && ui.drawCurrent(actual.data()) && actual==target);
    }
    ui.page=ui.volume.starts.size()-1;
    NextPage end;
    assert(!end.renderNext(ui,target.data(),go) && !ui.press(Key::Down));
    target[0]=0x77;
    assert(!prepareTextDifference(source.data(),target.data(),delta.data(),dirty.data(),end.changed,go));
    // No presented() calls: lookahead and unconfirmed navigation never save progress.
    puts("PASS: five full frames, differences and dirty rows; cancellation, menu, identity and EOF");
}
