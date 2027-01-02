#include "sound_clicks.h"
#include "pins.h"

#include <Arduino.h>
#include <atomic>
#include <driver/i2s_std.h>
#include <esp_random.h>
#include <math.h>
#include <string.h>

namespace {

constexpr i2s_port_t I2S_PORT_NUM = I2S_NUM_0;
constexpr uint32_t SAMPLE_RATE = 44100;
constexpr float INV_SR = 1.0f / 44100.0f;
constexpr float TWO_PI_F = 2.0f * static_cast<float>(M_PI);
constexpr int DMA_FRAME_LEN = 256;
constexpr int CLICK_SAMPLES = 1024; // 23.2 ms at 44.1 kHz (exact 4x DMA_FRAME_LEN)
constexpr size_t MAX_DROID_SYLLABLES = 10;

enum AudioCmd : uint32_t {
    CMD_RELAY_TICK      = 1,
    CMD_RELAY_TOCK      = 2,
    CMD_C64_ON          = 3,
    CMD_C64_OFF         = 4,
    CMD_R2_WARBLE_ON    = 5,
    CMD_R2_WARBLE_OFF   = 6,
    CMD_R2_PIP_ON       = 7,
    CMD_R2_FLAIR_ON     = 8,
    CMD_R2_PIP_OFF      = 9,
    CMD_STARTUP_S1      = 10,
    CMD_STARTUP_S2      = 11,
    CMD_STARTUP_S3      = 12,
    CMD_STARTUP_S4      = 13,
    CMD_STARTUP_S5      = 14,
    CMD_SHUTDOWN_D1     = 20,
    CMD_SHUTDOWN_D2     = 21,
    CMD_SHUTDOWN_D3     = 22,
    CMD_SHUTDOWN_D4     = 23,
    CMD_SHUTDOWN_D5     = 24,

