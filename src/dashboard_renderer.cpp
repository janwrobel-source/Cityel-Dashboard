#include <Arduino.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSansBold24pt7b.h>
#include "dashboard_icons.h"
#include "dashboard_renderer.h"
#include "cityel_logo.h"
#include "rtc_clock.h"

namespace {

constexpr uint8_t BAR_SEGMENT_COUNT = 10;
constexpr int16_t BAR_SEGMENT_HEIGHT = 12;
constexpr int16_t BAR_TOP_INSET = 4;
constexpr int16_t BAR_BOTTOM_INSET = 4;

constexpr uint8_t DITHER_MATRIX[8][8] = {
    {0, 32, 8, 40, 2, 34, 10, 42},
    {48, 16, 56, 24, 50, 18, 58, 26},
    {12, 44, 4, 36, 14, 46, 6, 38},
    {60, 28, 52, 20, 62, 30, 54, 22},
    {3, 35, 11, 43, 1, 33, 9, 41},
    {51, 19, 59, 27, 49, 17, 57, 25},
    {15, 47, 7, 39, 13, 45, 5, 37},
    {63, 31, 55, 23, 61, 29, 53, 21}
};

int16_t barSegmentY(int16_t y, int16_t height, uint8_t index_from_bottom) {
    uint8_t index_from_top = BAR_SEGMENT_COUNT - 1 - index_from_bottom;
    int16_t interior_height = height - BAR_TOP_INSET - BAR_BOTTOM_INSET;
    int16_t total_gaps = interior_height - (BAR_SEGMENT_COUNT * BAR_SEGMENT_HEIGHT);
    int16_t base_gap = total_gaps / (BAR_SEGMENT_COUNT - 1);
    int16_t extra_gaps = total_gaps % (BAR_SEGMENT_COUNT - 1);
    int16_t distributed_gap = (index_from_top * extra_gaps + BAR_SEGMENT_COUNT - 2) / (BAR_SEGMENT_COUNT - 1);
    return y + BAR_TOP_INSET + (index_from_top * (BAR_SEGMENT_HEIGHT + base_gap)) + distributed_gap;
}

void drawDitheredRect(DashboardDisplay &display, int16_t x, int16_t y, int16_t width, int16_t height,
                      uint8_t numerator, uint8_t denominator) {
    uint8_t threshold = (numerator * 64 + denominator / 2) / denominator;
    for (int16_t row = 0; row < height; row++) {
        for (int16_t column = 0; column < width; column++) {
            if (DITHER_MATRIX[(y + row) & 7][(x + column) & 7] < threshold) {
                display.drawPixel(x + column, y + row, GxEPD_BLACK);
            }
        }
    }
}

void drawCenteredText(DashboardDisplay &display, const char *text, int16_t cx, int16_t cy) {
    int16_t bounds_x = 0, bounds_y = 0;
    uint16_t text_w = 0, text_h = 0;
    display.getTextBounds(text, 0, 0, &bounds_x, &bounds_y, &text_w, &text_h);
    display.setCursor(cx - (int16_t)(text_w / 2) - bounds_x,
                      cy - (int16_t)(text_h / 2) - bounds_y);
    display.print(text);
}

void drawCenteredTextBaseline(DashboardDisplay &display, const char *text, int16_t cx, int16_t baseline_y) {
    int16_t bounds_x = 0, bounds_y = 0;
    uint16_t text_w = 0, text_h = 0;
    display.getTextBounds(text, 0, 0, &bounds_x, &bounds_y, &text_w, &text_h);
    display.setCursor(cx - (int16_t)(text_w / 2) - bounds_x, baseline_y);
    display.print(text);
}

void drawSpeedArch(DashboardDisplay &display, uint8_t speed_kmh) {
    const int16_t cx = 396, cy = 202, r_in = 116, r_out = 140;
    uint8_t clamped_spd = constrain(speed_kmh, 0, 75);
    float active_angle_rad = M_PI * (1.0f - ((float)clamped_spd / 75.0f));
    float cos_a = cosf(active_angle_rad);
    float sin_a = sinf(active_angle_rad);

    for (int16_t y = cy - r_out; y <= cy; y++) {
        for (int16_t x = cx - r_out; x <= cx + r_out; x++) {
            int32_t dx = x - cx, dy = cy - y;
            int32_t dist_sq = dx * dx + dy * dy;
            if (dist_sq >= (r_in * r_in) && dist_sq <= (r_out * r_out)) {
                if (dist_sq <= (r_in + 2) * (r_in + 2) || dist_sq >= (r_out - 2) * (r_out - 2) || dy <= 1) {
                    display.drawPixel(x, y, GxEPD_BLACK);
                } else if (((float)dy * cos_a - (float)dx * sin_a) >= 0.0f && (((x + y) & 1) == 0)) {
                    display.drawPixel(x, y, GxEPD_BLACK);
                }
            }
        }
    }

    // Leading-edge solid bar at current speed
    if (clamped_spd > 0 && clamped_spd < 75) {
        int16_t x_in  = cx + (int16_t)roundf(r_in * cos_a);
        int16_t y_in  = cy - (int16_t)roundf(r_in * sin_a);
        int16_t x_out = cx + (int16_t)roundf(r_out * cos_a);
        int16_t y_out = cy - (int16_t)roundf(r_out * sin_a);
        for (int16_t off = -1; off <= 1; off++) {
            display.drawLine(x_in + off, y_in, x_out + off, y_out, GxEPD_BLACK);
        }
    }

    // Uniform 5 km/h minor ticks & 15 km/h major ticks + labels (0, 15, 30, 45, 60, 75)
    display.setFont(&FreeSansBold9pt7b);
    display.setTextColor(GxEPD_BLACK);

    for (uint8_t st = 0; st <= 75; st += 5) {
        float ang = M_PI * (1.0f - ((float)st / 75.0f));
        float ca = cosf(ang);
        float sa = sinf(ang);
        bool major = (st % 15 == 0);
        int16_t tick_len = major ? 7 : 4;
        int16_t x1 = cx + (int16_t)roundf((r_out + 1) * ca);
        int16_t y1 = cy - (int16_t)roundf((r_out + 1) * sa);
        int16_t x2 = cx + (int16_t)roundf((r_out + tick_len) * ca);
        int16_t y2 = cy - (int16_t)roundf((r_out + tick_len) * sa);
        display.drawLine(x1, y1, x2, y2, GxEPD_BLACK);
        if (major) {
            display.drawLine(x1 + 1, y1, x2 + 1, y2, GxEPD_BLACK);
            int16_t lx = cx + (int16_t)roundf((r_out + 18) * ca);
            int16_t ly = cy - (int16_t)roundf((r_out + 13) * sa);
            char lbl[4];
            snprintf(lbl, sizeof(lbl), "%u", st);
            drawCenteredText(display, lbl, lx, ly);
        }
    }
}

void drawCurrentBar(DashboardDisplay &display, int16_t amps) {
    const int16_t bx = 114, by = 100, bw = 52, bh = 152;
    const int16_t zero_y = barSegmentY(by, bh, BAR_SEGMENT_COUNT - 3) - 2;

    display.drawRect(bx, by, bw, bh, GxEPD_BLACK);
    display.drawRect(bx + 1, by + 1, bw - 2, bh - 2, GxEPD_BLACK);

    // Full-width zero line & 50A interval ticks (+50, 0, -50, -100, -150, -200)
    display.fillRect(bx - 3, zero_y, bw + 8, 2, GxEPD_BLACK);
    display.fillRect(bx + bw, by, 4, 2, GxEPD_BLACK);
    display.fillRect(bx + bw, by + bh - 2, 4, 2, GxEPD_BLACK);
    for (uint8_t seg_idx : {5, 3, 1}) {
        int16_t ty = barSegmentY(by, bh, seg_idx) - 2;
        display.fillRect(bx + bw, ty, 3, 2, GxEPD_BLACK);
    }

    display.setFont(&FreeSansBold9pt7b);
    display.setTextColor(GxEPD_BLACK);
    display.setCursor(bx + bw + 5, by + 12);  display.print("+50");
    display.setCursor(bx + bw + 7, zero_y + 5); display.print("0");
    display.setCursor(bx + bw + 5, by + bh);  display.print("-200");

    int16_t clamped = constrain(amps, -200, 50);
    if (clamped > 0) {
        uint8_t magnitude = clamped;
        uint8_t chg_segs = magnitude / 25;
        for (uint8_t s = 0; s < chg_segs; s++) {
            uint8_t index_from_bottom = BAR_SEGMENT_COUNT - 2 + s;
            display.fillRect(bx + 4, barSegmentY(by, bh, index_from_bottom), bw - 8,
                             BAR_SEGMENT_HEIGHT, GxEPD_BLACK);
        }
        uint8_t remainder = magnitude % 25;
        if (remainder > 0) {
            uint8_t index_from_bottom = BAR_SEGMENT_COUNT - 2 + chg_segs;
            drawDitheredRect(display, bx + 4, barSegmentY(by, bh, index_from_bottom), bw - 8,
                             BAR_SEGMENT_HEIGHT, remainder, 25);
        }
    } else if (clamped < 0) {
        uint16_t magnitude = abs(clamped);
        uint8_t draw_segs = magnitude / 25;
        for (uint8_t s = 0; s < draw_segs; s++) {
            uint8_t index_from_bottom = BAR_SEGMENT_COUNT - 3 - s;
            display.fillRect(bx + 4, barSegmentY(by, bh, index_from_bottom), bw - 8,
                             BAR_SEGMENT_HEIGHT, GxEPD_BLACK);
        }
        uint8_t remainder = magnitude % 25;
        if (remainder > 0) {
            uint8_t index_from_bottom = BAR_SEGMENT_COUNT - 3 - draw_segs;
            drawDitheredRect(display, bx + 4, barSegmentY(by, bh, index_from_bottom), bw - 8,
                             BAR_SEGMENT_HEIGHT, remainder, 25);
        }
    }
}

void drawBatteryBar(DashboardDisplay &display, uint8_t soc) {
    const int16_t bx = 28, by = 100, bw = 52, bh = 152;
    display.fillRect(bx + 16, by - 4, 20, 4, GxEPD_BLACK);
    display.drawRect(bx, by, bw, bh, GxEPD_BLACK);
    display.drawRect(bx + 1, by + 1, bw - 2, bh - 2, GxEPD_BLACK);
    display.fillRect(bx + bw, by + bh / 2, 4, 2, GxEPD_BLACK);
    uint8_t level = constrain(soc, 0, 100);
    uint8_t segs = level / 10;
    for (uint8_t i = 0; i < segs; i++)
        display.fillRect(bx + 4, barSegmentY(by, bh, i), bw - 8, BAR_SEGMENT_HEIGHT, GxEPD_BLACK);
    uint8_t remainder = level % 10;
    if (remainder > 0 && segs < BAR_SEGMENT_COUNT) {
        drawDitheredRect(display, bx + 4, barSegmentY(by, bh, segs), bw - 8,
                         BAR_SEGMENT_HEIGHT, remainder, 10);
    }
}

void drawOdometerDigitTile(DashboardDisplay &display, int16_t x, int16_t y, int16_t width, int16_t height,
                           char digit, bool tenths) {
    uint16_t tile_color = tenths ? GxEPD_WHITE : GxEPD_BLACK;
    if (tenths) display.fillRoundRect(x + 1, y + 1, width - 2, height - 2, 4, tile_color);
    else        display.fillRect(x, y, width, height, tile_color);
    display.setFont(&FreeSansBold12pt7b);
    display.setTextColor(tenths ? GxEPD_BLACK : GxEPD_WHITE);

    char text[2] = {digit, '\0'};
    int16_t bounds_x, bounds_y;
    uint16_t text_width, text_height;
    display.getTextBounds(text, 0, 0, &bounds_x, &bounds_y, &text_width, &text_height);
    display.setCursor(x + (width - text_width) / 2 - bounds_x,
                      y + (height - text_height) / 2 - bounds_y);
    display.print(digit);
    display.setTextColor(GxEPD_BLACK);
}

void drawOdometerRoller(DashboardDisplay &display, uint32_t odo_km, uint8_t tenths) {
    const int16_t ox = 282, oy = 215, ow = 198, oh = 42;
    constexpr int16_t digit_spacing = 27;
    constexpr int16_t digit_count = 6;
    const int16_t tile_width = digit_spacing;
    const int16_t tile_height = oh - 10;
    const int16_t tile_y = oy + 5;
    const int16_t tiles_x = ox + (ow - ((digit_count + 1) * tile_width)) / 2;
    display.fillRoundRect(ox, oy, ow, oh, 4, GxEPD_BLACK);
    char buf[8];
    snprintf(buf, sizeof(buf), "%06lu", (unsigned long)(odo_km % 1000000UL));
    for (int16_t i = 0; i < digit_count; i++) {
        int16_t tx = tiles_x + (i * tile_width);
        drawOdometerDigitTile(display, tx, tile_y, tile_width, tile_height, buf[i], false);
        if (i > 0) {
            display.drawFastVLine(tx, tile_y + 3, tile_height - 6, GxEPD_WHITE);
        }
    }
    drawOdometerDigitTile(display, tiles_x + (digit_count * tile_width), tile_y, tile_width, tile_height,
                          (char)('0' + (tenths % 10)), true);
    display.setFont(&FreeSansBold12pt7b);
    display.setTextColor(GxEPD_BLACK);
    display.setCursor(ox + ow + 5, oy + 31);
    display.print("km");
}

void drawClockBadge(DashboardDisplay &display, uint8_t hour, uint8_t minute, ClockSetMode set_mode,
                    bool rtc_battery_low) {
    const int16_t cx_box = 348, cy_box = 5, cw = 96, ch = 32;
    const int16_t cx_mid = cx_box + cw / 2;
    const int16_t cy_mid = cy_box + ch / 2;

    if (rtc_battery_low && set_mode == ClockSetMode::NONE) {
        const char *alert_str = "CLK BAT LOW";
        display.setFont(&FreeSansBold9pt7b);
        int16_t bx = 0, by = 0;
        uint16_t tw = 0, th = 0;
        display.getTextBounds(alert_str, 0, 0, &bx, &by, &tw, &th);
        const int16_t alert_w = max<int16_t>(144, (int16_t)tw + 20);
        display.fillRoundRect(cx_mid - (alert_w / 2), cy_box, alert_w, ch, 5, GxEPD_BLACK);
        display.setTextColor(GxEPD_WHITE);
        drawCenteredText(display, alert_str, cx_mid, cy_mid);
        display.setTextColor(GxEPD_BLACK);
        return;
    }

    display.drawRoundRect(cx_box, cy_box, cw, ch, 5, GxEPD_BLACK);
    display.drawRoundRect(cx_box + 1, cy_box + 1, cw - 2, ch - 2, 4, GxEPD_BLACK);

    if (set_mode == ClockSetMode::HOURS) {
        display.fillRoundRect(cx_mid - 40, cy_box + 4, 38, ch - 8, 3, GxEPD_BLACK);
    } else if (set_mode == ClockSetMode::MINUTES) {
        display.fillRoundRect(cx_mid + 2, cy_box + 4, 38, ch - 8, 3, GxEPD_BLACK);
    }

    display.setFont(&FreeSansBold12pt7b);
    display.setTextColor(GxEPD_BLACK);

    // Use reference digit "8" for a constant vertical baseline across all digits
    int16_t ref_bx = 0, ref_by = 0;
    uint16_t ref_w = 0, ref_h = 0;
    display.getTextBounds("8", 0, 0, &ref_bx, &ref_by, &ref_w, &ref_h);
    const int16_t baseline_y = cy_mid - (int16_t)(ref_h / 2) - ref_by;

    // Fixed horizontal centers for the 4 tabular digit slots
    const int16_t digit_cx[4] = {
        (int16_t)(cx_mid - 29),
        (int16_t)(cx_mid - 13),
        (int16_t)(cx_mid + 13),
        (int16_t)(cx_mid + 29)
    };
    const char digits[4] = {
        (char)('0' + ((hour / 10) % 10)),
        (char)('0' + (hour % 10)),
        (char)('0' + ((minute / 10) % 10)),
        (char)('0' + (minute % 10))
    };

    for (uint8_t i = 0; i < 4; i++) {
        bool inverted = (i < 2 && set_mode == ClockSetMode::HOURS) ||
                        (i >= 2 && set_mode == ClockSetMode::MINUTES);
        display.setTextColor(inverted ? GxEPD_WHITE : GxEPD_BLACK);
        char d_str[2] = {digits[i], '\0'};
        drawCenteredTextBaseline(display, d_str, digit_cx[i], baseline_y);
    }
    display.setTextColor(GxEPD_BLACK);

    // Vertically and horizontally centered colon dots
    display.fillRect(cx_mid - 1, cy_mid - 6, 3, 3, GxEPD_BLACK);
    display.fillRect(cx_mid - 1, cy_mid + 3, 3, 3, GxEPD_BLACK);
}

void drawGearCircle(DashboardDisplay &display, int16_t cx, int16_t cy, char label, bool active) {
    if (active) { display.fillCircle(cx, cy, 20, GxEPD_BLACK); display.setTextColor(GxEPD_WHITE); }
    else { display.drawCircle(cx, cy, 20, GxEPD_BLACK); display.drawCircle(cx, cy, 19, GxEPD_BLACK); display.setTextColor(GxEPD_BLACK); }
    display.setFont(&FreeSansBold12pt7b);
    char text[2] = {label, '\0'};
    drawCenteredText(display, text, cx, cy);
    display.setTextColor(GxEPD_BLACK);
}

void drawLevelBox(DashboardDisplay &display, int16_t x, int16_t y, char label, bool active) {
    if (active) { display.fillRoundRect(x, y, 40, 40, 5, GxEPD_BLACK); display.setTextColor(GxEPD_WHITE); }
    else { display.drawRoundRect(x, y, 40, 40, 5, GxEPD_BLACK); display.drawRoundRect(x + 1, y + 1, 38, 38, 4, GxEPD_BLACK); display.setTextColor(GxEPD_BLACK); }
    display.setFont(&FreeSansBold12pt7b);
    char text[2] = {label, '\0'};
    drawCenteredText(display, text, x + 20, y + 20);
    display.setTextColor(GxEPD_BLACK);
}

void drawCityElLogo(DashboardDisplay &display) {
    const int16_t lx = (792 - CITYEL_LOGO_WIDTH) / 2;
    const int16_t ly = 40;
    display.drawBitmap(lx, ly, CITYEL_LOGO_BITMAP, CITYEL_LOGO_WIDTH, CITYEL_LOGO_HEIGHT, GxEPD_BLACK);
}

void drawClockSetBanner(DashboardDisplay &display, ClockSetMode mode) {
    const int16_t bx = 216, by = 211, bw = 380, bh = 50;
    const int16_t cx = bx + bw / 2;

    display.fillRoundRect(bx + 3, by + 3, bw, bh, 6, GxEPD_BLACK);
    display.fillRoundRect(bx, by, bw, bh, 6, GxEPD_WHITE);
    display.drawRoundRect(bx, by, bw, bh, 6, GxEPD_BLACK);
    display.drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 5, GxEPD_BLACK);

