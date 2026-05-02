#include "display.h"
#include "board_pins.h"
#include <Arduino.h>
#include "driver/spi_master.h"
#include <lvgl.h>
#include "ntp_time.h"

// ============ RAW QSPI DRIVER (working, proven) ============
static spi_device_handle_t spi_dev;

static inline void cs_low()  { GPIO.out_w1tc = (1 << PIN_LCD_CS); }
static inline void cs_high() { GPIO.out_w1ts = (1 << PIN_LCD_CS); }

static void write_cmd_addr_data(uint8_t cmd_bits, uint32_t cmd, uint8_t addr_bits,
                                 uint32_t address, const uint8_t *data, size_t length,
                                 uint8_t bus_width = 1) {
    spi_transaction_ext_t desc = {};
    desc.base.flags = SPI_TRANS_VARIABLE_ADDR | SPI_TRANS_VARIABLE_CMD | SPI_TRANS_VARIABLE_DUMMY;
    if (bus_width == 4) desc.base.flags |= SPI_TRANS_MODE_QIO;
    desc.command_bits = cmd_bits;
    desc.address_bits = addr_bits;
    desc.dummy_bits = 0;
    desc.base.cmd = cmd;
    desc.base.addr = address;
    const size_t max_chunk = 32768;
    do {
        size_t chunk = (length > max_chunk) ? max_chunk : length;
        if (data && chunk) {
            desc.base.length = chunk * 8;
            desc.base.tx_buffer = data;
            length -= chunk;
            data += chunk;
        } else {
            length = 0;
            desc.base.length = 0;
        }
        spi_device_polling_start(spi_dev, (spi_transaction_t *)&desc, portMAX_DELAY);
        spi_device_polling_end(spi_dev, portMAX_DELAY);
        desc.command_bits = 0;
        desc.address_bits = 0;
    } while (length != 0);
}

static void qspi_write_reg(uint8_t reg, const uint8_t *data, size_t len) {
    cs_low();
    write_cmd_addr_data(8, 0x02, 24, (uint32_t)reg << 8, data, len, 1);
    cs_high();
}
static void qspi_write_reg8(uint8_t reg, uint8_t val) { qspi_write_reg(reg, &val, 1); }

// Send pixel data to a region
static void lcd_draw_bitmap(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1,
                             const uint8_t *data, size_t len) {
    uint8_t ca[] = {(uint8_t)(x0>>8), (uint8_t)x0, (uint8_t)(x1>>8), (uint8_t)x1};
    qspi_write_reg(0x2A, ca, 4);
    uint8_t ra[] = {(uint8_t)(y0>>8), (uint8_t)y0, (uint8_t)(y1>>8), (uint8_t)y1};
    qspi_write_reg(0x2B, ra, 4);
    cs_low();
    write_cmd_addr_data(8, 0x32, 24, 0x2C << 8, data, len, 4);
    cs_high();
}

