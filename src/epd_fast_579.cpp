#include "epd_fast_579.h"

#include <math.h>
#include <string.h>
#include "rtc_clock.h"

CityElEpd579::CityElEpd579(int16_t cs, int16_t dc, int16_t rst, int16_t busy, int16_t sck, int16_t mosi)
    : GxEPD2_EPD(cs, dc, rst, busy, HIGH, 10000000, WIDTH, HEIGHT, panel,
                 hasColor, hasPartialUpdate, hasFastPartialUpdate) {
    enableRead(sck, mosi);
}

void CityElEpd579::setPartialMode(EpdPartialMode mode) {
    EpdPartialMode clean = (mode == EpdPartialMode::CUSTOM_FAST_LUT)
                         ? EpdPartialMode::CUSTOM_FAST_LUT
                         : EpdPartialMode::OTP_KEEPALIVE;
    if (clean != _partial_mode) {
        _partial_mode = clean;
        // Force clean LUT upload when entering CUSTOM_FAST_LUT after OTP updates
        _custom_lut_loaded = false;
    }
}

uint16_t CityElEpd579::estimateCustomWaveformMs(float temp_c) {
    // Phase A (drive_frames) + Phase B (1 settle frame) + EOPT (2 discharge frames) at 100 Hz (10 ms/frame)
    return static_cast<uint16_t>((_computeCustomDriveFrames(temp_c) + 3U) * 10U);
}

void CityElEpd579::clearScreen(uint8_t value) {
    _writeScreenBuffer(0x26, value); // previous
    _writeScreenBuffer(0x24, value); // current
    refresh(false);                  // full refresh
    _initial_write = false;
}

void CityElEpd579::writeScreenBuffer(uint8_t value) {
    if (_initial_write) {
        clearScreen(value);
        return;
    }
    _writeScreenBuffer(0x24, value);
}

void CityElEpd579::writeScreenBufferAgain(uint8_t value) {
    _writeScreenBuffer(0x24, value);
    _writeScreenBuffer(0x26, value);
}

void CityElEpd579::_fillControllerRamBlock(uint8_t command, uint8_t value, uint32_t byte_count) {
    uint8_t chunk[64];
    memset(chunk, value, sizeof(chunk));

    _writeCommand(command);
    _startTransfer();
    while (byte_count > 0) {
        uint32_t n = (byte_count > sizeof(chunk)) ? sizeof(chunk) : byte_count;
#if defined(ESP32)
        _pSPIx->writeBytes(chunk, n);
#else
        for (uint32_t i = 0; i < n; i++) _transfer(value);
#endif
        byte_count -= n;
    }
    _endTransfer();
}

void CityElEpd579::_writeScreenBuffer(uint8_t command, uint8_t value) {
    if (!_init_display_done) _InitDisplay();
    constexpr uint32_t half_panel_bytes = (uint32_t(WIDTH / 2) * uint32_t(HEIGHT)) / 8UL;

    _setPartialRamAreaMaster(0, 0, WIDTH / 2, HEIGHT);
    _fillControllerRamBlock(command, value, half_panel_bytes);

    _setPartialRamAreaMaster(0, HEIGHT / 2, WIDTH / 2, HEIGHT);
    _fillControllerRamBlock(command, value, half_panel_bytes);

    _setPartialRamAreaSlave(0, 0, WIDTH / 2, HEIGHT / 2);
    _fillControllerRamBlock(static_cast<uint8_t>(command | 0x80), value, half_panel_bytes);

    _setPartialRamAreaSlave(0, HEIGHT / 2, WIDTH / 2, HEIGHT);
    _fillControllerRamBlock(static_cast<uint8_t>(command | 0x80), value, half_panel_bytes);
}

void CityElEpd579::writeImage(const uint8_t bitmap[], int16_t x, int16_t y, int16_t w, int16_t h,
                              bool invert, bool mirror_y, bool pgm) {
    _writeImage(0x24, bitmap, x, y, w, h, invert, mirror_y, pgm);
}

void CityElEpd579::writeImageForFullRefresh(const uint8_t bitmap[], int16_t x, int16_t y, int16_t w, int16_t h,
                                            bool invert, bool mirror_y, bool pgm) {
    _writeImage(0x26, bitmap, x, y, w, h, invert, mirror_y, pgm);
    _writeImage(0x24, bitmap, x, y, w, h, invert, mirror_y, pgm);
}

void CityElEpd579::writeImageAgain(const uint8_t bitmap[], int16_t x, int16_t y, int16_t w, int16_t h,
                                   bool invert, bool mirror_y, bool pgm) {
    _writeImage(0x26, bitmap, x, y, w, h, invert, mirror_y, pgm);
    _writeImage(0x24, bitmap, x, y, w, h, invert, mirror_y, pgm);
}

void CityElEpd579::writeImageToPrevious(const uint8_t bitmap[], int16_t x, int16_t y, int16_t w, int16_t h,
                                        bool invert, bool mirror_y, bool pgm) {
    _writeImage(0x26, bitmap, x, y, w, h, invert, mirror_y, pgm);
}

