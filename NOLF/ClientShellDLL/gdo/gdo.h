/* Game Or Die Options: the settings menu for every port whose game has no Options menu of its own that can hold them
 * (console games rebuilt as PC ports).  It sits beside VR Options: in a VR build its pages show in the headset and VR is one
 * page of it.  A PC game with a real Options menu gets these rows inside its own menu instead, never a second menu.
 *
 * What every port gets the same:
 *   - the house's short list of pages (16 Dec 2026): VR, Game Tome, Graphics, Controls, Sound, Game, Saves,
 *     (the port's own pages), Quit.  A page with nothing on it is not shown.  Rows may also be given the pages Display
 *     and Photo (shown on Graphics and Game), and VR hands, VR screen, Keyboard, Gamepad, VR controls, Mods and About: each
 *     of those is opened by a row on VR, Controls or Game, and Back returns to that row.
 *   - one table of options: an option is one gdo_entry, read from settings.ini at start (its callback applies it),
 *     changed in the menu live and saved at once.
 *   - settings.ini in the player's folder (Documents\Game Or Die\<Game>\ on Windows), lines it does not know kept
 *     where they are; defaults.ini beside the program gives a test build's or a pack's starting values.
 *   - the house look (the player's pick, 15 Dec 2026): the arcade frame, white on black with the logo's teal shadow, the
 *     skull and the title in the logo's colors, everything else in plain easy letters, a help line, and the buttons of the machine it runs on (PC, Android, headset).
 *   - the house rows the port turns on with a callback each: Full screen, VSync, Master / Music / Effects, About,
 *     Quit to desktop, and Display > Menu text size.
 *   - rebinding keys, pad and VR buttons: choose, then press; a key taken from another action gives it this one's old.
 *   - the game never sees the press that opened or closed the menu (gdo_filter).
 *
 * What the port keeps: pausing the game while the menu is open, reading its own keyboard and pads, and putting the
 * menu's rectangles and letters on the screen (gdo_draw gives a list; gdo_paint puts it into a pixel picture with the
 * house lettering: use it, a port drawing the list itself gets neither the lettering nor the title).
 *
 * No allocation, no platform calls but stdio.  bench/gdo_test.c proves it. */
#ifndef GDO_H
#define GDO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GDO_VERSION "1.0"

/* --- the options --------------------------------------------------------------------------------------------- */
enum {
	GDO_TOGGLE,	/* Off / On */
	GDO_CHOICE,	/* one of opts, "First|Second|Third"; the value is its index */
	GDO_SLIDER,	/* a number: opts "MIN MAX STEP", and its unit after them if it has one ("25 100 5 %") */
	GDO_KEY,	/* keyboard keys (Windows virtual-key codes, up to four, a byte each): choose, then press */
	GDO_PAD,	/* gamepad inputs (the port's numbering 1-255, up to four, a byte each): the same */
	GDO_VR,		/* VR controllers' inputs (the port's numbering 1-255, up to four): the same */
	GDO_ACTION,	/* choosing it calls changed(0); with opts it asks first: opts is the help line, choosing it again does it */
	GDO_INFO	/* a line to read: the label, then text() (or opts) */
};

typedef struct gdo_entry {
	const char *page;		/* one of the house pages above, or the port's own (it goes before About) */
	int kind;			/* GDO_* */
	const char *label;
	const char *key;		/* in settings.ini, "display.fullscreen"; NULL for actions and info lines */
	int def;			/* the default */
	const char *opts;		/* choices, a slider's range, an action's "are you sure" line, or an info line's text */
	const char *help;		/* one line at the bottom while it is selected */
	void (*changed)(int value);	/* the value changed (and once at start, so every option applies from boot); actions: chosen */
	const char *(*text)(void);	/* info lines: the text, made when drawn; an action: a word at its right ("Open"), NULL none */
} gdo_entry;

