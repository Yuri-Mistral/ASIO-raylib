/*
 * visualizer.c — real-time audio spectrum visualizer with raylib (C99)
 *
 * Part of the ASIO-raylib fork: same idea as ASIO's spectral analysis
 * (window -> FFT -> log-scale bands -> shapes), but rendered live in a
 * raylib window instead of encoded to MP4.
 *
 * Deliberately dependency-light:
 *   - own minimal WAV (PCM) parser  -> no dr_wav/miniaudio vendored
 *   - own radix-2 FFT                  -> no kissfft/FFTW vendored
 *   - raylib only for window + drawing + playback of the same file
 *
 * The DSP is plain C on plain float arrays, so porting to CUDA later only
 * means swapping fft() for cuFFT — keep that function self-contained.
 *
 * Build (Linux):   gcc visualizer.c -o visualizer -lraylib -lGL -lm -lpthread -ldl -lrt -lX11
 * Build (Windows): gcc visualizer.c -o visualizer.exe -I<raylib>/src <raylib>/src/libraylib.a -lopengl32 -lgdi32 -lwinmm -mwindows
 * Run:             ./visualizer musique.wav
 *
 * Self-test (no raylib needed):  gcc -DVIS_TEST visualizer.c -lm -o vistest && ./vistest
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifndef VIS_TEST
#include "raylib.h"
#endif

#define FFT_N   2048          /* FFT window size, power of two            */
#define BARS    96            /* number of spectrum bars on screen       */
#define MIN_HZ  30.0f
#define MAX_HZ  16000.0f

typedef struct { float *samples; int count; int sampleRate; } WavData;

/* ------------------------------------------------------------------ */
/* Minimal WAV parser (RIFF/WAVE, PCM 8-bit unsigned or 16-bit, any      */
/* channel count -> converted to mono float in [-1, 1]).               */
/* ------------------------------------------------------------------ */
static int rd_u16(const unsigned char *p) { return p[0] | (p[1] << 8); }
static unsigned rd_u32(const unsigned char *p) {
    return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

static int wav_parse(const unsigned char *buf, size_t size, WavData *out) {
    if (size < 44 || memcmp(buf, "RIFF", 4) || memcmp(buf + 8, "WAVE", 4)) return 0;

    int format = 0, channels = 0, rate = 0, bits = 0;
    const unsigned char *data = NULL;
    unsigned dataSize = 0;

    size_t pos = 12;
    while (pos + 8 <= size) {
        unsigned chunkSize = rd_u32(buf + pos + 4);
        const unsigned char *body = buf + pos + 8;
        if (!memcmp(buf + pos, "fmt ", 4) && chunkSize >= 16 && pos + 8 + 16 <= size) {
            format   = rd_u16(body + 0);
            channels = rd_u16(body + 2);
            rate     = (int)rd_u32(body + 4);
            bits     = rd_u16(body + 14);
        } else if (!memcmp(buf + pos, "data", 4)) {
            if (pos + 8 + chunkSize > size) chunkSize = (unsigned)(size - pos - 8);
            data = body;
            dataSize = chunkSize;
        }
        pos += 8 + chunkSize + (chunkSize & 1);   /* chunks are word-aligned */
    }
    if (!data || format != 1 || channels < 1 || (bits != 8 && bits != 16) || rate <= 0)
        return 0;

    int bytesPerSample = bits / 8;
    int frames = (int)(dataSize / (bytesPerSample * channels));
    float *samples = (float *)malloc(sizeof(float) * (frames > 0 ? frames : 1));
    if (!samples) return 0;

    for (int i = 0; i < frames; i++) {
        float acc = 0.0f;
        for (int c = 0; c < channels; c++) {
            const unsigned char *p = data + (size_t)(i * channels + c) * bytesPerSample;
            if (bits == 16) {
                int s = (short)(p[0] | (p[1] << 8));
                acc += s / 32768.0f;
            } else {                            /* 8-bit PCM is unsigned */
                acc += ((int)p[0] - 128) / 128.0f;
            }
        }
        samples[i] = acc / channels;
    }
    out->samples = samples;
    out->count = frames;
    out->sampleRate = rate;
    return 1;
}

static int wav_load(const char *path, WavData *out) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0) { fclose(f); return 0; }
    unsigned char *buf = (unsigned char *)malloc((size_t)size);
    if (!buf || fread(buf, 1, (size_t)size, f) != (size_t)size) { free(buf); fclose(f); return 0; }
    fclose(f);
    int ok = wav_parse(buf, (size_t)size, out);
    free(buf);
    if (ok) return 1;

    /* Fallback: not a PCM WAV (e.g. MP3/FLAC) — decode via ffmpeg (same
     * dependency as ASIO itself) into a temp WAV, then parse that. */
    const char *tmp = "asio_visualizer_tmp.wav";
    char cmd[1200];
    snprintf(cmd, sizeof cmd,
             "ffmpeg -y -loglevel error -i \"%s\" -ac 1 -ar 44100 -f wav \"%s\"", path, tmp);
    if (system(cmd) == 0) {
        FILE *g = fopen(tmp, "rb");
        if (g) {
            fseek(g, 0, SEEK_END);
            long s2 = ftell(g);
            fseek(g, 0, SEEK_SET);
            unsigned char *b2 = (unsigned char *)malloc((size_t)s2);
            if (b2 && fread(b2, 1, (size_t)s2, g) == (size_t)s2)
                ok = wav_parse(b2, (size_t)s2, out);
            free(b2);
            fclose(g);
        }
        remove(tmp);
    }
    return ok;
}

