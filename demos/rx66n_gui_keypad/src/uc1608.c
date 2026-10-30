#include "uc1608.h"
#include "gpio_rx66n.h"
#include <string.h>
#include <stdlib.h>

/* Video Framebuffer: 240 columns x 16 pages = 3,840 bytes */
static uint8_t fb[UC1608_BUFFER_SIZE];
static uint16_t dirty_page_mask = 0xFFFF;

void uc1608_mark_dirty(int page)
{
    if (page >= 0 && page < UC1608_PAGES) {
        dirty_page_mask |= (1U << page);
    }
}

void uc1608_mark_all_dirty(void)
{
    dirty_page_mask = 0xFFFF;
}

/* Standard 5x7 Font (ASCII 32 to 127) */
static const uint8_t font5x7[][5] = {
    {0x00, 0x00, 0x00, 0x00, 0x00}, /* Space */
    {0x00, 0x00, 0x5F, 0x00, 0x00}, /* ! */
    {0x00, 0x07, 0x00, 0x07, 0x00}, /* " */
    {0x14, 0x7F, 0x14, 0x7F, 0x14}, /* # */
    {0x24, 0x2A, 0x7F, 0x2A, 0x12}, /* $ */
    {0x23, 0x13, 0x08, 0x64, 0x62}, /* % */
    {0x36, 0x49, 0x55, 0x22, 0x50}, /* & */
    {0x00, 0x05, 0x03, 0x00, 0x00}, /* ' */
    {0x00, 0x1C, 0x22, 0x41, 0x00}, /* ( */
    {0x00, 0x41, 0x22, 0x1C, 0x00}, /* ) */
    {0x14, 0x08, 0x3E, 0x08, 0x14}, /* * */
    {0x08, 0x08, 0x3E, 0x08, 0x08}, /* + */
    {0x00, 0x50, 0x30, 0x00, 0x00}, /* , */
    {0x08, 0x08, 0x08, 0x08, 0x08}, /* - */
    {0x00, 0x60, 0x60, 0x00, 0x00}, /* . */
    {0x20, 0x10, 0x08, 0x04, 0x02}, /* / */
    {0x3E, 0x51, 0x49, 0x45, 0x3E}, /* 0 */
    {0x00, 0x42, 0x7F, 0x40, 0x00}, /* 1 */
    {0x42, 0x61, 0x51, 0x49, 0x46}, /* 2 */
    {0x21, 0x41, 0x45, 0x4B, 0x31}, /* 3 */
    {0x18, 0x14, 0x12, 0x7F, 0x10}, /* 4 */
    {0x27, 0x45, 0x45, 0x45, 0x39}, /* 5 */
    {0x3C, 0x4A, 0x49, 0x49, 0x30}, /* 6 */
    {0x01, 0x71, 0x09, 0x05, 0x03}, /* 7 */
    {0x36, 0x49, 0x49, 0x49, 0x36}, /* 8 */
    {0x06, 0x49, 0x49, 0x29, 0x1E}, /* 9 */
    {0x00, 0x36, 0x36, 0x00, 0x00}, /* : */
    {0x00, 0x56, 0x36, 0x00, 0x00}, /* ; */
    {0x08, 0x14, 0x22, 0x41, 0x00}, /* < */
    {0x14, 0x14, 0x14, 0x14, 0x14}, /* = */
    {0x00, 0x41, 0x22, 0x14, 0x08}, /* > */
    {0x02, 0x01, 0x51, 0x09, 0x06}, /* ? */
    {0x32, 0x49, 0x79, 0x41, 0x3E}, /* @ */
    {0x7E, 0x11, 0x11, 0x11, 0x7E}, /* A */
    {0x7F, 0x49, 0x49, 0x49, 0x36}, /* B */
    {0x3E, 0x41, 0x41, 0x41, 0x22}, /* C */
    {0x7F, 0x41, 0x41, 0x22, 0x1C}, /* D */
    {0x7F, 0x49, 0x49, 0x49, 0x41}, /* E */
    {0x7F, 0x09, 0x09, 0x09, 0x01}, /* F */
    {0x3E, 0x41, 0x49, 0x49, 0x7A}, /* G */
    {0x7F, 0x08, 0x08, 0x08, 0x7F}, /* H */
    {0x00, 0x41, 0x7F, 0x41, 0x00}, /* I */
    {0x20, 0x40, 0x41, 0x3F, 0x01}, /* J */
    {0x7F, 0x08, 0x14, 0x22, 0x41}, /* K */
    {0x7F, 0x40, 0x40, 0x40, 0x40}, /* L */
    {0x7F, 0x02, 0x0C, 0x02, 0x7F}, /* M */
    {0x7F, 0x04, 0x08, 0x10, 0x7F}, /* N */
    {0x3E, 0x41, 0x41, 0x41, 0x3E}, /* O */
    {0x7F, 0x09, 0x09, 0x09, 0x06}, /* P */
    {0x3E, 0x41, 0x51, 0x21, 0x5E}, /* Q */
    {0x7F, 0x09, 0x19, 0x29, 0x46}, /* R */
    {0x46, 0x49, 0x49, 0x49, 0x31}, /* S */
    {0x01, 0x01, 0x7F, 0x01, 0x01}, /* T */
    {0x3F, 0x40, 0x40, 0x40, 0x3F}, /* U */
    {0x1F, 0x20, 0x40, 0x20, 0x1F}, /* V */
    {0x3F, 0x40, 0x38, 0x40, 0x3F}, /* W */
    {0x63, 0x14, 0x08, 0x14, 0x63}, /* X */
    {0x07, 0x08, 0x70, 0x08, 0x07}, /* Y */
    {0x61, 0x51, 0x49, 0x45, 0x43}, /* Z */
    {0x00, 0x7F, 0x41, 0x41, 0x00}, /* [ */
    {0x02, 0x04, 0x08, 0x10, 0x20}, /* \ */
    {0x00, 0x41, 0x41, 0x7F, 0x00}, /* ] */
    {0x04, 0x02, 0x01, 0x02, 0x04}, /* ^ */
    {0x40, 0x40, 0x40, 0x40, 0x40}, /* _ */
    {0x00, 0x01, 0x02, 0x04, 0x00}, /* ` */
    {0x20, 0x54, 0x54, 0x54, 0x78}, /* a */
    {0x7F, 0x48, 0x44, 0x44, 0x38}, /* b */
    {0x38, 0x44, 0x44, 0x44, 0x20}, /* c */
    {0x38, 0x44, 0x44, 0x48, 0x7F}, /* d */
    {0x38, 0x54, 0x54, 0x54, 0x18}, /* e */
    {0x08, 0x7E, 0x09, 0x01, 0x02}, /* f */
    {0x0C, 0x52, 0x52, 0x52, 0x3E}, /* g */
    {0x7F, 0x08, 0x04, 0x04, 0x78}, /* h */
    {0x00, 0x44, 0x7D, 0x40, 0x00}, /* i */
    {0x20, 0x40, 0x44, 0x3D, 0x00}, /* j */
    {0x7F, 0x10, 0x28, 0x44, 0x00}, /* k */
    {0x00, 0x41, 0x7F, 0x40, 0x00}, /* l */
    {0x7C, 0x04, 0x18, 0x04, 0x78}, /* m */
    {0x7C, 0x08, 0x04, 0x04, 0x78}, /* n */
    {0x38, 0x44, 0x44, 0x44, 0x38}, /* o */
    {0x7C, 0x14, 0x14, 0x14, 0x08}, /* p */
    {0x08, 0x14, 0x14, 0x18, 0x7C}, /* q */
    {0x7C, 0x08, 0x04, 0x04, 0x08}, /* r */
    {0x48, 0x54, 0x54, 0x54, 0x20}, /* s */
    {0x04, 0x3F, 0x44, 0x40, 0x20}, /* t */
    {0x3C, 0x40, 0x40, 0x20, 0x7C}, /* u */
    {0x1C, 0x20, 0x40, 0x20, 0x1C}, /* v */
    {0x3C, 0x40, 0x30, 0x40, 0x3C}, /* w */
    {0x44, 0x28, 0x10, 0x28, 0x44}, /* x */
    {0x0C, 0x50, 0x50, 0x50, 0x3C}, /* y */
    {0x44, 0x64, 0x54, 0x4C, 0x44}, /* z */
    {0x00, 0x08, 0x36, 0x41, 0x00}, /* { */
    {0x00, 0x00, 0x7F, 0x00, 0x00}, /* | */
    {0x00, 0x41, 0x36, 0x08, 0x00}, /* } */
    {0x08, 0x08, 0x2A, 0x1C, 0x08}  /* ~ */
};

