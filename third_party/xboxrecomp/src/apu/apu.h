/*
 * MCPX APU Audio Emulation - Public API
 *
 * Extracted from xemu (LGPL v2+), adapted for standalone use.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MCPXAPUState MCPXAPUState;

/* Optional title processing of one 48 kHz voice, before spatialization and mixing.
 * Register before initializing the APU. The callback runs on the audio thread. */
typedef void (*APUVoiceFilter)(unsigned slot, float (*frames)[2], unsigned count);
void apu_set_voice_filter(APUVoiceFilter filter);
typedef void (*APUVoiceMeter)(unsigned slot,const float (*frames)[2],unsigned count,float gain);
void apu_set_voice_meter(APUVoiceMeter meter);

/* Optional title-specific stereo mapping of the 32 VP bins. The callback
 * writes one block of 32 stereo frames before the normal output clamp. */
typedef void (*APUStereoMix)(const float bins[32][32], float frames[32][2]);
void apu_set_stereo_mix(APUStereoMix mix);

/* Optional replacement for one mono Xbox ADPCM block, before resampling.
 * The buffer is a private 36-byte copy. The address identifies repeated reads
 * within the same buffer or stream segment. */
typedef void (*APUMonoBlockFilter)(unsigned slot, uint32_t address, uint8_t *block);
void apu_set_mono_block_filter(APUMonoBlockFilter filter);

/* Initialize the APU emulation.
 * ram_ptr: pointer to the base of Xbox physical RAM (64MB).
 * Returns the APU state, or NULL on failure. */
MCPXAPUState *mcpx_apu_init_standalone(uint8_t *ram_ptr);

/* Shut down and free the APU state. */
void mcpx_apu_shutdown(MCPXAPUState *d);

/* MMIO read from APU register space (addr is offset from 0xFE800000). */
uint64_t mcpx_apu_mmio_read(MCPXAPUState *d, uint64_t addr, unsigned int size);

/* MMIO write to APU register space (addr is offset from 0xFE800000). */
void mcpx_apu_mmio_write(MCPXAPUState *d, uint64_t addr, uint64_t val, unsigned int size);

/* A diagnostic switch (RECOMP_APU_TRACE, RECOMP_APU_RING, ...) is on when
 * set, non-empty and not starting with '0'. */
int apu_env_on(const char *name);

/* Play a 440Hz test tone through the APU pipeline to verify audio output.
 * Directly programs a voice without going through DirectSound. */
void mcpx_apu_play_test_tone(MCPXAPUState *d);

/* ============================================================
 * Software mixer - DirectSound buffer bridge
 *
 * DirectSound buffers register here. The APU frame thread
 * mixes active buffers directly into the waveOut output,
 * bypassing the VP hardware voice pipeline.
 * ============================================================ */

#define APU_MIXER_MAX_VOICES 64

typedef struct APUMixerVoice {
    volatile int     active;       /* 1 = playing, 0 = stopped */
    volatile int     looping;      /* 1 = loop, 0 = one-shot */
    const int16_t   *pcm_data;     /* Pointer to 16-bit PCM samples */
    uint32_t         pcm_bytes;    /* Total buffer size in bytes */
    uint32_t         num_channels;  /* 1=mono, 2=stereo */
    uint32_t         sample_rate;   /* e.g. 22050, 44100, 48000 */
    uint64_t         play_offset; /* Source frame position, 16 fractional bits */
    float            volume;       /* 0.0 to 1.0 */
} APUMixerVoice;

/* Allocate a mixer voice slot. Returns slot index or -1 if full. */
int apu_mixer_alloc_voice(void);

/* Free a mixer voice slot. */
void apu_mixer_free_voice(int slot);

/* Get pointer to a mixer voice for configuration. */
APUMixerVoice *apu_mixer_get_voice(int slot);

/* Seek in PCM bytes (rounded down to a whole frame). Returns 0 if invalid. */
int apu_mixer_set_position(int slot, uint32_t byte_offset);
void apu_mixer_set_volume(int slot, float gain);
/* Decode one Xbox stereo ADPCM block to 64 interleaved frames. */
void apu_decode_stereo_block(int16_t *dest, const uint8_t *block);
void apu_set_low_latency(int enabled);

/* Snapshot playback state under the mixer lock; output pointers may be NULL. */
void apu_mixer_get_state(int slot, uint32_t *byte_offset, int *active, int *looping);

/* Start/resume or stop playback without changing the current position. */
void apu_mixer_play(int slot, int looping);
void apu_mixer_stop(int slot);

#ifdef __cplusplus
}
#endif
