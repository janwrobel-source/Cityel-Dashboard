#pragma once

#include <Arduino.h>
#include <GxEPD2_EPD.h>
#include "config.h"
#include "pins.h"

// Custom dual-cascade SSD1683 driver for the CrowPanel 5.79" E-Paper (GDEY0579T93, 792x272).
// Supports live runtime A/B switching (and compile-time default via EPD_PARTIAL_DRIVER_MODE) between:
//   1. EpdPartialMode::OTP_KEEPALIVE   : Factory temperature-compensated OTP partial LUT (0x22 = 0xFC)
//                                        with HV charge-pump keep-alive during active bursts.
//   2. EpdPartialMode::CUSTOM_FAST_LUT : Custom 227-byte SSD1683 differential RAM LUT (0x32 + 0x22 = 0xCC)
//                                        scaled using the in-panel SSD1683 0x1B thermometer (with DS3231
//                                        fallback and automatic <3 C cold-weather OTP protection),
//                                        plus HV charge-pump keep-alive during active bursts.
class CityElEpd579 : public GxEPD2_EPD {
public:
    static const uint16_t WIDTH                = 792;
    static const uint16_t WIDTH_VISIBLE        = WIDTH;
    static const uint16_t HEIGHT               = 272;
    static const GxEPD2::Panel panel           = GxEPD2::GDEY0579T93;
    static const bool hasColor                 = false;
    static const bool hasPartialUpdate         = true;
    static const bool hasFastPartialUpdate     = true;
    static const bool useFastFullUpdate        = true;
    static const uint16_t power_on_time        = 100;  // ms (~96 ms typical)
    static const uint16_t power_off_time       = 300;  // ms (~268 ms typical)
    static const uint16_t full_refresh_time    = 2200; // ms
    static const uint16_t partial_refresh_time = 450;  // ms

    CityElEpd579(int16_t cs, int16_t dc, int16_t rst, int16_t busy,
                 int16_t sck = EPD_SCK_PIN, int16_t mosi = EPD_MOSI_PIN);

    void setPartialMode(EpdPartialMode mode);
    EpdPartialMode getPartialMode() const { return _partial_mode; }
    bool isPowerOn() const { return _power_is_on; }
    float getLastTemperatureC() const { return _last_temp_c; }
    bool hasTemperatureSample() const { return _has_temp_sample; }
    bool isUsingInPanelTempSensor() const { return _using_in_panel_temp; }
    static uint16_t estimateCustomWaveformMs(float temp_c);

    void clearScreen(uint8_t value = 0xFF) override;
    void writeScreenBuffer(uint8_t value = 0xFF) override;
    void writeScreenBufferAgain(uint8_t value = 0xFF) override;

    void writeImage(const uint8_t bitmap[], int16_t x, int16_t y, int16_t w, int16_t h,
                    bool invert = false, bool mirror_y = false, bool pgm = false) override;
    void writeImageForFullRefresh(const uint8_t bitmap[], int16_t x, int16_t y, int16_t w, int16_t h,
                                  bool invert = false, bool mirror_y = false, bool pgm = false) override;
    void writeImageToPrevious(const uint8_t bitmap[], int16_t x, int16_t y, int16_t w, int16_t h,
                              bool invert = false, bool mirror_y = false, bool pgm = false) override;
    void writeImagePart(const uint8_t bitmap[], int16_t x_part, int16_t y_part, int16_t w_bitmap, int16_t h_bitmap,
                        int16_t x, int16_t y, int16_t w, int16_t h,
                        bool invert = false, bool mirror_y = false, bool pgm = false) override;
    void writeImagePartToPrevious(const uint8_t bitmap[], int16_t x_part, int16_t y_part, int16_t w_bitmap, int16_t h_bitmap,
                                  int16_t x, int16_t y, int16_t w, int16_t h,
                                  bool invert = false, bool mirror_y = false, bool pgm = false);
    void writeImage(const uint8_t *black, const uint8_t *color, int16_t x, int16_t y, int16_t w, int16_t h,
                    bool invert = false, bool mirror_y = false, bool pgm = false);
    void writeImagePart(const uint8_t *black, const uint8_t *color, int16_t x_part, int16_t y_part,
                        int16_t w_bitmap, int16_t h_bitmap, int16_t x, int16_t y, int16_t w, int16_t h,
                        bool invert = false, bool mirror_y = false, bool pgm = false);

