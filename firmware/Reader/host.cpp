// Exercise the exact reader navigation/rendering path with a local SD directory.
#include "navigation.h"
#include <iostream>
#include <sstream>

int main(int argc,char** argv) {
    using namespace reader;
    if (argc==2 && (string(argv[1])=="--index" || string(argv[1])=="--toc")) {
        string source,fontPath,storage;
        for (string* path:{&source,&fontPath,&storage}) {
            if (!std::getline(std::cin,*path)) return 2;
            if (!path->empty() && path->back()=='\r') path->pop_back();
        }
        Font font;
        Volume book;
        if (!font.open(fontPath) || !book.open({source,"",string(argv[1])=="--toc"},storage,font) ||
            !book.loadDirectory()) return 1;
        return 0;
    }
    if (argc!=2) { std::cerr<<"usage: reader_host CARD_DIRECTORY\n"; return 2; }
    Reader ui;
    ui.appearance=std::getenv("READER_LEGACY_FRAMES") ? 0 : 1;
    if (!ui.start(argv[1])) { std::cerr<<"cannot read books/ or reader/font.bin\n"; return 1; }
    vector<Row> rows;
    vector<uint8_t> frame(FrameBytes);
    string openingDump;
    auto show=[&]() {
        if (!ui.rows(rows) || !ui.drawCurrent(frame.data())) return false;
        static const char* names[]={"shelf","reading","menu","contents","notice","opening","contents","menu"};
        std::cout<<"@ "<<names[int(ui.screen)]<<" "<<ui.page+1<<" "<<ui.volume.starts.size()
                 <<" "<<ui.volume.chapters.size()<<" "<<int(ui.volume.cached)<<"\n";
        for (const Row& r:rows) std::cout<<r.text<<"\n";
        if (ui.screen==Screen::Opening && !openingDump.empty()) {
            FILE* f=openFile(openingDump,"wb");
            if (!f) return false;
            bool ok=fwrite(frame.data(),1,FrameBytes,f)==FrameBytes;
            openingDump.clear();
            return fclose(f)==0 && ok;
        }
        return true;
    };
    if (!show()) return 1;
    bool acknowledge=true;
    string line;
    while (std::getline(std::cin,line)) {
        if (!line.empty() && line.back()=='\r') line.pop_back();
        if (line=="quit") break;
        if (line=="index-source") {
            std::cout<<(ui.volume.embedded?"embedded":"local")<<"\n";
            continue;
        }
        if (line=="directory-source") { std::cout<<ui.volume.directorySource<<"\n"; continue; }
        if (line.compare(0,13,"dump-opening ")==0) { openingDump=line.substr(13); continue; }
        if (line=="unconfirmed") { acknowledge=false; continue; }
        if (line=="audit") {
            uint32_t checksum=0;
            vector<string> body;
            if (ui.screen!=Screen::Reading) return 2;
            for (size_t i=0;i<ui.volume.starts.size();++i) {
                if (!ui.volume.lines(i,ui.font,body) || body.size()>Lines) return 1;
                for (const string& text:body) checksum=crc32(text.data(),text.size(),checksum);
            }
            printf("AUDIT %08lX\n",(unsigned long)checksum);
            continue;
        }
        if (line.compare(0,5,"dump ")==0) {
            FILE* f=openFile(line.substr(5),"wb");
            if (!f) return 1;
            bool ok=fwrite(frame.data(),1,FrameBytes,f)==FrameBytes;
            if (fclose(f) || !ok) return 1;
            continue;
        }
        if (line!="up" && line!="down" && line!="select") return 2;
        Key key=line=="up"?Key::Up:line=="down"?Key::Down:Key::Select;
        if (ui.press(key)) {
            if (!show() || (acknowledge && !ui.presented())) return 1;
            if (ui.screen==Screen::Opening &&
                (!ui.finishOpening() || !show() || (acknowledge && !ui.presented()))) return 1;
        }
    }
    return 0;
}
