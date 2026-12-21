#include "usb_books.h"
#include "library.h"
#include "driver/uart.h"
#include "esp32s3/rom/miniz.h"
#include "mbedtls/sha256.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

namespace {
using namespace reader;
constexpr uart_port_t Port=UART_NUM_0;
constexpr size_t Chunk=8192;
constexpr char Storage[]="/sdcard/reader";
constexpr char Books[]="/sdcard/books";
void reply(const string& line) {
    string msg="[BOOKS] "+line+"\n"; uart_write_bytes(Port,msg.data(),msg.size());
}
bool directory(const char* path) {
    struct stat st;
    if (!stat(path,&st)) return S_ISDIR(st.st_mode);
    return errno==ENOENT && mkdir(path,0777)==0;
}
int digit(char c) {
    if (c>='0' && c<='9') return c-'0';
    if (c>='a' && c<='f') return c-'a'+10;
    return -1;
}
bool title(const char* hex,string& name) {
    name.clear(); size_t n=strlen(hex);
    if (n%2 || n<10 || n>480) return false;
    for (size_t i=0;i<n;i+=2) {
        int a=digit(hex[i]), b=digit(hex[i+1]);
        if (a<0 || b<0) return false;
        char c=char(a*16+b);
        if (static_cast<uint8_t>(c)<32 || strchr("<>:/\\|?*\"",c)) return false;
        name.push_back(c);
    }
    const char* p=name.data(); const char* end=p+name.size();
    uint32_t cp;
    while (p<end) if (!utf8(p,end,cp)) return false;
    string ext=name.substr(name.size()-4);
    for (char& c:ext) if (c>='A' && c<='Z') c+='a'-'A';
    return name.front()!='.' && ext==".txt";
}
bool hash(FILE* f,string& hex,uint32_t& count,FILE* copy=nullptr,uint32_t limit=UINT32_MAX) {
    if (fseek(f,0,SEEK_SET)) return false;
    vector<uint8_t> buffer(16384);
    mbedtls_sha256_context ctx; mbedtls_sha256_init(&ctx);
    bool ok=mbedtls_sha256_starts_ret(&ctx,0)==0;
    count=0;
    while (ok && count<limit) {
        size_t want=std::min<size_t>(buffer.size(),limit-count);
        size_t n=fread(buffer.data(),1,want,f);
        ok=!ferror(f) && mbedtls_sha256_update_ret(&ctx,buffer.data(),n)==0 &&
           (!copy || fwrite(buffer.data(),1,n,copy)==n);
        count+=n;
        if (n<want) break;
        if ((count & 0x7ffff)==0) vTaskDelay(1);
    }
    uint8_t digest[32];
    ok=ok && mbedtls_sha256_finish_ret(&ctx,digest)==0;
    mbedtls_sha256_free(&ctx);
    if (!ok) return false;
    char h[65];
    for (unsigned i=0;i<32;++i) snprintf(h+i*2,3,"%02x",digest[i]);
    hex=h; return true;
}
bool receive(uint8_t* dest,size_t bytes) {
    while (bytes) {
        int n=uart_read_bytes(Port,dest,bytes,pdMS_TO_TICKS(3000));
        if (n<=0) return false;
        dest+=n; bytes-=n;
    }
    return true;
}
struct FileImport {
    FILE* file=nullptr;
    string path,part,digest,original,sourceDigest,tableBook,indexFont;
    uint32_t size=0,offset=0;
    bool repairTable=false;
    vector<uint8_t> packed=vector<uint8_t>(Chunk+128),raw=vector<uint8_t>(Chunk);
    std::unique_ptr<tinfl_decompressor> decoder{new tinfl_decompressor};
    ~FileImport() { close(); }
    void close() { if (file) { fclose(file); file=nullptr; } }
    bool verifyComplete(FILE* f,string& got,const string& actualPath) {
        uint32_t length,limit=UINT32_MAX;
        if (!original.empty()) {
            PreparedFooter p;
            uint32_t base;
            if (!preparedFooter(f,p,&base)) return false;
            if (base==size) limit=base; // Same RB01 payload inside an RB02 copied directly to SD.
        }
        if (!hash(f,got,length,nullptr,limit) || length!=size || got!=digest) return false;
        if (!indexFont.empty()) {
            Font font;
            return font.openWithIndex(indexFont,actualPath) && font.compactIndex;
        }
        if (path==string(Storage)+"/kai.bin") {
            Font ink;
            return ink.open(actualPath);
        }
        if (!tableBook.empty()) {
            FILE* source=openFile(tableBook,"rb");
            if (!source) return false;
            Font font; Volume volume;
            bool ok=font.open(string(Storage)+"/font.bin") && volume.checkPrepared(source,font) && volume.checkNumberFile(f);
            fclose(source);
            return ok;
        }
        if (original.empty()) return true;
        Font font;
        Volume volume;
        return font.open(string(Storage)+"/font.bin") && volume.checkPrepared(f,font);
    }
    bool archiveOriginal() {
        if (original.empty()) return true;
        FILE* src=openFile(original,"rb");
        if (!src) return errno==ENOENT;
        FILE* packedBook=openFile(path,"rb");
        PreparedFooter p{};
        bool ok=packedBook && preparedFooter(packedBook,p) && !fseek(src,0,SEEK_END) &&
            ftell(src)==long(p.textSize) && !fseek(src,0,SEEK_SET) && !fseek(packedBook,0,SEEK_SET);
        // Only an exact byte-for-byte match may be moved out of the legacy shelf.
        for (uint32_t left=p.textSize;ok && left;) {
            size_t n=std::min<size_t>(raw.size(),left);
            ok=fread(raw.data(),1,n,src)==n && fread(packed.data(),1,n,packedBook)==n &&
               !memcmp(raw.data(),packed.data(),n);
            left-=n;
            if (!(left/Chunk%64)) vTaskDelay(1);
        }
        fclose(src);
        if (packedBook) fclose(packedBook);
        const string backup=string(Storage)+"/"+digest+".original.txt";
        struct stat st;
        if (!ok || !stat(backup.c_str(),&st) || errno!=ENOENT || rename(original.c_str(),backup.c_str())) return false;
        printf("[READER IMPORT] archived matching TXT bytes=%u\n",unsigned(p.textSize));
        return true;
    }
    bool begin(const string& line) {
        char kind=0,hex[65],nameHex[481]; unsigned bytes=0; int end=0;
        if (sscanf(line.c_str(),"BEGIN %c %u %64s %480s%n",&kind,&bytes,hex,nameHex,&end)!=4 ||
            !bytes || bytes>0x7fffffff || strlen(hex)!=64 ||
            !std::all_of(hex,hex+64,[](char c){return digit(c)>=0;})) return false;
        string name;
        original.clear(); sourceDigest.clear(); tableBook.clear(); indexFont.clear(); repairTable=false;
        if (kind!='P' && unsigned(end)!=line.size()) return false;
        if (kind=='F' && !strcmp(nameHex,"-")) path=string(Storage)+"/font.bin";
        else if (kind=='K' && !strcmp(nameHex,"-")) path=string(Storage)+"/kai.bin";
        else if ((kind=='I' || kind=='J') && !strcmp(nameHex,"-") && bytes<=512*1024) {
            indexFont=string(Storage)+(kind=='I'?"/font.bin":"/kai.bin");
            path=indexFont+".rfi";
        }
        else if (kind=='B' && title(nameHex,name)) path=string(Books)+"/"+name;
        else if (kind=='T' && title(nameHex,name)) {
            tableBook=string(Books)+"/"+name+".rbook";
            FILE* source=openFile(tableBook,"rb");
            if (!source) return false;
            PreparedFooter p;
            bool ok=preparedFooter(source,p); fclose(source);
            if (!ok) return false;
            path=computerTocPath(Storage,p.identity,name);
        }
        else if (kind=='P' && title(nameHex,name)) {
            if (line.size()!=unsigned(end)+65 || line[end]!=' ') return false;
            sourceDigest=line.substr(end+1);
            if (!std::all_of(sourceDigest.begin(),sourceDigest.end(),[](char c){return digit(c)>=0;})) return false;
            original=string(Books)+"/"+name; path=original+".rbook";
        }
        else return false;
        close();
        if (!directory(Storage) || !directory(Books)) return false;
        digest=hex; size=bytes;
        errno=0; FILE* existing=openFile(path,"rb");
        if (existing) {
            string got; bool ok=verifyComplete(existing,got,path); fclose(existing);
            if (ok) {
                if (!archiveOriginal()) return false;
                reply("EXISTS "+got); return true;
            }
            // Only the derived PC table can be replaced after the complete staged copy verifies.
            if (tableBook.empty()) return false;
            repairTable=true;
        } else if (errno!=ENOENT) return false;
        part=string(Storage)+"/"+digest+".part";
        file=openFile(part,"a+b");
        string prefix;
        if (!file || !hash(file,prefix,offset) || offset>size || fseek(file,0,SEEK_END)) return false;
        if (!original.empty() && !offset) {
            FILE* src=openFile(original,"rb");
            if (src) {
                bool ok=hash(src,prefix,offset,file) && prefix==sourceDigest && offset<size && !fflush(file);
                fclose(src);
                if (!ok) { close(); remove(part.c_str()); return false; }
            } else if (errno!=ENOENT) return false;
        }
        char position[20]; snprintf(position,sizeof(position),"%lu ",(unsigned long)offset);
        reply("AT "+string(position)+prefix); return true;
    }
    bool block(const string& line) {
        unsigned at,n,z,sum; int end=0;
        if (!file || sscanf(line.c_str(),"DATA %u %u %u %x%n",&at,&n,&z,&sum,&end)!=4 ||
            unsigned(end)!=line.size() || at!=offset || !n || n>Chunk || n>size-offset || !z ||
            z>packed.size()) return false;
        reply("SEND");
        if (!receive(packed.data(),z)) return false;
        size_t input=z, output=n;
        tinfl_init(decoder.get());
        if (tinfl_decompress(decoder.get(),packed.data(),&input,raw.data(),raw.data(),&output,
                TINFL_FLAG_PARSE_ZLIB_HEADER|TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF)!=TINFL_STATUS_DONE ||
            input!=z || output!=n || crc32(raw.data(),n)!=sum) return false;
        if (fwrite(raw.data(),1,n,file)!=n || fflush(file)) return false;
        offset+=n;
        char ack[32]; snprintf(ack,sizeof(ack),"ACK %lu",(unsigned long)offset);
        reply(ack); return true;
    }
    bool commit() {
        if (!file || offset!=size) return false;
        FILE* f=file; file=nullptr;
        if (!finishFile(f)) return false;
        f=openFile(part,"rb");
        if (!f) return false;
        string got;
        bool ok=verifyComplete(f,got,part); fclose(f);
        struct stat s;
        if (ok && repairTable && remove(path.c_str()) && errno!=ENOENT) return false;
        if (!ok || !stat(path.c_str(),&s) || errno!=ENOENT ||
            rename(part.c_str(),path.c_str()) || !archiveOriginal()) return false;
        reply("SAVED "+got); return true;
    }
};
}
reader::ButtonAction waitForBooks(ReaderInput& buttons) {
    if (uart_driver_install(Port,32768,0,0,nullptr,0)!=ESP_OK) abort();
    FileImport transfer;
    string line;
    bool busy=false;
    ButtonAction action=ButtonAction::None;
    reply("READY");
    for (;;) {
        uint8_t c;
        if (uart_read_bytes(Port,&c,1,pdMS_TO_TICKS(20))!=1) {
            if (!busy) {
                action=buttons.poll();
                if (action==ButtonAction::Select || action==ButtonAction::CleanCurrent) break;
                action=ButtonAction::None;
            }
            continue;
        }
        if (c=='\r') continue;
        if (c!='\n') { if (line.size()<700) line.push_back(char(c)); continue; }
        if (line.empty()) continue;
        bool ok=true;
        if (line=="HELLO") reply("READY");
        else if (line=="CAPS") reply("PREPARED RB01");
        else if (line=="CAPS TOC") reply("TOC1");
        else if (line=="CAPS FONTINDEX") reply("RFI1");
        else if (line=="SPEED 460800" || line=="SPEED 115200") {
            unsigned speed=line=="SPEED 460800"?460800:115200;
            reply("SWITCH"); uart_wait_tx_done(Port,pdMS_TO_TICKS(500));
            ok=uart_set_baudrate(Port,speed)==ESP_OK;
        } else if (line.compare(0,6,"BEGIN ")==0) { busy=true; ok=transfer.begin(line); }
        else if (line.compare(0,5,"DATA ")==0) ok=transfer.block(line);
        else if (line=="END") ok=transfer.commit();
        else if (line=="GO" && !transfer.file) { reply("START"); break; }
        else ok=false;
        if (!ok) { transfer.close(); reply("ERROR"); }
        line.clear();
    }
    uart_wait_tx_done(Port,pdMS_TO_TICKS(500));
    uart_set_baudrate(Port,115200); uart_driver_delete(Port);
    return action;
}