/* --- the port ------------------------------------------------------------------------------------------------ */
enum { GDO_PLAT_PC = 0, GDO_PLAT_ANDROID = 1, GDO_PLAT_VR = 2 };

typedef struct gdo_host {
	const char *game;		/* the game's name: settings.ini's first line names it */
	const char *user_dir;		/* settings.ini's folder, ending in a slash; NULL: a desk run, nothing written */
	const char *exe_dir;		/* defaults.ini's folder, ending in a slash; NULL none */
	int platform;			/* GDO_PLAT_*: which buttons the help lines name */
	const char *menu_button;	/* the open/close button in words ("F1 / Back"); NULL: the platform's usual */
	void (*log)(const char *line);	/* NULL: quiet */
	/* names of the port's gamepad and VR inputs for the binding rows; NULL: "Button 12" */
	const char *(*pad_name)(int code);
	const char *(*vr_name)(int code);
	/* a gamepad input's family (bits: which kinds of pad it belongs to) and the families of the pads plugged in now, so
	 * a binding row shows the names of the pad in use and keeps the others; NULL: one family */
	int (*pad_family)(int code);
	int (*pad_shown)(void);
	/* a row this machine has no use for (an About > Controls row only in a headset, say): return 0 to hide it; asked
	 * each time the menu is drawn or moved, so it follows gdo_set_platform.  NULL: every row shows */
	int (*shown)(const gdo_entry *e);
	/* the port's own help-line pairs, checked after the house's: { pc, android, vr, pc, android, vr, ..., NULL } */
	const char *const *words;
	/* the settings folder as the About page shows it (Android: as a PC sees the headset over USB); NULL: as given */
	const char *(*shown_path)(const char *path);
	int no_fullscreen_keys;		/* 1: the port has no Alt+Enter or F11, so Full screen's help does not name them */
} gdo_host;

/* Once, before anything else.  The host is copied. */
void gdo_init(const gdo_host *host);
/* The machine changed while the game runs (a PC version that finds a headset after start): the help words, the
 * button line and the hidden rows follow at once; nothing else is reset.  menu_button: the open/close button's new
 * words, NULL for the platform's usual. */
void gdo_set_platform(int platform, const char *menu_button);
/* What A and B are called on the controllers in use, in the button line and the help words of a headset: a left-handed
 * player's are X and Y on Touch.  Kept, not copied; NULL: "A" and "B". */
void gdo_set_buttons(const char *ok, const char *back);
const char *gdo_ok_button(void);
const char *gdo_back_button(void);
/* The house's list is already short (above); these are for a port's own pages.  After gdo_init, before the gdo_add of the
 * rows they move.  The rows keep their own page for everything else (a binding's clash is looked for among its own
 * page's rows).
 *   join: the page's rows are shown on another page.
 *   under: the page is opened by a row of its name on another page ("Wheel" under "Controls"); help is that row's line. */
void gdo_page_join(const char *page, const char *into);
void gdo_page_under(const char *page, const char *into, const char *help);
/*   after: the page's place in the list, right after that one (Doom VR: "Hands and Weapons" after "VR").  Without it a port's
 *   own page goes after the house's, before About. */
void gdo_page_after(const char *page, const char *after);
/* An option, kept where the port uses it; the entry must outlive the menu (static).  Before gdo_start. */
void gdo_add(const gdo_entry *e);
void gdo_add_list(const gdo_entry *e, int n);
/* Every option is read and applied through its callback.  After every gdo_add. */
void gdo_start(void);

/* The house rows: each one the port can do, turned on by giving its callback (NULL leaves the row out). */
void gdo_house_display(void (*fullscreen)(int on), void (*vsync)(int on));
void gdo_house_sound(void (*master)(int level), void (*music)(int level), void (*effects)(int level));	/* 0-100 */
/* About: version, a line about the port, and where settings and saves are; Quit: the game's save goes out first in
 * quit(); the port then closes. */
