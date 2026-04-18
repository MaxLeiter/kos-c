#ifndef _KNIGHTOS_DISPLAY_H
#define _KNIGHTOS_DISPLAY_H

#include <kos/compat.h>
#include <stddef.h>
#include <stdbool.h>

/*
 * KnightOS display / graphics API.
 *
 * The SCREEN opaque handle wraps a kernel-allocated screen buffer. On the
 * monochrome calculators it's a 768-byte 1bpp framebuffer (96x64);
 * on color models the kernel manages the 320x240 panel and the SCREEN
 * struct represents a drawable canvas.
 *
 * All drawing routines are thin wrappers around kernel syscalls (see
 * src/00/jumptable.config entries under "Graphics" and "Color Graphics")
 * and corelib entries. Names match the KCC-era headers used by the
 * samples in sdk/templates/c/.
 *
 * None of these are implemented here — the stubs live in the userspace
 * library binary linked by kos-cc. This header only provides a surface
 * Clang can parse.
 */

typedef struct SCREEN SCREEN;   /* opaque */

/* Bitmap / sprite primitive. Layout matches the kernel's sprite format:
 * width x height at 1 bit per pixel, row-major, padded to full bytes
 * per row. */
typedef struct {
    unsigned char  width;
    unsigned char  height;
    unsigned char *data;
} SPRITE;

/* ------------------------------------------------------------------ */
/* Screen buffer lifecycle                                            */
/* ------------------------------------------------------------------ */

SCREEN *screen_allocate(void);
void    screen_free(SCREEN *screen);

/* Blits the software buffer to the LCD. */
void    screen_draw(SCREEN *screen);

/* Fills the buffer with zero (all pixels off). */
void    screen_clear(SCREEN *screen);

/* ------------------------------------------------------------------ */
/* LCD locking                                                        */
/* ------------------------------------------------------------------ */

/* Acquire exclusive write access to the LCD. Blocks until granted. */
void    get_lcd_lock(void);
void    release_lcd_lock(void);
bool    has_lcd_lock(void);

/* ------------------------------------------------------------------ */
/* Drawing primitives                                                 */
/* ------------------------------------------------------------------ */

/* Text. x/y are in pixels; the kernel font is variable-width. */
void draw_string(SCREEN *screen, unsigned char x, unsigned char y,
                 const char *text);
void draw_string_clip(SCREEN *screen, unsigned char x, unsigned char y,
                      unsigned char x_max, const char *text);

/* Lines and rectangles. */
void draw_line(SCREEN *screen,
               unsigned char x0, unsigned char y0,
               unsigned char x1, unsigned char y1);
void draw_rect(SCREEN *screen,
               unsigned char x, unsigned char y,
               unsigned char w, unsigned char h);
void fill_rect(SCREEN *screen,
               unsigned char x, unsigned char y,
               unsigned char w, unsigned char h);
void invert_rect(SCREEN *screen,
                 unsigned char x, unsigned char y,
                 unsigned char w, unsigned char h);

/* Sprites. The three variants correspond to the kernel's putSpriteOR /
 * putSpriteAND / putSpriteXOR syscalls. */
void draw_sprite_or (SCREEN *screen, unsigned char x, unsigned char y,
                     const SPRITE *sprite);
void draw_sprite_and(SCREEN *screen, unsigned char x, unsigned char y,
                     const SPRITE *sprite);
void draw_sprite_xor(SCREEN *screen, unsigned char x, unsigned char y,
                     const SPRITE *sprite);

/* Single pixel. */
void set_pixel  (SCREEN *screen, unsigned char x, unsigned char y);
void clear_pixel(SCREEN *screen, unsigned char x, unsigned char y);
void invert_pixel(SCREEN *screen, unsigned char x, unsigned char y);

#endif /* _KNIGHTOS_DISPLAY_H */