    display.setFont(&FreeSansBold9pt7b);
    display.setTextColor(GxEPD_BLACK);
    if (mode == ClockSetMode::HOURS) {
        drawCenteredText(display, "SET CLOCK: HOURS", cx, by + 16);
        drawCenteredText(display, "UP/DN: Adjust   CONF: Minutes", cx, by + 36);
    } else {
        drawCenteredText(display, "SET CLOCK: MINUTES", cx, by + 16);
        drawCenteredText(display, "UP/DN: Adjust   CONF: Save", cx, by + 36);
    }
}

void drawSettingsTabPill(DashboardDisplay &display, int16_t x, int16_t y, int16_t w, int16_t h,
                         const char *label, bool active) {
    if (active) {
        display.fillRoundRect(x, y, w, h, 5, GxEPD_BLACK);
        display.setTextColor(GxEPD_WHITE);
    } else {
        display.drawRoundRect(x, y, w, h, 5, GxEPD_BLACK);
        display.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 4, GxEPD_BLACK);
        display.setTextColor(GxEPD_BLACK);
    }
    display.setFont(&FreeSansBold9pt7b);
    drawCenteredText(display, label, x + w / 2, y + h / 2);
    display.setTextColor(GxEPD_BLACK);
}

void drawCompactSoundRow(DashboardDisplay &display, int16_t x, int16_t y, int16_t w, int16_t h,
                         const char *title, const char *tag, bool selected) {
    uint16_t fg = selected ? GxEPD_WHITE : GxEPD_BLACK;
    if (selected) {
        display.fillRoundRect(x, y, w, h, 5, GxEPD_BLACK);
    } else {
        display.drawRoundRect(x, y, w, h, 5, GxEPD_BLACK);
        display.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 4, GxEPD_BLACK);
    }

    int16_t cy = y + h / 2;
    if (selected) {
        display.fillTriangle(x + 11, cy - 5, x + 11, cy + 5, x + 19, cy, fg);
    } else {
        display.drawCircle(x + 15, cy, 4, fg);
    }

    display.setFont(&FreeSansBold9pt7b);
    display.setTextColor(fg);
    int16_t bx = 0, by = 0;
    uint16_t tw = 0, th = 0;
    display.getTextBounds("A", 0, 0, &bx, &by, &tw, &th);
    display.setCursor(x + 28, cy - static_cast<int16_t>(th / 2) - by);
    display.print(title);

    display.getTextBounds(tag, 0, 0, &bx, &by, &tw, &th);
    display.setCursor(x + w - static_cast<int16_t>(tw) - 12 - bx,
                      cy - static_cast<int16_t>(th / 2) - by);
    display.print(tag);

    display.setTextColor(GxEPD_BLACK);
}

