#pragma once
#include "navigation.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32
#include <io.h>
#endif

namespace reader {
namespace slow_page_cache {
// A single private file shared by all books. Only the reader task accesses it.
constexpr uint32_t PackedBytes=FrameBytes/4;
static_assert(FrameBytes%4==0,"whole binary pixel groups");
struct Key {
    uint32_t targetSequence, sourceNonce, book, path, offset, font, frame;
};
constexpr char FileTag[16]="Reader slow v1";
struct Header {
    char tag[sizeof(FileTag)];
    Key key;
    uint8_t padding[512-sizeof(FileTag)-sizeof(Key)];
};
static_assert(sizeof(Header)==512,"sector-aligned payload");
constexpr size_t FileBytes=sizeof(Header)+PackedBytes;

inline bool pack(const uint8_t* pixels,uint8_t* result,size_t count) {
    for (size_t i=0;i<count;++i,pixels+=4) {
        unsigned bits=0;
        for (unsigned pair=0;pair<4;++pair) {
            const unsigned value=pixels[pair];
            if (value!=(value&0x11)*15) return false; // gray needs normal rendering
            bits|=((value&1)|((value>>3)&2))<<(pair*2);
        }
        result[i]=uint8_t(bits);
    }
    return true;
}
inline void unpack(const uint8_t* bytes,uint8_t* pixels,size_t count) {
    static const uint8_t pairs[]={0x00,0x0f,0xf0,0xff};
    for (size_t i=0;i<count;++i) {
        unsigned bits=bytes[i];
        for (unsigned j=0;j<4;++j,bits>>=2) *pixels++=pairs[bits&3];
    }
}

inline int openForWrite(const char* filename) {
    // The IDF 4.4 FatFs VFS does not implement the F_GETFL used by fdopen().
    int flags=O_RDWR;
#ifdef _WIN32
    flags|=O_BINARY;
#endif
    int fd=open(filename,flags);
    if (fd<0) {
        if (errno!=ENOENT) return -1;
        return open(filename,flags|O_CREAT|O_EXCL,0666);
    }
    struct stat info={};
    if (fstat(fd,&info)==0 && S_ISREG(info.st_mode)) {
        char tag[sizeof(FileTag)];
        const auto n=read(fd,tag,sizeof(tag));
        // Recover the private slot left empty by an interrupted or failed first creation.
        if (info.st_size==0 && n==0) return fd;
        if (n==sizeof(tag) && !memcmp(tag,FileTag,sizeof(tag))) {
            bool fits=info.st_size<=FileBytes;
            if (!fits) { // Repair an oversized file only after verifying its tag.
#ifdef _WIN32
                fits=_chsize(fd,FileBytes)==0;
#else
                fits=ftruncate(fd,FileBytes)==0;
#endif
            }
            if (fits && lseek(fd,0,SEEK_SET)==0) return fd;
        }
    }
    close(fd);
    return -1;
}

// Shared by read and write on the one reader task, bounded independently of the book length.
inline uint8_t* buffer() { static uint8_t chunk[4096]; return chunk; }
inline bool store(const char* filename,const Key& key,const uint8_t* frame,const ContinueWork& idle) {
    if (!idle()) return false;
    const int fd=openForWrite(filename);
    if (fd<0) return false;
    Header h={};
    memcpy(h.tag,FileTag,sizeof(h.tag));
    h.key=key;
    bool ok=write(fd,&h,sizeof(h))==sizeof(h);
    for (size_t i=0;ok && i<PackedBytes;i+=4096) {
        const size_t count=std::min<size_t>(4096,PackedBytes-i);
        ok=idle() && pack(frame+4*i,buffer(),count) && write(fd,buffer(),count)==static_cast<ssize_t>(count);
    }
    // A partial file never earns a handoff. It can be reused on a later turn.
    if (ok) {
#ifdef _WIN32
        ok=_commit(fd)==0;
#else
        ok=fsync(fd)==0;
#endif
    }
    return close(fd)==0 && ok;
}
// The caller verifies the unpacked frame against the durable display record.
inline bool readPixels(const char* filename,const Key& key,uint8_t* frame) {
    FILE* f=fopen(filename,"rb");
    if (!f) return false;
    Header h={};
    bool ok=fread(&h,1,sizeof(h),f)==sizeof(h) && !memcmp(h.tag,FileTag,sizeof(h.tag)) &&
            !memcmp(&h.key,&key,sizeof(key));
    for (size_t i=0;ok && i<PackedBytes;i+=4096) {
        const size_t count=std::min<size_t>(4096,PackedBytes-i);
        ok=fread(buffer(),1,count,f)==count;
        if (ok) unpack(buffer(),frame+4*i,count);
    }
    ok=ok && fgetc(f)==EOF && !ferror(f);
    return fclose(f)==0 && ok;
}
}
}
