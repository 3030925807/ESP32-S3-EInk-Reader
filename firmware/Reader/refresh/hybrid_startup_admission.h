#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cerrno>

// Production makeReferenceRange8Waveform(): compressed slot 3 is source label 8.
// This selects the existing source waveform; it never changes a LUT or timing.
namespace hybrid_startup {
constexpr unsigned kSourceRange8Index=3;
struct DuAudit {
    const char* reason="NOT_RUN";
    unsigned index=kSourceRange8Index, ranges=0, phases=0;
    bool mode_found=false, phase_times_null=false;
};

// Kept out of line so both corrected ELF and firmware diagnostics can be audited.
__attribute__((noinline)) inline bool validateDu(const EpdWaveform& waveform,
        unsigned index,const uint8_t* map,size_t scans,
        const uint8_t* retained,size_t retained_bytes,DuAudit& audit) {
    audit={};audit.index=index;
    if(!waveform.mode_data||!waveform.num_modes){audit.reason="MISSING_MODES";return false;}
    const EpdWaveformMode* mode=nullptr;
    for(unsigned i=0;i<waveform.num_modes;++i) {
        const auto* candidate=waveform.mode_data[i];
        if(!candidate){audit.reason="NULL_MODE";return false;}
        if(candidate->type==MODE_DU) {
            if(mode){audit.reason="DUPLICATE_MODE_DU";return false;}
            mode=candidate;
        }
    }
    if(!mode){audit.reason="MISSING_MODE_DU";return false;}
    audit.mode_found=true;audit.ranges=mode->temp_ranges;
    if(!mode->temp_ranges||index>=mode->temp_ranges||index>=waveform.num_temp_ranges) {
        audit.reason="RANGE_BOUNDS";return false;
    }
    if(!mode->range_data){audit.reason="NULL_RANGE_DATA";return false;}
    const auto* reference=mode->range_data[index]; // Only after verified bounds.
    if(!reference){audit.reason="NULL_REFERENCE";return false;}
    audit.phases=reference->phases;audit.phase_times_null=reference->phase_times==nullptr;
    if(reference->phases!=22){audit.reason="REFERENCE_PHASE_COUNT";return false;}
    if(!reference->luts){audit.reason="NULL_REFERENCE_LUT";return false;}
    if(reference->phase_times){audit.reason="PHASE_TIMES_CHANGED";return false;}
    if(!map||!retained||scans!=21||retained_bytes!=21*64) {
        audit.reason="RETAINED_GEOMETRY";return false;
    }
    for(unsigned i=0;i<21;++i) {
        const unsigned expected=i<20?i:21;
        if(map[i]!=expected){audit.reason="EXECUTION_MAP";return false;}
        if(std::memcmp(reference->luts+expected*64,retained+i*64,64)) {
            audit.reason="RETAINED_LUT_MISMATCH";return false;
        }
    }
    if(std::memcmp(reference->luts+20*64,reference->luts+19*64,64)) {
        audit.reason="OMITTED_PHASE_NOT_DUPLICATE";return false;
    }
    for(unsigned j=0;j<64;++j)if(reference->luts[21*64+j]) {
        audit.reason="TERMINAL_NOT_NOP";return false;
    }
    audit.reason="PASS";return true;
}

__attribute__((noinline)) inline bool validateQ38(const uint8_t* lut,size_t bytes) {
    if(!lut||bytes!=38*64)return false;
    for(unsigned phase=0;phase<38;++phase)for(unsigned j=0;j<64;++j) {
        unsigned expected=0;
        if(j==3&&phase>=13&&phase<=35)expected=1; // W -> B
        if(j==60)expected=phase>=7&&phase<=11?0x40:(phase>=12&&phase<=34?0x80:0);
        if(lut[phase*64+j]!=expected)return false;
    }
    return true; // Includes WW/BB and all unused/nonbinary LUT slots as NOP.
}

inline bool freshPathResult(bool exists,int error) {
    return !exists&&error==ENOENT; // An I/O error is never treated as absence.
}
} // namespace hybrid_startup