void drawEventToggleCard(DashboardDisplay &display, int16_t x, int16_t y, int16_t w, int16_t h,
                         bool is_up_key, const char *title, bool enabled) {
    uint16_t fg = enabled ? GxEPD_WHITE : GxEPD_BLACK;
    if (enabled) {
        display.fillRoundRect(x, y, w, h, 6, GxEPD_BLACK);
    } else {
        display.drawRoundRect(x, y, w, h, 6, GxEPD_BLACK);
        display.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 5, GxEPD_BLACK);
    }

    int16_t cy = y + h / 2;
    if (is_up_key) {
        display.fillTriangle(x + 15, cy - 6, x + 10, cy + 3, x + 20, cy + 3, fg);
    } else {
        display.fillTriangle(x + 15, cy + 6, x + 10, cy - 3, x + 20, cy - 3, fg);
    }

    if (enabled) {
        CityElIcons::drawSpeakerIcon(display, x + 26, cy - 12, fg);
    } else {
        CityElIcons::drawSpeakerMutedIcon(display, x + 26, cy - 12, fg);
    }

    display.setFont(&FreeSansBold12pt7b);
    display.setTextColor(fg);
    int16_t bx = 0, by = 0;
    uint16_t tw = 0, th = 0;
    display.getTextBounds("A", 0, 0, &bx, &by, &tw, &th);
    display.setCursor(x + 56, cy - static_cast<int16_t>(th / 2) - by);
    display.print(title);

    const char *state_tag = enabled ? "ON" : "OFF";
    display.getTextBounds(state_tag, 0, 0, &bx, &by, &tw, &th);
    display.setCursor(x + w - static_cast<int16_t>(tw) - 16 - bx,
                      cy - static_cast<int16_t>(th / 2) - by);
    display.print(state_tag);

    display.setTextColor(GxEPD_BLACK);
}