void gdo_house_about(const char *version, const char *about);
void gdo_house_quit(void (*quit)(int unused));
/* A game that does not save as it quits says so in its own words: help is the row's line, sure the one that asks before it
 * closes (keep "A / Enter again: quit. Up/Down or B: stay." at its end).  NULL: the house's.  Before gdo_start; kept, not
 * copied. */
void gdo_house_quit_words(const char *help, const char *sure);
/* Game Tome, the game's manual as a book: its own place in the list, saying what it is and the hands' gesture that opens
 * it.  Choosing it calls open, which shows the book and closes the menu.  flat: 1 when the port can show the book on a
 * monitor too; 0: the page is there only in the headset. */
void gdo_house_tome(void (*open)(int unused), int flat);

/* How the player wears their guns, in a game with guns on the body (30 Dec 2026): Off, Hip (a belt: the pistol at
 * the gun-side hip, magazines at the other), or Shoulder rig (as a detective's: the pistol lies under the other arm,
 * magazines under the gun arm); a long gun is over the shoulder in both.  On the VR page, the same row in every game, there
 * only in the headset.  changed gets GDO_HOLSTERS_*.  With the Features layer: hol_on = not off, hol_layout = shoulder rig. */
enum { GDO_HOLSTERS_OFF = 0, GDO_HOLSTERS_HIP = 1, GDO_HOLSTERS_RIG = 2 };
#define GDO_HOLSTERS_KEY	"vr.holsters"	/* its line in settings.ini */
void gdo_house_holsters(void (*changed)(int how));	/* before gdo_start */

/* The private Testing page for test builds (23 Dec 2026).  There only when the Workbench started the game
 * (gdo_testing.h); in a player's run nothing is added and no callback is ever called, so every build carries it and the files
 * he tests are the files players get.  Everything is off at every start and never written to settings.ini; each use is in
 * the log.  Gone while online (gdo_set_online).
 * Give what the game can do, NULL for the rest:
 *   god, ammo: 1 on, 0 off.  weapons: every weapon, loaded.  skip: this level ends as won, the game's own way.
 *   levels: "Dam|Facility|Runway" with go(0 for the first): starts it the way the game's own level select does.
 * Rows of the port's own: gdo_add with the page "Testing" (after this call), kept in memory like these; a key is needed
 * for a row with a value ("testing.time"). */
typedef struct gdo_testing_calls {
	void (*god)(int on);
	void (*ammo)(int on);
	void (*weapons)(int unused);
	void (*skip)(int unused);
	const char *levels;
	void (*go)(int level);
} gdo_testing_calls;
void gdo_house_testing(const gdo_testing_calls *calls);	/* after gdo_init, before gdo_start */
int gdo_testing(void);		/* 1: a testing run, and not online now */

/* The game's buttons as they are set now, for a page that lists them (the flat-screen Game Tome's): the nth action with its
 * keys and its gamepad buttons, "Z, Space" (empty: it has no such row; "None": nothing is set).  Rows of one name on
 * Keyboard and Gamepad are one action.  0 past the last. */
int gdo_controls(int n, const char **action, char *keys, int keys_size, char *pad, int pad_size);

/* --- the standard rows ---------------------------------------------------------------------------------------- */
/* The rows every rebuilt console port offers where its game allows them.  Name, page, order, choices, starting value,
 * help line and settings.ini key are the house's, the same in every game; the port connects what each one does.
 * A choice's value is its place in the list below whatever choices the port leaves out, so the numbers mean the same in
 * every port. */
