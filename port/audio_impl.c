/* Chaos VI's sound player (Linux port): miniaudio 0.11.26 + stb_vorbis 1.25. */
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#undef STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#include <stdlib.h>
#include <string.h>

#define CVI_SLOTS 16
static ma_engine g_engine;
static int g_state = 0; /* 0: not opened yet, 1: ready, -1: no sound device */
static ma_sound g_sound[CVI_SLOTS];
static ma_decoder g_dec[CVI_SLOTS];
static int g_has_dec[CVI_SLOTS];
static void* g_mem[CVI_SLOTS];
static int g_used[CVI_SLOTS];

static void cvi_free_slot(int i) {
    if (!g_used[i]) return;
    ma_sound_uninit(&g_sound[i]);
    if (g_has_dec[i]) {
        ma_decoder_uninit(&g_dec[i]);
        g_has_dec[i] = 0;
    }
    if (g_mem[i]) {
        free(g_mem[i]);
        g_mem[i] = NULL;
    }
    g_used[i] = 0;
}

static int cvi_ensure_engine(void) {
    if (g_state == 0) g_state = ma_engine_init(NULL, &g_engine) == MA_SUCCESS ? 1 : -1;
    return g_state > 0;
}

static int cvi_alloc_slot(void) {
    int i, slot = -1;
    for (i = 0; i < CVI_SLOTS; ++i) {
        if (g_used[i] && !ma_sound_is_playing(&g_sound[i])) cvi_free_slot(i);
    }
    for (i = 0; i < CVI_SLOTS && slot < 0; ++i) {
        if (!g_used[i]) slot = i;
    }
    return slot;
}

/* 0: playing; -1: no sound device; -2: 16 already playing; -3: the file couldn't be opened or read. */
int cvi_audio_play_utf8(const char* path, float volume) {
    if (!path || !*path) return -3;
    if (!cvi_ensure_engine()) return -1;
    int slot = cvi_alloc_slot();
    if (slot < 0) return -2;
    if (ma_sound_init_from_file(&g_engine, path, MA_SOUND_FLAG_STREAM | MA_SOUND_FLAG_NO_SPATIALIZATION, NULL, NULL,
                                &g_sound[slot]) != MA_SUCCESS)
        return -3;
    ma_sound_set_volume(&g_sound[slot], volume < 0.f ? 0.f : volume > 1.f ? 1.f : volume);
    if (ma_sound_start(&g_sound[slot]) != MA_SUCCESS) {
        ma_sound_uninit(&g_sound[slot]);
        return -3;
    }
    g_used[slot] = 1;
    return 0;
}

/* Play an in-memory WAV buffer (used for detonator beep). */
int cvi_audio_play_wav_mem(const void* data, size_t size, float volume) {
    if (!data || size == 0) return -3;
    if (!cvi_ensure_engine()) return -1;
    int slot = cvi_alloc_slot();
    if (slot < 0) return -2;
    void* copy = malloc(size);
    if (!copy) return -3;
    memcpy(copy, data, size);
    if (ma_decoder_init_memory(copy, size, NULL, &g_dec[slot]) != MA_SUCCESS) {
        free(copy);
        return -3;
    }
    if (ma_sound_init_from_data_source(&g_engine, &g_dec[slot], MA_SOUND_FLAG_NO_SPATIALIZATION, NULL,
                                       &g_sound[slot]) != MA_SUCCESS) {
        ma_decoder_uninit(&g_dec[slot]);
        free(copy);
        return -3;
    }
    ma_sound_set_volume(&g_sound[slot], volume < 0.f ? 0.f : volume > 1.f ? 1.f : volume);
    if (ma_sound_start(&g_sound[slot]) != MA_SUCCESS) {
        ma_sound_uninit(&g_sound[slot]);
        ma_decoder_uninit(&g_dec[slot]);
        free(copy);
        return -3;
    }
    g_mem[slot] = copy;
    g_has_dec[slot] = 1;
    g_used[slot] = 1;
    return 0;
}

void cvi_audio_shutdown(void) {
    int i;
    for (i = 0; i < CVI_SLOTS; ++i) cvi_free_slot(i);
    if (g_state == 1) ma_engine_uninit(&g_engine);
    g_state = 0;
}

void cvi_audio_stop_all(void) {
    int i;
    for (i = 0; i < CVI_SLOTS; ++i) cvi_free_slot(i);
}