void CityElEpd579::_writeImage(uint8_t command, const uint8_t bitmap[], int16_t x, int16_t y, int16_t w, int16_t h,
                               bool invert, bool mirror_y, bool pgm) {
    int16_t wbb = (w + 7) / 8;
    x -= (x >= 0) ? (x % 8) : (-x % 8);
    w = wbb * 8;
    int16_t x1 = (x < 0) ? 0 : x;
    int16_t y1 = (y < 0) ? 0 : y;
    int16_t w1 = (x + w < int16_t(WIDTH)) ? w : (int16_t(WIDTH) - x);
    int16_t h1 = (y + h < int16_t(HEIGHT)) ? h : (int16_t(HEIGHT) - y);
    int16_t dx1 = x1 - x;
    int16_t dy1 = y1 - y;
    w1 -= dx1;
    h1 -= dy1;
    if ((w1 <= 0) || (h1 <= 0)) return;
    if (!_init_display_done) _InitDisplay();
    if (_initial_write) writeScreenBuffer();
    _writeFromImage(command, bitmap, x1, y1, w1, h1, wbb, h, dx1, dy1, invert, mirror_y, pgm);
    yield();
}

void CityElEpd579::_writeFromImage(uint8_t command, const uint8_t bitmap[], int16_t x1, int16_t y1,
                                   int16_t w1, int16_t h1, int16_t wbb, int16_t hb, int16_t dx, int16_t dy,
                                   bool invert, bool mirror_y, bool pgm) {
    // Upper-left quadrant: Slave SSD1683 (x = 0..395, y = 0..135)
    if ((x1 < int16_t(WIDTH / 2)) && (y1 < int16_t(HEIGHT / 2))) {
        int16_t ws = (x1 + w1 <= int16_t(WIDTH / 2)) ? w1 : (int16_t(WIDTH / 2) - x1);
        int16_t hs = (y1 + h1 <= int16_t(HEIGHT / 2)) ? h1 : (int16_t(HEIGHT / 2) - y1);
        _setPartialRamAreaSlave(x1, y1, ws, hs, 0x03);
        _writeCommand(static_cast<uint8_t>(command | 0x80));
        _writeDataFromImage(bitmap, ws, hs, wbb, hb, dx, dy, invert, mirror_y, pgm);
    }

    // Upper-right quadrant: Master SSD1683 (x = 396..791, y = 0..135, X-decrement mode 0x02)
    if (((x1 + w1) > int16_t(WIDTH / 2)) && (y1 < int16_t(HEIGHT / 2))) {
        int16_t wm = (x1 >= int16_t(WIDTH / 2)) ? w1 : ((x1 + w1) - int16_t(WIDTH / 2));
        int16_t hm = (y1 + h1 <= int16_t(HEIGHT / 2)) ? h1 : (int16_t(HEIGHT / 2) - y1);
        int16_t xm = (x1 < int16_t(WIDTH / 2)) ? (int16_t(WIDTH / 2) - wm) : (int16_t(WIDTH) - x1 - wm);
        _setPartialRamAreaMaster(xm, y1, wm, hm, 0x02);
        _writeCommand(command);
        _writeDataFromImage(bitmap, wm, hm, wbb, hb, dx + w1 - wm, dy, invert, mirror_y, pgm);
    }

    // Lower-left quadrant: Slave SSD1683 (x = 0..395, y = 136..271)
    if ((x1 < int16_t(WIDTH / 2)) && ((y1 + h1) > int16_t(HEIGHT / 2))) {
        int16_t ws = (x1 + w1 <= int16_t(WIDTH / 2)) ? w1 : (int16_t(WIDTH / 2) - x1);
        int16_t hs = (y1 >= int16_t(HEIGHT / 2)) ? h1 : ((y1 + h1) - int16_t(HEIGHT / 2));
        int16_t ys = (y1 >= int16_t(HEIGHT / 2)) ? y1 : int16_t(HEIGHT / 2);
        _setPartialRamAreaSlave(x1, ys, ws, hs, 0x03);
        _writeCommand(static_cast<uint8_t>(command | 0x80));
        _writeDataFromImage(bitmap, ws, hs, wbb, hb, dx, dy + h1 - hs, invert, mirror_y, pgm);
    }

    // Lower-right quadrant: Master SSD1683 (x = 396..791, y = 136..271, X-decrement mode 0x02)
    if (((x1 + w1) > int16_t(WIDTH / 2)) && ((y1 + h1) > int16_t(HEIGHT / 2))) {
        int16_t wm = (x1 >= int16_t(WIDTH / 2)) ? w1 : ((x1 + w1) - int16_t(WIDTH / 2));
        int16_t hm = (y1 >= int16_t(HEIGHT / 2)) ? h1 : ((y1 + h1) - int16_t(HEIGHT / 2));
        int16_t xm = (x1 < int16_t(WIDTH / 2)) ? (int16_t(WIDTH / 2) - wm) : (int16_t(WIDTH) - x1 - wm);
        int16_t ym = (y1 >= int16_t(HEIGHT / 2)) ? y1 : int16_t(HEIGHT / 2);
        _setPartialRamAreaMaster(xm, ym, wm, hm, 0x02);
        _writeCommand(command);
        _writeDataFromImage(bitmap, wm, hm, wbb, hb, dx + w1 - wm, dy + h1 - hm, invert, mirror_y, pgm);
    }
}