    CMD_FLAG_LOCKED     = 0x80000000UL // Prevents preemption during real hardware power-loss shutdown
};

struct DroidSyllableSpec {
    float start_sec;
    float dur_sec;
    float f0;
    float mid_freq;    // <= 0.0f: single glide f0 -> f1; > 0.0f: two-stage f0 -> mid_freq -> f1
    float f1;
    float curve;       // glide exponent
    float fm_hz;       // FM vibrato start frequency (Hz)
    float fm_end_hz;   // <= 0.0f: constant fm_hz; > 0.0f: linear ramp fm_hz -> fm_end_hz
    float fm_depth;    // FM pitch deviation (Hz)
    float ring_hz;     // > 0.0f: ARP-2600 balanced ring-modulation frequency (Hz)
    float amp;         // peak envelope amplitude
    float second_harm; // 2nd harmonic warmth mix (0.0 .. 0.3)
    float env_pow;     // sin(pi*u)^env_pow vocal contour exponent
};

i2s_chan_handle_t tx_handle = nullptr;
TaskHandle_t audio_task_handle = nullptr;
int16_t tick_wave[CLICK_SAMPLES * 2];
int16_t tock_wave[CLICK_SAMPLES * 2];
int16_t silence_buf[DMA_FRAME_LEN * 2];
int16_t stream_buf[DMA_FRAME_LEN * 2];
bool audio_ready = false;
volatile bool audio_busy = false;
std::atomic<uint32_t> audio_cmd_gen{0};
volatile BlinkerSound current_blinker_sound = DEFAULT_BLINKER_SOUND;
volatile uint8_t current_volume_level = DEFAULT_SOUND_VOLUME_LEVEL;
volatile float current_volume_scale = SOUND_VOLUME_LEVEL_SCALE[DEFAULT_SOUND_VOLUME_LEVEL];

uint32_t r2_express_on_count = 0;
uint32_t last_blinker_edge_ms = 0;

inline int16_t floatToPcm16(float sample) {
    float scaled = sample * 32767.0f;
    if (scaled > 32767.0f) return 32767;
    if (scaled < -32767.0f) return -32767;
    return static_cast<int16_t>(scaled);
}

inline float edgeFade(int idx, int total, int fade_samples) {
    if (fade_samples <= 0) return 1.0f;
    if (idx < fade_samples) return static_cast<float>(idx) / static_cast<float>(fade_samples);
    int rem = total - 1 - idx;
    if (rem < fade_samples) return (rem > 0) ? (static_cast<float>(rem) / static_cast<float>(fade_samples)) : 0.0f;
    return 1.0f;
}

inline bool shouldAbortStream(uint32_t active_gen, bool locked) {
    return !locked && (audio_cmd_gen.load(std::memory_order_relaxed) != active_gen);
}

void primeAndFlushLeadIn() {
    size_t bytes_written = 0;
    i2s_channel_write(tx_handle, silence_buf, sizeof(silence_buf), &bytes_written, 50);
    i2s_channel_write(tx_handle, silence_buf, sizeof(silence_buf), &bytes_written, 50);
}

void flushLeadOut() {
    size_t bytes_written = 0;
    i2s_channel_write(tx_handle, silence_buf, sizeof(silence_buf), &bytes_written, 50);
}

void writeClickToI2S(bool is_tick) {
    if (!audio_ready || !tx_handle) return;
    const float vol_scale = current_volume_scale;
    if (vol_scale <= 0.0f) return;

    size_t bytes_written = 0;
    const int16_t *buf = is_tick ? tick_wave : tock_wave;

    primeAndFlushLeadIn();
    for (int base = 0; base < CLICK_SAMPLES; base += DMA_FRAME_LEN) {
        for (int i = 0; i < DMA_FRAME_LEN; i++) {
            int s_idx = base + i;
            int16_t pcm = static_cast<int16_t>(static_cast<float>(buf[s_idx * 2]) * vol_scale);
            stream_buf[i * 2]     = pcm;
            stream_buf[i * 2 + 1] = pcm;
        }
        i2s_channel_write(tx_handle, stream_buf, sizeof(stream_buf), &bytes_written, 100);
    }
    flushLeadOut();
}

// 1987 C64 / Arcade SID 28% Pulse-Wave Blip (C5 = 523.25 Hz on ON, G4 = 392.00 Hz on OFF)
void streamC64BlipToI2S(bool is_on) {
    if (!audio_ready || !tx_handle) return;
    const float vol_scale = current_volume_scale;
    if (vol_scale <= 0.0f) return;

    const float f0 = is_on ? 523.25f : 392.00f;
    const int total_samples = 13 * DMA_FRAME_LEN; // 3,328 samples (~75.5 ms)
    const int fade_n = 88; // 2 ms
    const float gain = AUDIO_EVENT_VOLUME * vol_scale;
    float phase = 0.0f;
    size_t bytes_written = 0;

    primeAndFlushLeadIn();

    for (int base = 0; base < total_samples; base += DMA_FRAME_LEN) {
        for (int i = 0; i < DMA_FRAME_LEN; i++) {
            int s_idx = base + i;
            float t = static_cast<float>(s_idx) * INV_SR;
            float f = f0 * (1.0f + 0.18f * expf(-t * 180.0f));
            phase += f * INV_SR;
            if (phase >= 1.0f) phase -= 1.0f;

            float pulse = (phase < 0.28f) ? 0.55f : -0.35f;
            float env = expf(-t * 28.0f) * (1.0f - expf(-t * 900.0f));
            float val = pulse * env * 0.75f * edgeFade(s_idx, total_samples, fade_n) * gain;

            int16_t pcm = floatToPcm16(val);
            stream_buf[i * 2]     = pcm;
            stream_buf[i * 2 + 1] = pcm;
        }
        i2s_channel_write(tx_handle, stream_buf, sizeof(stream_buf), &bytes_written, 100);
    }

    flushLeadOut();
}

// Generic ARP-2600 Astromech multi-syllable vocal/FM/ring-mod phrase streamer (0 heap allocations)
void streamDroidPhraseToI2S(const DroidSyllableSpec *specs, size_t count, float total_sec,
                            uint32_t active_gen, bool locked) {
    if (!audio_ready || !tx_handle || count == 0) return;
    if (count > MAX_DROID_SYLLABLES) count = MAX_DROID_SYLLABLES;
    const float vol_scale = current_volume_scale;
    if (vol_scale <= 0.0f) return;
    const float gain = AUDIO_EVENT_VOLUME * vol_scale;

    int start_samp[MAX_DROID_SYLLABLES];
    int dur_samp[MAX_DROID_SYLLABLES];
    float ph[MAX_DROID_SYLLABLES]    = {};
    float fm_ph[MAX_DROID_SYLLABLES] = {};
    float rm_ph[MAX_DROID_SYLLABLES] = {};

    for (size_t k = 0; k < count; k++) {
        start_samp[k] = static_cast<int>(specs[k].start_sec * static_cast<float>(SAMPLE_RATE));
        dur_samp[k]   = static_cast<int>(specs[k].dur_sec * static_cast<float>(SAMPLE_RATE));
        if (dur_samp[k] < 1) dur_samp[k] = 1;
    }

    const int raw_total = static_cast<int>(ceilf(total_sec * static_cast<float>(SAMPLE_RATE)));
    const int total_samples = ((raw_total + DMA_FRAME_LEN - 1) / DMA_FRAME_LEN) * DMA_FRAME_LEN;
    const int fade_n = 110; // ~2.5 ms syllable edge de-click
    size_t bytes_written = 0;

    primeAndFlushLeadIn();

    for (int base = 0; base < total_samples; base += DMA_FRAME_LEN) {
        if (shouldAbortStream(active_gen, locked)) {
            break;
        }

        for (int i = 0; i < DMA_FRAME_LEN; i++) {
            const int s_idx = base + i;
            float mix = 0.0f;

            for (size_t k = 0; k < count; k++) {
                const int local = s_idx - start_samp[k];
                if (local >= 0 && local < dur_samp[k]) {
                    const DroidSyllableSpec &sp = specs[k];
                    const float u = static_cast<float>(local) / static_cast<float>(dur_samp[k]);
                    float base_f;
                    if (sp.mid_freq > 0.0f) {
                        if (u < 0.5f) {
                            base_f = sp.f0 + (sp.mid_freq - sp.f0) * powf(u * 2.0f, sp.curve);
                        } else {
                            base_f = sp.mid_freq + (sp.f1 - sp.mid_freq) * powf((u - 0.5f) * 2.0f, sp.curve);
                        }
                    } else {
                        base_f = sp.f0 + (sp.f1 - sp.f0) * powf(u, sp.curve);
                    }

                    const float cur_fm_hz = (sp.fm_end_hz > 0.0f)
                                          ? (sp.fm_hz + (sp.fm_end_hz - sp.fm_hz) * u)
                                          : sp.fm_hz;
                    fm_ph[k] += TWO_PI_F * cur_fm_hz * INV_SR;
                    if (fm_ph[k] >= TWO_PI_F) fm_ph[k] -= TWO_PI_F;

                    float f = base_f + sp.fm_depth * sinf(fm_ph[k]);
                    if (f < 80.0f) f = 80.0f;

                    ph[k] += TWO_PI_F * f * INV_SR;
                    if (ph[k] >= TWO_PI_F) ph[k] -= TWO_PI_F;

                    float s = (1.0f - sp.second_harm) * sinf(ph[k]) + sp.second_harm * sinf(2.0f * ph[k]);
                    if (sp.ring_hz > 0.0f) {
                        rm_ph[k] += TWO_PI_F * sp.ring_hz * INV_SR;
                        if (rm_ph[k] >= TWO_PI_F) rm_ph[k] -= TWO_PI_F;
                        s = 0.35f * s + 0.65f * (s * sinf(rm_ph[k]));
                    }

                    const float env = powf(sinf(static_cast<float>(M_PI) * (u > 1.0f ? 1.0f : u)), sp.env_pow);
                    mix += s * env * sp.amp * edgeFade(local, dur_samp[k], fade_n);
                }
            }

            const int16_t pcm = floatToPcm16(mix * gain);
            stream_buf[i * 2]     = pcm;
            stream_buf[i * 2 + 1] = pcm;
        }
        i2s_channel_write(tx_handle, stream_buf, sizeof(stream_buf), &bytes_written, 100);
    }

    flushLeadOut();
}

// D5: Mini R2 Overload Scream -> Unplugged Wind-Down ("BWAHH-wooo...", 1.12 s)
void streamShutdownMiniScreamToI2S(uint32_t active_gen, bool locked) {
    if (!audio_ready || !tx_handle) return;
    const float vol_scale = current_volume_scale;
    if (vol_scale <= 0.0f) return;
    const float gain = AUDIO_EVENT_VOLUME * vol_scale;

    constexpr float dur_sec = 1.12f;
    const int raw_total = static_cast<int>(dur_sec * static_cast<float>(SAMPLE_RATE));
    const int total_samples = ((raw_total + DMA_FRAME_LEN - 1) / DMA_FRAME_LEN) * DMA_FRAME_LEN;
    const int fade_n = 132; // 3 ms
    float ph1 = 0.0f, ph2 = 0.0f, ph_rm = 0.0f;
    size_t bytes_written = 0;

    primeAndFlushLeadIn();

    for (int base = 0; base < total_samples; base += DMA_FRAME_LEN) {
        if (shouldAbortStream(active_gen, locked)) {
            break;
        }

        for (int i = 0; i < DMA_FRAME_LEN; i++) {
            const int s_idx = base + i;
            const float t = static_cast<float>(s_idx) * INV_SR;
            float val = 0.0f;

            if (t < 0.44f) {
                const float u = t / 0.44f;
                const float f1 = 2380.0f - 260.0f * u + 115.0f * sinf(TWO_PI_F * 58.0f * t);
                const float f2 = 1620.0f + 340.0f * sinf(TWO_PI_F * 23.0f * t);
                ph1 += TWO_PI_F * f1 * INV_SR;
                if (ph1 >= TWO_PI_F) ph1 -= TWO_PI_F;
                ph2 += TWO_PI_F * f2 * INV_SR;
                if (ph2 >= TWO_PI_F) ph2 -= TWO_PI_F;
                ph_rm += TWO_PI_F * 410.0f * INV_SR;
                if (ph_rm >= TWO_PI_F) ph_rm -= TWO_PI_F;

                const float raw = 0.62f * sinf(ph1 + 0.9f * sinf(ph2)) + 0.38f * sinf(ph1) * sinf(ph_rm);
                float clip_u = u * 0.92f + 0.08f;
                if (clip_u > 1.0f) clip_u = 1.0f;
                const float env = powf(sinf(static_cast<float>(M_PI) * clip_u), 0.35f);
                val = tanhf(raw * 1.5f) * env * 0.52f;
            } else if (t < dur_sec) {
                const float u = (t - 0.44f) / (dur_sec - 0.44f);
                const float f = 1980.0f * powf(1.0f - 0.78f * u, 1.55f)
                              + 28.0f * sinf(TWO_PI_F * (18.0f - 12.0f * u) * t);
                ph1 += TWO_PI_F * f * INV_SR;
                if (ph1 >= TWO_PI_F) ph1 -= TWO_PI_F;
                const float env = (1.0f - powf(u, 1.8f)) * 0.54f;
                val = (0.82f * sinf(ph1) + 0.18f * sinf(2.0f * ph1)) * env;
            }

            val *= edgeFade(s_idx, raw_total, fade_n);
            const int16_t pcm = floatToPcm16(val * gain);
            stream_buf[i * 2]     = pcm;
            stream_buf[i * 2 + 1] = pcm;
        }
        i2s_channel_write(tx_handle, stream_buf, sizeof(stream_buf), &bytes_written, 100);
    }

    flushLeadOut();
}

// --- R2-D2 Waveform Preset Tables (1:1 match with r2d2_soundboard.html) ---

// B2: Chatty FM Warble-Pip
constexpr DroidSyllableSpec kB2On[1] = {
    { 0.0f, 0.082f, 1720.0f, 0.0f, 1960.0f, 0.80f, 46.0f, 0.0f, 135.0f, 0.0f, 0.56f, 0.16f, 0.42f }
};
constexpr DroidSyllableSpec kB2Off[1] = {
    { 0.0f, 0.058f, 1260.0f, 0.0f, 1040.0f, 0.90f, 14.0f, 0.0f,  12.0f, 0.0f, 0.45f, 0.16f, 0.42f }
};

// B4: Expressive R2 (Pip-Boop baseline + playful 2-bend flair every 3rd blink)
constexpr DroidSyllableSpec kB4PipOn[1] = {
    { 0.0f, 0.066f, 1420.0f, 0.0f,   2080.0f, 0.75f, 24.0f, 0.0f, 18.0f, 0.0f, 0.58f, 0.16f, 0.42f }
};
constexpr DroidSyllableSpec kB4FlairOn[1] = {
    { 0.0f, 0.095f, 1380.0f, 2360.0f, 1880.0f, 0.80f, 42.0f, 0.0f, 90.0f, 0.0f, 0.58f, 0.16f, 0.42f }
};
constexpr DroidSyllableSpec kB4PipOff[1] = {
    { 0.0f, 0.060f, 1540.0f, 0.0f,   1090.0f, 0.85f, 18.0f, 0.0f, 10.0f, 0.0f, 0.46f, 0.16f, 0.42f }
};

// S1: Eager Co-Pilot Wake-Up (0.98 s)
constexpr DroidSyllableSpec kStartupS1[5] = {
    { 0.000f, 0.085f, 1180.0f, 0.0f, 1720.0f, 0.85f, 22.0f, 0.0f, 25.0f, 0.0f, 0.56f, 0.16f, 0.42f },
    { 0.105f, 0.075f, 1560.0f, 0.0f, 1480.0f, 0.85f, 30.0f, 0.0f, 35.0f, 0.0f, 0.56f, 0.16f, 0.42f },
    { 0.240f, 0.280f, 1240.0f, 0.0f, 2660.0f, 0.72f, 26.0f, 0.0f, 65.0f, 0.0f, 0.56f, 0.16f, 0.42f },
    { 0.570f, 0.170f, 2120.0f, 0.0f, 2440.0f, 0.65f, 18.0f, 0.0f, 30.0f, 0.0f, 0.56f, 0.16f, 0.42f },
    { 0.780f, 0.140f, 1780.0f, 0.0f, 1980.0f, 0.85f, 36.0f, 0.0f, 45.0f, 0.0f, 0.56f, 0.16f, 0.42f }
};

// S2: X-Wing Telemetry Scanner Lock (0.96 s)
constexpr DroidSyllableSpec kStartupS2[9] = {
    { 0.000f, 0.048f,  960.0f, 0.0f, 1008.0f, 0.85f,  0.0f, 0.0f,  0.0f, 370.0f, 0.50f, 0.16f, 0.35f },
    { 0.052f, 0.048f, 1780.0f, 0.0f, 1869.0f, 0.85f,  0.0f, 0.0f,  0.0f,   0.0f, 0.50f, 0.16f, 0.35f },
    { 0.104f, 0.048f, 1280.0f, 0.0f, 1344.0f, 0.85f,  0.0f, 0.0f,  0.0f, 370.0f, 0.50f, 0.16f, 0.35f },
    { 0.156f, 0.048f, 2240.0f, 0.0f, 2352.0f, 0.85f,  0.0f, 0.0f,  0.0f,   0.0f, 0.50f, 0.16f, 0.35f },
    { 0.208f, 0.048f, 1520.0f, 0.0f, 1596.0f, 0.85f,  0.0f, 0.0f,  0.0f, 370.0f, 0.50f, 0.16f, 0.35f },
    { 0.260f, 0.048f, 2060.0f, 0.0f, 2163.0f, 0.85f,  0.0f, 0.0f,  0.0f,   0.0f, 0.50f, 0.16f, 0.35f },
    { 0.312f, 0.048f, 1390.0f, 0.0f, 1460.0f, 0.85f,  0.0f, 0.0f,  0.0f, 370.0f, 0.50f, 0.16f, 0.35f },
    { 0.410f, 0.110f, 1640.0f, 0.0f, 1420.0f, 0.85f, 28.0f, 0.0f, 40.0f,   0.0f, 0.56f, 0.16f, 0.42f },
    { 0.550f, 0.360f, 1320.0f, 0.0f, 2620.0f, 0.70f, 24.0f, 0.0f, 50.0f,   0.0f, 0.58f, 0.16f, 0.42f }
};

// S3: Cheeky Wolf-Whistle (1.02 s)
constexpr DroidSyllableSpec kStartupS3[3] = {
    { 0.000f, 0.240f,  880.0f,    0.0f, 2540.0f, 0.68f, 16.0f, 0.0f, 25.0f, 0.0f, 0.58f, 0.16f, 0.42f },
    { 0.310f, 0.080f, 2180.0f,    0.0f, 2350.0f, 0.85f, 35.0f, 0.0f, 40.0f, 0.0f, 0.50f, 0.16f, 0.42f },
    { 0.440f, 0.520f, 2320.0f, 1320.0f, 2260.0f, 0.80f, 22.0f, 0.0f, 45.0f, 0.0f, 0.58f, 0.16f, 0.42f }
};

// S4: Sleepy Droid Shake-Awake (1.06 s)
constexpr DroidSyllableSpec kStartupS4[4] = {
    { 0.000f, 0.340f,  560.0f, 0.0f,  980.0f, 1.15f, 10.0f, 0.0f,  18.0f,   0.0f, 0.54f, 0.16f, 0.42f },
    { 0.400f, 0.290f, 1460.0f, 0.0f, 1840.0f, 0.85f, 44.0f, 0.0f, 190.0f, 260.0f, 0.54f, 0.16f, 0.42f },
    { 0.740f, 0.090f, 1950.0f, 0.0f, 2150.0f, 0.85f,  0.0f, 0.0f,   0.0f,   0.0f, 0.54f, 0.16f, 0.42f },
    { 0.860f, 0.160f, 2280.0f, 0.0f, 2640.0f, 0.85f, 24.0f, 0.0f,  35.0f,   0.0f, 0.58f, 0.16f, 0.42f }
};

// S5: Happy Beep-Triplet ("Bee-boo-WHEEP!", 0.84 s)
constexpr DroidSyllableSpec kStartupS5[4] = {
    { 0.000f, 0.110f, 2140.0f, 0.0f, 2220.0f, 0.85f, 25.0f, 0.0f, 25.0f, 0.0f, 0.56f, 0.16f, 0.42f },
    { 0.140f, 0.120f, 1380.0f, 0.0f, 1290.0f, 0.85f, 20.0f, 0.0f, 20.0f, 0.0f, 0.56f, 0.16f, 0.42f },
    { 0.290f, 0.080f, 1680.0f, 0.0f, 1820.0f, 0.85f, 38.0f, 0.0f, 70.0f, 0.0f, 0.56f, 0.16f, 0.42f },
    { 0.410f, 0.380f, 1440.0f, 0.0f, 2780.0f, 0.65f, 24.0f, 0.0f, 55.0f, 0.0f, 0.60f, 0.16f, 0.42f }
};

// D1: Worried Astromech Whistle (original #13, 1.04 s)
constexpr DroidSyllableSpec kShutdownD1[4] = {
    { 0.000f, 0.140f, 1450.0f, 0.0f, 2150.0f, 0.85f, 18.0f, 0.0f, 45.0f, 0.0f, 0.55f, 0.15f, 0.45f },
    { 0.170f, 0.130f, 1950.0f, 0.0f, 1620.0f, 0.85f, 35.0f, 0.0f, 45.0f, 0.0f, 0.55f, 0.15f, 0.45f },
    { 0.330f, 0.100f, 2250.0f, 0.0f, 2480.0f, 0.85f, 12.0f, 0.0f, 45.0f, 0.0f, 0.55f, 0.15f, 0.45f },
    { 0.470f, 0.520f, 1880.0f, 0.0f,  760.0f, 0.85f,  9.0f, 0.0f, 45.0f, 0.0f, 0.55f, 0.15f, 0.45f }
};

// D2: Sad Dome Power-Droop (1.14 s)
constexpr DroidSyllableSpec kShutdownD2[3] = {
    { 0.000f, 0.130f, 1920.0f, 0.0f, 2180.0f, 0.85f, 20.0f, 0.0f, 30.0f, 0.0f, 0.56f, 0.16f, 0.42f },
    { 0.170f, 0.180f, 1720.0f, 0.0f, 1240.0f, 0.90f, 16.0f, 0.0f, 25.0f, 0.0f, 0.56f, 0.16f, 0.42f },
    { 0.390f, 0.720f, 1520.0f, 0.0f,  480.0f, 1.25f, 24.0f, 5.0f, 42.0f, 0.0f, 0.58f, 0.16f, 0.42f }
};

// D3: Grumpy Mutter-Off (1.08 s)
constexpr DroidSyllableSpec kShutdownD3[5] = {
    { 0.000f, 0.090f, 1180.0f, 0.0f,  960.0f, 0.85f, 38.0f, 0.0f, 65.0f, 310.0f, 0.54f, 0.16f, 0.42f },
    { 0.110f, 0.080f,  890.0f, 0.0f, 1120.0f, 0.85f, 38.0f, 0.0f, 65.0f, 275.0f, 0.54f, 0.16f, 0.42f },
    { 0.210f, 0.110f, 1050.0f, 0.0f,  780.0f, 0.85f, 38.0f, 0.0f, 65.0f, 240.0f, 0.54f, 0.16f, 0.42f },
    { 0.350f, 0.080f, 1340.0f, 0.0f, 1180.0f, 0.85f, 38.0f, 0.0f, 65.0f,   0.0f, 0.54f, 0.16f, 0.42f },
    { 0.480f, 0.560f, 1380.0f, 0.0f,  620.0f, 1.05f, 14.0f, 6.0f, 30.0f,   0.0f, 0.56f, 0.16f, 0.42f }
};

// D4: Sleepy Purr & Goodnight Sigh (1.10 s)
constexpr DroidSyllableSpec kShutdownD4[3] = {
    { 0.000f, 0.420f, 1760.0f, 0.0f, 1280.0f, 0.90f, 36.0f, 22.0f, 95.0f, 0.0f, 0.50f, 0.16f, 0.42f },
    { 0.480f, 0.140f, 1160.0f, 0.0f, 1020.0f, 0.85f, 14.0f,  0.0f, 18.0f, 0.0f, 0.46f, 0.16f, 0.42f },
    { 0.670f, 0.400f,  940.0f, 0.0f,  590.0f, 1.10f, 10.0f,  0.0f, 14.0f, 0.0f, 0.48f, 0.16f, 0.42f }
};

void executeAudioCommand(uint32_t raw_cmd) {
    const bool locked = (raw_cmd & CMD_FLAG_LOCKED) != 0;
    const uint32_t cmd = raw_cmd & ~CMD_FLAG_LOCKED;
    const uint32_t gen = audio_cmd_gen.load(std::memory_order_relaxed);

    switch (cmd) {
        case CMD_RELAY_TICK:    writeClickToI2S(true);         break;
        case CMD_RELAY_TOCK:    writeClickToI2S(false);        break;
        case CMD_C64_ON:        streamC64BlipToI2S(true);      break;
        case CMD_C64_OFF:       streamC64BlipToI2S(false);     break;
        case CMD_R2_WARBLE_ON:  streamDroidPhraseToI2S(kB2On,      1, 0.085f, gen, locked); break;
        case CMD_R2_WARBLE_OFF: streamDroidPhraseToI2S(kB2Off,     1, 0.062f, gen, locked); break;
        case CMD_R2_PIP_ON:     streamDroidPhraseToI2S(kB4PipOn,   1, 0.070f, gen, locked); break;
        case CMD_R2_FLAIR_ON:   streamDroidPhraseToI2S(kB4FlairOn, 1, 0.098f, gen, locked); break;
        case CMD_R2_PIP_OFF:    streamDroidPhraseToI2S(kB4PipOff,  1, 0.064f, gen, locked); break;
        case CMD_STARTUP_S1:    streamDroidPhraseToI2S(kStartupS1, 5, 0.98f,  gen, locked); break;
        case CMD_STARTUP_S2:    streamDroidPhraseToI2S(kStartupS2, 9, 0.96f,  gen, locked); break;
        case CMD_STARTUP_S3:    streamDroidPhraseToI2S(kStartupS3, 3, 1.02f,  gen, locked); break;
        case CMD_STARTUP_S4:    streamDroidPhraseToI2S(kStartupS4, 4, 1.06f,  gen, locked); break;
        case CMD_STARTUP_S5:    streamDroidPhraseToI2S(kStartupS5, 4, 0.84f,  gen, locked); break;
        case CMD_SHUTDOWN_D1:   streamDroidPhraseToI2S(kShutdownD1, 4, 1.04f, gen, locked); break;
        case CMD_SHUTDOWN_D2:   streamDroidPhraseToI2S(kShutdownD2, 3, 1.14f, gen, locked); break;
        case CMD_SHUTDOWN_D3:   streamDroidPhraseToI2S(kShutdownD3, 5, 1.08f, gen, locked); break;
        case CMD_SHUTDOWN_D4:   streamDroidPhraseToI2S(kShutdownD4, 3, 1.10f, gen, locked); break;
        case CMD_SHUTDOWN_D5:   streamShutdownMiniScreamToI2S(gen, locked);                 break;
        default: break;
    }
}

void dispatchAudioCommand(uint32_t cmd) {
    if (!audio_ready || current_volume_scale <= 0.0f) return;
    audio_cmd_gen.fetch_add(1U, std::memory_order_relaxed);
    audio_busy = true;
    if (audio_task_handle != nullptr) {
        xTaskNotify(audio_task_handle, cmd, eSetValueWithOverwrite);
    } else {
        executeAudioCommand(cmd);
        audio_busy = false;
    }
}

void audioClickTask(void * /*param*/) {
    uint32_t cmd = 0;
    for (;;) {
        if (xTaskNotifyWait(0, UINT32_MAX, &cmd, portMAX_DELAY) == pdTRUE && cmd != 0) {
            audio_busy = true;
            executeAudioCommand(cmd);
            while (xTaskNotifyWait(0, UINT32_MAX, &cmd, 0) == pdTRUE && cmd != 0) {
                executeAudioCommand(cmd);
            }
            audio_busy = false;
        }
    }
}

} // namespace