void drawEpdOptionCard(DashboardDisplay &display, int16_t x, int16_t y, int16_t w, int16_t h,
                       const char *title, const char *tag, bool selected) {
    uint16_t fg = selected ? GxEPD_WHITE : GxEPD_BLACK;
    if (selected) {
        display.fillRoundRect(x, y, w, h, 6, GxEPD_BLACK);
    } else {
        display.drawRoundRect(x, y, w, h, 6, GxEPD_BLACK);
        display.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 5, GxEPD_BLACK);
    }

    int16_t cy = y + h / 2;
    if (selected) {
        display.fillTriangle(x + 12, cy - 6, x + 12, cy + 6, x + 21, cy, fg);
    }
    CityElIcons::drawEpdWaveformIcon(display, x + 26, cy - 12, fg);

    display.setFont(&FreeSansBold12pt7b);
    display.setTextColor(fg);
    int16_t bx = 0, by = 0;
    uint16_t tw = 0, th = 0;
    display.getTextBounds("A", 0, 0, &bx, &by, &tw, &th);
    display.setCursor(x + 56, cy - static_cast<int16_t>(th / 2) - by);
    display.print(title);

    display.setFont(&FreeSansBold9pt7b);
    display.getTextBounds(tag, 0, 0, &bx, &by, &tw, &th);
    display.setCursor(x + w - static_cast<int16_t>(tw) - 14 - bx,
                      cy - static_cast<int16_t>(th / 2) - by);
    display.print(tag);

    display.setTextColor(GxEPD_BLACK);
}