void CityElEpd579::_writeDataFromImage(const uint8_t bitmap[], int16_t w, int16_t h, int16_t wbb, int16_t hb,
                                       int16_t dx, int16_t dy, bool invert, bool mirror_y, bool pgm) {
    // Each SSD1683 half is at most 396 px -> (396 + 7) / 8 = 50 bytes per scanline.
    uint8_t row_buf[((WIDTH / 2) + 7) / 8];
    const int16_t row_bytes = (w + 7) / 8;

    _startTransfer();
    for (int16_t i = 0; i < h; i++) {
        const int16_t row_offset = mirror_y ? ((hb - 1 - (i + dy)) * wbb) : ((i + dy) * wbb);
        int16_t out_idx = 0;
        for (int16_t j = 0; j < w; j += 8) {
            const int32_t idx = int32_t((j + dx) / 8) + int32_t(row_offset);
            uint8_t data = pgm ? pgm_read_byte(&bitmap[idx]) : bitmap[idx];
            if (invert) data = static_cast<uint8_t>(~data);
            row_buf[out_idx++] = data;
        }
#if defined(ESP32)
        _pSPIx->writeBytes(row_buf, row_bytes);
#else
        for (int16_t b = 0; b < row_bytes; b++) _transfer(row_buf[b]);
#endif
    }
    _endTransfer();
}

void CityElEpd579::writeImagePart(const uint8_t bitmap[], int16_t x_part, int16_t y_part,
                                  int16_t w_bitmap, int16_t h_bitmap, int16_t x, int16_t y, int16_t w, int16_t h,
                                  bool invert, bool mirror_y, bool pgm) {
    _writeImagePart(0x24, bitmap, x_part, y_part, w_bitmap, h_bitmap, x, y, w, h, invert, mirror_y, pgm);
}

void CityElEpd579::writeImagePartAgain(const uint8_t bitmap[], int16_t x_part, int16_t y_part,
                                       int16_t w_bitmap, int16_t h_bitmap, int16_t x, int16_t y, int16_t w, int16_t h,
                                       bool invert, bool mirror_y, bool pgm) {
    _writeImagePart(0x24, bitmap, x_part, y_part, w_bitmap, h_bitmap, x, y, w, h, invert, mirror_y, pgm);
    _writeImagePart(0x26, bitmap, x_part, y_part, w_bitmap, h_bitmap, x, y, w, h, invert, mirror_y, pgm);
}

void CityElEpd579::writeImagePartToPrevious(const uint8_t bitmap[], int16_t x_part, int16_t y_part,
                                            int16_t w_bitmap, int16_t h_bitmap, int16_t x, int16_t y, int16_t w, int16_t h,
                                            bool invert, bool mirror_y, bool pgm) {
    _writeImagePart(0x26, bitmap, x_part, y_part, w_bitmap, h_bitmap, x, y, w, h, invert, mirror_y, pgm);
}

void CityElEpd579::_writeImagePart(uint8_t command, const uint8_t bitmap[], int16_t x_part, int16_t y_part,
                                   int16_t w_bitmap, int16_t h_bitmap, int16_t x, int16_t y, int16_t w, int16_t h,
                                   bool invert, bool mirror_y, bool pgm) {
    if ((w_bitmap < 0) || (h_bitmap < 0) || (w < 0) || (h < 0)) return;
    if ((x_part < 0) || (x_part >= w_bitmap)) return;
    if ((y_part < 0) || (y_part >= h_bitmap)) return;
    int16_t wb_bitmap = (w_bitmap + 7) / 8;
    x_part -= x_part % 8;
    w = (w_bitmap - x_part < w) ? (w_bitmap - x_part) : w;
    h = (h_bitmap - y_part < h) ? (h_bitmap - y_part) : h;
    x -= x % 8;
    w = 8 * ((w + 7) / 8);
    int16_t x1 = (x < 0) ? 0 : x;
    int16_t y1 = (y < 0) ? 0 : y;
    int16_t w1 = (x + w < int16_t(WIDTH)) ? w : (int16_t(WIDTH) - x);
    int16_t h1 = (y + h < int16_t(HEIGHT)) ? h : (int16_t(HEIGHT) - y);
    int16_t dx = x1 - x;
    int16_t dy = y1 - y;
    w1 -= dx;
    h1 -= dy;
    if ((w1 <= 0) || (h1 <= 0)) return;
    if (!_init_display_done) _InitDisplay();
    if (_initial_write) writeScreenBuffer();
    _writeFromImage(command, bitmap, x1, y1, w1, h1, wb_bitmap, h_bitmap, dx + x_part, dy + y_part, invert, mirror_y, pgm);
    yield();
}