enum {
	/* Display */
	GDO_STD_VRR,			/* 0 / 1 */
	GDO_STD_SHOW_FPS,		/* 0 / 1 */
	GDO_STD_BACKGROUND,		/* 0 / 1 */
	/* Graphics */
	GDO_STD_FRAME_RATE,		/* 0 original, 1 monitor, 2 limit */
	GDO_STD_FRAME_LIMIT,		/* 30-360, shown with Limit */
	GDO_STD_SHAPE,			/* 0 original 4:3, 1 stretch, 2 expand */
	GDO_STD_HUD,			/* 0 edges, 1 16:9, 2 4:3; shown with Expand */
	GDO_STD_RESOLUTION,		/* 0 window, 1-4 times the original; 5: 8 times, only with gdo_standard_choices */
	GDO_STD_AA,			/* 0 off, 1 2x, 2 4x (the start), 3 8x; 4: 16x, only with gdo_standard_choices */
	GDO_STD_FILTER,			/* 0 original, 1 bilinear, 2 sharp */
	GDO_STD_FOV,			/* percent of the game's own */
	GDO_STD_DRAW_DISTANCE,		/* 0 original, 1 far */
	GDO_STD_FOG,			/* 0 original, 1 less, 2 off */
	GDO_STD_WOBBLE,			/* 0 / 1, the console's look: the next four too */
	GDO_STD_PIXELS,
	GDO_STD_WARP,
	GDO_STD_DITHER,
	/* Controls, Keyboard */
	GDO_STD_CONTROL_STYLE,		/* 0 original, 1 modern */
	GDO_STD_CAMERA_SPEED,		/* percent; shown with Modern, the next two too */
	GDO_STD_CAMERA_INVERT_Y,
	GDO_STD_CAMERA_INVERT_X,
	GDO_STD_DEADZONE,		/* percent */
	GDO_STD_RUMBLE,			/* 0 off, 1 light, 2 normal, 3 strong */
	GDO_STD_LESS_LAG,		/* 0 / 1 */
	GDO_STD_KEY_FAST_FORWARD,	/* keys, as GDO_KEY */
	GDO_STD_KEY_REWIND,
	GDO_STD_KEY_SAVE_STATE,
	GDO_STD_KEY_LOAD_STATE,
	/* Game */
	GDO_STD_GAME_SPEED,		/* percent, 25-100 */
	GDO_STD_SKIP_INTROS,		/* 0 / 1 */
	GDO_STD_EVERYTHING_ORIGINAL,	/* sets every row here to the game's own way; changed() then does the port's own rows (or NULL) */
	/* Saves */
	GDO_STD_STATE_SLOT,		/* 0-3 */
	GDO_STD_SLOT_INFO,		/* gdo_standard_text: when it was saved, or exactly "Empty" */
	GDO_STD_SAVE_STATE,		/* action */
	GDO_STD_LOAD_STATE,		/* action */
	GDO_STD_REWIND,			/* 0 off, 1-4: 10, 20, 30, 60 seconds */
	GDO_STD_AUTOSAVE,		/* 0 / 1 */
	GDO_STD_BACKUP_INFO,		/* gdo_standard_text */
	GDO_STD_BACKUP_NOW,		/* action: every save copied to a new dated folder, never over an older backup.  One that
					 * could not copy them all says so and is never "the newest backup" (remove it, or
					 * give its folder a name Restore passes over) */
	GDO_STD_RESTORE,		/* action: FIRST today's saves to a folder of their own (that is what the menu
					 * promises the player), then the newest backup back.  That safety copy is never
					 * "the newest backup", or a second Restore undoes the first; and if today's saves
					 * cannot all be copied, stop with nothing overwritten */
	/* Photo */
	GDO_STD_PHOTO_MODE,		/* action */
	/* Mods (a row for each pack is the port's own) */
	GDO_STD_TEXTURE_PACKS,		/* 0 / 1 */
	GDO_STD_SOUND_PACKS,		/* 0 / 1 */
	GDO_STD_DUMP_TEXTURES,		/* action */
	GDO_STD_DUMP_SOUNDS,		/* action */
	GDO_STD_COUNT
};
/* Connects a row.  Before gdo_start, in any order: the menu keeps the house's order. */
void gdo_standard(int row, void (*changed)(int value));
/* An information row's text (GDO_STD_SLOT_INFO, GDO_STD_BACKUP_INFO); connects it too. */
void gdo_standard_text(int row, const char *(*text)(void));
/* Only these choices, a bit each (1 << value): what this game does, or what the graphics card offers.  Any time. */
void gdo_standard_choices(int row, unsigned choices);
/* A slider's ends where the game's own are tighter than the house's (Frame limit in a game that never draws more than
 * 60).  Ends outside the house's are brought in to them.  Any time. */
