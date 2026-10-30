#ifndef UC1608_H
#define UC1608_H

#include <stdint.h>

#define UC1608_WIDTH        240
#define UC1608_HEIGHT       128
#define UC1608_PAGES        (UC1608_HEIGHT / 8) /* 16 pages */
#define UC1608_BUFFER_SIZE  (UC1608_WIDTH * UC1608_PAGES) /* 3840 bytes */

/* Colors */
#define LCD_COLOR_WHITE     0 /* Pixel OFF */
#define LCD_COLOR_BLACK     1 /* Pixel ON */
#define LCD_COLOR_INVERT    2 /* Invert pixel */

/* Core Functions */
void uc1608_init(void);
void uc1608_clear(uint8_t color);
void uc1608_flush(void);
void uc1608_mark_dirty(int page);
void uc1608_mark_all_dirty(void);

/* Graphics Primitives */
void uc1608_draw_pixel(int x, int y, uint8_t color);
void uc1608_draw_hline(int x, int y, int w, uint8_t color);
void uc1608_draw_vline(int x, int y, int h, uint8_t color);
void uc1608_draw_line(int x0, int y0, int x1, int y1, uint8_t color);
void uc1608_draw_rect(int x, int y, int w, int h, uint8_t color);
void uc1608_fill_rect(int x, int y, int w, int h, uint8_t color);
void uc1608_draw_char(int x, int y, char c, uint8_t color, uint8_t bg);
void uc1608_draw_string(int x, int y, const char *str, uint8_t color, uint8_t bg);

#endif /* UC1608_H */