void CityElEpd579::writeImage(const uint8_t *black, const uint8_t * /*color*/, int16_t x, int16_t y, int16_t w, int16_t h,
                              bool invert, bool mirror_y, bool pgm) {
    if (black) writeImage(black, x, y, w, h, invert, mirror_y, pgm);
}

void CityElEpd579::writeImagePart(const uint8_t *black, const uint8_t * /*color*/, int16_t x_part, int16_t y_part,
                                  int16_t w_bitmap, int16_t h_bitmap, int16_t x, int16_t y, int16_t w, int16_t h,
                                  bool invert, bool mirror_y, bool pgm) {
    if (black) writeImagePart(black, x_part, y_part, w_bitmap, h_bitmap, x, y, w, h, invert, mirror_y, pgm);
}

void CityElEpd579::writeNative(const uint8_t *data1, const uint8_t * /*data2*/, int16_t x, int16_t y, int16_t w, int16_t h,
                               bool invert, bool mirror_y, bool pgm) {
    if (data1) writeImage(data1, x, y, w, h, invert, mirror_y, pgm);
}

void CityElEpd579::drawImage(const uint8_t bitmap[], int16_t x, int16_t y, int16_t w, int16_t h,
                             bool invert, bool mirror_y, bool pgm) {
    writeImage(bitmap, x, y, w, h, invert, mirror_y, pgm);
    refresh(x, y, w, h);
    writeImageAgain(bitmap, x, y, w, h, invert, mirror_y, pgm);
}

void CityElEpd579::drawImagePart(const uint8_t bitmap[], int16_t x_part, int16_t y_part,
                                 int16_t w_bitmap, int16_t h_bitmap, int16_t x, int16_t y, int16_t w, int16_t h,
                                 bool invert, bool mirror_y, bool pgm) {
    writeImagePart(bitmap, x_part, y_part, w_bitmap, h_bitmap, x, y, w, h, invert, mirror_y, pgm);
    refresh(x, y, w, h);
    writeImagePartAgain(bitmap, x_part, y_part, w_bitmap, h_bitmap, x, y, w, h, invert, mirror_y, pgm);
}

void CityElEpd579::drawImage(const uint8_t *black, const uint8_t * /*color*/, int16_t x, int16_t y, int16_t w, int16_t h,
                             bool invert, bool mirror_y, bool pgm) {
    if (black) drawImage(black, x, y, w, h, invert, mirror_y, pgm);
}

void CityElEpd579::drawImagePart(const uint8_t *black, const uint8_t * /*color*/, int16_t x_part, int16_t y_part,
                                 int16_t w_bitmap, int16_t h_bitmap, int16_t x, int16_t y, int16_t w, int16_t h,
                                 bool invert, bool mirror_y, bool pgm) {
    if (black) drawImagePart(black, x_part, y_part, w_bitmap, h_bitmap, x, y, w, h, invert, mirror_y, pgm);
}

void CityElEpd579::drawNative(const uint8_t *data1, const uint8_t * /*data2*/, int16_t x, int16_t y, int16_t w, int16_t h,
                              bool invert, bool mirror_y, bool pgm) {
    if (data1) drawImage(data1, x, y, w, h, invert, mirror_y, pgm);
}

void CityElEpd579::refresh(bool partial_update_mode) {
    if (partial_update_mode) {
        refresh(0, 0, WIDTH, HEIGHT);
    } else {
        _setPartialRamAreaSlave(0, 0, WIDTH / 2, HEIGHT);
        _setPartialRamAreaMaster(0, 0, WIDTH / 2, HEIGHT);
        _Update_Full();
        _initial_refresh = false;
    }
}

void CityElEpd579::refresh(int16_t x, int16_t y, int16_t w, int16_t h) {
    if (_initial_refresh) {
        refresh(false);
        return;
    }
    int16_t w1 = (x < 0) ? (w + x) : w;
    int16_t h1 = (y < 0) ? (h + y) : h;
    int16_t x1 = (x < 0) ? 0 : x;
    int16_t y1 = (y < 0) ? 0 : y;
    w1 = (x1 + w1 < int16_t(WIDTH)) ? w1 : (int16_t(WIDTH) - x1);
    h1 = (y1 + h1 < int16_t(HEIGHT)) ? h1 : (int16_t(HEIGHT) - y1);
    if ((w1 <= 0) || (h1 <= 0)) return;

    // Dual-cascade SSD1683 synchronously scans full gate range while differential LUT drives 0 V outside changed RAM
    _setPartialRamAreaSlave(0, 0, WIDTH / 2, HEIGHT);
    _setPartialRamAreaMaster(0, 0, WIDTH / 2, HEIGHT);
    _Update_Part();
}

void CityElEpd579::powerOff() {
    _PowerOff();
}

void CityElEpd579::hibernate() {
    _PowerOff();
    if (_rst >= 0) {
        _writeCommand(0x10); // Deep sleep mode
        _writeData(0x01);
        _hibernating = true;
        _init_display_done = false;
        _custom_lut_loaded = false;
    }
}

void CityElEpd579::_setPartialRamAreaMaster(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t mode) {
    _setPartialRamArea(x, y, w, h, mode, 0x00);
}