static void delay_short(void)
{
    __asm__ volatile ("nop; nop; nop; nop;");
}

static void lcd_write_cmd(uint8_t cmd)
{
    PORTA_PODR &= ~LCD_PIN_CD; /* CD = 0 (Command) */
    PORTA_PODR &= ~LCD_PIN_CS; /* CS = 0 (Select) */
    PORTG_PODR = cmd;          /* Data on Bus */
    PORTA_PODR &= ~LCD_PIN_WR; /* WR = 0 */
    delay_short();
    PORTA_PODR |= LCD_PIN_WR;  /* WR = 1 */
    PORTA_PODR |= LCD_PIN_CS;  /* CS = 1 */
}

static void lcd_write_data(uint8_t data)
{
    PORTA_PODR |= LCD_PIN_CD;  /* CD = 1 (Data) */
    PORTA_PODR &= ~LCD_PIN_CS; /* CS = 0 (Select) */
    PORTG_PODR = data;         /* Data on Bus */
    PORTA_PODR &= ~LCD_PIN_WR; /* WR = 0 */
    delay_short();
    PORTA_PODR |= LCD_PIN_WR;  /* WR = 1 */
    PORTA_PODR |= LCD_PIN_CS;  /* CS = 1 */
}

void uc1608_init(void)
{
    /* Hardware reset pulse */
    PORTA_PODR &= ~LCD_PIN_RESET;
    for (volatile int i = 0; i < 1000; i++) __asm__ volatile ("nop");
    PORTA_PODR |= LCD_PIN_RESET;
    for (volatile int i = 0; i < 1000; i++) __asm__ volatile ("nop");

    /* UC1608 Initialization Sequence */
    lcd_write_cmd(0xE2); /* System Reset */
    lcd_write_cmd(0x24); /* Temperature Compensation -0.05%/C */
    lcd_write_cmd(0xEB); /* LCD Bias Ratio: 1/12 Bias */
    lcd_write_cmd(0x81); /* Set Electronic Volume (Contrast) */
    lcd_write_cmd(0x20); /* Value = 32 */
    lcd_write_cmd(0x89); /* RAM Address Control: Auto Column Wrap */
    lcd_write_cmd(0xC4); /* LCD Mapping: Mirror Y, Normal X */
    lcd_write_cmd(0xA6); /* Display Normal (not inverted) */
    lcd_write_cmd(0xAF); /* Display Enable: ON */

    uc1608_clear(LCD_COLOR_WHITE);
    uc1608_flush();
}