void drawSegmentedLevelBar(DashboardDisplay &display, int16_t bx, int16_t by, uint8_t level, uint8_t max_level) {
    const int16_t bw = 353, bh = 32;
    display.drawRect(bx, by, bw, bh, GxEPD_BLACK);
    display.drawRect(bx + 1, by + 1, bw - 2, bh - 2, GxEPD_BLACK);

    // Supports both 10-step (30px wide, 4px gap) and 20-step (14px wide, 3px gap) bars cleanly
    const int16_t seg_w = (max_level > 10) ? 14 : 30;
    const int16_t pitch = (max_level > 10) ? 17 : 34;
    for (uint8_t i = 0; i < max_level; i++) {
        int16_t sx = bx + 8 + (i * pitch);
        int16_t sy = by + 6;
        if (i < level) {
            display.fillRect(sx, sy, seg_w, 20, GxEPD_BLACK);
        } else {
            display.drawRect(sx, sy, seg_w, 20, GxEPD_BLACK);
        }
    }
}

void drawSpeedCalibBar(DashboardDisplay &display, int16_t bx, int16_t by, uint16_t mult_permille) {
    const int16_t bw = 352, bh = 32;
    const int16_t mid_x = bx + bw / 2;

    display.drawRect(bx, by, bw, bh, GxEPD_BLACK);
    display.drawRect(bx + 1, by + 1, bw - 2, bh - 2, GxEPD_BLACK);

    // Center 1.000x (0%) reference tick & +/-12.5% quarter ticks across +/-25% fine window
    display.fillRect(mid_x - 1, by - 4, 2, 4, GxEPD_BLACK);
    display.fillRect(mid_x - 1, by + bh, 2, 4, GxEPD_BLACK);
    display.fillRect(mid_x - 1, by + 2, 2, bh - 4, GxEPD_BLACK);

    int16_t q_left  = bx + bw / 4;
    int16_t q_right = bx + (3 * bw) / 4;
    display.fillRect(q_left,  by - 3, 2, 3, GxEPD_BLACK);
    display.fillRect(q_left,  by + bh, 2, 3, GxEPD_BLACK);
    display.fillRect(q_right, by - 3, 2, 3, GxEPD_BLACK);
    display.fillRect(q_right, by + bh, 2, 3, GxEPD_BLACK);

    constexpr int32_t kFineRangePermille = 250L; // +/-25.0% (0.750x .. 1.250x) spans full bar width
    constexpr int16_t kHalfInnerPx = 168;
    int32_t delta = static_cast<int32_t>(mult_permille) - 1000L;
    int32_t clamped = constrain(delta, -kFineRangePermille, kFineRangePermille);
    int16_t span_px = static_cast<int16_t>((clamped * kHalfInnerPx) / kFineRangePermille);

    if (span_px > 0) {
        display.fillRect(mid_x + 1, by + 6, span_px, 20, GxEPD_BLACK);
        if (delta > kFineRangePermille) {
            int16_t ax = mid_x + span_px - 4;
            int16_t ay = by + 16;
            display.fillTriangle(ax, ay, ax - 6, ay - 5, ax - 6, ay + 5, GxEPD_WHITE);
        }
    } else if (span_px < 0) {
        display.fillRect(mid_x + span_px, by + 6, -span_px, 20, GxEPD_BLACK);
        if (delta < -kFineRangePermille) {
            int16_t ax = mid_x + span_px + 4;
            int16_t ay = by + 16;
            display.fillTriangle(ax, ay, ax + 6, ay - 5, ax + 6, ay + 5, GxEPD_WHITE);
        }
    } else {
        display.fillRect(mid_x - 2, by + 5, 4, 22, GxEPD_BLACK);
    }
}

void drawOdometerSettingsEditor(DashboardDisplay &display, const CityElState &car, int16_t mx, int16_t my, int16_t mw) {
    const int16_t cx = mx + mw / 2;

    // Prominent replacement-only advisory note
    display.setFont(&FreeSansBold9pt7b);
    display.setTextColor(GxEPD_BLACK);
    drawCenteredText(display, "Only use to set correct mileage", cx, my + 57);
    drawCenteredText(display, "when replacing an old dashboard.", cx, my + 74);

    uint32_t disp_tenths = car.odo_edit_active
                         ? (car.odo_edit_tenths % 10000000UL)
                         : (((car.odometer_km % 1000000UL) * 10UL) + (car.odo_tenths % 10U));
    char digits[8];
    snprintf(digits, sizeof(digits), "%07lu", static_cast<unsigned long>(disp_tenths));

    // 7 digit tiles: [0..5] whole km + decimal dot + [6] tenths + "km"
    constexpr int16_t tile_w = 27;
    constexpr int16_t tile_h = 34;
    constexpr int16_t tile_gap = 3;
    constexpr int16_t dot_gap = 10;
    const int16_t start_x = cx - 129;
    const int16_t tile_y = my + 98;

    for (uint8_t i = 0; i < 7; i++) {
        int16_t tx = start_x + i * (tile_w + tile_gap) + ((i == 6) ? (dot_gap - tile_gap) : 0);
        bool selected = car.odo_edit_active && (car.odo_edit_digit == i);

        if (car.odo_edit_active) {
            if (selected) {
                display.fillRoundRect(tx, tile_y, tile_w, tile_h, 4, GxEPD_BLACK);
                int16_t tcx = tx + tile_w / 2;
                display.fillTriangle(tcx, tile_y - 9, tcx - 6, tile_y - 3, tcx + 6, tile_y - 3, GxEPD_BLACK);
                display.fillTriangle(tcx, tile_y + tile_h + 8, tcx - 6, tile_y + tile_h + 2, tcx + 6, tile_y + tile_h + 2, GxEPD_BLACK);
            } else {
                display.drawRoundRect(tx, tile_y, tile_w, tile_h, 4, GxEPD_BLACK);
                display.drawRoundRect(tx + 1, tile_y + 1, tile_w - 2, tile_h - 2, 3, GxEPD_BLACK);
            }
            display.setTextColor(selected ? GxEPD_WHITE : GxEPD_BLACK);
        } else {
            bool is_tenths = (i == 6);
            if (is_tenths) {
                display.drawRoundRect(tx, tile_y, tile_w, tile_h, 4, GxEPD_BLACK);
                display.drawRoundRect(tx + 1, tile_y + 1, tile_w - 2, tile_h - 2, 3, GxEPD_BLACK);
                display.setTextColor(GxEPD_BLACK);
            } else {
                display.fillRoundRect(tx, tile_y, tile_w, tile_h, 4, GxEPD_BLACK);
                display.setTextColor(GxEPD_WHITE);
            }
        }

        display.setFont(&FreeSansBold12pt7b);
        char ch[2] = { digits[i], '\0' };
        drawCenteredText(display, ch, tx + tile_w / 2, tile_y + tile_h / 2);
    }

    // Decimal point before tenths tile + "km" unit label
    int16_t dot_x = start_x + 6 * (tile_w + tile_gap) - tile_gap + (dot_gap / 2) - 2;
    display.fillRect(dot_x, tile_y + tile_h - 6, 4, 4, GxEPD_BLACK);

    display.setFont(&FreeSansBold12pt7b);
    display.setTextColor(GxEPD_BLACK);
    int16_t km_x = start_x + 6 * (tile_w + tile_gap) - tile_gap + dot_gap + tile_w + 6;
    display.setCursor(km_x, tile_y + tile_h - 7);
    display.print("km");

    if (!car.odo_edit_active) {
        display.setFont(&FreeSansBold9pt7b);
        drawCenteredText(display,
                         car.speed_kmh == 0 ? "Press CONF to unlock mileage editor"
                                            : "Stop vehicle to edit mileage",
                         cx, my + 156);
    }
}