void CityElEpd579::_setPartialRamAreaSlave(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t mode) {
    _setPartialRamArea(x, y, w, h, mode, 0x80);
}

void CityElEpd579::_setPartialRamArea(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t mode, uint8_t target) {
    _writeCommand(static_cast<uint8_t>(0x11 | target));
    _writeData(mode);
    switch (mode) {
        case 0x00: // x decrement, y decrement
            _writeCommand(static_cast<uint8_t>(0x44 | target));
            _writeData((x + w - 1) / 8);
            _writeData(x / 8);
            _writeCommand(static_cast<uint8_t>(0x45 | target));
            _writeData((y + h - 1) % 256);
            _writeData((y + h - 1) / 256);
            _writeData(y % 256);
            _writeData(y / 256);
            _writeCommand(static_cast<uint8_t>(0x4E | target));
            _writeData((x + w - 1) / 8);
            _writeCommand(static_cast<uint8_t>(0x4F | target));
            _writeData((y + h - 1) % 256);
            _writeData((y + h - 1) / 256);
            break;
        case 0x01: // x increment, y decrement
            _writeCommand(static_cast<uint8_t>(0x44 | target));
            _writeData(x / 8);
            _writeData((x + w - 1) / 8);
            _writeCommand(static_cast<uint8_t>(0x45 | target));
            _writeData((y + h - 1) % 256);
            _writeData((y + h - 1) / 256);
            _writeData(y % 256);
            _writeData(y / 256);
            _writeCommand(static_cast<uint8_t>(0x4E | target));
            _writeData(x / 8);
            _writeCommand(static_cast<uint8_t>(0x4F | target));
            _writeData((y + h - 1) % 256);
            _writeData((y + h - 1) / 256);
            break;
        case 0x02: // x decrement, y increment (Master half)
            _writeCommand(static_cast<uint8_t>(0x44 | target));
            _writeData((x + w - 1) / 8);
            _writeData(x / 8);
            _writeCommand(static_cast<uint8_t>(0x45 | target));
            _writeData(y % 256);
            _writeData(y / 256);
            _writeData((y + h - 1) % 256);
            _writeData((y + h - 1) / 256);
            _writeCommand(static_cast<uint8_t>(0x4E | target));
            _writeData((x + w - 1) / 8);
            _writeCommand(static_cast<uint8_t>(0x4F | target));
            _writeData(y % 256);
            _writeData(y / 256);
            break;
        case 0x03: // x increment, y increment (Slave half)
            _writeCommand(static_cast<uint8_t>(0x44 | target));
            _writeData(x / 8);
            _writeData((x + w - 1) / 8);
            _writeCommand(static_cast<uint8_t>(0x45 | target));
            _writeData(y % 256);
            _writeData(y / 256);
            _writeData((y + h - 1) % 256);
            _writeData((y + h - 1) / 256);
            _writeCommand(static_cast<uint8_t>(0x4E | target));
            _writeData(x / 8);
            _writeCommand(static_cast<uint8_t>(0x4F | target));
            _writeData(y % 256);
            _writeData(y / 256);
            break;
    }
}

void CityElEpd579::_PowerOn() {
    if (!_power_is_on) {
        _writeCommand(0x22);
        _writeData(0xE0);
        _writeCommand(0x20);
        _waitWhileBusy("_PowerOn", power_on_time);
    }
    _power_is_on = true;
}

void CityElEpd579::_PowerOff() {
    if (_power_is_on) {
        _writeCommand(0x22);
        _writeData(0x83);
        _writeCommand(0x20);
        _waitWhileBusy("_PowerOff", power_off_time);
    }
    _power_is_on = false;
    _using_partial_mode = false;
}

void CityElEpd579::_InitDisplay() {
    if (_hibernating) _reset();
    _writeCommand(0x12); // SWRESET
    delay(10);

    _writeCommand(0x18); // Temperature Sensor Control
    _writeData(0x80);    // Select internal silicon temperature sensor
    _writeCommand(0x22); // Display Update Control 2
    _writeData(0xB1);    // Enable clock, load real temp into 0x1B, load factory OTP trim/LUT, disable clock
    _writeCommand(0x20); // Master Activation
    _waitWhileBusy(nullptr, 20);
    delay(2);

    // Always sample genuine in-panel temperature from 0x1B right after 0xB1 latched it
    // (before 0x1A = 0x64 fast-full index) so live in-car A/B switching has sensor data ready immediately.
    _pollPanelTemperature(false);

    _writeCommand(0x1A); // Select Good Display fast-full OTP LUT slot (100 C index)
    _writeData(0x64);
    _writeData(0x00);
    _writeCommand(0x22);
    _writeData(0x91);    // Load Mode-1 LUT for fast full refresh, disable clock
    _writeCommand(0x20);
    _waitWhileBusy(nullptr, 20);
    delay(2);

    _power_is_on = false;
    _using_partial_mode = false;
    _custom_lut_loaded = false;
    _init_display_done = true;
}

