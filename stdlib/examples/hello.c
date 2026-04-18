/* Parses the kcc template sample against the Clang shim headers. */
#include <knightos/display.h>
#include <knightos/system.h>

void main(void) {
    SCREEN *screen;
    get_lcd_lock();
    screen = screen_allocate();
    screen_clear(screen);
    draw_string(screen, 0, 0, "Hello world!");
    screen_draw(screen);
    while (1) { }
}