// ============ PANEL INIT (Waveshare-specific) ============
static void st77916_init_panel() {
    pinMode(PIN_LCD_RST, OUTPUT);
    digitalWrite(PIN_LCD_RST, HIGH); delay(100);
    digitalWrite(PIN_LCD_RST, LOW);  delay(10);
    digitalWrite(PIN_LCD_RST, HIGH); delay(120);

    qspi_write_reg8(0x3A, 0x55);
    qspi_write_reg8(0xF0, 0x28); qspi_write_reg8(0xF2, 0x28);
    qspi_write_reg8(0x73, 0xF0); qspi_write_reg8(0x7C, 0xD1);
    qspi_write_reg8(0x83, 0xE0); qspi_write_reg8(0x84, 0x61);
    qspi_write_reg8(0xF2, 0x82); qspi_write_reg8(0xF0, 0x00);
    qspi_write_reg8(0xF0, 0x01); qspi_write_reg8(0xF1, 0x01);
    qspi_write_reg8(0xB0, 0x56); qspi_write_reg8(0xB1, 0x4D);
    qspi_write_reg8(0xB2, 0x24); qspi_write_reg8(0xB4, 0x87);
    qspi_write_reg8(0xB5, 0x44); qspi_write_reg8(0xB6, 0x8B);
    qspi_write_reg8(0xB7, 0x40); qspi_write_reg8(0xB8, 0x86);
    qspi_write_reg8(0xBA, 0x00); qspi_write_reg8(0xBB, 0x08);
    qspi_write_reg8(0xBC, 0x08); qspi_write_reg8(0xBD, 0x00);
    qspi_write_reg8(0xC0, 0x80); qspi_write_reg8(0xC1, 0x10);
    qspi_write_reg8(0xC2, 0x37); qspi_write_reg8(0xC3, 0x80);
    qspi_write_reg8(0xC4, 0x10); qspi_write_reg8(0xC5, 0x37);
    qspi_write_reg8(0xC6, 0xA9); qspi_write_reg8(0xC7, 0x41);
    qspi_write_reg8(0xC8, 0x01); qspi_write_reg8(0xC9, 0xA9);
    qspi_write_reg8(0xCA, 0x41); qspi_write_reg8(0xCB, 0x01);
    qspi_write_reg8(0xD0, 0x91); qspi_write_reg8(0xD1, 0x68);
    qspi_write_reg8(0xD2, 0x68);
    uint8_t f5[] = {0x00, 0xA5};
    qspi_write_reg(0xF5, f5, 2);
    qspi_write_reg8(0xDD, 0x4F); qspi_write_reg8(0xDE, 0x4F);
    qspi_write_reg8(0xF1, 0x10); qspi_write_reg8(0xF0, 0x00);
    qspi_write_reg8(0xF0, 0x02);
    uint8_t e0[] = {0xF0,0x0A,0x10,0x09,0x09,0x36,0x35,0x33,0x4A,0x29,0x15,0x15,0x2E,0x34};
    qspi_write_reg(0xE0, e0, 14);
    uint8_t e1[] = {0xF0,0x0A,0x0F,0x08,0x08,0x05,0x34,0x33,0x4A,0x39,0x15,0x15,0x2D,0x33};
    qspi_write_reg(0xE1, e1, 14);
    qspi_write_reg8(0xF0, 0x10); qspi_write_reg8(0xF3, 0x10);
    qspi_write_reg8(0xE0, 0x07); qspi_write_reg8(0xE1, 0x00);
    qspi_write_reg8(0xE2, 0x00); qspi_write_reg8(0xE3, 0x00);
    qspi_write_reg8(0xE4, 0xE0); qspi_write_reg8(0xE5, 0x06);
    qspi_write_reg8(0xE6, 0x21); qspi_write_reg8(0xE7, 0x01);
    qspi_write_reg8(0xE8, 0x05); qspi_write_reg8(0xE9, 0x02);
    qspi_write_reg8(0xEA, 0xDA); qspi_write_reg8(0xEB, 0x00);
    qspi_write_reg8(0xEC, 0x00); qspi_write_reg8(0xED, 0x0F);
    qspi_write_reg8(0xEE, 0x00); qspi_write_reg8(0xEF, 0x00);
    qspi_write_reg8(0xF8, 0x00); qspi_write_reg8(0xF9, 0x00);
    qspi_write_reg8(0xFA, 0x00); qspi_write_reg8(0xFB, 0x00);
    qspi_write_reg8(0xFC, 0x00); qspi_write_reg8(0xFD, 0x00);
    qspi_write_reg8(0xFE, 0x00); qspi_write_reg8(0xFF, 0x00);
    qspi_write_reg8(0x60, 0x40); qspi_write_reg8(0x61, 0x04);
    qspi_write_reg8(0x62, 0x00); qspi_write_reg8(0x63, 0x42);
    qspi_write_reg8(0x64, 0xD9); qspi_write_reg8(0x65, 0x00);
    qspi_write_reg8(0x66, 0x00); qspi_write_reg8(0x67, 0x00);
    qspi_write_reg8(0x68, 0x00); qspi_write_reg8(0x69, 0x00);
    qspi_write_reg8(0x6A, 0x00); qspi_write_reg8(0x6B, 0x00);
    qspi_write_reg8(0x70, 0x40); qspi_write_reg8(0x71, 0x03);
    qspi_write_reg8(0x72, 0x00); qspi_write_reg8(0x73, 0x42);
    qspi_write_reg8(0x74, 0xD8); qspi_write_reg8(0x75, 0x00);
    qspi_write_reg8(0x76, 0x00); qspi_write_reg8(0x77, 0x00);
    qspi_write_reg8(0x78, 0x00); qspi_write_reg8(0x79, 0x00);
    qspi_write_reg8(0x7A, 0x00); qspi_write_reg8(0x7B, 0x00);
    qspi_write_reg8(0x80, 0x48); qspi_write_reg8(0x81, 0x00);
    qspi_write_reg8(0x82, 0x06); qspi_write_reg8(0x83, 0x02);
    qspi_write_reg8(0x84, 0xD6); qspi_write_reg8(0x85, 0x04);
    qspi_write_reg8(0x86, 0x00); qspi_write_reg8(0x87, 0x00);
    qspi_write_reg8(0x88, 0x48); qspi_write_reg8(0x89, 0x00);
    qspi_write_reg8(0x8A, 0x08); qspi_write_reg8(0x8B, 0x02);
    qspi_write_reg8(0x8C, 0xD8); qspi_write_reg8(0x8D, 0x04);
    qspi_write_reg8(0x8E, 0x00); qspi_write_reg8(0x8F, 0x00);
    qspi_write_reg8(0x90, 0x48); qspi_write_reg8(0x91, 0x00);
    qspi_write_reg8(0x92, 0x0A); qspi_write_reg8(0x93, 0x02);
    qspi_write_reg8(0x94, 0xDA); qspi_write_reg8(0x95, 0x04);
    qspi_write_reg8(0x96, 0x00); qspi_write_reg8(0x97, 0x00);
    qspi_write_reg8(0x98, 0x48); qspi_write_reg8(0x99, 0x00);
    qspi_write_reg8(0x9A, 0x0C); qspi_write_reg8(0x9B, 0x02);
    qspi_write_reg8(0x9C, 0xDC); qspi_write_reg8(0x9D, 0x04);
    qspi_write_reg8(0x9E, 0x00); qspi_write_reg8(0x9F, 0x00);
    qspi_write_reg8(0xA0, 0x48); qspi_write_reg8(0xA1, 0x00);
    qspi_write_reg8(0xA2, 0x05); qspi_write_reg8(0xA3, 0x02);
    qspi_write_reg8(0xA4, 0xD5); qspi_write_reg8(0xA5, 0x04);
    qspi_write_reg8(0xA6, 0x00); qspi_write_reg8(0xA7, 0x00);
    qspi_write_reg8(0xA8, 0x48); qspi_write_reg8(0xA9, 0x00);
    qspi_write_reg8(0xAA, 0x07); qspi_write_reg8(0xAB, 0x02);
    qspi_write_reg8(0xAC, 0xD7); qspi_write_reg8(0xAD, 0x04);
    qspi_write_reg8(0xAE, 0x00); qspi_write_reg8(0xAF, 0x00);
    qspi_write_reg8(0xB0, 0x48); qspi_write_reg8(0xB1, 0x00);
    qspi_write_reg8(0xB2, 0x09); qspi_write_reg8(0xB3, 0x02);
    qspi_write_reg8(0xB4, 0xD9); qspi_write_reg8(0xB5, 0x04);
    qspi_write_reg8(0xB6, 0x00); qspi_write_reg8(0xB7, 0x00);
    qspi_write_reg8(0xB8, 0x48); qspi_write_reg8(0xB9, 0x00);
    qspi_write_reg8(0xBA, 0x0B); qspi_write_reg8(0xBB, 0x02);
    qspi_write_reg8(0xBC, 0xDB); qspi_write_reg8(0xBD, 0x04);
    qspi_write_reg8(0xBE, 0x00); qspi_write_reg8(0xBF, 0x00);
    qspi_write_reg8(0xC0, 0x10); qspi_write_reg8(0xC1, 0x47);
    qspi_write_reg8(0xC2, 0x56); qspi_write_reg8(0xC3, 0x65);
    qspi_write_reg8(0xC4, 0x74); qspi_write_reg8(0xC5, 0x88);
    qspi_write_reg8(0xC6, 0x99); qspi_write_reg8(0xC7, 0x01);
    qspi_write_reg8(0xC8, 0xBB); qspi_write_reg8(0xC9, 0xAA);
    qspi_write_reg8(0xD0, 0x10); qspi_write_reg8(0xD1, 0x47);
    qspi_write_reg8(0xD2, 0x56); qspi_write_reg8(0xD3, 0x65);
    qspi_write_reg8(0xD4, 0x74); qspi_write_reg8(0xD5, 0x88);
    qspi_write_reg8(0xD6, 0x99); qspi_write_reg8(0xD7, 0x01);
    qspi_write_reg8(0xD8, 0xBB); qspi_write_reg8(0xD9, 0xAA);
    qspi_write_reg8(0xF3, 0x01); qspi_write_reg8(0xF0, 0x00);
    qspi_write_reg8(0x21, 0x00);
    qspi_write_reg8(0x11, 0x00); delay(120);
    qspi_write_reg8(0x29, 0x00);
    qspi_write_reg8(0x36, 0x00); delay(20);
    Serial.println("[DISP] Panel init done");
}