void CityElEpd579::_Update_Full() {
    _writeCommand(0x21); // Display Update Control 1
    _writeData(0x40);    // Bypass RED/previous RAM as 0 for full clear
    _writeData(0x10);    // Dual-SSD1683 cascade sync
    if (useFastFullUpdate) {
        _writeCommand(0x1A);
        _writeData(0x64);
        _writeData(0x00);
        _writeCommand(0x22);
        _writeData(0xD7); // Clock + Analog + Load OTP Mode-1 LUT + Display + PowerOff
    } else {
        _writeCommand(0x22);
        _writeData(0xF7);
    }
    _writeCommand(0x20);
    _waitWhileBusy("_Update_Full", full_refresh_time);
    _power_is_on = false;
    _using_partial_mode = false;
    _custom_lut_loaded = false;
}

void CityElEpd579::_Update_Part_OtpKeepAlive() {
    _writeCommand(0x3C); // Border Waveform Control
    _writeData(0x80);    // VCOM floating border
    _writeCommand(0x21); // Display Update Control 1
    _writeData(0x00);    // Normal differential comparison (0x26 old vs 0x24 new)
    _writeData(0x10);    // Dual-SSD1683 cascade sync
    _writeCommand(0x22); // Display Update Control 2
    // 0xFC = Enable Clock (0x80) | Enable Analog (0x40) | Load Internal Temp (0x20) |
    //        Load Factory OTP LUT (0x10) | Mode 2 Partial (0x08) | Display (0x04).
    // Omits 0x03 (Disable Analog & Clock) so HV charge pumps stay warm across blinker bursts,
    // skipping both the ~268 ms discharge and the ~96 ms ramp-up on consecutive frames.
    // 0xFC overwrites 0x32 LUT SRAM from factory OTP; mark custom LUT unloaded for future A->B switches
    _custom_lut_loaded = false;
    _writeData(0xFC);
    _writeCommand(0x20);
    _waitWhileBusy("_Update_Part_OTP", partial_refresh_time);
    _power_is_on = true;
    _using_partial_mode = true;
}

bool CityElEpd579::_readInPanelTempRegisterC(float &out_temp_c) {
    if ((_sck < 0) || (_mosi < 0) || (_cs < 0) || (_dc < 0)) {
        return false;
    }

    // Detach ESP32-S3 HW SPI MUX temporarily to perform half-duplex 4-wire SPI read on SDA (MOSI)
    _pSPIx->end();

    digitalWrite(_sck, LOW);
    pinMode(_sck, OUTPUT);
    pinMode(_mosi, OUTPUT);
    digitalWrite(_dc, LOW); // Command byte phase
    digitalWrite(_cs, LOW); // Keep CS# LOW continuously across command 0x1B + 2 data bytes (SSD1683 Fig 6-2)
    delayMicroseconds(1);

    uint8_t cmd = 0x1B; // Read from temperature register
    for (uint8_t bit = 0; bit < 8; bit++) {
        digitalWrite(_mosi, (cmd & 0x80) ? HIGH : LOW);
        delayMicroseconds(1);
        digitalWrite(_sck, HIGH);
        delayMicroseconds(1);
        digitalWrite(_sck, LOW);
        cmd <<= 1;
    }

    // Turn around bidirectional SDA line before raising D/C# HIGH for data readback
    pinMode(_mosi, INPUT_PULLUP);
    digitalWrite(_dc, HIGH);
    delayMicroseconds(2);

    uint8_t rx[2] = {0, 0};
    for (uint8_t byte_idx = 0; byte_idx < 2; byte_idx++) {
        uint8_t val = 0;
        for (uint8_t bit = 0; bit < 8; bit++) {
            val <<= 1;
            digitalWrite(_sck, HIGH);
            delayMicroseconds(1);
            if (digitalRead(_mosi)) {
                val |= 0x01;
            }
            digitalWrite(_sck, LOW);
            delayMicroseconds(1);
        }
        rx[byte_idx] = val;
    }

    digitalWrite(_cs, HIGH);
    digitalWrite(_dc, HIGH);
    pinMode(_mosi, OUTPUT);

    // Re-attach ESP32-S3 HW SPI to the CrowPanel's custom SCK/MOSI pins (CS remains manual GPIO)
#if defined(ESP32)
    _pSPIx->begin(_sck, -1, _mosi, -1);
#else
    _pSPIx->begin();
#endif

    // SSD1683 0x1B returns a 12-bit signed two's-complement temperature (1/16 C/LSB) in bits [15:4]
    // with bits [3:0] fixed to 0000. Floating pull-up (0xFFFF) or framing errors fail (rx[1] & 0x0F) == 0.
    if ((rx[1] & 0x0F) != 0x00) {
        return false;
    }

    const uint16_t raw16 = (static_cast<uint16_t>(rx[0]) << 8) | static_cast<uint16_t>(rx[1]);
    const int16_t raw12 = static_cast<int16_t>(raw16) >> 4;
    const float temp_c = static_cast<float>(raw12) * (1.0f / 16.0f);

    // Reject unlatched 0x1A = 0x64 (+100 C fast-full index) or out-of-spec silicon values
    if ((temp_c < -35.0f) || (temp_c > 85.0f)) {
        return false;
    }

    // Cross-check exact 0x0000 against DS3231 (if present) to distinguish genuine 0.0 C winter air from a stuck-LOW line
    if (raw12 == 0) {
        float rtc_temp_c = 0.0f;
        if (CityElRTC::getAmbientTempC(rtc_temp_c) && (fabsf(rtc_temp_c) > 8.0f)) {
            return false;
        }
    }

    out_temp_c = temp_c;
    return true;
}