void uc1608_clear(uint8_t color)
{
    memset(fb, color ? 0xFF : 0x00, sizeof(fb));
    dirty_page_mask = 0xFFFF;
}

void uc1608_draw_pixel(int x, int y, uint8_t color)
{
    if (x < 0 || x >= UC1608_WIDTH || y < 0 || y >= UC1608_HEIGHT) {
        return;
    }
    int page = y >> 3; /* y / 8 */
    int bit  = y & 7;  /* y % 8 */
    int idx  = (page * UC1608_WIDTH) + x;

    uint8_t old_val = fb[idx];
    if (color == LCD_COLOR_BLACK) {
        fb[idx] |= (1U << bit);
    } else if (color == LCD_COLOR_WHITE) {
        fb[idx] &= ~(1U << bit);
    } else if (color == LCD_COLOR_INVERT) {
        fb[idx] ^= (1U << bit);
    }

    if (fb[idx] != old_val) {
        dirty_page_mask |= (1U << page);
    }
}

void uc1608_draw_hline(int x, int y, int w, uint8_t color)
{
    if (y < 0 || y >= UC1608_HEIGHT || w <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (x + w > UC1608_WIDTH) w = UC1608_WIDTH - x;
    if (w <= 0) return;

    int page = y >> 3;
    uint8_t mask = (uint8_t)(1U << (y & 7));
    uint8_t *p = &fb[page * UC1608_WIDTH + x];

    if (color == LCD_COLOR_BLACK) {
        for (int i = 0; i < w; i++) p[i] |= mask;
    } else if (color == LCD_COLOR_WHITE) {
        uint8_t not_mask = (uint8_t)~mask;
        for (int i = 0; i < w; i++) p[i] &= not_mask;
    } else if (color == LCD_COLOR_INVERT) {
        for (int i = 0; i < w; i++) p[i] ^= mask;
    }
    dirty_page_mask |= (1U << page);
}

void uc1608_draw_vline(int x, int y, int h, uint8_t color)
{
    if (x < 0 || x >= UC1608_WIDTH || h <= 0) return;
    if (y < 0) { h += y; y = 0; }
    if (y + h > UC1608_HEIGHT) h = UC1608_HEIGHT - y;
    if (h <= 0) return;

    int y_start = y;
    int y_end = y + h;
    int p0 = y_start >> 3;
    int p1 = (y_end - 1) >> 3;

    for (int p = p0; p <= p1; p++) {
        int lo = (p == p0) ? (y_start & 7) : 0;
        int hi = (p == p1) ? ((y_end - 1) & 7) : 7;
        uint8_t mask = (uint8_t)(((0xFFu << lo) & (0xFFu >> (7 - hi))));

        int idx = (p * UC1608_WIDTH) + x;
        uint8_t old_val = fb[idx];

        if (color == LCD_COLOR_BLACK) {
            fb[idx] |= mask;
        } else if (color == LCD_COLOR_WHITE) {
            fb[idx] &= ~mask;
        } else if (color == LCD_COLOR_INVERT) {
            fb[idx] ^= mask;
        }

        if (fb[idx] != old_val) {
            dirty_page_mask |= (1U << p);
        }
    }
}

void uc1608_draw_line(int x0, int y0, int x1, int y1, uint8_t color)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;

    while (1) {
        uc1608_draw_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void uc1608_draw_rect(int x, int y, int w, int h, uint8_t color)
{
    if (w <= 0 || h <= 0) return;
    uc1608_draw_hline(x, y, w, color);
    if (h > 1) {
        uc1608_draw_hline(x, y + h - 1, w, color);
    }
    if (h > 2) {
        uc1608_draw_vline(x, y + 1, h - 2, color);
        if (w > 1) {
            uc1608_draw_vline(x + w - 1, y + 1, h - 2, color);
        }
    }
}

void uc1608_fill_rect(int x, int y, int w, int h, uint8_t color)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x >= UC1608_WIDTH || y >= UC1608_HEIGHT || w <= 0 || h <= 0) return;
    if (x + w > UC1608_WIDTH) w = UC1608_WIDTH - x;
    if (y + h > UC1608_HEIGHT) h = UC1608_HEIGHT - y;

    for (int row = 0; row < h; row++) {
        uc1608_draw_hline(x, y + row, w, color);
    }
}