    void writeImageAgain(const uint8_t bitmap[], int16_t x, int16_t y, int16_t w, int16_t h,
                         bool invert = false, bool mirror_y = false, bool pgm = false) override;
    void writeImagePartAgain(const uint8_t bitmap[], int16_t x_part, int16_t y_part, int16_t w_bitmap, int16_t h_bitmap,
                             int16_t x, int16_t y, int16_t w, int16_t h,
                             bool invert = false, bool mirror_y = false, bool pgm = false) override;

    void writeNative(const uint8_t *data1, const uint8_t *data2, int16_t x, int16_t y, int16_t w, int16_t h,
                     bool invert = false, bool mirror_y = false, bool pgm = false);
    void drawImage(const uint8_t bitmap[], int16_t x, int16_t y, int16_t w, int16_t h,
                   bool invert = false, bool mirror_y = false, bool pgm = false);
    void drawImagePart(const uint8_t bitmap[], int16_t x_part, int16_t y_part, int16_t w_bitmap, int16_t h_bitmap,
                       int16_t x, int16_t y, int16_t w, int16_t h,
                       bool invert = false, bool mirror_y = false, bool pgm = false);
    void drawImage(const uint8_t *black, const uint8_t *color, int16_t x, int16_t y, int16_t w, int16_t h,
                   bool invert = false, bool mirror_y = false, bool pgm = false);
    void drawImagePart(const uint8_t *black, const uint8_t *color, int16_t x_part, int16_t y_part,
                       int16_t w_bitmap, int16_t h_bitmap, int16_t x, int16_t y, int16_t w, int16_t h,
                       bool invert = false, bool mirror_y = false, bool pgm = false);
    void drawNative(const uint8_t *data1, const uint8_t *data2, int16_t x, int16_t y, int16_t w, int16_t h,
                    bool invert = false, bool mirror_y = false, bool pgm = false);

    void refresh(bool partial_update_mode = false) override;
    void refresh(int16_t x, int16_t y, int16_t w, int16_t h) override;
    void powerOff() override;
    void hibernate() override;

private:
    void _writeScreenBuffer(uint8_t command, uint8_t value);
    void _fillControllerRamBlock(uint8_t command, uint8_t value, uint32_t byte_count);
    void _writeImage(uint8_t command, const uint8_t bitmap[], int16_t x, int16_t y, int16_t w, int16_t h,
                     bool invert = false, bool mirror_y = false, bool pgm = false);
    void _writeFromImage(uint8_t command, const uint8_t bitmap[], int16_t x1, int16_t y1, int16_t w1, int16_t h1,
                         int16_t wbb, int16_t hb, int16_t dx, int16_t dy, bool invert, bool mirror_y, bool pgm);
    void _writeDataFromImage(const uint8_t bitmap[], int16_t w, int16_t h, int16_t wbb, int16_t hb,
                             int16_t dx, int16_t dy, bool invert, bool mirror_y, bool pgm);
    void _writeImagePart(uint8_t command, const uint8_t bitmap[], int16_t x_part, int16_t y_part,
                         int16_t w_bitmap, int16_t h_bitmap, int16_t x, int16_t y, int16_t w, int16_t h,
                         bool invert = false, bool mirror_y = false, bool pgm = false);
    void _setPartialRamAreaMaster(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t mode = 0x03);
    void _setPartialRamAreaSlave(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t mode = 0x03);
    void _setPartialRamArea(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t mode, uint8_t target);
    void _PowerOn();
    void _PowerOff();
    void _InitDisplay();
    void _Update_Full();
    void _Update_Part();
    void _Update_Part_OtpKeepAlive();
    bool _readInPanelTempRegisterC(float &out_temp_c);
    void _pollPanelTemperature(bool trigger_adc_sample);
    static uint8_t _computeCustomDriveFrames(float temp_c);
    void _uploadCustomPartialLut(uint8_t drive_frames);

    EpdPartialMode _partial_mode = DEFAULT_EPD_PARTIAL_MODE;
    float _last_temp_c = 22.0f;
    uint32_t _last_temp_poll_ms = 0;
    uint8_t _loaded_drive_frames = 0;
    bool _custom_lut_loaded = false;
    bool _has_temp_sample = false;
    bool _using_in_panel_temp = false;
    bool _logged_temp_source = false;
};