// ============ LVGL INTEGRATION ============
static lv_display_t *lvgl_disp = NULL;

static uint32_t flush_count = 0;

static void lvgl_flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map) {
    uint16_t x0 = area->x1, y0 = area->y1;
    uint16_t x1 = area->x2, y1 = area->y2;
    size_t len = (x1 - x0 + 1) * (y1 - y0 + 1) * 2;
    lcd_draw_bitmap(x0, y0, x1, y1, px_map, len);
    flush_count++;
    lv_display_flush_ready(disp);
}

// ============ PUBLIC API ============
void display_init() {
    Serial.println("[DISP] Init QSPI + LVGL...");

    pinMode(PIN_LCD_CS, OUTPUT);
    digitalWrite(PIN_LCD_CS, HIGH);

    spi_bus_config_t buscfg = {};
    buscfg.mosi_io_num = PIN_LCD_D0;
    buscfg.miso_io_num = PIN_LCD_D1;
    buscfg.sclk_io_num = PIN_LCD_PCLK;
    buscfg.quadwp_io_num = PIN_LCD_D2;
    buscfg.quadhd_io_num = PIN_LCD_D3;
    buscfg.max_transfer_sz = 65536;
    buscfg.flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_GPIO_PINS;
    spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO);

    spi_device_interface_config_t devcfg = {};
    devcfg.mode = 0;
    devcfg.clock_speed_hz = 40000000;
    devcfg.spics_io_num = -1;
    devcfg.flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_NO_DUMMY;
    devcfg.queue_size = 1;
    spi_bus_add_device(SPI2_HOST, &devcfg, &spi_dev);
    spi_device_acquire_bus(spi_dev, portMAX_DELAY);

    ledcSetup(0, 5000, 8);
    ledcAttachPin(PIN_LCD_BL, 0);
    ledcWrite(0, 200);

    st77916_init_panel();

    // LVGL init
    lv_init();

    // Create display (360x360, 16-bit color)
    lvgl_disp = lv_display_create(360, 360);
    lv_display_set_flush_cb(lvgl_disp, lvgl_flush_cb);

    // Partial render with DMA-capable internal RAM buffers
    size_t buf_size = 360 * 20 * sizeof(lv_color_t);  // 20 rows at a time
    void *buf1 = heap_caps_malloc(buf_size, MALLOC_CAP_DMA);
    void *buf2 = heap_caps_malloc(buf_size, MALLOC_CAP_DMA);
    lv_display_set_buffers(lvgl_disp, buf1, buf2, buf_size, LV_DISPLAY_RENDER_MODE_PARTIAL);

    Serial.printf("[DISP] LVGL ready, buf=%u bytes\n", buf_size);
}