void uc1608_draw_char(int x, int y, char c, uint8_t color, uint8_t bg)
{
    if (c < 32 || c > 126) c = '?';
    int font_idx = c - 32;

    for (int col = 0; col < 5; col++) {
        uint8_t line = font5x7[font_idx][col];
        for (int row = 0; row < 7; row++) {
            if (line & (1 << row)) {
                uc1608_draw_pixel(x + col, y + row, color);
            } else if (bg != LCD_COLOR_INVERT) {
                uc1608_draw_pixel(x + col, y + row, bg);
            }
        }
    }
    /* 1-pixel inter-character spacing */
    if (bg != LCD_COLOR_INVERT) {
        for (int row = 0; row < 7; row++) {
            uc1608_draw_pixel(x + 5, y + row, bg);
        }
    }
}

void uc1608_draw_string(int x, int y, const char *str, uint8_t color, uint8_t bg)
{
    int cursor_x = x;
    while (*str) {
        if (*str == '\n') {
            cursor_x = x;
            y += 9;
        } else {
            uc1608_draw_char(cursor_x, y, *str, color, bg);
            cursor_x += 6;
        }
        str++;
    }
}

void uc1608_flush(void)
{
    if (dirty_page_mask == 0) {
        return;
    }

    for (int page = 0; page < UC1608_PAGES; page++) {
        if ((dirty_page_mask & (1U << page)) == 0) {
            continue;
        }

        /* Set Page Address (0xB0 | page) */
        lcd_write_cmd(0xB0 | page);
        /* Set Column Address LSB & MSB (0x00) */
        lcd_write_cmd(0x00);
        lcd_write_cmd(0x10);

        uint8_t *page_data = &fb[page * UC1608_WIDTH];
        for (int col = 0; col < UC1608_WIDTH; col++) {
            lcd_write_data(page_data[col]);
        }
    }

    dirty_page_mask = 0;
}
