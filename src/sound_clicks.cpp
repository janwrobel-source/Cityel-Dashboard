#include "sound_clicks.h"
#include "pins.h"

#include <Arduino.h>
#include <driver/i2s_std.h>
#include <esp_random.h>
#include <math.h>

namespace {

constexpr i2s_port_t I2S_PORT_NUM = I2S_NUM_0;
constexpr uint32_t SAMPLE_RATE = 44100;
constexpr float INV_SR = 1.0f / 44100.0f;
constexpr float TWO_PI_F = 2.0f * (float)M_PI;
constexpr int DMA_FRAME_LEN = 256;
constexpr int CLICK_SAMPLES = 1024; // 23.2 ms at 44.1 kHz (exact 4x DMA_FRAME_LEN)

enum AudioCmd : uint32_t {
    CMD_RELAY_TICK    = 1,
    CMD_RELAY_TOCK    = 2,
    CMD_C64_ON        = 3,
    CMD_C64_OFF       = 4,
    CMD_POWER_DOWN_9  = 5,
    CMD_POWER_DOWN_13 = 6
};

i2s_chan_handle_t tx_handle = nullptr;
TaskHandle_t audio_task_handle = nullptr;
int16_t tick_wave[CLICK_SAMPLES * 2];
int16_t tock_wave[CLICK_SAMPLES * 2];
int16_t silence_buf[DMA_FRAME_LEN * 2];
int16_t stream_buf[DMA_FRAME_LEN * 2];
bool audio_ready = false;
volatile bool audio_busy = false;
volatile BlinkerSound current_blinker_sound = DEFAULT_BLINKER_SOUND;
volatile uint8_t current_volume_level = DEFAULT_SOUND_VOLUME_LEVEL;
volatile float current_volume_scale = SOUND_VOLUME_LEVEL_SCALE[DEFAULT_SOUND_VOLUME_LEVEL];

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

void primeAndFlushLeadIn() {
    size_t bytes_written = 0;
    // Drain the 2 stale descriptor pointers from msg_queue so audio aligns to a fresh DMA buffer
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

// #3: 1987 C64 / Arcade SID 28% Pulse-Wave Blip (C5 = 523.25 Hz on ON, G4 = 392.00 Hz on OFF)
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

// #9: Power-Off Option A — Supercapacitor Shutdown Flourish (D5 -> A4 -> F#4 -> D4 with tape glide)
void streamPowerDown9ToI2S() {
    if (!audio_ready || !tx_handle) return;
    const float vol_scale = current_volume_scale;
    if (vol_scale <= 0.0f) return;
    const float gain = AUDIO_EVENT_VOLUME * vol_scale;

    struct NoteSpec {
        int start_sample;
        int dur_samples;
        float f0;
        float dur_sec;
        float decay;
        bool droop;
    };

    const NoteSpec notes[4] = {
        { 0,                             static_cast<int>(0.22f * SAMPLE_RATE), 587.33f, 0.22f, 9.0f, false },
        { static_cast<int>(0.16f * SAMPLE_RATE), static_cast<int>(0.22f * SAMPLE_RATE), 440.00f, 0.22f, 9.0f, false },
        { static_cast<int>(0.32f * SAMPLE_RATE), static_cast<int>(0.24f * SAMPLE_RATE), 369.99f, 0.24f, 9.0f, false },
        { static_cast<int>(0.48f * SAMPLE_RATE), static_cast<int>(0.62f * SAMPLE_RATE), 293.66f, 0.62f, 4.2f, true  },
    };

    const int total_samples = 198 * DMA_FRAME_LEN; // 50,688 samples (~1.15 s)
    const int fade_n = 132; // 3 ms
    float phases[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    size_t bytes_written = 0;

    primeAndFlushLeadIn();

    for (int base = 0; base < total_samples; base += DMA_FRAME_LEN) {
        for (int i = 0; i < DMA_FRAME_LEN; i++) {
            int s_idx = base + i;
            float mix = 0.0f;

            for (int k = 0; k < 4; k++) {
                int local = s_idx - notes[k].start_sample;
                if (local >= 0 && local < notes[k].dur_samples) {
                    float t = static_cast<float>(local) * INV_SR;
                    float f = notes[k].f0;
                    if (notes[k].droop) {
                        float u = t / notes[k].dur_sec;
                        f *= (1.0f - 0.14f * u * u);
                    }
                    phases[k] += TWO_PI_F * f * INV_SR;
                    if (phases[k] >= TWO_PI_F) phases[k] -= TWO_PI_F;

                    float ph = phases[k];
                    float s = 0.70f * sinf(ph) + 0.30f * sinf(2.0f * ph) + 0.15f * sinf(3.0f * ph);
                    float env = expf(-t * notes[k].decay) * (1.0f - expf(-t * 500.0f));
                    mix += s * env * 0.52f * edgeFade(local, notes[k].dur_samples, fade_n);
                }
            }

            int16_t pcm = floatToPcm16(mix * gain);
            stream_buf[i * 2]     = pcm;
            stream_buf[i * 2 + 1] = pcm;
        }
        i2s_channel_write(tx_handle, stream_buf, sizeof(stream_buf), &bytes_written, 100);
    }

    flushLeadOut();
}

// #13: Power-Off Option B — Worried Astromech Droid Whistle (4 FM whistle syllables)
void streamPowerDown13ToI2S() {
    if (!audio_ready || !tx_handle) return;
    const float vol_scale = current_volume_scale;
    if (vol_scale <= 0.0f) return;
    const float gain = AUDIO_EVENT_VOLUME * vol_scale;

    struct WhistleSeg {
        int start_sample;
        int dur_samples;
        float f0;
        float f1;
        float dur_sec;
        float fm_hz;
    };

    const WhistleSeg segs[4] = {
        { 0,                             static_cast<int>(0.14f * SAMPLE_RATE), 1450.0f, 2150.0f, 0.14f, 18.0f },
        { static_cast<int>(0.17f * SAMPLE_RATE), static_cast<int>(0.13f * SAMPLE_RATE), 1950.0f, 1620.0f, 0.13f, 35.0f },
        { static_cast<int>(0.33f * SAMPLE_RATE), static_cast<int>(0.10f * SAMPLE_RATE), 2250.0f, 2480.0f, 0.10f, 12.0f },
        { static_cast<int>(0.47f * SAMPLE_RATE), static_cast<int>(0.52f * SAMPLE_RATE), 1880.0f,  760.0f, 0.52f,  9.0f },
    };

    const int total_samples = 180 * DMA_FRAME_LEN; // 46,080 samples (~1.04 s)
    const int fade_n = 132; // 3 ms
    float phases[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    size_t bytes_written = 0;

    primeAndFlushLeadIn();

    for (int base = 0; base < total_samples; base += DMA_FRAME_LEN) {
        for (int i = 0; i < DMA_FRAME_LEN; i++) {
            int s_idx = base + i;
            float mix = 0.0f;

            for (int k = 0; k < 4; k++) {
                int local = s_idx - segs[k].start_sample;
                if (local >= 0 && local < segs[k].dur_samples) {
                    float t = static_cast<float>(local) * INV_SR;
                    float u = t / segs[k].dur_sec;
                    float f = segs[k].f0 + (segs[k].f1 - segs[k].f0) * powf(u, 0.85f)
                            + 45.0f * sinf(TWO_PI_F * segs[k].fm_hz * t);

                    phases[k] += TWO_PI_F * f * INV_SR;
                    if (phases[k] >= TWO_PI_F) phases[k] -= TWO_PI_F;

                    float ph = phases[k];
                    float env = powf(sinf((float)M_PI * u), 0.45f);
                    float s = (0.85f * sinf(ph) + 0.15f * sinf(2.0f * ph)) * env * 0.55f;
                    mix += s * edgeFade(local, segs[k].dur_samples, fade_n);
                }
            }

            int16_t pcm = floatToPcm16(mix * gain);
            stream_buf[i * 2]     = pcm;
            stream_buf[i * 2 + 1] = pcm;
        }
        i2s_channel_write(tx_handle, stream_buf, sizeof(stream_buf), &bytes_written, 100);
    }

    flushLeadOut();
}

void executeAudioCommand(uint32_t cmd) {
    switch (cmd) {
        case CMD_RELAY_TICK:    writeClickToI2S(true);         break;
        case CMD_RELAY_TOCK:    writeClickToI2S(false);        break;
        case CMD_C64_ON:        streamC64BlipToI2S(true);      break;
        case CMD_C64_OFF:       streamC64BlipToI2S(false);     break;
        case CMD_POWER_DOWN_9:  streamPowerDown9ToI2S();       break;
        case CMD_POWER_DOWN_13: streamPowerDown13ToI2S();      break;
        default: break;
    }
}

void dispatchAudioCommand(uint32_t cmd) {
    if (!audio_ready || current_volume_scale <= 0.0f) return;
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
            // Check immediately if another command arrived while playing before clearing audio_busy
            if (xTaskNotifyWait(0, UINT32_MAX, &cmd, 0) == pdTRUE && cmd != 0) {
                executeAudioCommand(cmd);
            }
            audio_busy = false;
        }
    }
}

} // namespace

namespace CityElAudio {

void buildRelayWaveforms(float volume) {
    uint32_t lfsr = 0xACE1u;
    memset(silence_buf, 0, sizeof(silence_buf));

    for (int i = 0; i < CLICK_SAMPLES; i++) {
        float t = (float)i / (float)SAMPLE_RATE;
        float env_body  = expf(-t * 140.0f);
        float env_snap  = expf(-t * 380.0f);

        lfsr = (lfsr >> 1) ^ (-(lfsr & 1u) & 0xB400u);
        float noise = ((float)(int16_t)lfsr / 32768.0f) * env_snap;

        // Hard mechanical armature strike + resonant relay body (overdriven & clamped for maximum RMS punch)
        float tick_val = (0.95f * sinf(2.0f * M_PI * 1650.0f * t) +
                          0.65f * sinf(2.0f * M_PI * 2900.0f * t)) * env_body + (0.85f * noise);
        int16_t pcm_tick = (int16_t)constrain(tick_val * volume * 32767.0f, -32767.0f, 32767.0f);
        tick_wave[i * 2] = pcm_tick;
        tick_wave[i * 2 + 1] = pcm_tick;

        float tock_val = (1.05f * sinf(2.0f * M_PI * 980.0f * t) +
                          0.60f * sinf(2.0f * M_PI * 1850.0f * t)) * env_body + (0.70f * noise);
        int16_t pcm_tock = (int16_t)constrain(tock_val * volume * 32767.0f, -32767.0f, 32767.0f);
        tock_wave[i * 2] = pcm_tock;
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
            .bclk = (gpio_num_t)I2S_BCLK_PIN,
            .ws = (gpio_num_t)I2S_LRC_PIN,
            .dout = (gpio_num_t)I2S_DOUT_PIN,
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
    xTaskCreate(audioClickTask, "AudioSynth", 3072, nullptr, 2, &audio_task_handle);
    Serial.printf("[AUDIO] MAX98357A I2S Synthesizer Ready (blinker=%s)!\n",
                  current_blinker_sound == BlinkerSound::C64_BLIP ? "C64_BLIP" : "RELAY_CLICK");
    return true;
}

void setBlinkerSound(BlinkerSound mode) {
    current_blinker_sound = mode;
}

BlinkerSound getBlinkerSound() {
    return current_blinker_sound;
}

BlinkerSound toggleBlinkerSound() {
    BlinkerSound next = (current_blinker_sound == BlinkerSound::RELAY_CLICK)
                      ? BlinkerSound::C64_BLIP
                      : BlinkerSound::RELAY_CLICK;
    current_blinker_sound = next;
    Serial.printf("[AUDIO] Blinker sound switched to: %s\n",
                  next == BlinkerSound::C64_BLIP ? "C64_BLIP" : "RELAY_CLICK");
    playBlinkerSound(true);
    return next;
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

void playBlinkerSound(bool is_on) {
    if (current_blinker_sound == BlinkerSound::C64_BLIP) {
        dispatchAudioCommand(is_on ? CMD_C64_ON : CMD_C64_OFF);
    } else {
        dispatchAudioCommand(is_on ? CMD_RELAY_TICK : CMD_RELAY_TOCK);
    }
}

void updateTurnSignalClicks(const CityElState &car) {
    static bool prev_blinker_lit = false;
    bool current_blinker_lit = !car.power_off && (car.turn_left || car.turn_right || car.hazard_lights);

    if (current_blinker_lit != prev_blinker_lit) {
        if (!car.power_off) {
            playBlinkerSound(current_blinker_lit);
        }
        prev_blinker_lit = current_blinker_lit;
    }
}

void playPowerDownSound() {
    if (!audio_ready || current_volume_scale <= 0.0f) return;
    bool pick_droid = (esp_random() & 1U) != 0;
    Serial.printf("[AUDIO] Playing power-down sound: %s\n",
                  pick_droid ? "#13 Worried Droid Whistle" : "#9 Supercap Shutdown Flourish");
    dispatchAudioCommand(pick_droid ? CMD_POWER_DOWN_13 : CMD_POWER_DOWN_9);
}

void waitUntilIdle(uint32_t timeout_ms) {
    if (!audio_ready) return;
    uint32_t start_ms = millis();
    while (audio_busy && (millis() - start_ms < timeout_ms)) {
        delay(5);
    }
}

}