// ============ PHASE 1: SCROLL/IDLE DISPLAY ============
// Two states: ACTIVE (arrow + speed bar, fading to 0 over 2s) and IDLE (clock).
// All LVGL objects created once, visibility toggled — no rebuild_screen() on
// state transitions (FSD §10.4: avoids 30-60ms cold swap).

enum DisplayState { DISP_ACTIVE, DISP_IDLE };

static DisplayState disp_state  = DISP_IDLE;
static uint32_t last_scroll_ms  = 0;
static uint32_t last_render_ms  = 0;
static bool     render_dirty    = true;

// --- LVGL objects (created once, visibility toggled) ---
static lv_obj_t *scr         = NULL;
static lv_obj_t *arrow_label = NULL;   // active group
static lv_obj_t *bar_obj     = NULL;   // active group
static lv_obj_t *time_label  = NULL;   // idle group
static lv_obj_t *brand_label = NULL;   // idle group

// --- Arrow bounce state ---
static struct {
    uint32_t bounce_start;
    int8_t   direction;      // +1 = down, -1 = up
    int16_t  base_y;         // rest Y position
} arrow_state = {0, 1, 0};

// --- Speed measurement (ring buffer of detent timestamps) ---
#define SPEED_WINDOW_MS   200
#define DETENT_LOG_SIZE   32

