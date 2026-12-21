#pragma once
#include <cstddef>
#include <cstdint>

// Binary source is the actually displayed image. Target is FINAL composed 4bpp.
// No allocation, GPIO, timing, logging, white-source assumption or framebuffer copy.
namespace direct_b {
constexpr size_t kWidth=1872, kHeight=1404, kBytes=kWidth*kHeight/2;
constexpr unsigned kScans=38;
static_assert(__BYTE_ORDER__==__ORDER_LITTLE_ENDIAN__,"Difference word packing is little-endian");
struct Result { bool valid; uint32_t binary_hash, source_hash, black, dirty_count, changed_pixels; };
inline uint8_t threshold(uint8_t v) {
    return (((v>>4)<=7 ? 0 : 15)<<4) | ((v&15)<=7 ? 0 : 15);
}
inline uint32_t spread16(uint32_t v) {
    v&=0xffffu;
    v=(v|(v<<8))&0x00ff00ffu;
    return (v|(v<<4))&0x0f0f0f0fu;
}
inline Result prepare(const uint8_t *__restrict__ source, uint8_t *__restrict__ target,
                      uint8_t *__restrict__ difference, bool *__restrict__ dirty) {
    Result r={false,2166136261u,2166136261u,0,0,0};
    if(!source || !target || !difference || !dirty || source==target ||
       difference==source || difference==target) return r;
    if((reinterpret_cast<uintptr_t>(source)|reinterpret_cast<uintptr_t>(target)|
        reinterpret_cast<uintptr_t>(difference))&3u)return r;
    static_assert((kWidth/2)%4==0,"Packed row requires whole words");
    bool binary_source=true;
    for(size_t y=0;y<kHeight;++y) {
        bool row=false;
        for(size_t x=0;x<kWidth/2;x+=4) {
            const size_t i=y*(kWidth/2)+x;
            uint32_t old,normal;
            __builtin_memcpy(&old,source+i,4);__builtin_memcpy(&normal,target+i,4);
            // Nibble's bit3 is exactly FINAL brightness>7. Multiplication expands
            // each nonoverlapping 1-bit nibble to F without cross-nibble carries.
            const uint32_t v=((normal&0x88888888u)>>3)*15u;
            binary_source &= old==((old&0x11111111u)*15u);
            __builtin_memcpy(target+i,&v,4);
            r.binary_hash=(r.binary_hash^(v&255))*16777619u;
            r.binary_hash=(r.binary_hash^((v>>8)&255))*16777619u;
            r.binary_hash=(r.binary_hash^((v>>16)&255))*16777619u;
            r.binary_hash=(r.binary_hash^(v>>24))*16777619u;
            // Fresh source identity in the already required sequential read.
            // Normal target hash stays in its own preceding pass.
            r.source_hash=(r.source_hash^(old&255))*16777619u;
            r.source_hash=(r.source_hash^((old>>8)&255))*16777619u;
            r.source_hash=(r.source_hash^((old>>16)&255))*16777619u;
            r.source_hash=(r.source_hash^(old>>24))*16777619u;
            r.black+=8-__builtin_popcount(v&0x11111111u);
            const uint32_t lo=spread16(old)|(spread16(v)<<4);
            const uint32_t hi=spread16(old>>16)|(spread16(v>>16)<<4);
            __builtin_memcpy(difference+2*i,&lo,4);
            __builtin_memcpy(difference+2*i+4,&hi,4);
            row|=v!=old;
            r.changed_pixels+=__builtin_popcount((v^old)&0x11111111u);
        }
        dirty[y]=row; r.dirty_count+=row;
    }
    // Invalid input may have touched scratch; caller must invalidate and stop.
    r.valid=binary_source;
    return r;
}
enum class Role { Invalid, SourceReady, Prepared, Active, Displayed };
inline bool begin(Role &role) {
    if(role!=Role::Prepared) return false;
    role=Role::Active; return true;
}
inline bool commit(uint8_t *&front,uint8_t *&back,Role &role,bool transport_ok) {
    if(role!=Role::Active || !transport_ok || !front || !back || front==back) {
        role=Role::Invalid; return false;
    }
    uint8_t *target=front; front=back; back=target; role=Role::Displayed;
    return true;
}
}
