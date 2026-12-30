/* Game Or Die Options: what its own files share.  Not for ports. */
#ifndef GDO_INTERNAL_H
#define GDO_INTERNAL_H

#include "gdo.h"

const gdo_host *gdo_host_now(void);
void gdo_log(const char *fmt, ...);
void gdo_settings_reset(void);

/* the menu's state, for drawing */
typedef struct gdo_view {
	int open, page, focus, sel, capture, large, hint_frames, hint, note_frames;
	int narrow;	/* the last picture was the narrow layout ("< Display >"): Left/Right turn its pages */
	const gdo_entry *confirm;
	const char *sub;	/* the page a row opened inside this one (Controls > Keyboard), NULL none */
	int sub_sel;		/* and that row */
	char note[160];
} gdo_view;

const gdo_view *gdo_view_now(void);
void gdo_view_narrow(int narrow);		/* gdo_draw: the layout it drew */
int gdo_page_count(void);			/* pages with something on them */
const char *gdo_page_name(int page);		/* by that count */
int gdo_page_opens(int page);			/* choosing it in the list does its first row at once (Game Tome) */
const char *gdo_sub_of(const gdo_entry *e);	/* the page this row opens, NULL none */
int gdo_entry_count(void);
const gdo_entry *gdo_entry_at(int i);
int gdo_on_page(const gdo_entry *e, int page);
int gdo_nth_selectable(int page, int n);	/* the index in the table, -1 none */
int gdo_selectable_count(int page);
int gdo_value(const gdo_entry *e);
const char *gdo_value_text(const gdo_entry *e, char *buf, int size);
const char *gdo_words(const char *t, char *buf, int size);	/* the help line in this machine's buttons */
const char *gdo_menu_button(void);
/* between the menu and the standard rows */
int gdo_started(void);
int gdo_has(const char *key);			/* settings.ini has a line for it */
int gdo_choice_count(const gdo_entry *e);
void gdo_set_value(const gdo_entry *e, int v);
void gdo_rows_changed(void);			/* rows came or went: the selection stays on one that is there */
void gdo_standard_reset(void);
int gdo_standard_allowed(const gdo_entry *e, int choice);
int gdo_standard_fix(const gdo_entry *e, int v);
int gdo_standard_hidden(const gdo_entry *e);
const char *gdo_standard_unit(const gdo_entry *e);
int gdo_standard_asks(const gdo_entry *e);
int gdo_standard_rank(const gdo_entry *e);
void gdo_standard_report(void);
/* the Testing page: its rows' values are in memory only */
void gdo_testing_reset(void);
int gdo_testing_row(const gdo_entry *e);
int gdo_testing_refused(const gdo_entry *e);
int gdo_testing_hidden(const gdo_entry *e);
int gdo_testing_value(const gdo_entry *e);
int gdo_testing_keep(const gdo_entry *e, int v);
void gdo_testing_online(int on);
void gdo_hint_tick(void);
/* places the last gdo_draw put on the screen that the mouse can hit */
enum { GDO_HIT_PAGE = 1, GDO_HIT_ROW = 2, GDO_HIT_PREV_PAGE = 3, GDO_HIT_NEXT_PAGE = 4, GDO_HIT_CLOSE = 5, GDO_HIT_UP = 6 };
typedef struct gdo_hit { int x, y, w, h, kind, a, value_x; } gdo_hit;
const gdo_hit *gdo_hit_at(int x, int y);
void gdo_note_tick(void);

#endif