namespace CityElAudio {

const char *blinkerSoundName(BlinkerSound mode) {
    switch (mode) {
        case BlinkerSound::C64_BLIP:   return "C64_BLIP";
        case BlinkerSound::R2_WARBLE:  return "R2_WARBLE";
        case BlinkerSound::R2_EXPRESS: return "R2_EXPRESS";
        default:                       return "RELAY_CLICK";
    }
}

void buildRelayWaveforms(float volume) {
    uint32_t lfsr = 0xACE1u;
    memset(silence_buf, 0, sizeof(silence_buf));

    for (int i = 0; i < CLICK_SAMPLES; i++) {
        float t = static_cast<float>(i) / static_cast<float>(SAMPLE_RATE);
        float env_body = expf(-t * 140.0f);
        float env_snap = expf(-t * 380.0f);

        lfsr = (lfsr >> 1) ^ (-(lfsr & 1u) & 0xB400u);
        float noise = (static_cast<float>(static_cast<int16_t>(lfsr)) / 32768.0f) * env_snap;

        float tick_val = (0.95f * sinf(2.0f * static_cast<float>(M_PI) * 1650.0f * t) +
                          0.65f * sinf(2.0f * static_cast<float>(M_PI) * 2900.0f * t)) * env_body + (0.85f * noise);
        int16_t pcm_tick = static_cast<int16_t>(constrain(tick_val * volume * 32767.0f, -32767.0f, 32767.0f));
        tick_wave[i * 2]     = pcm_tick;
        tick_wave[i * 2 + 1] = pcm_tick;

        float tock_val = (1.05f * sinf(2.0f * static_cast<float>(M_PI) * 980.0f * t) +
                          0.60f * sinf(2.0f * static_cast<float>(M_PI) * 1850.0f * t)) * env_body + (0.70f * noise);
        int16_t pcm_tock = static_cast<int16_t>(constrain(tock_val * volume * 32767.0f, -32767.0f, 32767.0f));
        tock_wave[i * 2]     = pcm_tock;
        tock_wave[i * 2 + 1] = pcm_tock;
    }
}

bool begin(float volume) {
    buildRelayWaveforms(volume);
    current_blinker_sound = DEFAULT_BLINKER_SOUND;

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_PORT_NUM, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = 3;
    chan_cfg.dma_frame_num = DMA_FRAME_LEN;
    chan_cfg.auto_clear = true;

    if (i2s_new_channel(&chan_cfg, &tx_handle, nullptr) != ESP_OK) return false;

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = static_cast<gpio_num_t>(I2S_BCLK_PIN),
            .ws = static_cast<gpio_num_t>(I2S_LRC_PIN),
            .dout = static_cast<gpio_num_t>(I2S_DOUT_PIN),
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };

    if (i2s_channel_init_std_mode(tx_handle, &std_cfg) != ESP_OK) return false;
    if (i2s_channel_enable(tx_handle) != ESP_OK) return false;

    audio_ready = true;
    xTaskCreate(audioClickTask, "AudioSynth", 4096, nullptr, 2, &audio_task_handle);
    Serial.printf("[AUDIO] MAX98357A I2S Synthesizer Ready (blinker=%s)!\n",
                  blinkerSoundName(current_blinker_sound));
    return true;
}

void setBlinkerSound(BlinkerSound mode) {
    uint8_t idx = static_cast<uint8_t>(mode);
    current_blinker_sound = (idx < BLINKER_SOUND_COUNT) ? mode : DEFAULT_BLINKER_SOUND;
    r2_express_on_count = 0;
}

BlinkerSound getBlinkerSound() {
    return current_blinker_sound;
}

BlinkerSound stepBlinkerSound(int8_t direction) {
    int next_idx = static_cast<int>(current_blinker_sound) + (direction >= 0 ? 1 : -1);
    if (next_idx < 0) next_idx = static_cast<int>(BLINKER_SOUND_COUNT) - 1;
    if (next_idx >= static_cast<int>(BLINKER_SOUND_COUNT)) next_idx = 0;

    BlinkerSound next = static_cast<BlinkerSound>(next_idx);
    current_blinker_sound = next;
    r2_express_on_count = 0;
    Serial.printf("[AUDIO] Blinker sound switched to: %s\n", blinkerSoundName(next));
    // Play signature flair when previewing R2_EXPRESS in Settings so user hears how B4 differs
    playBlinkerSound(true, next == BlinkerSound::R2_EXPRESS);
    return next;
}

