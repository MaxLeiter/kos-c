#ifndef _KNIGHTOS_CORELIB_H
#define _KNIGHTOS_CORELIB_H

#include <kos/compat.h>
#include <knightos/display.h>
#include <errno.h>
#include <stdbool.h>

/*
 * KnightOS corelib bindings — thin C wrappers around the library entries
 * dispatched through `rst 0x10 / .db _CORELIB_ID / call <offset>`.
 *
 * Verbatim transcription of corelib.h from github.com/KnightOS/corelib;
 * only additions are the KOS_NAKED annotations on the two functions that
 * had `__naked` in the original.
 *
 * Implementations live in bindings.c, linked into the user binary at
 * link time — we do not provide them here.
 */

#define _CORELIB_ID 0x02

#define CHARSET_UPPER    0
#define CHARSET_LOWER    1
#define CHARSET_SYMBOL   2
#define CHARSET_EXTENDED 3
#define CHARSET_HEX      4

#define WIN_DEFAULTS        0
#define WIN_SKIP_LAUNCHER   1
#define WIN_SKIP_THREADLIST 2
#define WIN_SHOW_MENU       4

#define _CORELIB_APPGETKEY             6
#define _CORELIB_APPWAITKEY            9
#define _CORELIB_DRAWWINDOW           12
#define _CORELIB_GETCHARACTERINPUT    15
#define _CORELIB_DRAWCHARSETINDICATOR 18
#define _CORELIB_SETCHARSET           21
#define _CORELIB_GETCHARSET           24
#define _CORELIB_LAUNCHCASTLE         27
#define _CORELIB_LAUNCHTHREADLIST     30
#define _CORELIB_SHOWMESSAGE          33
#define _CORELIB_SHOWERROR            36
#define _CORELIB_SHOWERRORANDQUIT     39
#define _CORELIB_OPEN                 42
#define _CORELIB_DRAWSCROLLBAR        45
#define _CORELIB_PROMPTSTRING         48
#define _CORELIB_SHOWMENU             51
#define _CORELIB_WORDWRAP             54
#define _CORELIB_DRAWTABS             57

unsigned char app_get_key (unsigned char *lost_focus) KOS_NAKED;
unsigned char app_wait_key(unsigned char *lost_focus) KOS_NAKED;
void          draw_window(SCREEN *screen, const char *title,
                          unsigned char flags);
char          get_character_input(unsigned char *raw_key) KOS_NAKED;
void          draw_charset_indicator(void);
void          set_charset(unsigned char charset);
unsigned char get_charset(void);
void          launch_castle(void);
void          launch_threadlist(void);
unsigned char show_message(SCREEN *screen, const char *message,
                           const char *message_list, unsigned char icon);
void          show_error         (SCREEN *screen, int errnum);
void          show_error_and_quit(SCREEN *screen, int errnum);
bool          open_file(const char *path);
void          draw_scrollbar(SCREEN *screen,
                             unsigned char length, unsigned char scroll);
bool          prompt_string(SCREEN *screen, unsigned short buffer_length,
                            const char *title, char *buffer);
char          show_menu(SCREEN *screen, const char *menu,
                        unsigned char width);
void          draw_string_word_wrap(SCREEN *screen, const char *text,
                                    unsigned char x, unsigned char y,
                                    unsigned char x_max, unsigned char y_max);
void          draw_tabs(SCREEN *screen, const char *tabs, const char *tab);

#endif /* _KNIGHTOS_CORELIB_H */