/* ------------------------------------------------------------------ */
/* Radix-2 iterative FFT, in-place. Keep self-contained: this is the    */
/* function you will replace with cuFFT when porting to CUDA.          */
/* ------------------------------------------------------------------ */
static void fft(float *re, float *im, int n) {
    for (int i = 1, j = 0; i < n; i++) {          /* bit-reversal permutation */
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float t;
            t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (int len = 2; len <= n; len <<= 1) {        /* butterfly stages */
        float ang = (float)(-2.0 * M_PI / len);
        float wr = cosf(ang), wi = sinf(ang);
        for (int i = 0; i < n; i += len) {
            float cwr = 1.0f, cwi = 0.0f;
            for (int j = 0; j < len / 2; j++) {
                int a = i + j, b = i + j + len / 2;
                float tr = re[b] * cwr - im[b] * cwi;
                float ti = re[b] * cwi + im[b] * cwr;
                re[b] = re[a] - tr;  im[b] = im[a] - ti;
                re[a] += tr;         im[a] += ti;
                float nwr = cwr * wr - cwi * wi;
                cwi = cwr * wi + cwi * wr;
                cwr = nwr;
            }
        }
    }
}

/* Hann window + FFT + log-frequency mapping to `nbars` bar targets in [0,1]. */
static void compute_bars(const float *window, int n, int sampleRate, float *bars, int nbars) {
    static float re[FFT_N], im[FFT_N];
    if (n != FFT_N) return;
    for (int i = 0; i < n; i++) {
        float w = 0.5f * (1.0f - cosf(2.0f * (float)M_PI * i / (n - 1)));   /* Hann */
        re[i] = window[i] * w;
        im[i] = 0.0f;
    }
    fft(re, im, n);
    for (int b = 0; b < nbars; b++) {
        float f0 = MIN_HZ * powf(MAX_HZ / MIN_HZ, (float)b / nbars);
        float f1 = MIN_HZ * powf(MAX_HZ / MIN_HZ, (float)(b + 1) / nbars);
        int b0 = (int)(f0 * n / sampleRate);
        int b1 = (int)(f1 * n / sampleRate);
        if (b0 < 1) b0 = 1;
        if (b1 <= b0) b1 = b0 + 1;
        if (b1 > n / 2) b1 = n / 2;
        float mag = 0.0f;
        for (int k = b0; k < b1; k++) mag += sqrtf(re[k] * re[k] + im[k] * im[k]);
        mag /= (b1 - b0) * (n / 2.0f);                       /* normalize */
        float db = 20.0f * log10f(mag + 1e-9f);
        float t = (db + 60.0f) / 60.0f;                       /* -60 dB .. 0 dB -> 0..1 */
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
        bars[b] = t;
    }
}

#ifndef VIS_TEST
/* ------------------------------------------------------------------ */
/* raylib real-time visualizer                                         */
/* ------------------------------------------------------------------ */
int main(int argc, char **argv) {
    const char *path = (argc > 1) ? argv[1] : "demo.wav";

    WavData wav;
    if (!wav_load(path, &wav)) {
        fprintf(stderr, "Cannot load '%s' (only PCM WAV, 8 or 16 bit).\n", path);
        return 1;
    }
    printf("Loaded %s: %d samples @ %d Hz (%.1f s)\n", path, wav.count, wav.sampleRate, (float)wav.count / wav.sampleRate);

    InitWindow(960, 540, "ASIO-raylib — spectrum visualizer");
    InitAudioDevice();
    SetTargetFPS(60);

    Music music = LoadMusicStream(path);       /* raylib plays the same file */
    /* Portability note: raylib <= 5.0 had IsMusicStreamValid(), raylib >= 5.5
     * renamed it to IsAudioStreamValid(). frameCount == 0 works on all versions. */
    if (music.frameCount == 0) {
        fprintf(stderr, "raylib could not open '%s' for playback.\n", path);
        CloseAudioDevice();
        CloseWindow();
        return 1;
    }
    PlayMusicStream(music);

    float bars[BARS] = {0};
    float target[BARS] = {0};

    while (!WindowShouldClose()) {
        UpdateMusicStream(music);                       /* required every frame */

        /* window of FFT_N samples centered on the current playback time */
        float t = GetMusicTimePlayed(music);
        int start = (int)(t * wav.sampleRate);
        if (wav.count > FFT_N) {
            if (start > wav.count - FFT_N) start = wav.count - FFT_N;
            if (start < 0) start = 0;
            compute_bars(wav.samples + start, FFT_N, wav.sampleRate, target, BARS);
        }

        /* fast attack, slow release smoothing */
        float dt = GetFrameTime();
        for (int i = 0; i < BARS; i++) {
            float rate = (target[i] > bars[i]) ? 14.0f : 4.0f;
            bars[i] += (target[i] - bars[i]) * (1.0f - expf(-rate * dt));
        }

        BeginDrawing();
            ClearBackground((Color){ 13, 13, 18, 255 });
            int w = GetScreenWidth(), h = GetScreenHeight();
            int bw = w / BARS;
            for (int i = 0; i < BARS; i++) {
                int bh = (int)(bars[i] * (h - 90));
                if (bh < 2) bh = 2;
                Color c = ColorFromHSV(210.0f - 170.0f * bars[i], 0.85f, 0.95f);
                DrawRectangle(i * bw, h - 40 - bh, bw - 1, bh, Fade(c, 0.35f)); /* fake glow */
                DrawRectangle(i * bw, h - 40 - bh, bw - 1, bh, c);
            }
            DrawText(TextFormat("%.1f / %.1f s", t, GetMusicTimeLength(music)), 10, 10, 20, LIGHTGRAY);
            DrawText("ESC to quit", w - 130, 10, 20, GRAY);
        EndDrawing();
    }

    UnloadMusicStream(music);
    CloseAudioDevice();
    CloseWindow();
    free(wav.samples);
    return 0;
}
#else
/* ------------------------------------------------------------------ */
/* Self-test: synthesize a WAV in memory, parse it, FFT it, check    */
/* the spectral peak lands near the synthesized frequency. No raylib.   */
/* ------------------------------------------------------------------ */
int main(void) {
    const int rate = 44100, secs = 1, freq = 440;
    int n = rate * secs;
    int dataSize = n * 2;
    size_t total = 44 + (size_t)dataSize;
    unsigned char *buf = malloc(total);
    memcpy(buf, "RIFF", 4); *(unsigned *)(buf + 4) = (unsigned)(total - 8); memcpy(buf + 8, "WAVE", 4);
    memcpy(buf + 12, "fmt ", 4); *(unsigned *)(buf + 16) = 16;
    *(unsigned short *)(buf + 20) = 1; *(unsigned short *)(buf + 22) = 1;
    *(unsigned *)(buf + 24) = (unsigned)rate; *(unsigned *)(buf + 28) = (unsigned)(rate * 2);
    *(unsigned short *)(buf + 32) = 2; *(unsigned short *)(buf + 34) = 16;
    memcpy(buf + 36, "data", 4); *(unsigned *)(buf + 40) = (unsigned)dataSize;
    for (int i = 0; i < n; i++) {
        short s = (short)(32767 * sinf(2.0f * (float)M_PI * freq * i / rate));
        buf[44 + i * 2] = (unsigned char)(s & 0xFF);
        buf[45 + i * 2] = (unsigned char)((s >> 8) & 0xFF);
    }

    WavData wav;
    if (!wav_parse(buf, total, &wav)) { printf("FAIL: wav_parse\n"); return 1; }
    if (wav.sampleRate != rate || wav.count != n) { printf("FAIL: header fields\n"); return 1; }

    float bars[BARS];
    compute_bars(wav.samples + rate / 2, FFT_N, wav.sampleRate, bars, BARS);
    int peak = 0;
    for (int i = 1; i < BARS; i++) if (bars[i] > bars[peak]) peak = i;
    float f0 = MIN_HZ * powf(MAX_HZ / MIN_HZ, (float)peak / BARS);
    printf("OK: parsed %d samples @ %d Hz, spectral peak bar %d (~%.0f Hz), value %.2f\n",
           wav.count, wav.sampleRate, peak, f0, bars[peak]);
    if (f0 < 300.0f || f0 > 600.0f) { printf("FAIL: peak not near 440 Hz\n"); return 1; }
    printf("SELF-TEST PASSED\n");
    free(wav.samples);
    free(buf);
    return 0;
}
#endif
