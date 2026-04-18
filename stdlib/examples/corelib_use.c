/* Exercises the corelib + errno surface. */
#include <knightos/corelib.h>
#include <errno.h>

void main(void) {
    SCREEN *s = screen_allocate();
    draw_window(s, "Test", WIN_DEFAULTS);
    unsigned char lost = 0;
    unsigned char key = app_wait_key(&lost);
    if (key == 0 && lost) {
        show_error(s, errFileNotFound);
    }
}
