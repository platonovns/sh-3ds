
#include <stdint.h>
#include <cstring>
#if defined(SH_STAGE11A_TRACEFIX)
extern "C" unsigned game_spu_silent_fast_enabled(void);
extern "C" void game_spu_silent_fast_observe(uint32_t eligible, uint32_t used, uint32_t grouped, unsigned frames);
#endif
#if defined(SH_3DS_GAME) && !defined(SH_STAGE11A_LIFETIME)
#include "game_profile.h"
#endif
// PsyX_SPUCore.cpp - see PsyX_SPUCore.h for design notes/limitations.

#include "PsyX_SPUCore.h"

#include "PsyX/PsyX_public.h" /* g_PsyX_SfxOverride */

#include <string.h>
#include <algorithm>
#include <cmath>

namespace PsyX
{

// ---------------------------------------------------------------------------
// Documented 512-entry, 8bit-indexed 4-point Gaussian interpolation table.
//
// Verbatim from the SPU hardware documentation (values as originally
// reverse-engineered and published in the "SPU ADPCM Pitch / 4-Point
// Gaussian Interpolation" section of the public nocash/psx-spx PS1 hardware
// specification). This is a fixed data table describing real silicon
// behavior (like a CRC table), not creative content.
// ---------------------------------------------------------------------------
static constexpr int16_t s_gaussTable[512] =
{
    -0x0001,-0x0001,-0x0001,-0x0001,-0x0001,-0x0001,-0x0001,-0x0001,
    -0x0001,-0x0001,-0x0001,-0x0001,-0x0001,-0x0001,-0x0001,-0x0001,
     0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0001,
     0x0001, 0x0001, 0x0001, 0x0002, 0x0002, 0x0002, 0x0003, 0x0003,
     0x0003, 0x0004, 0x0004, 0x0005, 0x0005, 0x0006, 0x0007, 0x0007,
     0x0008, 0x0009, 0x0009, 0x000A, 0x000B, 0x000C, 0x000D, 0x000E,
     0x000F, 0x0010, 0x0011, 0x0012, 0x0013, 0x0015, 0x0016, 0x0018,
     0x0019, 0x001B, 0x001C, 0x001E, 0x0020, 0x0021, 0x0023, 0x0025,
     0x0027, 0x0029, 0x002C, 0x002E, 0x0030, 0x0033, 0x0035, 0x0038,
     0x003A, 0x003D, 0x0040, 0x0043, 0x0046, 0x0049, 0x004D, 0x0050,
     0x0054, 0x0057, 0x005B, 0x005F, 0x0063, 0x0067, 0x006B, 0x006F,
     0x0074, 0x0078, 0x007D, 0x0082, 0x0087, 0x008C, 0x0091, 0x0096,
     0x009C, 0x00A1, 0x00A7, 0x00AD, 0x00B3, 0x00BA, 0x00C0, 0x00C7,
     0x00CD, 0x00D4, 0x00DB, 0x00E3, 0x00EA, 0x00F2, 0x00FA, 0x0101,
     0x010A, 0x0112, 0x011B, 0x0123, 0x012C, 0x0135, 0x013F, 0x0148,
     0x0152, 0x015C, 0x0166, 0x0171, 0x017B, 0x0186, 0x0191, 0x019C,
     0x01A8, 0x01B4, 0x01C0, 0x01CC, 0x01D9, 0x01E5, 0x01F2, 0x0200,
     0x020D, 0x021B, 0x0229, 0x0237, 0x0246, 0x0255, 0x0264, 0x0273,
     0x0283, 0x0293, 0x02A3, 0x02B4, 0x02C4, 0x02D6, 0x02E7, 0x02F9,
     0x030B, 0x031D, 0x0330, 0x0343, 0x0356, 0x036A, 0x037E, 0x0392,
     0x03A7, 0x03BC, 0x03D1, 0x03E7, 0x03FC, 0x0413, 0x042A, 0x0441,
     0x0458, 0x0470, 0x0488, 0x04A0, 0x04B9, 0x04D2, 0x04EC, 0x0506,
     0x0520, 0x053B, 0x0556, 0x0572, 0x058E, 0x05AA, 0x05C7, 0x05E4,
     0x0601, 0x061F, 0x063E, 0x065C, 0x067C, 0x069B, 0x06BB, 0x06DC,
     0x06FD, 0x071E, 0x0740, 0x0762, 0x0784, 0x07A7, 0x07CB, 0x07EF,
     0x0813, 0x0838, 0x085D, 0x0883, 0x08A9, 0x08D0, 0x08F7, 0x091E,
     0x0946, 0x096F, 0x0998, 0x09C1, 0x09EB, 0x0A16, 0x0A40, 0x0A6C,
     0x0A98, 0x0AC4, 0x0AF1, 0x0B1E, 0x0B4C, 0x0B7A, 0x0BA9, 0x0BD8,
     0x0C07, 0x0C38, 0x0C68, 0x0C99, 0x0CCB, 0x0CFD, 0x0D30, 0x0D63,
     0x0D97, 0x0DCB, 0x0E00, 0x0E35, 0x0E6B, 0x0EA1, 0x0ED7, 0x0F0F,
     0x0F46, 0x0F7F, 0x0FB7, 0x0FF1, 0x102A, 0x1065, 0x109F, 0x10DB,
     0x1116, 0x1153, 0x118F, 0x11CD, 0x120B, 0x1249, 0x1288, 0x12C7,
     0x1307, 0x1347, 0x1388, 0x13C9, 0x140B, 0x144D, 0x1490, 0x14D4,
     0x1517, 0x155C, 0x15A0, 0x15E6, 0x162C, 0x1672, 0x16B9, 0x1700,
     0x1747, 0x1790, 0x17D8, 0x1821, 0x186B, 0x18B5, 0x1900, 0x194B,
     0x1996, 0x19E2, 0x1A2E, 0x1A7B, 0x1AC8, 0x1B16, 0x1B64, 0x1BB3,
     0x1C02, 0x1C51, 0x1CA1, 0x1CF1, 0x1D42, 0x1D93, 0x1DE5, 0x1E37,
     0x1E89, 0x1EDC, 0x1F2F, 0x1F82, 0x1FD6, 0x202A, 0x207F, 0x20D4,
     0x2129, 0x217F, 0x21D5, 0x222C, 0x2282, 0x22DA, 0x2331, 0x2389,
     0x23E1, 0x2439, 0x2492, 0x24EB, 0x2545, 0x259E, 0x25F8, 0x2653,
     0x26AD, 0x2708, 0x2763, 0x27BE, 0x281A, 0x2876, 0x28D2, 0x292E,
     0x298B, 0x29E7, 0x2A44, 0x2AA1, 0x2AFF, 0x2B5C, 0x2BBA, 0x2C18,
     0x2C76, 0x2CD4, 0x2D33, 0x2D91, 0x2DF0, 0x2E4F, 0x2EAE, 0x2F0D,
     0x2F6C, 0x2FCC, 0x302B, 0x308B, 0x30EA, 0x314A, 0x31AA, 0x3209,
     0x3269, 0x32C9, 0x3329, 0x3389, 0x33E9, 0x3449, 0x34A9, 0x3509,
     0x3569, 0x35C9, 0x3629, 0x3689, 0x36E8, 0x3748, 0x37A8, 0x3807,
     0x3867, 0x38C6, 0x3926, 0x3985, 0x39E4, 0x3A43, 0x3AA2, 0x3B00,
     0x3B5F, 0x3BBD, 0x3C1B, 0x3C79, 0x3CD7, 0x3D35, 0x3D92, 0x3DEF,
     0x3E4C, 0x3EA9, 0x3F05, 0x3F62, 0x3FBD, 0x4019, 0x4074, 0x40D0,
     0x412A, 0x4185, 0x41DF, 0x4239, 0x4292, 0x42EB, 0x4344, 0x439C,
     0x43F4, 0x444C, 0x44A3, 0x44FA, 0x4550, 0x45A6, 0x45FC, 0x4651,
     0x46A6, 0x46FA, 0x474E, 0x47A1, 0x47F4, 0x4846, 0x4898, 0x48E9,
     0x493A, 0x498A, 0x49D9, 0x4A29, 0x4A77, 0x4AC5, 0x4B13, 0x4B5F,
     0x4BAC, 0x4BF7, 0x4C42, 0x4C8D, 0x4CD7, 0x4D20, 0x4D68, 0x4DB0,
     0x4DF7, 0x4E3E, 0x4E84, 0x4EC9, 0x4F0E, 0x4F52, 0x4F95, 0x4FD7,
     0x5019, 0x505A, 0x509A, 0x50DA, 0x5118, 0x5156, 0x5194, 0x51D0,
     0x520C, 0x5247, 0x5281, 0x52BA, 0x52F3, 0x532A, 0x5361, 0x5397,
     0x53CC, 0x5401, 0x5434, 0x5467, 0x5499, 0x54CA, 0x54FA, 0x5529,
     0x5558, 0x5585, 0x55B2, 0x55DE, 0x5609, 0x5632, 0x565B, 0x5684,
     0x56AB, 0x56D1, 0x56F6, 0x571B, 0x573E, 0x5761, 0x5782, 0x57A3,
     0x57C3, 0x57E2, 0x57FF, 0x581C, 0x5838, 0x5853, 0x586D, 0x5886,
     0x589E, 0x58B5, 0x58CB, 0x58E0, 0x58F4, 0x5907, 0x5919, 0x592A,
     0x593A, 0x5949, 0x5958, 0x5965, 0x5971, 0x597C, 0x5986, 0x598F,
     0x5997, 0x599E, 0x59A4, 0x59A9, 0x59AD, 0x59B0, 0x59B2, 0x59B3,
};

const int16_t* SPUCore::GaussTable() { return s_gaussTable; }

double SPUCore::EvaluateIdealGaussian(const int16_t taps[4], uint32_t pitchCounter)
{
    const int i = static_cast<int>((pitchCounter >> 4) & 0xFFu);
    return (static_cast<double>(s_gaussTable[0x0FF - i]) * taps[3] +
            static_cast<double>(s_gaussTable[0x1FF - i]) * taps[2] +
            static_cast<double>(s_gaussTable[0x100 + i]) * taps[1] +
            static_cast<double>(s_gaussTable[0x000 + i]) * taps[0]) / 32768.0;
}

// SPU/XA-ADPCM filter coefficients (K0,K1), scaled by 64 (>>6 after the
// multiply-accumulate). This is the same "same as for CD-XA" filter table
// referenced by the SPU-ADPCM sample format documentation.
static const int32_t s_adpcmFilterK0[5] = {   0,  60, 115,  98, 122 };
static const int32_t s_adpcmFilterK1[5] = {   0,   0, -52, -55, -60 };

static inline int16_t SaturateS16(int32_t v)
{
#if defined(__arm__)
    return static_cast<int16_t>(__builtin_arm_ssat(v, 16));
#else
    if (v > 32767)  return 32767;
    if (v < -32768) return -32768;
    return static_cast<int16_t>(v);
#endif
}

// ---------------------------------------------------------------------------
// Construction / reset
// ---------------------------------------------------------------------------

SPUCore::SPUCore()
{
    Reset();
}

void SPUCore::ResetVoice(SPUVoiceState& v)
{
    memset(&v, 0, sizeof(v));
    v.attr.volmode.left  = SPU_VOICE_DIRECT16;
    v.attr.volmode.right = SPU_VOICE_DIRECT16;
    v.envPhase = EnvPhase::Off;
}

void SPUCore::Reset()
{
    memset(m_ram, 0, sizeof(m_ram));

    for (int i = 0; i < kNumVoices; ++i)
    {
        ResetVoice(m_voices[i]);
        m_voices[i].attr.voice = SPU_VOICECH(i);
    }

    m_malloc.initialized = false;
    m_malloc.heapBase = 0;
    m_malloc.heapEnd = kSpuRamSize;
    m_malloc.maxRecords = 0;
    m_malloc.blocks.clear();

    m_transferStartAddr = 0;
    m_transferCurAddr = 0;
    m_transferMode = TransferMode::Stop;

    m_masterVolL = m_masterVolR = 0;
    m_masterVolModeL = m_masterVolModeR = SPU_VOICE_DIRECT16;
    m_curMasterVolL = m_curMasterVolR = 0;
    m_masterSweepCounterL = m_masterSweepCounterR = 0;
    m_muted = SPU_OFF;

    m_reverbMasterEnable = false;
    memset(&m_reverbAttr, 0, sizeof(m_reverbAttr));
    m_reverb.Reset();
    m_noiseClock = 0;
    m_noiseCount = 0;
    m_noiseLevel = 1;

    m_cdEnable = false;
    m_cdReverb = false;
    m_cdVolL = m_cdVolR = 0;
    m_xaMasterGainQ16 = 65536u;
    m_xaMasterGain = 1.0;
    m_cdQueue.clear();
    m_cdQueueDouble.clear();
    m_lastCdFrame.l = m_lastCdFrame.r = 0;
    m_nativePhase = 0;
    m_referenceSincProcessCount = 0;
    for (int i = 0; i < kNumVoices; ++i)
    {
        m_highRateVoiceSamples[i] = 0.0;
        m_highRateVoiceSteps[i] = 0;
    }
}

// ---------------------------------------------------------------------------
// Sound RAM Data Transfer port
// ---------------------------------------------------------------------------

uint32_t SPUCore::SetTransferStartAddr(uint32_t addr)
{
    m_transferStartAddr = addr & (kSpuRamSize - 1u);
    m_transferCurAddr = m_transferStartAddr;
    return m_transferStartAddr;
}

uint32_t SPUCore::GetTransferStartAddr() const
{
    return m_transferStartAddr;
}

uint32_t SPUCore::GetCurrentTransferAddr() const
{
    return m_transferCurAddr;
}

void SPUCore::SetTransferMode(TransferMode mode)
{
    m_transferMode = mode;
}

TransferMode SPUCore::GetTransferMode() const
{
    return m_transferMode;
}

u_int SPUCore::Write(const u_char* src, u_int sizeBytes)
{
    if (m_transferMode == TransferMode::Stop)
        return 0;

    u_int remaining = (m_transferCurAddr < kSpuRamSize) ? (kSpuRamSize - m_transferCurAddr) : 0;
    u_int n = (sizeBytes < remaining) ? sizeBytes : remaining;
    if (n > 0)
    {
        memcpy(m_ram + m_transferCurAddr, src, n);
        m_transferCurAddr += n;
    }
    return n;
}

u_int SPUCore::Read(u_char* dst, u_int sizeBytes)
{
    u_int remaining = (m_transferCurAddr < kSpuRamSize) ? (kSpuRamSize - m_transferCurAddr) : 0;
    u_int n = (sizeBytes < remaining) ? sizeBytes : remaining;
    if (n > 0)
    {
        memcpy(dst, m_ram + m_transferCurAddr, n);
        m_transferCurAddr += n;
    }
    return n;
}

// ---------------------------------------------------------------------------
// SPU RAM allocator (SDK convenience, see header comment on SPUMallocState)
// ---------------------------------------------------------------------------

void SPUCore::InitMalloc(int numRecords, uint32_t heapBaseAddr)
{
    m_malloc.initialized = true;
    m_malloc.maxRecords = numRecords;
    m_malloc.heapBase = heapBaseAddr;
    m_malloc.heapEnd = kSpuRamSize;
    m_malloc.blocks.clear();
    if (heapBaseAddr < kSpuRamSize)
    {
        SPUMallocState::Block b;
        b.addr = heapBaseAddr;
        b.size = kSpuRamSize - heapBaseAddr;
        b.free = true;
        m_malloc.blocks.push_back(b);
    }
}

uint32_t SPUCore::Malloc(uint32_t sizeBytes)
{
    if (!m_malloc.initialized)
        return 0;

    // 8-byte alignment, matching SPU address granularity.
    uint32_t alignedSize = (sizeBytes + 7u) & ~7u;

    for (size_t i = 0; i < m_malloc.blocks.size(); ++i)
    {
        SPUMallocState::Block& b = m_malloc.blocks[i];
        if (!b.free || b.size < alignedSize)
            continue;
        if (b.addr + alignedSize > m_malloc.heapEnd)
            continue;

        uint32_t addr = b.addr;
        if (b.size > alignedSize)
        {
            SPUMallocState::Block rest;
            rest.addr = b.addr + alignedSize;
            rest.size = b.size - alignedSize;
            rest.free = true;
            b.size = alignedSize;
            b.free = false;
            m_malloc.blocks.insert(m_malloc.blocks.begin() + i + 1, rest);
        }
        else
        {
            b.free = false;
        }
        return addr;
    }
    return 0; // SPU_NULL: no fitting free block
}

uint32_t SPUCore::MallocWithStartAddr(uint32_t addr, uint32_t sizeBytes)
{
    if (!m_malloc.initialized)
        return 0;

    uint32_t alignedSize = (sizeBytes + 7u) & ~7u;
    if (addr + alignedSize > m_malloc.heapEnd)
        return 0;

    for (size_t i = 0; i < m_malloc.blocks.size(); ++i)
    {
        SPUMallocState::Block& b = m_malloc.blocks[i];
        if (!b.free || addr < b.addr || addr + alignedSize > b.addr + b.size)
            continue;

        // Split off [b.addr, addr) as free, [addr, addr+alignedSize) as used,
        // and the remainder tail as free.
        std::vector<SPUMallocState::Block> newBlocks;
        if (addr > b.addr)
        {
            SPUMallocState::Block pre;
            pre.addr = b.addr; pre.size = addr - b.addr; pre.free = true;
            newBlocks.push_back(pre);
        }
        SPUMallocState::Block mid;
        mid.addr = addr; mid.size = alignedSize; mid.free = false;
        newBlocks.push_back(mid);
        uint32_t tailStart = addr + alignedSize;
        uint32_t blockEnd = b.addr + b.size;
        if (tailStart < blockEnd)
        {
            SPUMallocState::Block post;
            post.addr = tailStart; post.size = blockEnd - tailStart; post.free = true;
            newBlocks.push_back(post);
        }
        m_malloc.blocks.erase(m_malloc.blocks.begin() + i);
        m_malloc.blocks.insert(m_malloc.blocks.begin() + i, newBlocks.begin(), newBlocks.end());
        return addr;
    }
    return 0;
}

void SPUCore::Free(uint32_t addr)
{
    for (size_t i = 0; i < m_malloc.blocks.size(); ++i)
    {
        if (m_malloc.blocks[i].addr == addr)
        {
            m_malloc.blocks[i].free = true;
            break;
        }
    }

    // Coalesce adjacent free blocks.
    for (size_t i = 0; i + 1 < m_malloc.blocks.size(); )
    {
        SPUMallocState::Block& a = m_malloc.blocks[i];
        SPUMallocState::Block& b = m_malloc.blocks[i + 1];
        if (a.free && b.free && a.addr + a.size == b.addr)
        {
            a.size += b.size;
            m_malloc.blocks.erase(m_malloc.blocks.begin() + i + 1);
        }
        else
        {
            ++i;
        }
    }
}

// ---------------------------------------------------------------------------
// ADSR field packing helpers (adsr1/adsr2 <-> discrete fields), per the
// documented 32bit ADSR register layout.
// ---------------------------------------------------------------------------

// NOTE on `ar`/`sr`: the documented ADSR register packs each of these as a
// combined (shift<<2 | step) field (7 bits: 5-bit shift + 2-bit step), and
// that is exactly the bit pattern SpuVoiceAttr::ar / ::sr hold here - i.e.
// ar/sr are NOT plain shift values, they are the raw 7-bit register
// subfield, matching how adsr1/adsr2 (which are unquestionably the raw
// register halves) are packed. `dr`/`rr` have no step subfield on real
// hardware (fixed step -8), so they hold the plain shift value only.
//
// NOTE on `s_mode`: SpuVoiceAttr has no dedicated "sustain direction" field,
// yet the hardware ADSR register has one (bit30, distinct from bit31's
// linear/exponential mode) because Sustain - unlike Attack/Decay/Release -
// can run in either direction. We expose that 2nd bit by packing it into
// s_mode: bit0 = curve (0=Linear,1=Exponential), bit1 = direction
// (0=Increase,1=Decrease). a_mode/r_mode stay plain 0/1 since Attack is
// hardwired to increase and Release/Decay are hardwired to decrease.
static void UnpackAdsr(SpuVoiceAttr& a)
{
    unsigned short w1 = a.adsr1;
    unsigned short w2 = a.adsr2;

    a.a_mode = (w1 >> 15) & 1;
    a.ar     = (w1 >> 8) & 0x7F;     // bits 14-8: attack shift(5)+step(2) combined field
    a.dr     = (w1 >> 4) & 0xF;      // bits 7-4: decay shift
    a.sl     = w1 & 0xF;             // bits 3-0: sustain level nibble

    a.s_mode = ((w2 >> 15) & 1) | (((w2 >> 14) & 1) << 1); // bit0=mode, bit1=direction
    a.sr     = (w2 >> 6) & 0x7F;     // bits 22-16 relative: shift(5)+step(2)
    a.r_mode = (w2 >> 5) & 1;        // release mode
    a.rr     = w2 & 0x1F;            // release shift
}

static void PackAdsr(SpuVoiceAttr& a)
{
    unsigned short w1 = 0;
    w1 |= (a.a_mode & 1) << 15;
    w1 |= (a.ar & 0x7F) << 8;
    w1 |= (a.dr & 0xF) << 4;
    w1 |= (a.sl & 0xF);
    a.adsr1 = w1;

    unsigned short w2 = 0;
    w2 |= (a.s_mode & 1) << 15;
    w2 |= ((a.s_mode >> 1) & 1) << 14;
    w2 |= (a.sr & 0x7F) << 6;
    w2 |= (a.r_mode & 1) << 5;
    w2 |= (a.rr & 0x1F);
    a.adsr2 = w2;
}

// ---------------------------------------------------------------------------
// Voice attribute set/get
// ---------------------------------------------------------------------------

void SPUCore::ApplyVoiceAttrFields(SPUVoiceState& v, const SpuVoiceAttr& src, uint32_t mask)
{
    SpuVoiceAttr& a = v.attr;

    if (mask & SPU_VOICE_VOLL)      a.volume.left  = src.volume.left;
    if (mask & SPU_VOICE_VOLR)      a.volume.right = src.volume.right;
    if (mask & SPU_VOICE_VOLMODEL)  a.volmode.left  = src.volmode.left;
    if (mask & SPU_VOICE_VOLMODER)  a.volmode.right = src.volmode.right;
    if (mask & SPU_VOICE_PITCH)     a.pitch = src.pitch;
    if (mask & SPU_VOICE_NOTE)      a.note = src.note;
    if (mask & SPU_VOICE_SAMPLE_NOTE) a.sample_note = src.sample_note;
    if (mask & SPU_VOICE_WDSA)
    {
        a.addr = src.addr;
    }
    if (mask & SPU_VOICE_LSAX)
    {
        a.loop_addr = src.loop_addr;
        v.repeatAddr = src.loop_addr & (kSpuRamSize - 1u);
    }

    if (mask & SPU_VOICE_ADSR_ADSR1) a.adsr1 = src.adsr1;
    if (mask & SPU_VOICE_ADSR_ADSR2) a.adsr2 = src.adsr2;
    if (mask & (SPU_VOICE_ADSR_ADSR1 | SPU_VOICE_ADSR_ADSR2))
        UnpackAdsr(a);

    if (mask & SPU_VOICE_ADSR_AMODE) a.a_mode = src.a_mode;
    if (mask & SPU_VOICE_ADSR_SMODE) a.s_mode = src.s_mode;
    if (mask & SPU_VOICE_ADSR_RMODE) a.r_mode = src.r_mode;
    if (mask & SPU_VOICE_ADSR_AR)    a.ar = src.ar;
    if (mask & SPU_VOICE_ADSR_DR)    a.dr = src.dr;
    if (mask & SPU_VOICE_ADSR_SR)    a.sr = src.sr;
    if (mask & SPU_VOICE_ADSR_RR)    a.rr = src.rr;
    if (mask & SPU_VOICE_ADSR_SL)    a.sl = src.sl;

    const bool touchedDiscrete =
        (mask & (SPU_VOICE_ADSR_AMODE | SPU_VOICE_ADSR_SMODE |
                 SPU_VOICE_ADSR_RMODE | SPU_VOICE_ADSR_AR |
                 SPU_VOICE_ADSR_DR | SPU_VOICE_ADSR_SR |
                 SPU_VOICE_ADSR_RR | SPU_VOICE_ADSR_SL)) != 0;
    if (touchedDiscrete)
        PackAdsr(a);
}

void SPUCore::SetVoiceAttr(const SpuVoiceAttr& attr)
{
    for (int i = 0; i < kNumVoices; ++i)
    {
        if ((attr.voice & SPU_VOICECH(i)) == 0)
            continue;
        ApplyVoiceAttrFields(m_voices[i], attr, attr.mask);
    }
}

void SPUCore::GetVoiceAttr(SpuVoiceAttr& attr) const
{
    for (int i = 0; i < kNumVoices; ++i)
    {
        if (attr.voice != static_cast<unsigned long>(SPU_VOICECH(i)))
            continue;
        attr = m_voices[i].attr;
        attr.voice = SPU_VOICECH(i);
        return;
    }
    memset(&attr, 0, sizeof(attr));
}

void SPUCore::SetVoiceAttrIndexed(int voiceIndex, const SpuVoiceAttr& attr)
{
    if (voiceIndex < 0 || voiceIndex >= kNumVoices)
        return;
    ApplyVoiceAttrFields(m_voices[voiceIndex], attr, attr.mask);
}

void SPUCore::GetVoiceAttrIndexed(int voiceIndex, SpuVoiceAttr& attr) const
{
    if (voiceIndex < 0 || voiceIndex >= kNumVoices)
    {
        memset(&attr, 0, sizeof(attr));
        return;
    }
    attr = m_voices[voiceIndex].attr;
}

void SPUCore::SetVoiceVolume(int voiceIndex, int16_t volL, int16_t volR)
{
    if (voiceIndex < 0 || voiceIndex >= kNumVoices)
        return;
    m_voices[voiceIndex].attr.volume.left = volL;
    m_voices[voiceIndex].attr.volume.right = volR;
    m_voices[voiceIndex].attr.volmode.left = SPU_VOICE_DIRECT16;
    m_voices[voiceIndex].attr.volmode.right = SPU_VOICE_DIRECT16;
}

void SPUCore::GetVoiceVolume(int voiceIndex, int16_t* volL, int16_t* volR) const
{
    if (voiceIndex < 0 || voiceIndex >= kNumVoices)
        return;
    if (volL) *volL = m_voices[voiceIndex].attr.volume.left;
    if (volR) *volR = m_voices[voiceIndex].attr.volume.right;
}

void SPUCore::GetVoiceVolumeX(int voiceIndex, int16_t* volXL, int16_t* volXR) const
{
    if (voiceIndex < 0 || voiceIndex >= kNumVoices)
        return;
    if (volXL) *volXL = m_voices[voiceIndex].attr.volumex.left;
    if (volXR) *volXR = m_voices[voiceIndex].attr.volumex.right;
}

void SPUCore::SetVoicePitch(int voiceIndex, uint16_t pitch)
{
    if (voiceIndex < 0 || voiceIndex >= kNumVoices)
        return;
    m_voices[voiceIndex].attr.pitch = pitch;
}

void SPUCore::GetVoicePitch(int voiceIndex, uint16_t* pitch) const
{
    if (voiceIndex < 0 || voiceIndex >= kNumVoices)
        return;
    if (pitch) *pitch = m_voices[voiceIndex].attr.pitch;
}

void SPUCore::SetVoiceStartAddr(int voiceIndex, uint32_t startAddr)
{
    if (voiceIndex < 0 || voiceIndex >= kNumVoices)
        return;
    SPUVoiceState& v = m_voices[voiceIndex];
    v.attr.addr = startAddr;
}

void SPUCore::SetVoiceLoopStartAddr(int voiceIndex, uint32_t lsa)
{
    if (voiceIndex < 0 || voiceIndex >= kNumVoices)
        return;
    SPUVoiceState& v = m_voices[voiceIndex];
    v.attr.loop_addr = lsa;
    v.repeatAddr = lsa & (kSpuRamSize - 1u);
}

void SPUCore::GetVoiceEnvelope(int voiceIndex, int16_t* envx) const
{
    if (voiceIndex < 0 || voiceIndex >= kNumVoices)
        return;
    if (envx) *envx = static_cast<int16_t>(m_voices[voiceIndex].envLevel);
}

int32_t SPUCore::GetVoiceLastOutputX(int voiceIndex) const
{
    if (voiceIndex < 0 || voiceIndex >= kNumVoices)
        return 0;
    return m_voices[voiceIndex].lastOutX;
}

// ---------------------------------------------------------------------------
// Key on/off + 4-state key status
// ---------------------------------------------------------------------------

void SPUCore::KeyOnVoice(SPUVoiceState& v, int voiceIndex)
{
    v.curAddr = v.attr.addr & (kSpuRamSize - 1u);
    v.repeatAddr = v.attr.loop_addr & (kSpuRamSize - 1u);
    v.repeatAddrLatchedByBlock = false;
    v.adpcmHist1 = 0;
    v.adpcmHist2 = 0;
    memset(v.blockSamples, 0, sizeof(v.blockSamples));
    v.blockSamplePos = kAdpcmBlockSamples; // force a decode on first tick
    v.blockValid = false;
    v.interpTaps[0] = v.interpTaps[1] = v.interpTaps[2] = v.interpTaps[3] = 0;
    v.pitchCounter = 0;
    v.reachedLoopEnd = false;   // Key On clears ENDX for this voice
    v.blockLoopEnd = false;
    v.forceReleaseOnBlockEnd = false;

    v.envPhase = EnvPhase::Attack;
    v.envLevel = 0;             // Key On always resets envelope to 0
    v.envCounter = 0;
    v.everKeyedOn = true;

    // Loose per-sound replacement, the same registry the OpenAL voice path uses
    // (g_PsyX_SfxOverride -> pc_sfx_override.c), keyed on the SPU address this
    // voice plays from. Without this the software SPU just decodes the original
    // ADPCM and every sound mod is silently ignored -- which is what happened to
    // all of them when the software SPU became the default renderer.
    v.ovrPcm = nullptr;
    v.ovrCount = 0;
    v.ovrPos = 0;
    v.ovrStep = 0x10000u;
    {
        const short* modPcm = nullptr;
        int modCount = 0;
        int modRate = 0;

        if (g_PsyX_SfxOverride != nullptr &&
            g_PsyX_SfxOverride(static_cast<int>(v.attr.addr), &modPcm, &modCount, &modRate) &&
            modCount > 0 && modPcm != nullptr)
        {
            // A replacement whose rate is KNOWN plays at the rate it was AUTHORED
            // at. A voice consumes decoded samples at (pitch/4096) per 44.1kHz
            // tick, so advancing the source by rate*4096/(44100*pitch) per emitted
            // sample lands it at its own rate for this Key On. Pitch the game
            // applies later still scales relative to that latch, so a modulated
            // sound keeps its modulation -- the same contract the OpenAL path
            // documents.
            //
            // An UNKNOWN rate (modRate 0) falls back to native semantics instead:
            // one source sample per (pitch/4096) tick, exactly what the original
            // ADPCM at this address would have done. That is every sample lifted
            // out of a whole-bank SND/<BANK>.VAB replacement -- ADPCM carries no
            // rate, so the registry reports 0 and the game's own pitch is the only
            // thing that knows how fast the sound should run. Latching a 44100
            // baseline there played such a bank at a flat 44.1kHz however low the
            // game keyed it, which is what broke the replaced weapon sounds:
            // PISTOL and SHOTGUN are whole-bank mods. The OpenAL path draws the
            // same line -- overridePitchBase stays 0 unless modRate > 0, leaving
            // plain pitch/4096 semantics in place.
            uint64_t step = 0x10000ull;

            if (modRate > 0 && v.attr.pitch > 0)
            {
                const uint64_t pitch = static_cast<uint64_t>(v.attr.pitch);
                const uint64_t rate = static_cast<uint64_t>(modRate);

                step = (rate * 4096ull * 65536ull) / (44100ull * pitch);
            }

            if (step == 0) step = 1;
            if (step > 0xFFFFFFFFull) step = 0xFFFFFFFFull;

            v.ovrPcm = reinterpret_cast<const int16_t*>(modPcm);
            v.ovrCount = static_cast<uint32_t>(modCount);
            v.ovrStep = static_cast<uint32_t>(step);
        }
    }

}

void SPUCore::KeyOffVoice(SPUVoiceState& v)
{
    v.envPhase = EnvPhase::Release;
    v.envCounter = 0;
}

void SPUCore::SetKey(int onOffCmd, uint32_t voiceBitmask)
{
    for (int i = 0; i < kNumVoices; ++i)
    {
        if ((voiceBitmask & SPU_VOICECH(i)) == 0)
            continue;

        SPUVoiceState& v = m_voices[i];
        switch (onOffCmd)
        {
        case KeyCmd_On:
            KeyOnVoice(v, i);
            break;
        case KeyCmd_Off:
            KeyOffVoice(v);
            break;
        case KeyCmd_OffEnvOn:
            // Silence the voice's audible output but leave the envelope
            // generator running (matches libspu.h's SPU_OFF_ENV_ON, see
            // KeyCommand doc). We model "silenced" by forcing envLevel to 0
            // while explicitly NOT touching envPhase/envCounter, so the
            // generator keeps ticking exactly where it left off.
            v.envLevel = 0;
            break;
        case KeyCmd_OnEnvOff:
            // Resume/keep audible output without perturbing the envelope
            // generator's phase/level/counter (SPU_ON_ENV_OFF). If the
            // voice was never keyed on, treat it as an immediate full-level
            // Sustain so audio is actually produced.
            if (!v.everKeyedOn)
                KeyOnVoice(v, i);
            if (v.envPhase == EnvPhase::Off || v.envPhase == EnvPhase::Attack)
            {
                v.envPhase = EnvPhase::Sustain;
                v.envLevel = 0x7FFF;
            }
            break;
        default:
            break;
        }
    }
}

int SPUCore::GetKeyStatus(uint32_t voiceBit) const
{
    for (int i = 0; i < kNumVoices; ++i)
    {
        if (voiceBit != static_cast<uint32_t>(SPU_VOICECH(i)))
            continue;

        const SPUVoiceState& v = m_voices[i];
        switch (v.envPhase)
        {
        case EnvPhase::Attack:
        case EnvPhase::Decay:
            return KeyStatus_On;
        case EnvPhase::Sustain:
            return v.envLevel > 0 ? KeyStatus_On : KeyStatus_OnEnvOff;
        case EnvPhase::Release:
            return v.envLevel > 0 ? KeyStatus_OffEnvOn : KeyStatus_Off;
        case EnvPhase::Off:
        default:
            return KeyStatus_Off;
        }
    }
    return KeyStatus_Off;
}

void SPUCore::GetAllKeysStatus(char* statusOut, int count) const
{
    int n = (count < kNumVoices) ? count : kNumVoices;
    for (int i = 0; i < n; ++i)
        statusOut[i] = static_cast<char>(GetKeyStatus(SPU_VOICECH(i)));
}

uint32_t SPUCore::GetEndxFlags() const
{
    uint32_t mask = 0;
    for (int i = 0; i < kNumVoices; ++i)
    {
        if (m_voices[i].reachedLoopEnd)
            mask |= static_cast<uint32_t>(SPU_VOICECH(i));
    }
    return mask;
}

// ---------------------------------------------------------------------------
// Reverb-send / noise / pitch-mod controls
// ---------------------------------------------------------------------------

void SPUCore::SetVoiceReverbSend(uint32_t voiceBitmask, bool enable)
{
    for (int i = 0; i < kNumVoices; ++i)
        if (voiceBitmask & SPU_VOICECH(i))
            m_voices[i].reverbSend = enable;
}

uint32_t SPUCore::GetVoiceReverbSendMask() const
{
    uint32_t mask = 0;
    for (int i = 0; i < kNumVoices; ++i)
        if (m_voices[i].reverbSend)
            mask |= static_cast<uint32_t>(SPU_VOICECH(i));
    return mask;
}

void SPUCore::SetReverbMasterEnable(bool enable)
{
    m_reverbMasterEnable = enable;
    m_reverb.SetMasterEnable(enable);
}
bool SPUCore::GetReverbMasterEnable() const { return m_reverbMasterEnable; }

void SPUCore::SetReverbModeParam(const SpuReverbAttr& attr)
{
    if (attr.mask & SPU_REV_MODE)
    {
        int mode = attr.mode & 0xFF;
        if (mode >= 0 && mode < static_cast<int>(PsyX_SPUReverb::PresetId::Count))
        {
            PsyX_SPUReverb::PresetId presetId = static_cast<PsyX_SPUReverb::PresetId>(mode);
            const PsyX_SPUReverb::Preset& preset = PsyX_SPUReverb::GetPreset(presetId);
            m_reverb.LoadPreset(presetId);
            m_reverb.SetBaseAddress(static_cast<uint16_t>((kSpuRamSize - preset.workAreaBytes) / 8u));
            // The reverb writes [kSpuRamSize - workAreaBytes, kSpuRamSize) every
            // tick, so the allocator must stop below it or a sample allocated up
            // there is overwritten with reverb state. PsyQ does this via
            // SpuReserveReverbWorkArea; there is no such entry point here.
            m_malloc.heapEnd = kSpuRamSize - preset.workAreaBytes;
        }
        m_reverbAttr.mode = attr.mode;
    }
    if (attr.mask & SPU_REV_DEPTHL)
        m_reverbAttr.depth.left = attr.depth.left;
    if (attr.mask & SPU_REV_DEPTHR)
        m_reverbAttr.depth.right = attr.depth.right;
    if (attr.mask & (SPU_REV_DEPTHL | SPU_REV_DEPTHR))
        m_reverb.SetOutputVolume(m_reverbAttr.depth.left, m_reverbAttr.depth.right);
    if (attr.mask & SPU_REV_DELAYTIME)
        m_reverbAttr.delay = attr.delay;
    if (attr.mask & SPU_REV_FEEDBACK)
        m_reverbAttr.feedback = attr.feedback;
    m_reverbAttr.mask |= attr.mask;

}
void SPUCore::GetReverbModeParam(SpuReverbAttr& attr) const { attr = m_reverbAttr; }

void SPUCore::ClearReverbWorkArea()
{
    int mode = m_reverbAttr.mode & 0xFF;
    if (mode < 0 || mode >= static_cast<int>(PsyX_SPUReverb::PresetId::Count))
        mode = static_cast<int>(PsyX_SPUReverb::PresetId::Off);
    const PsyX_SPUReverb::Preset& preset =
        PsyX_SPUReverb::GetPreset(static_cast<PsyX_SPUReverb::PresetId>(mode));
    memset(m_ram + kSpuRamSize - preset.workAreaBytes, 0, preset.workAreaBytes);
    m_reverb.ClearDelayState();

}

void SPUCore::SetVoiceNoiseMode(uint32_t voiceBitmask, bool enable)
{
    for (int i = 0; i < kNumVoices; ++i)
        if (voiceBitmask & SPU_VOICECH(i))
            m_voices[i].noiseMode = enable;
}

uint32_t SPUCore::GetVoiceNoiseModeMask() const
{
    uint32_t mask = 0;
    for (int i = 0; i < kNumVoices; ++i)
        if (m_voices[i].noiseMode)
            mask |= static_cast<uint32_t>(SPU_VOICECH(i));
    return mask;
}

void SPUCore::SetNoiseClock(int nClock) { m_noiseClock = nClock; }
int SPUCore::GetNoiseClock() const { return m_noiseClock; }
int16_t SPUCore::GetCurrentNoiseLevel() const { return static_cast<int16_t>(m_noiseLevel); }

void SPUCore::SetVoicePitchModEnable(uint32_t voiceBitmask, bool enable)
{
    for (int i = 0; i < kNumVoices; ++i)
        if (voiceBitmask & SPU_VOICECH(i))
            m_voices[i].pitchModEnable = enable;
}

uint32_t SPUCore::GetVoicePitchModEnableMask() const
{
    uint32_t mask = 0;
    for (int i = 0; i < kNumVoices; ++i)
        if (m_voices[i].pitchModEnable)
            mask |= static_cast<uint32_t>(SPU_VOICECH(i));
    return mask;
}

// ---------------------------------------------------------------------------
// Master / CD controls
// ---------------------------------------------------------------------------

void SPUCore::SetMasterVolume(int16_t left, int16_t right)
{
    m_masterVolL = left;
    m_masterVolR = right;
    // Explicit direct setter: force Direct mode so the value takes effect
    // immediately, same convention as SetVoiceVolume().
    m_masterVolModeL = m_masterVolModeR = SPU_VOICE_DIRECT16;
}
void SPUCore::GetMasterVolume(int16_t* left, int16_t* right) const
{
    if (left) *left = m_masterVolL;
    if (right) *right = m_masterVolR;
}

void SPUCore::GetCurrentMasterVolume(int16_t* left, int16_t* right) const
{
    if (left) *left = SaturateS16(m_curMasterVolL);
    if (right) *right = SaturateS16(m_curMasterVolR);
}

void SPUCore::SetCommonAttr(const SpuCommonAttr& attr)
{
    if (attr.mask & SPU_COMMON_MVOLL) m_masterVolL = attr.mvol.left;
    if (attr.mask & SPU_COMMON_MVOLR) m_masterVolR = attr.mvol.right;
    if (attr.mask & SPU_COMMON_MVOLMODEL) m_masterVolModeL = attr.mvolmode.left;
    if (attr.mask & SPU_COMMON_MVOLMODER) m_masterVolModeR = attr.mvolmode.right;
    if (attr.mask & SPU_COMMON_CDVOLL) m_cdVolL = attr.cd.volume.left;
    if (attr.mask & SPU_COMMON_CDVOLR) m_cdVolR = attr.cd.volume.right;
    if (attr.mask & SPU_COMMON_CDREV) m_cdReverb = attr.cd.reverb != 0;
    if (attr.mask & SPU_COMMON_CDMIX) m_cdEnable = attr.cd.mix != 0;
}

void SPUCore::GetCommonAttr(SpuCommonAttr& attr) const
{
    memset(&attr, 0, sizeof(attr));
    attr.mvol.left = m_masterVolL;
    attr.mvol.right = m_masterVolR;
    attr.mvolmode.left = static_cast<short>(m_masterVolModeL);
    attr.mvolmode.right = static_cast<short>(m_masterVolModeR);
    attr.mvolx.left = SaturateS16(m_curMasterVolL);
    attr.mvolx.right = SaturateS16(m_curMasterVolR);
    attr.cd.volume.left = m_cdVolL;
    attr.cd.volume.right = m_cdVolR;
    attr.cd.reverb = m_cdReverb ? 1 : 0;
    attr.cd.mix = m_cdEnable ? 1 : 0;
}

int SPUCore::SetMute(int onOff)
{
    int prev = m_muted;
    m_muted = onOff;
    return prev;
}

int SPUCore::GetMute() const { return m_muted; }

void SPUCore::SetCdAudioEnable(bool enable) { m_cdEnable = enable; }
bool SPUCore::GetCdAudioEnable() const { return m_cdEnable; }
void SPUCore::SetCdAudioReverb(bool enable) { m_cdReverb = enable; }
bool SPUCore::GetCdAudioReverb() const { return m_cdReverb; }
void SPUCore::SetCdVolume(int16_t left, int16_t right) { m_cdVolL = left; m_cdVolR = right; }
void SPUCore::GetCdVolume(int16_t* left, int16_t* right) const
{
    if (left) *left = m_cdVolL;
    if (right) *right = m_cdVolR;
}

void SPUCore::SetXaMasterGain(double gain)
{
    if (!std::isfinite(gain))
        gain = 1.0;
    gain = std::max(0.0, std::min(1.0, gain));
    m_xaMasterGain = gain;
    m_xaMasterGainQ16 = static_cast<uint32_t>(gain * 65536.0 + 0.5);
}

void SPUCore::PushCdStereoFrame(int16_t left, int16_t right)
{
    CdFrame f; f.l = left; f.r = right;
    m_cdQueue.push_back(f);
}

void SPUCore::PushCdStereoFrameDouble(double left, double right)
{
    CdFrameDouble f{left, right};
    m_cdQueueDouble.push_back(f);
}

void SPUCore::ClearCdQueue()
{
    m_cdQueue.clear();
    m_cdQueueDouble.clear();
}

// ---------------------------------------------------------------------------
// SPU-ADPCM decode (block-on-demand)
// ---------------------------------------------------------------------------

void SPUCore::DecodeAdpcmBlock(SPUVoiceState& v, int voiceIndex)
{
    if (v.ovrPcm != nullptr)
    {
        // Replaced sample: fill the block from PC-owned PCM rather than decoding
        // the ADPCM at curAddr. Nothing downstream changes.
        bool ended = false;

        for (int i = 0; i < kAdpcmBlockSamples; ++i)
        {
            const uint32_t idx = static_cast<uint32_t>(v.ovrPos >> 16);

            if (idx >= v.ovrCount)
            {
                v.blockSamples[i] = 0;
                ended = true;
                continue;
            }
            v.blockSamples[i] = v.ovrPcm[idx];
            v.ovrPos += v.ovrStep;
        }

        v.blockSamplePos = 0;
        v.blockValid = true;

        // Running out ends the voice the way a final block carrying End+Mute
        // does, so it releases instead of falling back into the original ADPCM
        // at the repeat address. Clearing the pointer means the block decoded
        // after the release is the real (silent, enveloped-off) data again.
        v.blockLoopEnd = ended;
        v.forceReleaseOnBlockEnd = ended;
        if (ended)
        {
            v.reachedLoopEnd = true;
            v.ovrPcm = nullptr;
        }
        return;
    }

    if (v.curAddr + kAdpcmBlockBytes > kSpuRamSize)
    {
        // Out-of-range: treat as silence rather than reading (and corrupting
        // history from) memory outside the modeled 512KiB SPU RAM.
        memset(v.blockSamples, 0, sizeof(v.blockSamples));
        v.blockSamplePos = 0;
        v.blockValid = true;
        return;
    }

    const uint8_t* block = m_ram + v.curAddr;
    uint8_t shiftFilter = block[0];
    uint8_t flags = block[1];

    int shift = shiftFilter & 0xF;
    int filter = (shiftFilter >> 4) & 0xF;
    if (shift >= 13) shift = 9;      // documented hardware quirk: shift 13..15 behave as 9
    if (filter > 4) filter = 4;      // defensive clamp; filter>4 is undocumented/unused by real data

    int32_t f0 = s_adpcmFilterK0[filter];
    int32_t f1 = s_adpcmFilterK1[filter];

    bool loopEnd = (flags & 0x1) != 0;
    bool loopRepeat = (flags & 0x2) != 0;
    bool loopStart = (flags & 0x4) != 0;

    if (loopStart)
        v.repeatAddr = v.curAddr; // hardware auto-latches current block addr as the repeat address

    int32_t hist1 = v.adpcmHist1;
    int32_t hist2 = v.adpcmHist2;

    // Consume both nibbles from one byte. Keep the serial predictor and
    // saturation between samples; the second predictor uses the first result.
    for (int i = 0; i < kAdpcmBlockSamples; i += 2)
    {
        const uint8_t byte = block[2 + (i >> 1)];
        const int32_t low = static_cast<int16_t>((byte & 15) << 12) >> shift;
        const int32_t high = static_cast<int16_t>((byte >> 4) << 12) >> shift;
        int32_t a = SaturateS16(low + ((hist1 * f0 + hist2 * f1) >> 6));
        int32_t b = SaturateS16(high + ((a * f0 + hist1 * f1) >> 6));
        v.blockSamples[i] = static_cast<int16_t>(a);
        v.blockSamples[i + 1] = static_cast<int16_t>(b);
        hist2 = a; hist1 = b;
    }

    v.adpcmHist1 = hist1;
    v.adpcmHist2 = hist2;
    v.blockSamplePos = 0;
    v.blockValid = true;

    // Loop end handling happens AFTER the block finishes playing (i.e. once
    // ShiftInNextRawSample has consumed all 28 samples of THIS block); we
    // stash the pending action here and apply it when the block is exhausted.
    v.blockLoopEnd = loopEnd;
    if (loopEnd)
    {
        v.reachedLoopEnd = true;
        if (!loopRepeat)
            v.forceReleaseOnBlockEnd = true; // Code 1: End+Mute
        // Code 3 (End+Repeat): reachedLoopEnd set, no forced release.
        // The actual address jump to repeatAddr is applied in
        // ShiftInNextRawSample() once this block is fully consumed.
    }

    v.curAddr += kAdpcmBlockBytes;
}

void SPUCore::ShiftInNextRawSample(SPUVoiceState& v, int voiceIndex)
{
    if (!v.blockValid || v.blockSamplePos >= kAdpcmBlockSamples)
    {
        // Was the block we just finished flagged Loop End? Apply the
        // pending jump/mute now, before decoding the next block.
        if (v.blockValid && v.blockLoopEnd)
        {
            bool wasForceRelease = v.forceReleaseOnBlockEnd;
            v.blockLoopEnd = false;
            v.forceReleaseOnBlockEnd = false;
            v.curAddr = v.repeatAddr;
            if (wasForceRelease)
            {
                v.envPhase = EnvPhase::Release;
                v.envLevel = 0;
                v.envCounter = 0;
            }
        }
        DecodeAdpcmBlock(v, voiceIndex);
    }

    int16_t newSample = v.blockSamples[v.blockSamplePos++];
    v.interpTaps[3] = v.interpTaps[2];
    v.interpTaps[2] = v.interpTaps[1];
    v.interpTaps[1] = v.interpTaps[0];
    v.interpTaps[0] = newSample;
}

// ---------------------------------------------------------------------------
// 4-point Gaussian interpolation (exact documented formula)
// ---------------------------------------------------------------------------

static inline int32_t GaussInterpolate(const int16_t taps[4], int i)
{
    // taps: [0]=new, [1]=old, [2]=older, [3]=oldest ; i in [0,255]
    const int16_t* g = s_gaussTable;
    int32_t out = (static_cast<int32_t>(g[0x0FF - i]) * taps[3]) >> 15;
    out += (static_cast<int32_t>(g[0x1FF - i]) * taps[2]) >> 15;
    out += (static_cast<int32_t>(g[0x100 + i]) * taps[1]) >> 15;
    out += (static_cast<int32_t>(g[0x000 + i]) * taps[0]) >> 15;
    return out;
}

// ---------------------------------------------------------------------------
// Pitch counter + per-tick voice stepping
// ---------------------------------------------------------------------------

int32_t SPUCore::StepVoiceOneSample(SPUVoiceState& v, int voiceIndex, int32_t prevVoiceOutX)
{
    uint32_t step = ResolveVoiceStep(v, voiceIndex, prevVoiceOutX);

    v.pitchCounter += step;
    while (v.pitchCounter >= kPitchUnity)
    {
        ShiftInNextRawSample(v, voiceIndex);
        v.pitchCounter -= kPitchUnity;
    }

    int interpIndex = static_cast<int>((v.pitchCounter >> 4) & 0xFF);
    return GaussInterpolate(v.interpTaps, interpIndex);
}

uint32_t SPUCore::ResolveVoiceStep(const SPUVoiceState& v, int voiceIndex, int32_t prevVoiceOutX) const
{
    uint32_t step = v.attr.pitch;
    if (v.pitchModEnable && voiceIndex > 0)
    {
        const int32_t factor = prevVoiceOutX + 0x8000;
        const int32_t signedStep = static_cast<int16_t>(step);
        const int64_t product = static_cast<int64_t>(signedStep) * static_cast<int64_t>(factor);
        step = static_cast<uint32_t>(static_cast<int32_t>(product >> 15)) & 0xFFFFu;
    }
    return step > kPitchStepClip ? kPitchClippedStep : step;
}

double SPUCore::GaussInterpolateDouble(const int16_t taps[4], uint32_t pitchCounter) const
{
    return EvaluateIdealGaussian(taps, pitchCounter);
}

// ---------------------------------------------------------------------------
// Shared envelope stepper: the exact documented Shift/Step/Mode/Direction
// pseudocode from psx-spx's "Envelope Operation" section. This single
// implementation backs BOTH the ADSR generator (StepAdsr(), always called
// with phaseNegative=false - plain ADSR has no such concept) and the
// Left/Right/Master volume Sweep envelopes (StepVolumeSweep()), since the
// hardware documents them as sharing one formula. Returns true if the
// level/counter actually stepped this tick (false => no-op tick, matching
// "no step this cycle" in the pseudocode).
// ---------------------------------------------------------------------------
static bool StepGenericEnvelope(int32_t& level, uint32_t& counter,
                                 int shift, int stepSel, bool hasStepField,
                                 bool exponential, bool decreasing, bool phaseNegative)
{
    int32_t adsrStep = hasStepField ? (7 - stepSel) : 7; // Decay/Release/no-step-field: fixed "-8" encoding
    if (decreasing != phaseNegative) // Decreasing XOR PhaseNegative
        adsrStep = ~adsrStep;        // +7..+4 => -8..-5

    int shiftForStep = (11 - shift);
    if (shiftForStep < 0) shiftForStep = 0;
    adsrStep <<= shiftForStep;

    int shiftForCounter = (shift - 11);
    if (shiftForCounter < 0) shiftForCounter = 0;
    uint32_t counterIncrement = 0x8000u >> shiftForCounter;

    if (exponential && !decreasing && level > 0x6000)
    {
        if (shift < 10)
            adsrStep /= 4;
        else if (shift >= 11)
            counterIncrement /= 4;
        else
        {
            adsrStep /= 2;
            counterIncrement /= 2;
        }
    }
    else if (exponential && decreasing)
    {
        const int32_t scaled =
            static_cast<int32_t>((static_cast<int64_t>(adsrStep) * level) / 0x8000);

        /* Integer division truncates toward zero, so this scaling reaches ZERO
         * while the level is still audible: with the fixed -8 step Decay and
         * Release use, any level below 0x8000/8 = 4096 gives -0.99.. -> 0, and
         * the envelope then never moves again. A key-off in that band is a
         * voice that plays FOREVER, which on a looping sample means forever
         * out loud -- the radio still going on the main menu long after the
         * demo ended, logged at exactly env=4095, one below the threshold.
         *
         * Keep the step's sign whenever it has any distance left to travel, so
         * an exponential decrease always converges. It costs at most 4095 extra
         * steps (~0.7 s of tail at the release rate that reported this). */
        adsrStep = (scaled == 0 && adsrStep != 0 && level > 0)
                 ? ((adsrStep < 0) ? -1 : 1)
                 : scaled;
    }

    // "Using a step value of all-ones causes the volume to never step, and
    // additionally never saturate" - all-ones means every bit of the
    // (step,shift) register field for this phase is 1.
    uint32_t allOnesMask = hasStepField ? 0x7Fu : 0x1Fu;
    uint32_t fieldBits = hasStepField ? (static_cast<uint32_t>(stepSel) | (static_cast<uint32_t>(shift) << 2))
                                       : static_cast<uint32_t>(shift);
    if (fieldBits != allOnesMask)
    {
        if (counterIncrement < 1) counterIncrement = 1;
    }

    counter += counterIncrement;
    if ((counter & 0x8000u) == 0)
        return false; // no step this 44.1kHz tick

    counter &= 0x7FFFu;
    level += adsrStep;

    // Saturate depending on mode (exact documented rules).
    if (!decreasing)
    {
        if (level > 0x7FFF) level = 0x7FFF;
        if (level < -0x8000) level = -0x8000;
    }
    else if (phaseNegative)
    {
        if (level < -0x8000) level = -0x8000;
        if (level > 0) level = 0;
    }
    else
    {
        if (level < 0) level = 0;
    }
    return true;
}

// ---------------------------------------------------------------------------
// ADSR envelope generator (exact documented shift/step/counter rules)
// ---------------------------------------------------------------------------

void SPUCore::StepAdsr(SPUVoiceState& v)
{
    if (v.envPhase == EnvPhase::Off)
        return;

    int shift = 0;
    int stepSel = 0;      // 0..3, only meaningful for Attack/Sustain
    bool hasStepField = false;
    bool exponential = false;
    bool decreasing = false;

    switch (v.envPhase)
    {
    case EnvPhase::Attack:
        shift = (v.attr.ar >> 2) & 0x1F;
        stepSel = v.attr.ar & 0x3;
        hasStepField = true;
        exponential = (v.attr.a_mode != 0);
        decreasing = false;
        break;
    case EnvPhase::Decay:
        shift = v.attr.dr & 0xF;
        stepSel = 0;
        hasStepField = false;
        exponential = true; // Decay Mode is fixed always-exponential
        decreasing = true;
        break;
    case EnvPhase::Sustain:
        shift = (v.attr.sr >> 2) & 0x1F;
        stepSel = v.attr.sr & 0x3;
        hasStepField = true;
        exponential = (v.attr.s_mode & 1) != 0;
        decreasing = (v.attr.s_mode & 2) != 0; // see s_mode packing note above UnpackAdsr
        break;
    case EnvPhase::Release:
        shift = v.attr.rr & 0x1F;
        stepSel = 0;
        hasStepField = false;
        exponential = (v.attr.r_mode != 0);
        decreasing = true;
        break;
    default:
        return;
    }

    // Plain ADSR never runs in PhaseNegative mode (that concept only exists
    // for the Sweep volume envelope, see StepVolumeSweep()).
    if (!StepGenericEnvelope(v.envLevel, v.envCounter, shift, stepSel, hasStepField,
                              exponential, decreasing, /*phaseNegative=*/false))
        return; // no step this tick

    // Automatic phase transitions.
    switch (v.envPhase)
    {
    case EnvPhase::Attack:
        if (v.envLevel >= 0x7FFF)
        {
            v.envLevel = 0x7FFF;
            v.envPhase = EnvPhase::Decay;
            v.envCounter = 0;
        }
        break;
    case EnvPhase::Decay:
    {
        int32_t sustainLevel = (static_cast<int32_t>(v.attr.sl) + 1) * 0x800;
        if (v.envLevel <= sustainLevel)
        {
            v.envLevel = sustainLevel;
            v.envPhase = EnvPhase::Sustain;
            v.envCounter = 0;
        }
        break;
    }
    default:
        break;
    }
}

// ---------------------------------------------------------------------------
// Left/Right/Master volume Sweep envelope (exact documented shift/step rules,
// shared with ADSR via StepGenericEnvelope() - see psx-spx "Sweep Volume
// Mode"). Direct (fixed) mode is NOT handled here: it is live-mirrored
// inline by the caller every tick (see RenderFrames()), since Direct mode
// has no envelope state of its own to step.
// ---------------------------------------------------------------------------

void SPUCore::StepVolumeSweep(int32_t& curVol, uint32_t& counter, int volMode, int rawRate)
{
    if (volMode == SPU_VOICE_DIRECT16)
        return;

    // SDK-level Sweep mode enum -> hardware Mode/Direction/Phase bits. See
    // libspu.h's SPU_VOICE_LINEARIncN..EXPDec block: N=Normal(Phase=0
    // Positive), R=Reverse(Phase=1 Negative); EXPDec has no N/R distinction
    // because "Phase bit has no effect in Exponential Decrease mode" (psx-spx).
    bool exponential   = (volMode == SPU_VOICE_EXPIncN || volMode == SPU_VOICE_EXPIncR || volMode == SPU_VOICE_EXPDec);
    bool decreasing    = (volMode == SPU_VOICE_LINEARDecN || volMode == SPU_VOICE_LINEARDecR || volMode == SPU_VOICE_EXPDec);
    bool phaseNegative = (volMode == SPU_VOICE_LINEARIncR || volMode == SPU_VOICE_LINEARDecR || volMode == SPU_VOICE_EXPIncR);

    // rawRate packs the documented 7bit (Shift<<2|Step) Sweep rate field,
    // the same convention this core already uses for ar/sr (see PackAdsr's
    // header note) - a documented assumption since SpuVoiceAttr has no
    // dedicated Sweep-rate field of its own.
    int shift = (rawRate >> 2) & 0x1F;
    int stepSel = rawRate & 0x3;

    StepGenericEnvelope(curVol, counter, shift, stepSel, /*hasStepField=*/true,
                         exponential, decreasing, phaseNegative);
}

// ---------------------------------------------------------------------------
// Shared noise generator (one generator for the whole SPU). This is the
// cross-validated Dr. Hell/PCSX-R table-driven waveform used by mature cores.
// ---------------------------------------------------------------------------

void SPUCore::StepSharedNoise()
{
    static const uint8_t kWaveAdd[64] =
    {
        1,0,0,1,0,1,1,0,1,0,0,1,0,1,1,0,
        1,0,0,1,0,1,1,0,1,0,0,1,0,1,1,0,
        0,1,1,0,1,0,0,1,0,1,1,0,1,0,0,1,
        0,1,1,0,1,0,0,1,0,1,1,0,1,0,0,1
    };
    static const uint8_t kFrequencyAdd[5] = { 0, 84, 140, 180, 210 };

    uint32_t noiseClock = static_cast<uint32_t>(m_noiseClock) & 0x3Fu;
    uint32_t level = (0x8000u >> (noiseClock >> 2)) << 16;
    m_noiseCount += 0x10000u + kFrequencyAdd[noiseClock & 3u];
    if ((m_noiseCount & 0xFFFFu) >= kFrequencyAdd[4])
    {
        m_noiseCount += 0x10000u;
        m_noiseCount -= kFrequencyAdd[noiseClock & 3u];
    }
    if (m_noiseCount < level)
        return;

    m_noiseCount %= level;
    m_noiseLevel = (m_noiseLevel << 1) | kWaveAdd[(m_noiseLevel >> 10) & 63u];
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------

#if defined(SH_STAGE11A_TRACEFIX)
// Identical unkeyed ADPCM machines see the same RAM image on each sample:
// voice stepping only reads RAM; reverb writes occur AFTER all voices. Step
// one representative at the original sample cadence, then copy decoder state
// before returning under the core lock. No read is moved across a reverb tick.
static bool SameSilentDecoder(const SPUVoiceState& a,const SPUVoiceState& b)
{
    return a.curAddr == b.curAddr &&
        a.repeatAddr == b.repeatAddr &&
        a.repeatAddrLatchedByBlock == b.repeatAddrLatchedByBlock &&
        a.adpcmHist1 == b.adpcmHist1 &&
        a.adpcmHist2 == b.adpcmHist2 &&
        a.blockSamplePos == b.blockSamplePos &&
        a.blockValid == b.blockValid &&
        a.pitchCounter == b.pitchCounter &&
        a.reachedLoopEnd == b.reachedLoopEnd &&
        a.blockLoopEnd == b.blockLoopEnd &&
        a.forceReleaseOnBlockEnd == b.forceReleaseOnBlockEnd &&
        a.envPhase == b.envPhase &&
        a.envLevel == b.envLevel &&
        a.envCounter == b.envCounter &&
        std::memcmp(a.blockSamples,b.blockSamples,sizeof(a.blockSamples)) == 0 &&
        std::memcmp(a.interpTaps,b.interpTaps,sizeof(a.interpTaps)) == 0;
}
static void CopySilentDecoder(SPUVoiceState& a,const SPUVoiceState& b)
{
    a.curAddr = b.curAddr;
    a.repeatAddr = b.repeatAddr;
    a.repeatAddrLatchedByBlock = b.repeatAddrLatchedByBlock;
    a.adpcmHist1 = b.adpcmHist1;
    a.adpcmHist2 = b.adpcmHist2;
    a.blockSamplePos = b.blockSamplePos;
    a.blockValid = b.blockValid;
    a.pitchCounter = b.pitchCounter;
    a.reachedLoopEnd = b.reachedLoopEnd;
    a.blockLoopEnd = b.blockLoopEnd;
    a.forceReleaseOnBlockEnd = b.forceReleaseOnBlockEnd;
    a.envPhase = b.envPhase;
    a.envLevel = b.envLevel;
    a.envCounter = b.envCounter;
    std::memcpy(a.blockSamples,b.blockSamples,sizeof(a.blockSamples));
    std::memcpy(a.interpTaps,b.interpTaps,sizeof(a.interpTaps));
}
#endif

#ifdef SH_STAGE11A_TRACEFIX
// Sustain and Release never change phase by themselves. Probe the same
// envelope routine at counter zero and just before a tick. If no tick
// can occur or the level is already stationary, commit all counter ticks
// together. End+Mute overwrites this prediction at the decoder boundary.
static bool AdvanceFlatEnvelope(SPUVoiceState& v, unsigned count)
{
    if(v.envPhase==EnvPhase::Off)return true;
    const bool sustain=v.envPhase==EnvPhase::Sustain;
    if((!sustain && v.envPhase!=EnvPhase::Release) || v.envCounter>=0x8000)return false;
    const int shift=sustain?(v.attr.sr>>2)&31:v.attr.rr&31;
    const int sel=sustain?v.attr.sr&3:0;
    const bool exp=sustain?(v.attr.s_mode&1)!=0:v.attr.r_mode!=0;
    const bool dec=!sustain || (v.attr.s_mode&2)!=0;
    int32_t level=v.envLevel;
    uint32_t inc=0;
    const bool tick=StepGenericEnvelope(level,inc,shift,sel,sustain,exp,dec,false);
    if(tick)inc=0x8000;
    const unsigned end=v.envCounter+count*inc;
    if(end>=0x8000) {
        if(!tick) {
            uint32_t probe=0x7fff;
            StepGenericEnvelope(level,probe,shift,sel,sustain,exp,dec,false);
        }
        if(level!=v.envLevel)return false;
    }
    v.envCounter=end&0x7fff;
    return true;
}

static unsigned spanVoices,flatVoices;
extern "C" void old_spu_span_counts(unsigned *spans,unsigned *flat)
{
    *spans=__atomic_load_n(&spanVoices,__ATOMIC_RELAXED);
    *flat=__atomic_load_n(&flatVoices,__ATOMIC_RELAXED);
}
static unsigned roomBlocks,groupFrames,octetFrames;
extern "C" unsigned old_spu_octet_frames()
{
    return __atomic_load_n(&octetFrames,__ATOMIC_RELAXED);
}
extern "C" unsigned old_spu_group_frames()
{
    return __atomic_load_n(&groupFrames,__ATOMIC_RELAXED);
}
extern "C" unsigned old_spu_room_blocks(void)
{
    return __atomic_load_n(&roomBlocks,__ATOMIC_RELAXED);
}
static unsigned blockMixer, blockVoices, blockSilent;
extern "C" void old_spu_mixer(unsigned enabled)
{
    __atomic_store_n(&blockMixer,enabled,__ATOMIC_RELEASE);
}
extern "C" void old_spu_counts(unsigned *direct,unsigned *silent)
{
    *direct=__atomic_load_n(&blockVoices,__ATOMIC_RELAXED);
    *silent=__atomic_load_n(&blockSilent,__ATOMIC_RELAXED);
}

// Only move reads ahead of reverb when all eight write taps wrap inside
// the work area. Larger custom offsets can wrap twice in MemoryHalfwordIndex.
static unsigned ReadOnlyPrefix(const PsyX_SPUReverb::Reverb& rv)
{
    if(!rv.GetMasterEnable())return kSpuRamSize;
    const unsigned base=rv.GetBaseAddressRaw()*8u;
    const auto& r=rv.GetRegisters();
    for(unsigned tap : {r.mLSAME,r.mRSAME,r.mLDIFF,r.mRDIFF,
                        r.mLAPF1,r.mRAPF1,r.mLAPF2,r.mRAPF2})
        if(tap*8u>kSpuRamSize-base)return 0;
    return base;
}

static unsigned liteBlocks, liteVoices, quarterVoices,eighthVoices,changingVoices;
extern "C" unsigned old_spu_changing_voices()
{
    return __atomic_load_n(&changingVoices,__ATOMIC_RELAXED);
}
extern "C" unsigned old_spu_eighth_voices()
{
    return __atomic_load_n(&eighthVoices,__ATOMIC_RELAXED);
}
extern "C" unsigned old_spu_quarter_voices()
{
    return __atomic_load_n(&quarterVoices,__ATOMIC_RELAXED);
}
extern "C" void old_spu_lite_counts(unsigned *blocks,unsigned *voices)
{
    *blocks=__atomic_load_n(&liteBlocks,__ATOMIC_RELAXED);
    *voices=__atomic_load_n(&liteVoices,__ATOMIC_RELAXED);
}

// Mode 5 keeps the same Gaussian curve and ADPCM phase. Store each phase
// in two contiguous halfword pairs for ARM11 dual signed multiply-add.
// Each dot product fits int32. Rounding once instead of four times differs
// by 0..3 units, so subtract the mean bias. The final voice sample uses
// the original rounding for exact OUTX and subsequent modulation.
struct PackedGaussian {
    struct Pair { unsigned a,b; } phase[256];
    constexpr PackedGaussian():phase{} {
        for(int i=0;i<256;i++) {
            phase[i].a=uint16_t(s_gaussTable[255-i]) | (unsigned(uint16_t(s_gaussTable[511-i]))<<16);
            phase[i].b=uint16_t(s_gaussTable[256+i]) | (unsigned(uint16_t(s_gaussTable[i]))<<16);
        }
    }
};
static constexpr PackedGaussian packedGauss{};
static inline int BusSample(const int16_t* taps,unsigned i,bool packed)
{
    if(!packed)
        return ((s_gaussTable[255-i]*taps[0])>>15)
             + ((s_gaussTable[511-i]*taps[1])>>15)
             + ((s_gaussTable[256+i]*taps[2])>>15)
             + ((s_gaussTable[i]*taps[3])>>15);
#if defined(__arm__) && defined(__ARM_FEATURE_SIMD32)
    const unsigned a=uint16_t(taps[0])|(unsigned(uint16_t(taps[1]))<<16);
    const unsigned b=uint16_t(taps[2])|(unsigned(uint16_t(taps[3]))<<16);
    int sum;
    asm("smuad %0, %1, %2" : "=r"(sum) : "r"(a),"r"(packedGauss.phase[i].a));
    asm("smlad %0, %1, %2, %3" : "=r"(sum) : "r"(b),"r"(packedGauss.phase[i].b),"r"(sum));
#else
    const auto& c=packedGauss.phase[i];
    int sum=int16_t(c.a)*taps[0]+int16_t(c.a>>16)*taps[1]
           +int16_t(c.b)*taps[2]+int16_t(c.b>>16)*taps[3];
#endif
    // Average floor error tends to zero for silence, so special-case it.
    return sum ? ((sum-49152)>>15) : 0;
}

// A 22.05 kHz voice bus cannot carry bright material above 11 kHz.
// Leave unclassified attacks and bright/noisy ADPCM on the original
// path. First-difference magnitude is a proxy for high-band content,
// available at block granularity without a second decode.
static bool NeedsFullRate(const SPUVoiceState& v,unsigned step)
{
    if(step>kPitchUnity)return true;
    if(step<=kPitchUnity/2)return false;
    if(!v.blockValid)return true;
    unsigned level=0,difference=0;
    for(int i=1;i<kAdpcmBlockSamples;i++) {
        const int x=v.blockSamples[i], d=x-v.blockSamples[i-1];
        level+=x<0?-x:x;
        difference+=d<0?-d:d;
    }
    // Both sides fit in 32 bits (27*65535*1024 at worst).
    return difference*(step>>2)>level*(kPitchUnity>>2);
}

// Reserve the 11.025 kHz bus for low-band, already-decoded voices.
// Reject large pitch and rough blocks, including transients. The maximum
// product of difference and pitch is 27*65535*2048, below UINT32_MAX.
static bool LowBand(const SPUVoiceState& v,unsigned step,unsigned divisor)
{
    if(step>kPitchUnity || !v.blockValid)return false;
    unsigned level=0,difference=0;
    for(int i=1;i<kAdpcmBlockSamples;i++) {
        const int x=v.blockSamples[i], d=x-v.blockSamples[i-1];
        level+=x<0?-x:x;
        difference+=d<0?-d:d;
    }
    return level && difference*(step>>1)<=level*(kPitchUnity/divisor);
}

// Resample the sum rather than every voice. The sparse pass seeds the
// odd slots before the ordinary half-rate pass. Include an exact first
// sample for a seamless transition between blocks.
// Upsample the dry/wet stereo buses once before the ordinary 44.1 kHz
// master and reverb stages. Preserve end-of-block state even if the next
// block changes mixer, enables pitch modulation or requests split output.
#include "OldEnvelope.inc"

template<int stride>
uint32_t SPUCore::MixSteadyBus(Bus* bus,int frames,uint32_t skip,unsigned limit,bool packed,bool seeded,unsigned *varyingCount)
{
    if(frames<16 || frames%stride)return 0;
    uint32_t taken=0;
    for(int vi=0;vi<kNumVoices;vi++) {
        const unsigned bit=1u<<vi;
        if(skip&bit)continue;
        auto& v=m_voices[vi];
        if(v.noiseMode || v.pitchModEnable || (vi+1<kNumVoices && m_voices[vi+1].pitchModEnable) ||
           v.ovrPcm || v.attr.volmode.left!=SPU_VOICE_DIRECT16 ||
           v.attr.volmode.right!=SPU_VOICE_DIRECT16 || !v.envLevel)continue;
        const unsigned step=v.attr.pitch;
        if(!step || (stride>=4?!LowBand(v,step,stride==8?14:6):NeedsFullRate(v,step)))continue;
        // Never reorder an ADPCM fetch across a possible work RAM write.
        const unsigned end=v.pitchCounter+step*frames;
        const unsigned span=((end/kPitchUnity+27)/28)*kAdpcmBlockBytes;
        if(span>limit || v.curAddr>limit-span || v.repeatAddr>limit-span)continue;
        const bool varying=!AdvanceFlatEnvelope(v,frames);
        if(varying) {
            if(!varyingCount)continue;
            ++*varyingCount;
        }
        if(!taken && !seeded)std::memset(bus,0,frames*sizeof(*bus));
        taken|=bit;
        const int32_t left=v.curVolL=int32_t(v.attr.volume.left)*2;
        const int32_t right=v.curVolR=int32_t(v.attr.volume.right)*2;
        v.attr.volumex.left=SaturateS16(left);
        v.attr.volumex.right=SaturateS16(right);
        const bool wet=v.reverbSend;
        int16_t raw[4+kAdpcmBlockSamples];
        for(int i=0;i<4;i++)raw[i]=v.interpTaps[3-i];
        unsigned available=v.blockValid?kAdpcmBlockSamples-v.blockSamplePos:0;
        if(available)std::memcpy(raw+4,v.blockSamples+v.blockSamplePos,available*sizeof(int16_t));
        unsigned phase=v.pitchCounter;
        int32_t sample=0;
        OldEnvelope envelope;
        for(int f=0;f<frames;f+=f?stride:stride-1) {
            const unsigned advance=f==0?1:f==stride-1?stride-1:stride;
            // Envelope and key-off are still clocked at 44.1 kHz. A forced
            // release resets the counter on the actual block crossing.
            unsigned ticks=advance;
            phase+=advance*step;
            if(phase/kPitchUnity>available) {
                std::memmove(raw,raw+available,4*sizeof(int16_t));
                phase-=available*kPitchUnity;
                const bool mute=v.blockValid && v.blockLoopEnd && v.forceReleaseOnBlockEnd;
                v.blockSamplePos=kAdpcmBlockSamples;
                ShiftInNextRawSample(v,vi);
                if(mute) {
                    // End+Mute may have fired on the intervening 44.1k
                    // tick. Release at zero stays silent but the counter
                    // must still include that tick.
                    unsigned earlier=0;
                    while(earlier+1<advance && phase>=kPitchUnity+(earlier+1)*step)++earlier;
                    if(varying)ticks=earlier+1;
                    else AdvanceFlatEnvelope(v,frames-f+earlier);
                }
                v.blockSamplePos=0;
                available=kAdpcmBlockSamples;
                std::memcpy(raw+4,v.blockSamples,sizeof(v.blockSamples));
            }
            if(varying && !envelope.advance(v,ticks))for(unsigned n=0;n<ticks;n++)StepAdsr(v);
            if(!v.envLevel){sample=0;continue;}
            const int16_t *taps=raw+phase/kPitchUnity;
            const unsigned i=(phase>>4)&255;
            const int32_t value=BusSample(taps,i,packed && f+1<frames);
            sample=(value*v.envLevel)>>15;
            const int32_t l=(int64_t(sample)*left)>>15;
            const int32_t r=(int64_t(sample)*right)>>15;
            bus[f].l+=l;bus[f].r+=r;
            if(wet){bus[f].wetL+=l;bus[f].wetR+=r;}
        }
        const unsigned consumed=phase/kPitchUnity;
        v.blockSamplePos+=consumed;
        v.pitchCounter=phase%kPitchUnity;
        for(int i=0;i<4;i++)v.interpTaps[3-i]=raw[consumed+i];
        v.attr.envx=int16_t(v.envLevel);
        v.lastOutX=SaturateS16(sample);
    }
    if(taken || seeded) {
        // Four-point midpoint interpolation in the interior, linear at
        // the two boundaries. Even a full set of voices fits in int32_t.
        auto midpoint=[](int a,int b,int c,int d){return (9*(b+c)-a-d+8)>>4;};
        auto edge=[](int a,int b){return (a+b+1)>>1;};
        if(stride==8) {
            // Complete the quarter-rate grid once for the combined bass bus.
            const Bus& a=bus[0];const Bus& b=bus[7];
            auto first=[](int x,int y){return (4*x+3*y)/7;};
            bus[3]={first(a.l,b.l),first(a.r,b.r),first(a.wetL,b.wetL),first(a.wetR,b.wetR)};
            for(int f=11;f<frames;f+=8) {
                const Bus& u=bus[f-4];const Bus& v=bus[f+4];
                if(f==11 || f+12>=frames)
                    bus[f]={edge(u.l,v.l),edge(u.r,v.r),edge(u.wetL,v.wetL),edge(u.wetR,v.wetR)};
                else {
                    const Bus& p=bus[f-12];const Bus& q=bus[f+12];
                    bus[f]={midpoint(p.l,u.l,v.l,q.l),midpoint(p.r,u.r,v.r,q.r),
                            midpoint(p.wetL,u.wetL,v.wetL,q.wetL),midpoint(p.wetR,u.wetR,v.wetR,q.wetR)};
                }
            }
            return taken;
        }
        if(stride==4) {
            auto first=[](int a,int b){return (2*a+b)/3;};
            const Bus& a=bus[0];const Bus& b=bus[3];
            bus[1]={first(a.l,b.l),first(a.r,b.r),first(a.wetL,b.wetL),first(a.wetR,b.wetR)};
            for(int f : {5,frames-3}) {
                const Bus& u=bus[f-2];const Bus& v=bus[f+2];
                bus[f]={edge(u.l,v.l),edge(u.r,v.r),edge(u.wetL,v.wetL),edge(u.wetR,v.wetR)};
            }
            for(int f=9;f<frames-3;f+=4) {
                const Bus& u=bus[f-6];const Bus& v=bus[f-2];
                const Bus& w=bus[f+2];const Bus& z=bus[f+6];
                bus[f]={midpoint(u.l,v.l,w.l,z.l),midpoint(u.r,v.r,w.r,z.r),
                        midpoint(u.wetL,v.wetL,w.wetL,z.wetL),midpoint(u.wetR,v.wetR,w.wetR,z.wetR)};
            }
            return taken;
        }
        for(int f : {2,frames-2}) {
            const Bus& a=bus[f-1];const Bus& b=bus[f+1];
            bus[f]={edge(a.l,b.l),edge(a.r,b.r),edge(a.wetL,b.wetL),edge(a.wetR,b.wetR)};
        }
        for(int f=4;f<frames-2;f+=2) {
            const Bus& a=bus[f-3];const Bus& b=bus[f-1];
            const Bus& c=bus[f+1];const Bus& d=bus[f+3];
            bus[f]={midpoint(a.l,b.l,c.l,d.l),midpoint(a.r,b.r,c.r,d.r),
                    midpoint(a.wetL,b.wetL,c.wetL,d.wetL),midpoint(a.wetR,b.wetR,c.wetR,d.wetR)};
        }
    }
    return taken;
}
#endif

void SPUCore::RenderFrames(int16_t* outInterleavedLR, int frameCount, SplitOutput* split)
{
    uint32_t frozenVoices = 0;
#if defined(SH_STAGE11A_TRACEFIX)
    uint32_t silentAdvanceVoices = 0, silentEligibleVoices = 0;
    uint32_t silentGroupedVoices = 0;
    unsigned silentParent[kNumVoices] = {};
    uint32_t silentSteps[kNumVoices] = {};
    const bool silentFastEnabled = game_spu_silent_fast_enabled() != 0;
#endif
    if (frameCount > 0 && !split)
    {
        for (int vi = 0; vi < kNumVoices; ++vi)
        {
            SPUVoiceState& v = m_voices[vi];
            // libsd stops unused voices in Release with RR=0. At zero level
            // and shift <=11, each envelope tick adds 0x8000 then masks it
            // off, leaving both level and counter unchanged. Preserve that
            // Release phase rather than normalizing it to Off.
            const bool frozenEnvelope = v.envPhase == EnvPhase::Off ||
                (v.envPhase == EnvPhase::Release && v.envLevel == 0 && (v.attr.rr & 31) <= 11);
#if defined(SH_STAGE11A_TRACEFIX)
            // RR<=11 at level zero leaves the low 15 envelope-counter bits
            // unchanged, for linear AND exponential release. Decode may set
            // Release/level=0/counter=0 on End+Mute; this remains stationary.
            // PMON and sweeps fall back; split taps use the original path.
            const bool silentEligible = v.attr.pitch != 0 && v.envLevel == 0 &&
                frozenEnvelope && (v.attr.rr & 31) <= 11 && v.envCounter < 0x8000u &&
                !v.pitchModEnable && v.attr.volmode.left == SPU_VOICE_DIRECT16 &&
                v.attr.volmode.right == SPU_VOICE_DIRECT16;
            if (silentEligible) silentEligibleVoices |= 1u << vi;
            if ((v.attr.pitch == 0 || (silentFastEnabled && silentEligible)) && frozenEnvelope &&
#else
            if (v.attr.pitch == 0 && frozenEnvelope &&
#endif
                v.attr.volmode.left == SPU_VOICE_DIRECT16 &&
                v.attr.volmode.right == SPU_VOICE_DIRECT16)
            {
                v.curVolL = static_cast<int32_t>(v.attr.volume.left) * 2;
                v.curVolR = static_cast<int32_t>(v.attr.volume.right) * 2;
                v.attr.volumex.left = SaturateS16(v.curVolL);
                v.attr.volumex.right = SaturateS16(v.curVolR);
                v.attr.envx = 0;
                v.lastOutX = 0;
#if defined(SH_STAGE11A_TRACEFIX)
                if (v.attr.pitch != 0)
                {
                    silentAdvanceVoices |= 1u << vi;
                    silentSteps[vi] = ResolveVoiceStep(v, vi, 0);
                }
                else
#endif
                frozenVoices |= 1u << vi;
            }
        }
    }

#if defined(SH_3DS_GAME) && !defined(SH_STAGE11A_LIFETIME)
    static unsigned profile_phase;
    const int profile_frame = game_prof_enabled && frameCount > 0 ?
        (int)((profile_phase++ * 73u) % (unsigned)frameCount) : -1;
#endif
#if defined(SH_STAGE11A_TRACEFIX)
    for (unsigned vi=0;vi<kNumVoices;vi++) if ((silentAdvanceVoices & (1u<<vi)) &&
        !m_voices[vi].everKeyedOn && !m_voices[vi].ovrPcm)
    {
        for (unsigned parent=0;parent<vi;parent++) if ((silentAdvanceVoices & (1u<<parent)) &&
            !m_voices[parent].everKeyedOn && !m_voices[parent].ovrPcm &&
            silentSteps[vi] == silentSteps[parent] && SameSilentDecoder(m_voices[vi],m_voices[parent]))
        {
            silentParent[vi]=parent;silentGroupedVoices |= 1u<<vi;
            silentAdvanceVoices &= ~(1u<<vi);frozenVoices |= 1u<<vi;break;
        }
    }
    game_spu_silent_fast_observe(silentEligibleVoices, silentAdvanceVoices | silentGroupedVoices, silentGroupedVoices,
                                frameCount > 0 ? (unsigned)frameCount : 0);
#endif
    // Old 3DS: accumulate direct voices in voice order across a whole NDSP
    // block. Noise, PMON chains, sweep and RAM aliases keep sample order.
    Bus bus[512];
    bool mixed=false;
#ifdef SH_STAGE11A_TRACEFIX
    const unsigned requested=__atomic_load_n(&blockMixer,__ATOMIC_ACQUIRE);
    const bool roomMixer=requested>=4 && requested<=9;
    const unsigned mixer=roomMixer?3:requested;
#if defined(SH_SPU_ROOM_SPECIALIZATION)
    bool room=false;
    const bool shortRoom=requested>=6 && !split && m_cdQueue.empty();
    if(roomMixer && frameCount>0) {
        const auto& preset=PsyX_SPUReverb::GetPreset(PsyX_SPUReverb::PresetId::Room);
        // Verify the live register image, not just the requested mode.
        room=m_reverb.GetBaseAddressRaw()*8u==kSpuRamSize-preset.workAreaBytes &&
             std::memcmp(&m_reverb.GetRegisters(),&preset.regs,sizeof(preset.regs))==0;
        if(room)__atomic_fetch_add(&roomBlocks,1u,__ATOMIC_RELAXED);
    }
#endif
    if(!split && frameCount>0 && frameCount<=512 && mixer) {
        const unsigned limit=ReadOnlyPrefix(m_reverb);
        unsigned direct=0,silent=0,flatCount=0;
        if(mixer==3) {
            const uint32_t skip=frozenVoices|silentAdvanceVoices;
            // Leave mode 6 in charge while XA is queued. Retain the full
            // output and envelope clock for every mode.
            unsigned changing=0;
            unsigned *counter=requested>=7 && m_cdQueue.empty()?&changing:nullptr;
            const uint32_t bass=counter ? MixSteadyBus<8>(bus,frameCount,skip,limit,false,false):0;
            if(bass)__atomic_fetch_add(&eighthVoices,__builtin_popcount(bass),__ATOMIC_RELAXED);
            const uint32_t quarter=requested>=6 ? bass|MixSteadyBus<4>(bus,frameCount,skip|bass,limit,false,bass!=0,counter):0;
            if(quarter)__atomic_fetch_add(&quarterVoices,__builtin_popcount(quarter),__ATOMIC_RELAXED);
            const uint32_t half=quarter|MixSteadyBus<2>(bus,frameCount,skip|quarter,limit,requested==5,quarter!=0,counter);
            frozenVoices|=half;
            mixed=half!=0;
            direct=__builtin_popcount(half);
            flatCount=direct-changing;
            if(changing)__atomic_fetch_add(&changingVoices,changing,__ATOMIC_RELAXED);
            __atomic_fetch_add(&liteBlocks,1u,__ATOMIC_RELAXED);
            __atomic_fetch_add(&liteVoices,direct,__ATOMIC_RELAXED);
        }
        for(int vi=0;vi<kNumVoices;++vi) {
            const unsigned bit=1u<<vi;
            if(frozenVoices&bit)continue;
            auto& v=m_voices[vi];
            if(v.pitchModEnable || (vi+1<kNumVoices && m_voices[vi+1].pitchModEnable) ||
               v.noiseMode || v.ovrPcm || v.attr.volmode.left!=SPU_VOICE_DIRECT16 ||
               v.attr.volmode.right!=SPU_VOICE_DIRECT16)continue;
            const unsigned step=ResolveVoiceStep(v,vi,0);
            const unsigned end=v.pitchCounter+step*frameCount;
            // Each jump is either to the original repeat address or to a
            // loop start encountered on one of the two bounded read paths.
            const unsigned span=((end/kPitchUnity+27)/28)*kAdpcmBlockBytes;
            if(span>limit || v.curAddr>limit-span || v.repeatAddr>limit-span)continue;
            frozenVoices|=bit;
            if(silentAdvanceVoices&bit) {
                unsigned n=end/kPitchUnity;
                v.pitchCounter=end%kPitchUnity;
                // Only the final four raw samples survive in interpTaps.
                // Still execute every block transition, including End+Mute.
                while(n) {
                    if(n>4 && v.blockValid && v.blockSamplePos<kAdpcmBlockSamples) {
                        unsigned skip=std::min(n-4,unsigned(kAdpcmBlockSamples-v.blockSamplePos));
                        v.blockSamplePos+=skip;
                        n-=skip;
                    } else {
                        ShiftInNextRawSample(v,vi);
                        --n;
                    }
                }
                ++silent;
                continue;
            }
            if(!mixed){std::memset(bus,0,frameCount*sizeof(Bus));mixed=true;}
            ++direct;
            v.curVolL=int32_t(v.attr.volume.left)*2;
            v.curVolR=int32_t(v.attr.volume.right)*2;
            v.attr.volumex.left=SaturateS16(v.curVolL);
            v.attr.volumex.right=SaturateS16(v.curVolR);
            int32_t sample=0;
            if(mixer==2 || mixer==3) {
                // raw[0..3] is the history in playback order. Walk the
                // decoded block by phase, without shifting four taps on
                // every sample. Decode only on the exact crossing tick.
                int16_t raw[4+kAdpcmBlockSamples];
                for(int i=0;i<4;i++)raw[i]=v.interpTaps[3-i];
                unsigned available=v.blockValid?kAdpcmBlockSamples-v.blockSamplePos:0;
                if(available)std::memcpy(raw+4,v.blockSamples+v.blockSamplePos,available*sizeof(int16_t));
                unsigned phase=v.pitchCounter;
                bool flat=AdvanceFlatEnvelope(v,frameCount);
                flatCount+=flat;
                for(int f=0;f<frameCount;++f) {
                    phase+=step;
                    if(phase/kPitchUnity>available) {
                        // At most four raw samples per tick, versus 28 in
                        // a fresh block. Carry even a short initial tail.
                        std::memmove(raw,raw+available,4*sizeof(int16_t));
                        phase-=available*kPitchUnity;
                        const bool mute=v.blockValid && v.blockLoopEnd && v.forceReleaseOnBlockEnd;
                        v.blockSamplePos=kAdpcmBlockSamples;
                        ShiftInNextRawSample(v,vi);
                        if(mute)flat=AdvanceFlatEnvelope(v,frameCount-f);
                        v.blockSamplePos=0;
                        available=kAdpcmBlockSamples;
                        std::memcpy(raw+4,v.blockSamples,sizeof(v.blockSamples));
                    }
                    if(!flat)StepAdsr(v);
                    if(!v.envLevel){sample=0;continue;}
                    const int16_t* taps=raw+phase/kPitchUnity;
                    const unsigned i=(phase>>4)&255;
                    // Round each term separately, exactly like GaussInterpolate.
                    const int32_t value=BusSample(taps,i,requested==5 && f+1<frameCount);
                    sample=(value*v.envLevel)>>15;
                    const int32_t l=(int64_t(sample)*v.curVolL)>>15;
                    const int32_t r=(int64_t(sample)*v.curVolR)>>15;
                    bus[f].l+=l;bus[f].r+=r;
                    if(v.reverbSend){bus[f].wetL+=l;bus[f].wetR+=r;}
                }
                const unsigned consumed=phase/kPitchUnity;
                v.blockSamplePos+=consumed;
                v.pitchCounter=phase%kPitchUnity;
                for(int i=0;i<4;i++)v.interpTaps[3-i]=raw[consumed+i];
            } else for(int f=0;f<frameCount;++f) {
                v.pitchCounter+=step;
                while(v.pitchCounter>=kPitchUnity) {
                    ShiftInNextRawSample(v,vi);
                    v.pitchCounter-=kPitchUnity;
                }
                StepAdsr(v);
                sample=(GaussInterpolate(v.interpTaps,(v.pitchCounter>>4)&255)*v.envLevel)>>15;
                const int32_t l=(int64_t(sample)*v.curVolL)>>15;
                const int32_t r=(int64_t(sample)*v.curVolR)>>15;
                bus[f].l+=l;bus[f].r+=r;
                if(v.reverbSend){bus[f].wetL+=l;bus[f].wetR+=r;}
            }
            v.attr.envx=int16_t(v.envLevel);
            v.lastOutX=SaturateS16(sample);
        }
        if(mixer==2 || mixer==3) {
            __atomic_fetch_add(&spanVoices,direct,__ATOMIC_RELAXED);
            __atomic_fetch_add(&flatVoices,flatCount,__ATOMIC_RELAXED);
        }
        __atomic_fetch_add(&blockVoices,direct,__ATOMIC_RELAXED);
        __atomic_fetch_add(&blockSilent,silent,__ATOMIC_RELAXED);
    }
#endif
    // Iterate the residual voices only. A hole still disconnects PMON.
    const unsigned residual=((1u<<kNumVoices)-1) & ~frozenVoices;
#if defined(SH_STAGE11A_TRACEFIX) && defined(SH_SPU_ROOM_GROUP)
    // All voices have been rendered in order or are known silent. No
    // residual RAM readers, XA or sweeps may interleave this output pass.
    if((requested==8 || requested==9) && room && shortRoom && mixed && !residual && !m_muted &&
       !(frameCount&3) && !(m_reverb.GroupPhase()&3) &&
       m_masterVolModeL==SPU_VOICE_DIRECT16 && m_masterVolModeR==SPU_VOICE_DIRECT16) {
        m_curMasterVolL=int32_t(m_masterVolL)*2;
        m_curMasterVolR=int32_t(m_masterVolR)*2;
        // Preserve the shared noise state on every handoff. With a zero
        // fractional increment and no clock edge, the counter is affine.
        const unsigned level=(0x8000u>>((m_noiseClock&63u)>>2))<<16;
        const unsigned step=(m_noiseCount&0xffffu)>=210?0x20000u:0x10000u;
        if(!(m_noiseClock&3) && m_noiseCount<level && step*frameCount<level-m_noiseCount)
            m_noiseCount+=step*frameCount;
        else for(int f=0;f<frameCount;f++)StepSharedNoise();
        const bool eight=requested==9 && !(frameCount&7) && !(m_reverb.GroupPhase()&7)
                         && !(m_reverb.GetCurrentAddress()&3);
        const int stride=eight?8:4;
        for(int f=0;f<frameCount;f+=stride) {
            int32_t l[8],r[8],wl=0,wr=0;
            for(int j=0;j<stride;j++) {
                wl+=SaturateS16(bus[f+j].wetL);
                wr+=SaturateS16(bus[f+j].wetR);
            }
            if(eight)m_reverb.ProcessRoomEight(m_ram,kSpuRamSize,wl>>3,wr>>3,l,r);
            else m_reverb.ProcessRoomGroup(m_ram,kSpuRamSize,wl>>2,wr>>2,l,r);
            if(outInterleavedLR)for(int j=0;j<stride;j++) {
                const int a=SaturateS16(bus[f+j].l+l[j]);
                const int b=SaturateS16(bus[f+j].r+r[j]);
                outInterleavedLR[2*(f+j)]=SaturateS16((int64_t(a)*m_curMasterVolL)>>15);
                outInterleavedLR[2*(f+j)+1]=SaturateS16((int64_t(b)*m_curMasterVolR)>>15);
            }
        }
        if(eight)__atomic_fetch_add(&octetFrames,frameCount,__ATOMIC_RELAXED);
        __atomic_fetch_add(&groupFrames,frameCount,__ATOMIC_RELAXED);
    } else
#endif
    for (int f = 0; f < frameCount; ++f)
    {
#if defined(SH_3DS_GAME) && !defined(SH_STAGE11A_LIFETIME)
        uint64_t profile_voice = f == profile_frame ? game_prof_clock() : 0;
#endif

        // One shared noise-generator tick per output frame, regardless of
        // how many (if any) voices currently have NON set - see
        // StepSharedNoise()/IsNoiseGeneratorImplemented().
        StepSharedNoise();

        int64_t mixL=mixed?bus[f].l:0, mixR=mixed?bus[f].r:0;
        int64_t reverbInL=mixed?bus[f].wetL:0, reverbInR=mixed?bus[f].wetR:0;
        int32_t prevVoiceOutX=0;
        for(unsigned mask=residual;mask;mask&=mask-1) {
            const int vi=__builtin_ctz(mask);
            if(((1u<<vi)>>1)&frozenVoices)prevVoiceOutX=0;
            SPUVoiceState& v = m_voices[vi];
#if defined(SH_STAGE11A_TRACEFIX)
            if (silentAdvanceVoices & (1u << vi))
            {
                // Same pitch ticks, raw-sample shifts, decoder history,
                // loop/repeat/ENDX and reverb/RAM chronology as the reference.
                // Gaussian interpolation has no state; zero envelope makes
                // interpolation/noise/pan/reverb-send contributions exactly 0.
                v.pitchCounter += silentSteps[vi];
                while (v.pitchCounter >= kPitchUnity)
                {
                    ShiftInNextRawSample(v, vi);
                    v.pitchCounter -= kPitchUnity;
                }
                prevVoiceOutX = 0;
                continue;
            }
#endif

            // Hardware always keeps decoding/advancing every voice
            // regardless of key state (ENDX/IRQ can still fire on a keyed-
            // off voice) - see psx-spx: "even if the ADSR pattern has
            // finished the Release period". We mirror that: the pitch
            // counter and ADPCM decoder always run - even for Noise-mode
            // voices, whose ADPCM/loop/ENDX bookkeeping is identical to a
            // normal voice - only the ADSR envelope generator is gated by
            // envPhase, which naturally zeroes the voice's audible
            // contribution once Off/level==0.
            int32_t interpolated = StepVoiceOneSample(v, vi, prevVoiceOutX);
            StepAdsr(v);

            // Noise mode (NON): substitute the shared noise generator's
            // current level for this tick's ADPCM/Gaussian sample. The
            // ADPCM decode above still ran unconditionally (see comment).
            int32_t rawSample = v.noiseMode ? static_cast<int16_t>(m_noiseLevel) : interpolated;

            int32_t envScaled = (rawSample * v.envLevel) >> 15;

            // VxOUTX: saturated post-ADSR, pre-L/R-volume sample, consumed
            // by the NEXT voice's PMON pitch-modulation factor (see
            // StepVoiceOneSample()) and exposed via GetVoiceLastOutputX().
            int32_t outX = SaturateS16(envScaled);
            v.lastOutX = outX;
            prevVoiceOutX = outX;

            // Left/Right volume: Direct mode is a live mirror of the fixed
            // register (matches hardware always reading the current
            // register value); Sweep mode evolves the envelope by one tick
            // via StepVolumeSweep() (see SPUVoiceState::curVolL/R doc).
            // Fixed (direct) volume register stores volume/2 in
            // -0x4000..0x3FFF, actual multiplier is regVal*2 in
            // -0x8000..0x7FFE (see psx-spx "Voice Volume Left/Right").
            if (v.attr.volmode.left == SPU_VOICE_DIRECT16)
                v.curVolL = static_cast<int32_t>(v.attr.volume.left) * 2;
            else
                StepVolumeSweep(v.curVolL, v.sweepCounterL, v.attr.volmode.left, v.attr.volume.left);

            if (v.attr.volmode.right == SPU_VOICE_DIRECT16)
                v.curVolR = static_cast<int32_t>(v.attr.volume.right) * 2;
            else
                StepVolumeSweep(v.curVolR, v.sweepCounterR, v.attr.volmode.right, v.attr.volume.right);

            v.attr.volumex.left  = SaturateS16(v.curVolL);
            v.attr.volumex.right = SaturateS16(v.curVolR);
            v.attr.envx = static_cast<int16_t>(v.envLevel);

            /* Pre-pan mono tap for the spatialiser: the exact sample the mix
             * below is about to pan, so the two can never disagree. */
            if (split && split->voiceMono[vi])
                split->voiceMono[vi][f] = SaturateS16(envScaled);

            int32_t voiceL = static_cast<int32_t>((static_cast<int64_t>(envScaled) * v.curVolL) >> 15);
            int32_t voiceR = static_cast<int32_t>((static_cast<int64_t>(envScaled) * v.curVolR) >> 15);
            mixL += voiceL;
            mixR += voiceR;
            if (v.reverbSend)
            {
                reverbInL += voiceL;
                reverbInR += voiceR;
            }
        }

#if defined(SH_3DS_GAME) && !defined(SH_STAGE11A_LIFETIME)
        if (f == profile_frame) game_prof_audio_add(GP_SPU_VOICES,
            (game_prof_clock() - profile_voice) * frameCount);
#endif
        if (m_muted)
        {
            mixL = 0;
            mixR = 0;
            reverbInL = 0;
            reverbInR = 0;
        }

        // CD Audio input (post CD volume), matching the mixer path described
        // for 1F801DB0h CD Audio Input Volume. Missing input is silence.
        if (m_cdEnable)
        {
            CdFrame cd = { 0, 0 };
            if (!m_cdQueue.empty())
            {
                cd = m_cdQueue.front();
                m_cdQueue.pop_front();
                m_lastCdFrame = cd;
            }
            const int32_t xaL = static_cast<int32_t>(
                (static_cast<int64_t>(cd.l) * m_xaMasterGainQ16) >> 16);
            const int32_t xaR = static_cast<int32_t>(
                (static_cast<int64_t>(cd.r) * m_xaMasterGainQ16) >> 16);
            int32_t cdL = static_cast<int32_t>((static_cast<int64_t>(xaL) * m_cdVolL) >> 15);
            int32_t cdR = static_cast<int32_t>((static_cast<int64_t>(xaR) * m_cdVolR) >> 15);
            if (split && split->cdLR)
            {
                split->cdLR[f * 2 + 0] = SaturateS16(cdL);
                split->cdLR[f * 2 + 1] = SaturateS16(cdR);
            }
            mixL += cdL;
            mixR += cdR;
            nativeCdNonzero += (cdL != 0) + (cdR != 0);
            uint32_t cdPeakL = cdL < 0 ? -cdL : cdL;
            uint32_t cdPeakR = cdR < 0 ? -cdR : cdR;
            if (cdPeakL > nativeCdPeak) nativeCdPeak = cdPeakL;
            if (cdPeakR > nativeCdPeak) nativeCdPeak = cdPeakR;

            if (m_cdReverb)
            {
                reverbInL += cdL;
                reverbInR += cdR;
            }
        }

        else if (split && split->cdLR)
        {
            split->cdLR[f * 2 + 0] = 0;
            split->cdLR[f * 2 + 1] = 0;
        }

        int32_t reverbOutL = 0;
        int32_t reverbOutR = 0;
#if defined(SH_3DS_GAME) && !defined(SH_STAGE11A_LIFETIME)
        uint64_t profile_reverb = f == profile_frame ? game_prof_clock() : 0;
#endif
        const int32_t wetL=SaturateS16(static_cast<int32_t>(reverbInL));
        const int32_t wetR=SaturateS16(static_cast<int32_t>(reverbInR));
#if defined(SH_STAGE11A_TRACEFIX) && defined(SH_SPU_ROOM_SPECIALIZATION)
        if(room && shortRoom)
            m_reverb.ProcessRoomLite(m_ram,kSpuRamSize,wetL,wetR,&reverbOutL,&reverbOutR);
        else if(room)
            m_reverb.ProcessRoom(m_ram,kSpuRamSize,wetL,wetR,&reverbOutL,&reverbOutR);
        else
#endif
            m_reverb.Process(m_ram,kSpuRamSize,wetL,wetR,&reverbOutL,&reverbOutR);
#if defined(SH_3DS_GAME) && !defined(SH_STAGE11A_LIFETIME)
        if (f == profile_frame) game_prof_audio_add(GP_SPU_REVERB,
            (game_prof_clock() - profile_reverb) * frameCount);
        uint64_t profile_mix = f == profile_frame ? game_prof_clock() : 0;
#endif

        if (split && split->wetLR)
        {
            split->wetLR[f * 2 + 0] = SaturateS16(reverbOutL);
            split->wetLR[f * 2 + 1] = SaturateS16(reverbOutR);
        }
        mixL += reverbOutL;
        mixR += reverbOutR;

        // Hardware clamps the accumulated mix before applying main volume.
        int32_t clampedL = SaturateS16(static_cast<int32_t>(mixL));
        int32_t clampedR = SaturateS16(static_cast<int32_t>(mixR));

        // Master volume: same Direct-mirror-or-Sweep handling as per-voice
        // volume above (see SetMasterVolume/SetCommonAttr doc comments).
        if (m_masterVolModeL == SPU_VOICE_DIRECT16)
            m_curMasterVolL = static_cast<int32_t>(m_masterVolL) * 2;
        else
            StepVolumeSweep(m_curMasterVolL, m_masterSweepCounterL, m_masterVolModeL, m_masterVolL);

        if (m_masterVolModeR == SPU_VOICE_DIRECT16)
            m_curMasterVolR = static_cast<int32_t>(m_masterVolR) * 2;
        else
            StepVolumeSweep(m_curMasterVolR, m_masterSweepCounterR, m_masterVolModeR, m_masterVolR);

        mixL = (static_cast<int64_t>(clampedL) * m_curMasterVolL) >> 15;
        mixR = (static_cast<int64_t>(clampedR) * m_curMasterVolR) >> 15;

        if (outInterleavedLR)
        {
            outInterleavedLR[f * 2 + 0] = SaturateS16(static_cast<int32_t>(mixL));
            outInterleavedLR[f * 2 + 1] = SaturateS16(static_cast<int32_t>(mixR));
        }
#if defined(SH_3DS_GAME) && !defined(SH_STAGE11A_LIFETIME)
        if (f == profile_frame) game_prof_audio_add(GP_SPU_MIX,
            (game_prof_clock() - profile_mix) * frameCount);
#endif
    }

#if defined(SH_STAGE11A_TRACEFIX)
    for (unsigned vi=0;vi<kNumVoices;vi++) if (silentGroupedVoices & (1u<<vi))
        CopySilentDecoder(m_voices[vi],m_voices[silentParent[vi]]);
#endif

    if (split)
    {
        /* End-of-block pan, for the caller's azimuth. Sampling once per block
         * rather than per frame is deliberate: OpenAL positions a source once
         * per queued buffer anyway. */
        for (int vi = 0; vi < kNumVoices; ++vi)
        {
            split->panL[vi] = m_voices[vi].curVolL;
            split->panR[vi] = m_voices[vi].curVolR;
        }
        split->masterL = m_curMasterVolL;
        split->masterR = m_curMasterVolR;
    }
}


} // namespace PsyX