void drawSettingsModal(DashboardDisplay &display, const CityElState &car) {
    const int16_t mx = 214, my = 50, mw = 392, mh = 212;
    const int16_t cx = mx + mw / 2;

    // Card drop-shadow + double border
    display.fillRoundRect(mx + 4, my + 4, mw, mh, 8, GxEPD_BLACK);
    display.fillRoundRect(mx, my, mw, mh, 8, GxEPD_WHITE);
    display.drawRoundRect(mx, my, mw, mh, 8, GxEPD_BLACK);
    display.drawRoundRect(mx + 1, my + 1, mw - 2, mh - 2, 7, GxEPD_BLACK);

    // 7 Top navigation tabs (50 + 44 + 5 * 50 + 6 * 4 = 368 px, 12 px symmetric side margins)
    bool on_sound  = (car.settings_mode == SettingsMode::BLINKER_SOUND);
    bool on_fx     = (car.settings_mode == SettingsMode::EVENT_SOUNDS);
    bool on_volume = (car.settings_mode == SettingsMode::SOUND_VOLUME);
    bool on_light  = (car.settings_mode == SettingsMode::BRIGHTNESS);
    bool on_speed  = (car.settings_mode == SettingsMode::SPEED_CALIB);
    bool on_epd    = (car.settings_mode == SettingsMode::EPD_MODE);
    bool on_odo    = (car.settings_mode == SettingsMode::ODOMETER);
    drawSettingsTabPill(display, mx + 12,  my + 8, 50, 30, "SND", on_sound);
    drawSettingsTabPill(display, mx + 66,  my + 8, 44, 30, "FX",  on_fx);
    drawSettingsTabPill(display, mx + 114, my + 8, 50, 30, "VOL", on_volume);
    drawSettingsTabPill(display, mx + 168, my + 8, 50, 30, "LED", on_light);
    drawSettingsTabPill(display, mx + 222, my + 8, 50, 30, "SPD", on_speed);
    drawSettingsTabPill(display, mx + 276, my + 8, 50, 30, "EPD", on_epd);
    drawSettingsTabPill(display, mx + 330, my + 8, 50, 30, "ODO", on_odo);
    display.drawFastHLine(mx + 12, my + 44, mw - 24, GxEPD_BLACK);

    if (on_sound) {
        drawCompactSoundRow(display, mx + 16, my + 49,  360, 27, "RELAY CLICK",     "Classic",
                            car.blinker_sound == BlinkerSound::RELAY_CLICK);
        drawCompactSoundRow(display, mx + 16, my + 80,  360, 27, "1987 C64 BLIP",   "Retro SID",
                            car.blinker_sound == BlinkerSound::C64_BLIP);
        drawCompactSoundRow(display, mx + 16, my + 111, 360, 27, "R2 CHATTY (B2)",  "FM Trill",
                            car.blinker_sound == BlinkerSound::R2_WARBLE);
        drawCompactSoundRow(display, mx + 16, my + 142, 360, 27, "R2 EXPRESS (B4)", "3rd Flair",
                            car.blinker_sound == BlinkerSound::R2_EXPRESS);
    } else if (on_fx) {
        drawEventToggleCard(display, mx + 16, my + 50, 360, 43, true,  "STARTUP R2-D2",  car.startup_sound_enabled);
        drawEventToggleCard(display, mx + 16, my + 99, 360, 43, false, "SHUTDOWN R2-D2", car.shutdown_sound_enabled);

        display.setFont(&FreeSansBold9pt7b);
        display.setTextColor(GxEPD_BLACK);
        drawCenteredText(display, "Boot: 2s delay  |  Off: >30s run", cx, my + 158);
    } else if (on_volume) {
        uint8_t vol = constrain(car.sound_volume_level, 0, SOUND_VOLUME_MAX_LEVEL);
        if (vol == 0) {
            CityElIcons::drawSpeakerMutedIcon(display, mx + 32, my + 60, GxEPD_BLACK);
        } else {
            CityElIcons::drawSpeakerIcon(display, mx + 32, my + 60, GxEPD_BLACK);
        }

        char vol_str[16];
        if (vol == 0) {
            snprintf(vol_str, sizeof(vol_str), "MUTE (0%%)");
        } else {
            snprintf(vol_str, sizeof(vol_str), "%u%%", static_cast<unsigned>(vol * 10U));
        }
        display.setFont(&FreeSansBold18pt7b);
        display.setTextColor(GxEPD_BLACK);
        drawCenteredText(display, vol_str, cx + 10, my + 72);

        drawSegmentedLevelBar(display, mx + 20, my + 102, vol, SOUND_VOLUME_MAX_LEVEL);

        display.setFont(&FreeSansBold9pt7b);
        display.setTextColor(GxEPD_BLACK);
        drawCenteredText(display,
                         vol > 0 ? "Blinker, boot & off volume" : "All dashboard sounds muted",
                         cx, my + 154);
    } else if (on_light) {
        uint8_t level = constrain(car.frontlight_level, 0, FRONT_LIGHT_MAX_LEVEL);
        CityElIcons::drawParkingLights(display, mx + 28, my + 56, GxEPD_BLACK);

        display.setFont(&FreeSansBold18pt7b);
        display.setTextColor(GxEPD_BLACK);
        drawCenteredText(display, FRONT_LIGHT_LEVEL_LABELS[level], cx + 10, my + 72);

        drawSegmentedLevelBar(display, mx + 20, my + 102, level, FRONT_LIGHT_MAX_LEVEL);

        char sub_str[40];
        if (level > 0) {
            snprintf(sub_str, sizeof(sub_str), "Live LED preview ON (Step %u/%u)",
                     static_cast<unsigned>(level), static_cast<unsigned>(FRONT_LIGHT_MAX_LEVEL));
        } else {
            snprintf(sub_str, sizeof(sub_str), "Panel LEDs OFF (Step 0/%u)",
                     static_cast<unsigned>(FRONT_LIGHT_MAX_LEVEL));
        }
        display.setFont(&FreeSansBold9pt7b);
        display.setTextColor(GxEPD_BLACK);
        drawCenteredText(display, sub_str, cx, my + 154);
    } else if (on_speed) {
        uint16_t mult_pm = constrain(
            car.speed_multiplier_permille,
            SPEED_MULTIPLIER_PERMILLE_MIN,
            SPEED_MULTIPLIER_PERMILLE_MAX
        );
        CityElIcons::drawSpeedometerIcon(display, mx + 24, my + 56, GxEPD_BLACK);

        char mult_str[12];
        snprintf(mult_str, sizeof(mult_str), "%u.%03ux",
                 static_cast<unsigned>(mult_pm / 1000U),
                 static_cast<unsigned>(mult_pm % 1000U));
        display.setFont(&FreeSansBold18pt7b);
        display.setTextColor(GxEPD_BLACK);
        drawCenteredText(display, mult_str, mx + 154, my + 72);

        int32_t delta_tenths_pct = static_cast<int32_t>(mult_pm) - 1000L;
        char pct_str[16];
        if (delta_tenths_pct == 0) {
            snprintf(pct_str, sizeof(pct_str), "0.0%%");
        } else {
            char sign = (delta_tenths_pct > 0) ? '+' : '-';
            uint32_t abs_t = static_cast<uint32_t>(delta_tenths_pct > 0 ? delta_tenths_pct : -delta_tenths_pct);
            snprintf(pct_str, sizeof(pct_str), "%c%lu.%lu%%",
                     sign,
                     static_cast<unsigned long>(abs_t / 10UL),
                     static_cast<unsigned long>(abs_t % 10UL));
        }
        display.setFont(&FreeSansBold12pt7b);
        int16_t bx = 0, by = 0;
        uint16_t tw = 0, th = 0;
        display.getTextBounds(pct_str, 0, 0, &bx, &by, &tw, &th);
        display.setCursor(mx + mw - 22 - static_cast<int16_t>(tw) - bx,
                          my + 72 - static_cast<int16_t>(th / 2) - by);
        display.print(pct_str);

        drawSpeedCalibBar(display, mx + 20, my + 102, mult_pm);

        char sub_str[48];
        if constexpr (SPEED_SOURCE == SpeedSource::HALL_SENSOR) {
            uint32_t eff_mm = (HALL_WHEEL_CIRCUMFERENCE_MM * static_cast<uint32_t>(mult_pm) + 500UL) / 1000UL;
            snprintf(sub_str, sizeof(sub_str), "Live: %u km/h  (Eff: %lu mm/rev)",
                     static_cast<unsigned>(car.speed_kmh),
                     static_cast<unsigned long>(eff_mm));
        } else {
            snprintf(sub_str, sizeof(sub_str), "Live: %u km/h  (SIF scale x%u.%03u)",
                     static_cast<unsigned>(car.speed_kmh),
                     static_cast<unsigned>(mult_pm / 1000U),
                     static_cast<unsigned>(mult_pm % 1000U));
        }
        display.setFont(&FreeSansBold9pt7b);
        display.setTextColor(GxEPD_BLACK);
        drawCenteredText(display, sub_str, cx, my + 154);
    } else if (on_epd) {
        bool otp_sel = (car.epd_partial_mode != EpdPartialMode::CUSTOM_FAST_LUT);
        drawEpdOptionCard(display, mx + 16, my + 50, 360, 43, "OTP KEEP-ALIVE", "Mode A", otp_sel);
        drawEpdOptionCard(display, mx + 16, my + 99, 360, 43, "FAST RAM LUT",   "Mode B", !otp_sel);

        float temp_c = display.epd2.getLastTemperatureC();
        const char *src_tag = "0x1B";
        if (!display.epd2.isUsingInPanelTempSensor()) {
            float rtc_c = temp_c;
            if (CityElRTC::getAmbientTempC(rtc_c)) {
                temp_c = rtc_c;
                src_tag = "RTC";
            } else {
                src_tag = "DEF";
            }
        }
        int16_t temp_tenths = static_cast<int16_t>(roundf(temp_c * 10.0f));
        char sign_prefix[2] = { (temp_tenths < 0) ? '-' : '\0', '\0' };
        uint16_t abs_tenths = static_cast<uint16_t>(temp_tenths < 0 ? -temp_tenths : temp_tenths);

        char sub_str[56];
        if (otp_sel) {
            snprintf(sub_str, sizeof(sub_str), "Temp: %s%u.%u C (%s)  |  Factory OTP",
                     sign_prefix,
                     static_cast<unsigned>(abs_tenths / 10U),
                     static_cast<unsigned>(abs_tenths % 10U),
                     src_tag);
        } else if (temp_c < EPD_CUSTOM_LUT_MIN_TEMP_C) {
            snprintf(sub_str, sizeof(sub_str), "Temp: %s%u.%u C (%s)  |  Cold OTP (<3C)",
                     sign_prefix,
                     static_cast<unsigned>(abs_tenths / 10U),
                     static_cast<unsigned>(abs_tenths % 10U),
                     src_tag);
        } else {
            uint16_t wf_ms = CityElEpd579::estimateCustomWaveformMs(temp_c);
            snprintf(sub_str, sizeof(sub_str), "Temp: %s%u.%u C (%s)  |  Pulse ~%u ms",
                     sign_prefix,
                     static_cast<unsigned>(abs_tenths / 10U),
                     static_cast<unsigned>(abs_tenths % 10U),
                     src_tag,
                     static_cast<unsigned>(wf_ms));
        }
        display.setFont(&FreeSansBold9pt7b);
        display.setTextColor(GxEPD_BLACK);
        drawCenteredText(display, sub_str, cx, my + 158);
    } else {
        drawOdometerSettingsEditor(display, car, mx, my, mw);
    }

    // Bottom control legend
    display.drawFastHLine(mx + 12, my + 174, mw - 24, GxEPD_BLACK);
    display.setFont(&FreeSansBold9pt7b);
    display.setTextColor(GxEPD_BLACK);
    const char *footer = nullptr;
    if (on_sound) {
        footer = "UP/DN: Select  MENU: FX   CONF: OK";
    } else if (on_fx) {
        footer = "UP: Boot  DN: Off  MENU: Vol  CONF: OK";
    } else if (on_volume) {
        footer = "UP/DN: Volume  MENU: Led  CONF: OK";
    } else if (on_light) {
        footer = "UP/DN: Level   MENU: Spd  CONF: OK";
    } else if (on_speed) {
        footer = "UP/DN: Scale   MENU: Epd  CONF: OK";
    } else if (on_epd) {
        footer = "UP/DN: Mode    MENU: Odo  CONF: OK";
    } else if (!car.odo_edit_active) {
        footer = (car.speed_kmh == 0) ? "CONF: Edit   MENU / EXIT: Done"
                                      : "MENU / CONF / EXIT: Done";
    } else if (car.odo_edit_digit < 6) {
        footer = "UP/DN: Digit  CONF: Next  EXIT: Cancel";
    } else {
        footer = "UP/DN: Digit  CONF: Save  EXIT: Cancel";
    }
    drawCenteredText(display, footer, cx, my + 193);
}