void gdo_standard_range(int row, int lo, int hi);
/* A standard row's help line in this game's words, where the house's is not true of it (Monitor in a game that stops at
 * 60).  Before gdo_start; the text is kept, not copied.  The row's name, choices and place stay the house's. */
void gdo_standard_help(int row, const char *help);
/* A row this game leaves out, and why: the log lists every one, and any with no reason stands out. */
void gdo_standard_skip(int row, const char *why);
/* An update that moves the port's own row onto a standard one: the player's old value comes along, once.  map[old] is
 * the new value (-1: leave the starting value); NULL: the same number.  After gdo_init, before gdo_start. */
void gdo_standard_carry(int row, const char *old_key, const int *map, int n);
/* The value in force now: a limited machine's or an online game's, not only what settings.ini says. */
int gdo_standard_value(int row);
/* Online: save states, rewind, game speed, photo mode and less input lag are off and hidden until it ends.  Each one
 * that was on gets its callback. */
void gdo_set_online(int on);

/* --- the settings file ------------------------------------------------------------------------------------- */
int gdo_get_int(const char *key, int def);		/* def is written to the file the first time, so it lists every option */
const char *gdo_get_str(const char *key, const char *def);
void gdo_set_int(const char *key, int value);		/* written at once when it differs */
void gdo_set_str(const char *key, const char *value);
int gdo_item(int i, const char **key, const char **value);	/* the i-th line with a key, 0 past the last (crash reports) */
void gdo_save(void);
const char *gdo_settings_path(void);			/* NULL in a desk run */

/* --- each frame ---------------------------------------------------------------------------------------------- */
/* The menu's buttons, held now, from every controller and the keyboard together. */
enum {
	GDO_UP = 1, GDO_DOWN = 2, GDO_LEFT = 4, GDO_RIGHT = 8,
	GDO_OK = 16,		/* A, Enter */
	GDO_BACK = 32,		/* B, Backspace: back a level; on the page list it closes */
	GDO_MENU = 64,		/* the open/close button: F1, the pad's Back, a headset's held Menu */
	GDO_CLOSE = 128		/* Esc: closes from anywhere, and cancels a key being bound */
};
/* Every frame, open or not.  Returns 1 while the menu is open: the port pauses the game and draws the menu. */
int gdo_frame(unsigned held);
int gdo_is_open(void);
/* The name of the page showing ("Controls", or "Keyboard" opened from it), "" with the menu closed: for a port that paints a picture on one page.  It
 * has the wide layout when gdo_page_area says so. */
const char *gdo_open_page(void);
void gdo_open(void);
/* The same, on the page of that name ("Controls", "Sound"): for a port that opens it from a thing in its own menu. A name
 * that is not among the pages opens it where it was. */
void gdo_open_on(const char *page);
void gdo_close(void);
/* Frames since it opened, -1 closed (desk scripts drive it by this). */
int gdo_frames(void);
/* A fresh press the port saw this frame, for a row being bound (0 none). */
void gdo_pressed_key(int vk);
void gdo_pressed_pad(int code);
void gdo_pressed_vr(int code);
/* The mouse, every frame while the menu is open, in the same pixels gdo_draw was given (0,0 top left): pointing at a
 * row selects it; a left click changes a choice (its "<" side goes back), opens a page, runs an action or starts a
 * binding; a right click is Back; wheel > 0 up, < 0 down.  buttons: bit 0 left, bit 1 right, held now.  Off the
 * screen (x < 0): the mouse is not used.  A port with no mouse never calls it. */
