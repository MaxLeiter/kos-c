/* Sanity check: the umbrella header must parse stand-alone. */
#include <kos.h>

void main(void) {
    SCREEN *s = screen_allocate();
    draw_string(s, 0, 0, "ok");
    screen_draw(s);
    for (;;) { }
}