void CityElEpd579::_pollPanelTemperature(bool trigger_adc_sample) {
    if (trigger_adc_sample && !_power_is_on) {
        // Sample internal silicon thermometer into 0x1B without touching HV analog rails or OTP LUT
        _writeCommand(0x18);
        _writeData(0x80);
        _writeCommand(0x22);
        _writeData(0xA1); // Enable Clock (0x80) | Load Temp (0x20) | Disable Clock (0x01)
        _writeCommand(0x20);
        _waitWhileBusy(nullptr, 20);
        _custom_lut_loaded = false; // Force clean 0.11 ms LUT refresh after clock toggle
    }

    float measured_c = 22.0f;
    if (_readInPanelTempRegisterC(measured_c)) {
        _last_temp_c = measured_c;
        _using_in_panel_temp = true;
        _has_temp_sample = true;
        _last_temp_poll_ms = millis();
        if (!_logged_temp_source) {
            _logged_temp_source = true;
            Serial.printf("[EPD] Custom Fast-LUT temp sensor: in-panel SSD1683 (0x1B) = %.2f C\n", _last_temp_c);
        }
        return;
    }

    if (CityElRTC::getAmbientTempC(measured_c)) {
        _last_temp_c = measured_c;
    } else if (!_has_temp_sample) {
        _last_temp_c = 22.0f;
    }
    _using_in_panel_temp = false;
    _has_temp_sample = true;
    _last_temp_poll_ms = millis();
    if (!_logged_temp_source) {
        _logged_temp_source = true;
        Serial.printf("[EPD] Custom Fast-LUT temp sensor: DS3231/default fallback = %.2f C\n", _last_temp_c);
    }
}

uint8_t CityElEpd579::_computeCustomDriveFrames(float temp_c) {
    // Piecewise-linear temperature compensation for SSD1683 100 Hz (10 ms/frame) differential drive.
    // Scales Phase-A duration inversely with electrophoretic ink mobility across [3 C .. 30+ C].
    struct TempPoint {
        float temp_c;
        float frames;
    };
    static constexpr TempPoint kCurve[] = {
        {  3.0f, 40.0f }, // ~410 ms waveform (+3 C cold cabin threshold)
        {  5.0f, 34.0f }, // ~350 ms
        { 10.0f, 25.0f }, // ~260 ms
        { 15.0f, 19.0f }, // ~200 ms
        { 20.0f, 15.0f }, // ~160 ms
        { 25.0f, 12.0f }, // ~130 ms
        { 30.0f, 10.0f }  // ~110 ms (warm cabin floor for deep black contrast)
    };
    constexpr size_t kNumPoints = sizeof(kCurve) / sizeof(kCurve[0]);

    if (temp_c <= kCurve[0].temp_c) {
        return static_cast<uint8_t>(kCurve[0].frames);
    }
    for (size_t i = 1; i < kNumPoints; i++) {
        if (temp_c <= kCurve[i].temp_c) {
            const float span = kCurve[i].temp_c - kCurve[i - 1].temp_c;
            const float t = (temp_c - kCurve[i - 1].temp_c) / span;
            const float interp = kCurve[i - 1].frames + t * (kCurve[i].frames - kCurve[i - 1].frames);
            const int rounded = static_cast<int>(lroundf(interp));
            return static_cast<uint8_t>(constrain(rounded, 8, 63));
        }
    }
    return static_cast<uint8_t>(kCurve[kNumPoints - 1].frames);
}