void drawTopStatusIcons(DashboardDisplay &display, const CityElState &car) {
    if (car.turn_left)       CityElIcons::drawTurnLeft(display,        20, 6, GxEPD_BLACK);
    if (car.hazard_lights)   CityElIcons::drawHazard(display,          96, 6, GxEPD_BLACK);
    if (car.parking_lights)  CityElIcons::drawParkingLights(display,  154, 6, GxEPD_BLACK);
    if (car.low_beam)        CityElIcons::drawLowBeam(display,        212, 6, GxEPD_BLACK);
    if (car.high_beam)       CityElIcons::drawHighBeam(display,       270, 6, GxEPD_BLACK);
    drawClockBadge(display, car.clock_hour, car.clock_min, car.clock_set_mode, car.rtc_battery_low);
    if (car.handbrake)       CityElIcons::drawHandbrake(display,      490, 6, GxEPD_BLACK);
    if (car.brake_fluid_err) CityElIcons::drawBrakeFluidFault(display,548, 6, GxEPD_BLACK);
    if (car.charger_conn)    CityElIcons::drawChargerIcon(display,    606, 6, GxEPD_BLACK);
    if (car.isOverheated())  CityElIcons::drawOverheatWarning(display,664, 6, GxEPD_BLACK);
    if (car.turn_right)      CityElIcons::drawTurnRight(display,      740, 6, GxEPD_BLACK);
}

} // namespace