BlinkerSound toggleBlinkerSound() {
    return stepBlinkerSound(1);
}

void setVolumeLevel(uint8_t level) {
    uint8_t clamped = (level <= SOUND_VOLUME_MAX_LEVEL) ? level : DEFAULT_SOUND_VOLUME_LEVEL;
    current_volume_level = clamped;
    current_volume_scale = SOUND_VOLUME_LEVEL_SCALE[clamped];
}

uint8_t getVolumeLevel() {
    return current_volume_level;
}

void playRelayClick(bool is_tick) {
    dispatchAudioCommand(is_tick ? CMD_RELAY_TICK : CMD_RELAY_TOCK);
}

void playBlinkerSound(bool is_on, bool preview_flair) {
    uint32_t now = millis();
    if (now - last_blinker_edge_ms > 1500UL) {
        r2_express_on_count = 0;
    }
    last_blinker_edge_ms = now;

    switch (current_blinker_sound) {
        case BlinkerSound::C64_BLIP:
            dispatchAudioCommand(is_on ? CMD_C64_ON : CMD_C64_OFF);
            break;
        case BlinkerSound::R2_WARBLE:
            dispatchAudioCommand(is_on ? CMD_R2_WARBLE_ON : CMD_R2_WARBLE_OFF);
            break;
        case BlinkerSound::R2_EXPRESS:
            if (is_on) {
                bool flair = preview_flair || ((r2_express_on_count % 3U) == 2U);
                r2_express_on_count++;
                dispatchAudioCommand(flair ? CMD_R2_FLAIR_ON : CMD_R2_PIP_ON);
            } else {
                dispatchAudioCommand(CMD_R2_PIP_OFF);
            }
            break;
        case BlinkerSound::RELAY_CLICK:
        default:
            dispatchAudioCommand(is_on ? CMD_RELAY_TICK : CMD_RELAY_TOCK);
            break;
    }
}