static uint32_t detent_log[DETENT_LOG_SIZE];
static uint8_t  detent_log_head = 0;

static void log_detent() {
    detent_log[detent_log_head] = millis();
    detent_log_head = (detent_log_head + 1) % DETENT_LOG_SIZE;
}

static uint16_t calc_bar_width() {
    uint32_t now = millis();
    uint8_t count = 0;
    for (int i = 0; i < DETENT_LOG_SIZE; i++) {
        if (detent_log[i] != 0 && now - detent_log[i] <= SPEED_WINDOW_MS)
            count++;
    }
    uint16_t w = count * 10;        // ~10px per detent in window
    return (w > 200) ? 200 : w;     // cap at 200px
}

// --- Group visibility ---
static void show_active_group() {
    lv_obj_clear_flag(arrow_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(bar_obj, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(time_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(brand_label, LV_OBJ_FLAG_HIDDEN);
}

static void show_idle_group() {
    lv_obj_add_flag(arrow_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(bar_obj, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(time_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(brand_label, LV_OBJ_FLAG_HIDDEN);
}

// --- Arrow bounce animation (position-based, FSD §6.3) ---
static void update_arrow_bounce() {
    if (disp_state == DISP_IDLE) return;

    uint32_t t = millis() - arrow_state.bounce_start;
    int16_t offset = 0;

    if (t < 75)
        offset = (int16_t)(8.0f * (t / 75.0f));
    else if (t < 150)
        offset = (int16_t)(8.0f - 8.0f * ((t - 75) / 75.0f));

    // Move arrow in the scroll direction
    int16_t y = arrow_state.base_y +
                (arrow_state.direction > 0 ? offset : -offset);
    lv_obj_set_y(arrow_label, y);
}

// --- Public API ---

void display_build_screen() {
    scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    // ---- Active group ----
    arrow_label = lv_label_create(scr);
    lv_obj_set_style_text_font(arrow_label, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(arrow_label, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_align(arrow_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(arrow_label, 360);
    lv_obj_align(arrow_label, LV_ALIGN_CENTER, 0, -30);
    lv_label_set_text(arrow_label, "v");

    // Force layout so we can read back the computed Y
    lv_obj_update_layout(scr);
    arrow_state.base_y = lv_obj_get_y(arrow_label);

    bar_obj = lv_obj_create(scr);
    lv_obj_set_size(bar_obj, 40, 4);
    lv_obj_set_style_bg_color(bar_obj, lv_color_hex(0xAAAAAA), 0);
    lv_obj_set_style_bg_opa(bar_obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(bar_obj, 0, 0);
    lv_obj_set_style_radius(bar_obj, 2, 0);
    lv_obj_align(bar_obj, LV_ALIGN_CENTER, 0, 30);

    // ---- Idle group ----
    time_label = lv_label_create(scr);
    lv_obj_set_style_text_font(time_label, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(time_label, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_align(time_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(time_label, 360);
    lv_obj_align(time_label, LV_ALIGN_CENTER, 0, -20);
    lv_label_set_text(time_label, "--:--");

    brand_label = lv_label_create(scr);
    lv_obj_set_style_text_font(brand_label, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(brand_label, lv_color_hex(0x808080), 0);
    lv_obj_set_style_text_align(brand_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(brand_label, 360);
    lv_obj_align(brand_label, LV_ALIGN_CENTER, 0, 30);
    lv_label_set_text(brand_label, "winDial");

    // Start in idle: active group hidden
    lv_obj_add_flag(arrow_label, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(bar_obj, LV_OBJ_FLAG_HIDDEN);

    lv_screen_load(scr);

    // Force initial render so the screen isn't random noise
    lv_timer_handler();
    lv_refr_now(lvgl_disp);
    render_dirty = true;
}

void display_scroll_active(int8_t dir, uint8_t steps) {
    if (disp_state == DISP_IDLE) {
        show_active_group();
        disp_state = DISP_ACTIVE;
    }

    // Reset opacity to full (cancels any ongoing fade)
    lv_obj_set_style_opa(arrow_label, LV_OPA_COVER, 0);
    lv_obj_set_style_opa(bar_obj, LV_OPA_COVER, 0);

    // Update arrow direction
    arrow_state.direction = dir;
    lv_label_set_text(arrow_label, dir > 0 ? "v" : "^");

    // Start bounce animation
    arrow_state.bounce_start = millis();

    // Log detents for speed bar
    for (uint8_t i = 0; i < steps; i++) log_detent();
    uint16_t w = calc_bar_width();
    lv_obj_set_width(bar_obj, (w < 10) ? 10 : w);
    lv_obj_align(bar_obj, LV_ALIGN_CENTER, 0, 30);

    last_scroll_ms = millis();
    render_dirty = true;
}

void display_update_state() {
    uint32_t now = millis();

    if (disp_state == DISP_ACTIVE) {
        uint32_t since = now - last_scroll_ms;
        if (since >= 2000) {
            // Transition to idle
            disp_state = DISP_IDLE;
            show_idle_group();
            // Set clock immediately
            String t = ntp_time_str();
            lv_label_set_text(time_label, t.substring(0, 5).c_str());
            render_dirty = true;
        } else {
            // Fade opacity: 255 at 0ms → 0 at 2000ms
            uint8_t opa = (uint8_t)(255 - (since * 255 / 2000));
            lv_obj_set_style_opa(arrow_label, opa, 0);
            lv_obj_set_style_opa(bar_obj, opa, 0);

            // Decay bar as detents age out
            uint16_t w = calc_bar_width();
            lv_obj_set_width(bar_obj, (w < 10) ? 10 : w);
            lv_obj_align(bar_obj, LV_ALIGN_CENTER, 0, 30);

            render_dirty = true;
        }
    } else {
        // IDLE: update clock every second
        static uint32_t last_clock_ms = 0;
        if (now - last_clock_ms >= 1000) {
            last_clock_ms = now;
            String t = ntp_time_str();
            // Truncate "HH:MM:SS" to "HH:MM"; "--:--:--" becomes "--:--"
            lv_label_set_text(time_label, t.substring(0, 5).c_str());
            render_dirty = true;
        }
    }
}

void display_render() {
    if (!render_dirty) return;
    uint32_t now = millis();
    if (now - last_render_ms < 33) return;   // 30 Hz cap

    if (disp_state == DISP_ACTIVE) {
        update_arrow_bounce();
    }

    lv_refr_now(lvgl_disp);
    last_render_ms = now;

    // Active: keep dirty (continuous animation/fade)
    // Idle: clear dirty (next render on clock tick)
    if (disp_state == DISP_IDLE) render_dirty = false;
}

void display_set_brightness(uint8_t level) {
    ledcWrite(0, level);
}