enum { GDO_MOUSE_LEFT = 1, GDO_MOUSE_RIGHT = 2 };
void gdo_mouse(int x, int y, unsigned buttons, int wheel);
/* The game's buttons for one controller (0-3), in the port's own bits: 0 while the menu is open; after it closes, the
 * buttons held then are kept from the game until let go. */
uint32_t gdo_filter(int pad, uint32_t buttons);
/* A short note for three seconds ("Saved to slot 2"): at the top over the game, in place of the help line while the menu is
 * open.  Say there when something could not be done, too. */
void gdo_note(const char *text);

/* --- drawing ------------------------------------------------------------------------------------------------- */
#define GDO_CELL_W	6	/* the font's cell at scale 1: 5 pixels and a gap */
#define GDO_CELL_H	11
#define GDO_OPS		512
#define GDO_TEXT	8192

typedef struct gdo_op {
	int x, y, w, h;		/* a rectangle (text: w = h = 0) */
	uint32_t rgba;		/* 0xRRGGBBAA */
	int scale;		/* text: whole pixels per font pixel */
	int text, len;		/* text: where in gdo_ops.text; -1 a rectangle */
	int style;		/* GDO_OP_*; 0: a plain rectangle, or text in the pixel font at scale */
	int size;		/* GDO_OP_FACE, GDO_OP_BOLD: the letters' height in pixels (y: the line's top) */
} gdo_op;
enum { GDO_OP_FACE = 1, GDO_OP_BOLD, GDO_OP_TITLE, GDO_OP_SKULL, GDO_OP_LEFT, GDO_OP_RIGHT };

typedef struct gdo_ops {
	int count, used;
	gdo_op op[GDO_OPS];
	char text[GDO_TEXT];
} gdo_ops;

/* What goes over the game now, for a screen sw x sh pixels: the menu, the first start's hint, or a note.  Draw the
 * ops in order.  Returns how many (0: nothing over the game). */
int gdo_draw(int sw, int sh, gdo_ops *out);
/* The hint or the note again at a second size in the same frame (the headset's picture beside the window's), with no time
 * counted for it: gdo_draw counts a frame each time.  Nothing while the menu is open. */
int gdo_draw_notes(int sw, int sh, gdo_ops *out);
/* Where the page's rows go, in the last gdo_draw's pixels, for a port that paints a picture there (the controls
 * picture).  0: no wide menu was drawn. */
int gdo_page_area(int *x, int *y, int *w, int *h);
/* and the y just under the last row in it, for a picture that goes below the page's rows; 0 with no wide menu */
int gdo_page_rows_end(void);

/* The ops into a 32-bit picture (pitch in pixels), blended, with the house font.  order: how the picture keeps its
 * colors. */
enum { GDO_XRGB = 0, GDO_XBGR = 1 };	/* 0x00RRGGBB (Windows DIBs), 0x00BBGGRR (GL_RGBA bytes on little-endian) */
void gdo_paint(const gdo_ops *ops, uint32_t *px, int w, int h, int pitch, int order);
/* How wide a text is in the house lettering, in pixels: for a port that makes its own ops in it (the controls picture's
 * labels).  Such an op has style GDO_OP_FACE or GDO_OP_BOLD, size the letters' height in pixels, x its left, y its top. */
int gdo_text_width(const char *text, int len, int size, int bold);

/* The house colors, for a port's own screens that should match. */
#define GDO_C_DIM	0x000000B0u
#define GDO_C_PANEL	0x07070DF7u
#define GDO_C_EDGE	0xF2F2F2FFu	/* the frame, white */
#define GDO_C_SEL	0x4326FFFFu	/* the logo's blue */
#define GDO_C_SEL_DIM	0x2A2470FFu
#define GDO_C_TEXT	0xF2F2F2FFu
#define GDO_C_SOFT	0x9AA6BCFFu
#define GDO_C_ACCENT	0x1FD8B8FFu	/* the logo's teal */
#define GDO_C_GOLD	0xFFCF3FFFu	/* the chosen value */

#ifdef __cplusplus
}
#endif

#endif