void updateTurnSignalClicks(const CityElState &car) {
    static bool prev_blinker_lit = false;
    bool current_blinker_lit = !car.power_off && (car.turn_left || car.turn_right || car.hazard_lights);

    if (current_blinker_lit != prev_blinker_lit) {
        if (!car.power_off) {
            playBlinkerSound(current_blinker_lit, false);
        }
        prev_blinker_lit = current_blinker_lit;
    }
}

void playStartupSound() {
    if (!audio_ready || current_volume_scale <= 0.0f) return;
    static constexpr const char *kNames[5] = {
        "S1 Eager Co-Pilot",
        "S2 Scanner Lock",
        "S3 Wolf-Whistle",
        "S4 Shake-Awake",
        "S5 Happy Triplet"
    };
    uint32_t pick = esp_random() % 5U;
    Serial.printf("[AUDIO] Playing R2-D2 startup sound: %s\n", kNames[pick]);
    dispatchAudioCommand(CMD_STARTUP_S1 + pick);
}

void playPowerDownSound(bool uninterruptible) {
    if (!audio_ready || current_volume_scale <= 0.0f) return;
    static constexpr const char *kNames[5] = {
        "D1 Worried Whistle (#13)",
        "D2 Sad Dome Droop",
        "D3 Grumpy Mutter-Off",
        "D4 Sleepy Purr",
        "D5 Mini Scream-Fade"
    };
    uint32_t pick = esp_random() % 5U;
    Serial.printf("[AUDIO] Playing R2-D2 power-down sound: %s\n", kNames[pick]);
    uint32_t cmd = (CMD_SHUTDOWN_D1 + pick) | (uninterruptible ? CMD_FLAG_LOCKED : 0UL);
    dispatchAudioCommand(cmd);
}

void waitUntilIdle(uint32_t timeout_ms) {
    if (!audio_ready) return;
    uint32_t start_ms = millis();
    while (audio_busy && (millis() - start_ms < timeout_ms)) {
        delay(5);
    }
}

}