void renderDashboardTopBar(DashboardDisplay &display, const CityElState &car) {
    // Fast 792x40 top-strip partial update: skips lower 232 scanlines & speedometer rasterization
    display.setPartialWindow(0, 0, 792, 40);
    display.firstPage();
    do {
        display.fillScreen(GxEPD_WHITE);
        display.setTextColor(GxEPD_BLACK);
        display.setTextSize(1);
        drawTopStatusIcons(display, car);
    } while (display.nextPage());
}

void renderDashboard(DashboardDisplay &display, const CityElState &car, bool full_refresh) {
    if (full_refresh) display.setFullWindow();
    else              display.setPartialWindow(0, 0, 792, 272);

    display.firstPage();
    do {
        display.fillScreen(GxEPD_WHITE);
        display.setTextColor(GxEPD_BLACK);
        display.setTextSize(1);

        if (car.power_off) {
            drawCityElLogo(display);
            drawOdometerRoller(display, car.odometer_km, car.odo_tenths);
            continue;
        }

        display.fillRect(12, 42, 768, 2, GxEPD_BLACK);
        drawTopStatusIcons(display, car);

        display.setFont(&FreeSansBold12pt7b);
        display.setTextColor(GxEPD_BLACK);
        char soc_str[8];
        snprintf(soc_str, sizeof(soc_str), "%u%%", car.battery_soc);
        drawCenteredTextBaseline(display, "BAT", 28 + 26, 68);
        drawCenteredTextBaseline(display, soc_str, 28 + 26, 92);
        drawBatteryBar(display, car.battery_soc);

        display.setFont(&FreeSansBold12pt7b);
        display.setTextColor(GxEPD_BLACK);
        char amp_str[8];
        snprintf(amp_str, sizeof(amp_str), "%+dA", car.current_amps);
        drawCenteredTextBaseline(display, "AMP", 114 + 26, 68);
        drawCenteredTextBaseline(display, amp_str, 114 + 26, 92);
        drawCurrentBar(display, car.current_amps);

        if (car.settings_mode != SettingsMode::NONE) {
            drawSettingsModal(display, car);
        } else {
            drawSpeedArch(display, car.speed_kmh);
            display.setFont(&FreeSansBold24pt7b);
            display.setTextColor(GxEPD_BLACK);
            display.setTextSize(2);
            char spd_str[4];
            snprintf(spd_str, sizeof(spd_str), "%u", car.speed_kmh);
            drawCenteredTextBaseline(display, spd_str, 396, 174);
            display.setTextSize(1);

            display.setFont(&FreeSansBold12pt7b);
            display.setTextColor(GxEPD_BLACK);
            drawCenteredTextBaseline(display, "km/h", 396, 202);
            if (car.clock_set_mode != ClockSetMode::NONE) {
                drawClockSetBanner(display, car.clock_set_mode);
            } else {
                drawOdometerRoller(display, car.odometer_km, car.odo_tenths);
            }
        }

        drawGearCircle(display, 638, 76, 'F', car.gear == 'F');
        drawGearCircle(display, 690, 76, 'N', car.gear == 'N');
        drawGearCircle(display, 742, 76, 'R', car.gear == 'R');

        display.setFont(&FreeSansBold12pt7b);
        display.setTextColor(GxEPD_BLACK);
        drawCenteredTextBaseline(display, "FAN", 716, 128);
        CityElIcons::drawFanIcon(display, 620, 138, GxEPD_BLACK);
        drawLevelBox(display, 672, 136, '1', car.fan_level == 1);
        drawLevelBox(display, 720, 136, '2', car.fan_level == 2);

        display.setFont(&FreeSansBold12pt7b);
        display.setTextColor(GxEPD_BLACK);
        drawCenteredTextBaseline(display, "HEAT", 716, 206);
        CityElIcons::drawDefrosterIcon(display, 620, 216, GxEPD_BLACK);
        drawLevelBox(display, 672, 214, '1', car.heat_level == 1);
        drawLevelBox(display, 720, 214, '2', car.heat_level == 2);
    } while (display.nextPage());
}