void CityElEpd579::_uploadCustomPartialLut(uint8_t drive_frames) {
    // SSD1683 227-byte Write LUT Register (0x32) layout (Datasheet Rev 1.0, Section 6.7 / Fig 6-7):
    //   Bytes 0..209   : 5 LUT blocks x 6 groups x 7 bytes:
    //                      Offset   0..41  : LUTC  (VCOM common electrode)
    //                      Offset  42..83  : LUTWW (Old 0x26 = 1 White -> New 0x24 = 1 White)
    //                      Offset  84..125 : LUTBW (Old 0x26 = 1 White -> New 0x24 = 0 Black)
    //                      Offset 126..167 : LUTWB (Old 0x26 = 0 Black -> New 0x24 = 1 White)
    //                      Offset 168..209 : LUTBB (Old 0x26 = 0 Black -> New 0x24 = 0 Black)
    //                    Each 7-byte group: [RP, (VS_A<<6)|TP_A, (VS_B<<6)|TP_B, (VS_C<<6)|TP_C, (VS_D<<6)|TP_D, SR_AB, SR_CD]
    //                    VS codes: 0 = VSS/VCOM (0 V), 1 = VSH1 (+15 V Black), 2 = VSL (-15 V White).
    //   Bytes 210..223 : Reserved (0x00)
    //   Byte  224      : FR = 0x02 (100 Hz frame clock -> ~10 ms/frame)
    //   Bytes 225..226 : XON = 0x00, 0x00 (normal gate scan)
    uint8_t lut[227];
    memset(lut, 0, sizeof(lut));

    constexpr uint8_t kVsZero  = 0; // 0 V (VSS for source / VCOM for common)
    constexpr uint8_t kVsBlack = 1; // VSH1 (+15 V -> drives pixel Black)
    constexpr uint8_t kVsWhite = 2; // VSL  (-15 V -> drives pixel White)

    const uint8_t tp_a = static_cast<uint8_t>(drive_frames & 0x3F);
    constexpr uint8_t tp_b = 1; // 1-frame (10 ms) 0 V settle before EOPT

    auto setGroup0 = [&](uint16_t offset, uint8_t vs_a) {
        lut[offset + 0] = 0x01;                                         // RP[0] = 1 pass
        lut[offset + 1] = static_cast<uint8_t>((vs_a << 6) | tp_a);     // Phase A: differential drive
        lut[offset + 2] = static_cast<uint8_t>((kVsZero << 6) | tp_b);  // Phase B: 0 V clean settle
        lut[offset + 5] = 0x01;                                         // SR_AB = 1 sub-phase pass (required on SSD1683!)
    };

    setGroup0(0,   kVsZero);  // LUTC  : VCOM steady across active phases
    setGroup0(42,  kVsZero);  // LUTWW : White -> White unchanged (0 V, zero background flash)
    setGroup0(84,  kVsBlack); // LUTBW : White -> Black changed   (+15 V for tp_a frames)
    setGroup0(126, kVsWhite); // LUTWB : Black -> White changed   (-15 V for tp_a frames)
    setGroup0(168, kVsZero);  // LUTBB : Black -> Black unchanged (0 V, zero edge bleed)

    lut[224] = 0x02; // 100 Hz frame rate
    lut[225] = 0x00; // XON
    lut[226] = 0x00; // XON

    // Broadcast 227-byte waveform LUT + 2-frame TFT discharge option (0x3F) to both cascaded SSD1683s.
    // Panel-specific VGH/VSH1/VSH2/VSL/VCOM/SoftStart remain intact from factory OTP (_InitDisplay / _Update_Full).
    _writeCommand(0x32);
    _writeData(lut, sizeof(lut));
    _writeCommand(0x3F);
    _writeData(0x22);

    _custom_lut_loaded = true;
    _loaded_drive_frames = drive_frames;
}

void CityElEpd579::_Update_Part() {
    if (_partial_mode == EpdPartialMode::OTP_KEEPALIVE) {
        _Update_Part_OtpKeepAlive();
        return;
    }

    const uint32_t now = millis();
    if (!_has_temp_sample || ((now - _last_temp_poll_ms) >= EPD_TEMP_POLL_INTERVAL_MS)) {
        if (!_power_is_on) {
            _pollPanelTemperature(true);
        } else if (!_using_in_panel_temp) {
            // Safe to refresh cached DS3231 ambient fallback even while EPD HV rails are live
            float rtc_temp_c = _last_temp_c;
            if (CityElRTC::getAmbientTempC(rtc_temp_c)) {
                _last_temp_c = rtc_temp_c;
            }
            _last_temp_poll_ms = now;
        }
    }

    // Below +3 C, cold viscous pigment requires Good Display's multi-phase cold OTP waveform
    if (_last_temp_c < EPD_CUSTOM_LUT_MIN_TEMP_C) {
        _custom_lut_loaded = false;
        _Update_Part_OtpKeepAlive();
        return;
    }

    const uint8_t drive_frames = _computeCustomDriveFrames(_last_temp_c);
    if (!_custom_lut_loaded || (drive_frames != _loaded_drive_frames)) {
        _uploadCustomPartialLut(drive_frames);
    }

    _writeCommand(0x3C); // Border Waveform Control
    _writeData(0x80);    // VCOM floating border
    _writeCommand(0x21); // Display Update Control 1
    _writeData(0x00);    // Normal differential comparison (0x26 old vs 0x24 new)
    _writeData(0x10);    // Dual-SSD1683 cascade sync
    _writeCommand(0x22); // Display Update Control 2
    // 0xCC = Enable Clock (0x80) | Enable Analog (0x40) | Mode 2 Partial (0x08) | Display (0x04).
    // Omits 0x20 (Load Temp) and 0x10 (Load OTP LUT) so SSD1683 executes our custom 227-byte RAM LUT in 0x32,
    // and omits 0x03 (Disable Analog & Clock) to keep HV charge pumps warm during active bursts.
    _writeData(0xCC);
    _writeCommand(0x20);
    _waitWhileBusy("_Update_Part_FastLUT", partial_refresh_time);
    _power_is_on = true;
    _using_partial_mode = true;
}
