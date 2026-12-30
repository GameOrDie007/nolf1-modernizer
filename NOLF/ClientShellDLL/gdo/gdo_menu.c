/* Game Or Die Options: the table of options, the pages, and the menu's buttons (see gdo.h).  From SWE1R N64's menu.c
 * (21 Oct 2026), made the house's: every game-specific row left in the port, the platform calls given by the port. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gdo.h"
#include "gdo_internal.h"

/* --- the port ------------------------------------------------------------------------------------------------ */
static gdo_host s_host;

const gdo_host *gdo_host_now(void)
{
	return &s_host;
}

void gdo_log(const char *fmt, ...)
{
	char buf[1400];
	va_list ap;
	if (!s_host.log)
		return;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	s_host.log(buf);
}

/* --- the table and the pages --------------------------------------------------------------------------------- */
#define MAX_ENTRIES	256
#define MAX_PAGES	24

static const char *const k_house_pages[] = {
	"VR", "Game Tome", "VR hands", "VR screen", "Display", "Graphics", "Controls", "Keyboard", "Gamepad", "VR controls", "Sound", "Game", "Saves", "Photo",
	"Mods", "About", "Testing", "Quit"
};
#define HOUSE_PAGES ((int)(sizeof(k_house_pages) / sizeof(k_house_pages[0])))

static const gdo_entry *s_entry[MAX_ENTRIES];
static int s_nentry;
static const char *s_page[MAX_PAGES];	/* every page known, in order */
static int s_npage;
static int s_started, s_starting;
static gdo_view s_v;
static int s_frames = -1;
static unsigned s_prev;
static int s_held, s_held_frames, s_capture_frames;
static int s_key, s_pad, s_vr;		/* fresh presses for a row being bound */
static uint32_t s_hold[4];		/* held when the menu closed: kept from the game until let go */
static int s_hold_set[4];
static int s_tome_flat;			/* Game Tome opens on a monitor too */

const gdo_view *gdo_view_now(void)
{
	return &s_v;
}

/* Where a page goes that is not in the list at the left: its rows on another page, or a page of its own that a row on
 * the other page opens.  The house's own list, for all games (16 Dec 2026): VR, Game Tome,
 * Graphics, Controls, Sound, Game, Saves, Quit. */
typedef struct page_move {
	const char *page, *into;
	int row;		/* 1: opened by a row on into; 0: its rows are on into */
	const char *help;	/* that row's help line */
} page_move;
static const page_move k_moves[] = {
	{ "VR hands", "VR", 1, "How your hands look and work." },
	{ "VR screen", "VR", 1, "The game's screen in the headset." },
	{ "Display", "Graphics", 0, NULL },
	{ "Keyboard", "Controls", 1, "Every key, and how to change it." },
	{ "Gamepad", "Controls", 1, "Every gamepad button, and how to change it." },
	{ "VR controls", "Controls", 1, "What the VR controllers' buttons do." },
	{ "Photo", "Game", 0, NULL },
	{ "Mods", "Game", 1, "Packs that change how the game looks and sounds." },
	{ "About", "Game", 1, "The version, the website, and where your settings and saves are." },
};
#define HOUSE_MOVES ((int)(sizeof(k_moves) / sizeof(k_moves[0])))
#define MAX_MOVES 32
static page_move s_move[MAX_MOVES];
static int s_nmove;
static gdo_entry s_sub[MAX_MOVES];	/* the rows that open a page, made by gdo_start */
static int s_nsub;

static const page_move *move_of(const char *page)
{
	int i;
	for (i = 0; i < s_nmove; i++)
		if (!strcmp(page, s_move[i].page))
			return &s_move[i];
	return NULL;
}

static void move_page(const char *page, const char *into, int row, const char *help)
{
	page_move *m;
	if (!page || !into || s_started)
		return;
	m = (page_move *)move_of(page);	/* the port's word on a page goes before the house's */
	if (!m && s_nmove >= MAX_MOVES)
		return;
	if (!m)
		m = &s_move[s_nmove++];
	m->page = page;
	m->into = into;
	m->row = row && strcmp(page, into) != 0;
	m->help = help;
}

void gdo_page_join(const char *page, const char *into)
{
	move_page(page, into, 0, NULL);
}

void gdo_page_under(const char *page, const char *into, const char *help)
{
	move_page(page, into, 1, help);
}

/* In the list right after that one: a page of the port's own, or one of the house's this port wants elsewhere. */
void gdo_page_after(const char *page, const char *after)
{
	int i, at = -1, from = -1;
	if (!page || !after || s_started || !strcmp(page, after))
		return;
	for (i = 0; i < s_npage; i++)
		if (!strcmp(s_page[i], page))
			from = i;
	if (from < 0 && s_npage >= MAX_PAGES)
		return;
	if (from >= 0) {
		for (i = from; i < s_npage - 1; i++)
			s_page[i] = s_page[i + 1];
		s_npage--;
	}
	for (i = 0; i < s_npage; i++)
		if (!strcmp(s_page[i], after))
			at = i + 1;
	if (at < 0)
		at = from >= 0 ? from : s_npage;	/* no such page: where it was, or the end */
	for (i = s_npage; i > at; i--)
		s_page[i] = s_page[i - 1];
	s_page[at] = page;
	s_npage++;
}

/* the page a row shows on */
static const char *page_of(const gdo_entry *e)
{
	const page_move *m = move_of(e->page);
	return m && !m->row ? m->into : e->page;
}

/* the page this row opens; NULL: it is not such a row */
const char *gdo_sub_of(const gdo_entry *e)
{
	return e >= s_sub && e < s_sub + s_nsub ? e->label : NULL;
}

static int is_sub(const char *page)
{
	const page_move *m = move_of(page);
	return m && m->row;
}

/* a row for each page that is opened from another; one whose page has nothing on it is hidden */
static void add_subs(void)
{
	int i, j, n = s_nentry;
	for (i = 0; i < s_nmove; i++) {
		for (j = 0; s_move[i].row && j < n; j++)
			if (!strcmp(page_of(s_entry[j]), s_move[i].page))
				break;
		if (s_move[i].row && j < n) {
			gdo_entry *e = &s_sub[s_nsub++];
			memset(e, 0, sizeof(*e));
			e->page = s_move[i].into;
			e->kind = GDO_ACTION;
			e->label = s_move[i].page;
			e->help = s_move[i].help;
			gdo_add(e);
		}
	}
}

void gdo_view_narrow(int narrow)
{
	s_v.narrow = narrow;
}

static void add_page(const char *name)
{
	int i, about = -1;
	for (i = 0; i < s_npage; i++) {
		if (!strcmp(s_page[i], name))
			return;
		if (!strcmp(s_page[i], "About"))
			about = i;
	}
	if (s_npage >= MAX_PAGES)
		return;
	if (about < 0)
		about = s_npage;
	for (i = s_npage; i > about; i--)
		s_page[i] = s_page[i - 1];
	s_page[about] = name;
	s_npage++;
}

void gdo_init(const gdo_host *host)
{
	int i;
	memset(&s_host, 0, sizeof(s_host));
	if (host)
		s_host = *host;
	s_nentry = 0;
	s_npage = 0;
	memcpy(s_move, k_moves, sizeof(k_moves));
	s_nmove = HOUSE_MOVES;
	s_nsub = 0;
	for (i = 0; i < HOUSE_PAGES; i++)
		s_page[s_npage++] = k_house_pages[i];
	s_started = 0;
	s_tome_flat = 0;
	gdo_house_quit_words(NULL, NULL);
	memset(&s_v, 0, sizeof(s_v));
	s_frames = -1;
	s_prev = 0;
	s_held = s_held_frames = 0;
	s_key = s_pad = s_vr = 0;
	memset(s_hold, 0, sizeof(s_hold));
	memset(s_hold_set, 0, sizeof(s_hold_set));
	gdo_settings_reset();
	gdo_standard_reset();
	gdo_testing_reset();
}

int gdo_started(void)
{
	return s_started;
}

static int hidden(const gdo_entry *e);

void gdo_rows_changed(void)
{
	int n, i;
	if (s_v.page >= gdo_page_count())	/* a page may have emptied */
		s_v.page = 0, s_v.focus = 0, s_v.sub = NULL;
	for (i = 0; s_v.sub && i < s_nsub; i++)	/* or one that a row opened */
		if (s_sub[i].label == s_v.sub && hidden(&s_sub[i]))
			s_v.sub = NULL, s_v.sel = s_v.sub_sel;
	n = gdo_selectable_count(s_v.page);
	if (s_v.sel >= n)
		s_v.sel = n > 0 ? n - 1 : 0;
	if (n == 0 && !s_v.sub)
		s_v.focus = 0;
	s_v.capture = 0;
	s_v.confirm = NULL;
}

void gdo_set_platform(int platform, const char *menu_button)
{
	if (platform == s_host.platform && menu_button == s_host.menu_button)
		return;
	s_host.platform = platform;
	s_host.menu_button = menu_button;
	gdo_rows_changed();
	gdo_log("options: platform %d", platform);
}

static const char *s_ok, *s_back;

void gdo_set_buttons(const char *ok, const char *back)
{
	s_ok = ok;
	s_back = back;
}

const char *gdo_ok_button(void) { return s_ok ? s_ok : "A"; }
const char *gdo_back_button(void) { return s_back ? s_back : "B"; }

void gdo_add(const gdo_entry *e)
{
	if (!e || !e->page || s_nentry >= MAX_ENTRIES || gdo_testing_refused(e))
		return;
	s_entry[s_nentry++] = e;
	add_page(page_of(e));
}

void gdo_add_list(const gdo_entry *e, int n)
{
	int i;
	for (i = 0; i < n; i++)
		gdo_add(&e[i]);
}

int gdo_entry_count(void)
{
	return s_nentry;
}

const gdo_entry *gdo_entry_at(int i)
{
	return i >= 0 && i < s_nentry ? s_entry[i] : NULL;
}

static int tome_hidden(const gdo_entry *e);
static int holsters_hidden(const gdo_entry *e);

/* an option this machine has no use for: full screen on Android (always the whole screen) */
static int hidden(const gdo_entry *e)
{
	int i;
	if (gdo_sub_of(e)) {
		for (i = 0; i < s_nentry; i++)
			if (!gdo_sub_of(s_entry[i]) && !strcmp(page_of(s_entry[i]), e->label) && !hidden(s_entry[i]))
				return 0;
		return 1;
	}
	if (tome_hidden(e) || holsters_hidden(e))
		return 1;
	if ((s_host.shown && !s_host.shown(e)) || gdo_standard_hidden(e) || gdo_testing_hidden(e))
		return 1;
	return e->key && !strcmp(e->key, "display.fullscreen") && s_host.platform == GDO_PLAT_ANDROID;
}

static int page_used(int k)
{
	int i;
	if (is_sub(s_page[k]))
		return 0;
	for (i = 0; i < s_nentry; i++)
		if (!strcmp(page_of(s_entry[i]), s_page[k]) && !hidden(s_entry[i]))
			return 1;
	return 0;
}

int gdo_page_count(void)
{
	int k, n = 0;
	for (k = 0; k < s_npage; k++)
		n += page_used(k);
	return n;
}

const char *gdo_page_name(int page)
{
	int k;
	for (k = 0; k < s_npage; k++)
		if (page_used(k) && page-- == 0)
			return s_page[k];
	return "";
}

int gdo_on_page(const gdo_entry *e, int page)
{
	return !strcmp(page_of(e), s_v.sub && page == s_v.page ? s_v.sub : gdo_page_name(page)) && !hidden(e);
}

static int selectable(const gdo_entry *e)
{
	return e->kind != GDO_INFO;
}

int gdo_nth_selectable(int page, int n)
{
	int i;
	for (i = 0; i < s_nentry; i++)
		if (gdo_on_page(s_entry[i], page) && selectable(s_entry[i]) && n-- == 0)
			return i;
	return -1;
}

int gdo_selectable_count(int page)
{
	int i, n = 0;
	for (i = 0; i < s_nentry; i++)
		n += gdo_on_page(s_entry[i], page) && selectable(s_entry[i]);
	return n;
}

int gdo_value(const gdo_entry *e)
{
	if (gdo_testing_row(e))
		return gdo_testing_value(e);
	return e->key ? gdo_standard_fix(e, gdo_get_int(e->key, e->def)) : e->def;
}

void gdo_set_value(const gdo_entry *e, int v)
{
	if (!e->key || v == gdo_value(e))
		return;
	if (!gdo_testing_row(e))
		gdo_set_int(e->key, v);
	else if (!gdo_testing_keep(e, v))
		return;
	gdo_log("options: %s = %d", e->key, v);
	if (e->changed)
		e->changed(v);
}

/* --- the house rows ------------------------------------------------------------------------------------------ */
static void menu_text(int v)
{
	s_v.large = v == 1;
}

static const char *s_version, *s_about;

static const char *about_version(void)
{
	return s_version ? s_version : "";
}

static const char *about_folder(void)
{
	if (!s_host.user_dir)
		return "nowhere: a desk run keeps them in memory";
	return s_host.shown_path ? s_host.shown_path(s_host.user_dir) : s_host.user_dir;
}

static gdo_entry s_full = { "Display", GDO_TOGGLE, "Full screen", "display.fullscreen", 1, NULL,
	"Borderless full screen on the monitor the game is on. Alt+Enter or F11 too.", NULL, NULL };
static gdo_entry s_vsync = { "Display", GDO_TOGGLE, "VSync", "display.vsync", 1, NULL,
	"On: the monitor paces the frames, no tearing. Off: the game paces them.", NULL, NULL };
static const gdo_entry s_text = { "Display", GDO_CHOICE, "Menu text size", "display.menutext", 0, "Normal|Large",
	"Large: these menus' letters a size bigger (on a narrow screen they stay as they fit).", menu_text, NULL };
static gdo_entry s_master = { "Sound", GDO_SLIDER, "Master volume", "sound.master", 100, "0 100 5",
	"Everything. 100 is the game's own loudness.", NULL, NULL };
static gdo_entry s_music = { "Sound", GDO_SLIDER, "Music", "sound.music", 100, "0 100 5",
	"The music alone.", NULL, NULL };
static gdo_entry s_effects = { "Sound", GDO_SLIDER, "Effects", "sound.effects", 100, "0 100 5",
	"Every sound but the music.", NULL, NULL };
static const gdo_entry s_ver = { "About", GDO_INFO, "Version", NULL, 0, NULL, NULL, NULL, about_version };
static gdo_entry s_line = { "About", GDO_INFO, "", NULL, 0, NULL, NULL, NULL, NULL };
static const gdo_entry s_folder = { "About", GDO_INFO, "Settings, saves", NULL, 0, NULL, NULL, NULL, about_folder };
#define QUIT_SURE "Your progress is saved first. A / Enter again: quit. Up/Down or B: stay."
#define QUIT_HELP "Closes the game. Your progress is saved first."
static gdo_entry s_quit = { "Quit", GDO_ACTION, "Quit to desktop", NULL, 0, QUIT_SURE, QUIT_HELP, NULL, NULL };

void gdo_house_display(void (*fullscreen)(int on), void (*vsync)(int on))
{
	if (fullscreen) {
		s_full.changed = fullscreen;
		s_full.help = s_host.no_fullscreen_keys ? "Borderless full screen on the monitor the game is on." :
			"Borderless full screen on the monitor the game is on. Alt+Enter or F11 too.";
		gdo_add(&s_full);
	}
	if (vsync) {
		s_vsync.changed = vsync;
		gdo_add(&s_vsync);
	}
	gdo_add(&s_text);
}

void gdo_house_sound(void (*master)(int level), void (*music)(int level), void (*effects)(int level))
{
	if (master) {
		s_master.changed = master;
		gdo_add(&s_master);
	}
	if (music) {
		s_music.changed = music;
		gdo_add(&s_music);
	}
	if (effects) {
		s_effects.changed = effects;
		gdo_add(&s_effects);
	}
}

void gdo_house_about(const char *version, const char *about)
{
	s_version = version;
	s_about = about;
	if (version)
		gdo_add(&s_ver);
	if (about) {
		s_line.opts = about;
		gdo_add(&s_line);
	}
	gdo_add(&s_folder);
}

/* Game Tome: a place of its own in the list (16 Dec 2026): a player who does not know what it is understands at once on
 * choosing it.  Choosing it there opens the book at once. */
static gdo_entry s_tome = { "Game Tome", GDO_ACTION, "Open the book", NULL, 0, NULL, "The game's manual, in your hands.", NULL, NULL };
static const gdo_entry k_tome_vr[] = {
	{ "Game Tome", GDO_INFO, "", NULL, 0, "The game's own manual, as a real book you hold and read in the headset.", NULL, NULL, NULL },
	{ "Game Tome", GDO_INFO, "Any time", NULL, 0,
		"Hold your hands together in front of you, palms up, like an open book. After a second, it opens.", NULL, NULL, NULL },
	{ "Game Tome", GDO_INFO, "To close it", NULL, 0, "B, Y or Menu.", NULL, NULL, NULL },
};
static const gdo_entry k_tome_flat[] = {
	{ "Game Tome", GDO_INFO, "", NULL, 0, "The game's own manual, as a book on your screen.", NULL, NULL, NULL },
	{ "Game Tome", GDO_INFO, "Turn pages", NULL, 0, "Left and Right.", NULL, NULL, NULL },
	{ "Game Tome", GDO_INFO, "To close it", NULL, 0, "B or Esc.", NULL, NULL, NULL },
};

static int tome_hidden(const gdo_entry *e)
{
	const int vr = s_host.platform == GDO_PLAT_VR;
	if (e == &s_tome)
		return !vr && !s_tome_flat;
	if (e >= k_tome_vr && e < k_tome_vr + 3)
		return !vr;
	return e >= k_tome_flat && e < k_tome_flat + 3 && (vr || !s_tome_flat);
}

void gdo_house_tome(void (*open)(int unused), int flat)
{
	if (!open)
		return;
	s_tome.changed = open;
	s_tome_flat = flat;
	gdo_add(&s_tome);
	gdo_add_list(k_tome_vr, 3);
	gdo_add_list(k_tome_flat, 3);
}

/* The Holsters row (30 Dec 2026): more than one place to wear them. */
static gdo_entry s_holsters = { "VR", GDO_CHOICE, "Holsters", GDO_HOLSTERS_KEY, GDO_HOLSTERS_HIP, "Off|Hip|Shoulder rig",
	"Hip: pistol on your hip, magazines on the other. Shoulder rig: pistol under one arm, magazines under the other.", NULL, NULL };

static int holsters_hidden(const gdo_entry *e)
{
	return e == &s_holsters && s_host.platform != GDO_PLAT_VR;
}

void gdo_house_holsters(void (*changed)(int how))
{
	if (!changed)
		return;
	s_holsters.changed = changed;
	gdo_add(&s_holsters);
}

int gdo_page_opens(int page)
{
	const int i = gdo_nth_selectable(page, 0);
	return i >= 0 && s_entry[i] == &s_tome;
}

void gdo_house_quit(void (*quit)(int unused))
{
	if (!quit)
		return;
	s_quit.changed = quit;
	gdo_add(&s_quit);
}

void gdo_house_quit_words(const char *help, const char *sure)
{
	s_quit.help = help ? help : QUIT_HELP;
	s_quit.opts = sure ? sure : QUIT_SURE;
}

/* full screen, VSync and the text size first, the standard rows in their own order, then the port's; pages without a
 * standard row keep the order the port added; the rows that open another page last */
static int rank(const gdo_entry *e)
{
	if (gdo_sub_of(e))
		return 1000;	/* the rows that open a page: last */
	return e == &s_full || e == &s_vsync || e == &s_text ? 0 : gdo_standard_rank(e);
}

static void order_rows(void)
{
	int i, j;
	for (i = 1; i < s_nentry; i++) {
		const gdo_entry *e = s_entry[i];
		for (j = i; j > 0 && rank(s_entry[j - 1]) > rank(e); j--)
			s_entry[j] = s_entry[j - 1];
		s_entry[j] = e;
	}
}

void gdo_start(void)
{
	int i;
	if (s_started)
		return;
	add_subs();
	s_started = 1;
	s_starting = 1;
	order_rows();
	for (i = 0; i < s_nentry; i++) {
		const gdo_entry *e = s_entry[i];
		if (gdo_testing_row(e))
			continue;	/* off, and the game already is: nothing to apply */
		if (e->key && e->changed)
			e->changed(gdo_value(e));
		else if (e->key)
			gdo_value(e);	/* listed in settings.ini with its default */
	}
	s_starting = 0;
	s_v.hint = gdo_get_int("options.hint", 1);
	gdo_log("options: %d option(s) on %d page(s)", s_nentry, gdo_page_count());
	gdo_standard_report();
}

/* --- words --------------------------------------------------------------------------------------------------- */
const char *gdo_menu_button(void)
{
	if (s_host.menu_button)
		return s_host.menu_button;
	return s_host.platform == GDO_PLAT_VR ? "Hold Menu" : s_host.platform == GDO_PLAT_ANDROID ? "Back" : "F1 / Back";
}

/* A help line as this machine reads it: the PC's words as written; in a headset or on Android the keyboard's keys give
 * way to the buttons there.  Each pair is replaced wherever it occurs, so one table covers every page. */
static const struct { const char *pc, *android, *vr; } k_words[] = {
	{ "A / Enter again", "A again", "A again" },
	{ "A / Enter:", "A:", "A:" },
	{ "A/Enter", "A", "A" },
	{ " Enter: change it", " A: change it", " A: change it" },
	{ "on an XInput pad", "on a gamepad", "on the controllers" },
	{ "flat on the monitor", "flat on the screen", "flat on the screen" },
	{ "Alt+Enter or F11 too.", "", "" },
};

static void swap_words(char *buf, int size, const char *from, const char *to)
{
	char *at, rest[1024];
	size_t from_n = strlen(from), to_n = strlen(to);
	if (!from_n)
		return;
	at = buf;
	while ((at = strstr(at, from)) != NULL) {
		snprintf(rest, sizeof(rest), "%s", at + from_n);
		snprintf(at, (size_t)(size - (at - buf)), "%s%s", to, rest);
		at += to_n;	/* never read our own words again */
		if (at >= buf + size - 1)
			break;
	}
}

const char *gdo_words(const char *t, char *buf, int size)
{
	unsigned i;
	const int vr = s_host.platform == GDO_PLAT_VR;
	if (s_host.platform == GDO_PLAT_PC)
		return t;
	snprintf(buf, (size_t)size, "%s", t);
	for (i = 0; i < sizeof(k_words) / sizeof(k_words[0]); i++)
		swap_words(buf, size, k_words[i].pc, vr ? k_words[i].vr : k_words[i].android);
	if (vr && (s_ok || s_back)) {	/* "Right or A:", "A again:", "Up/Down or B:" */
		char to[32];
		snprintf(to, sizeof(to), "%s:", gdo_ok_button());
		swap_words(buf, size, "A:", to);
		snprintf(to, sizeof(to), "%s again", gdo_ok_button());
		swap_words(buf, size, "A again", to);
		snprintf(to, sizeof(to), "%s:", gdo_back_button());
		swap_words(buf, size, "B:", to);
	}
	if (s_host.words)
		for (i = 0; s_host.words[i] && s_host.words[i + 1] && s_host.words[i + 2]; i += 3)
			swap_words(buf, size, s_host.words[i], vr ? s_host.words[i + 2] : s_host.words[i + 1]);
	return buf;
}

static const char *key_name(int vk, char *buf, int size)
{
	static const struct { int vk; const char *name; } names[] = {
		{ 0x08, "Backspace" }, { 0x09, "Tab" }, { 0x0D, "Enter" }, { 0x10, "Shift" }, { 0x11, "Ctrl" },
		{ 0x12, "Alt" }, { 0x14, "Caps Lock" }, { 0x1B, "Esc" }, { 0x20, "Space" }, { 0x21, "Page Up" },
		{ 0x22, "Page Down" }, { 0x23, "End" }, { 0x24, "Home" }, { 0x25, "Left" }, { 0x26, "Up" },
		{ 0x27, "Right" }, { 0x28, "Down" }, { 0x2D, "Insert" }, { 0x2E, "Delete" }, { 0xA0, "Left Shift" },
		{ 0xA1, "Right Shift" }, { 0xA2, "Left Ctrl" }, { 0xA3, "Right Ctrl" }, { 0xBA, ";" }, { 0xBB, "=" },
		{ 0xBC, "," }, { 0xBD, "-" }, { 0xBE, "." }, { 0xBF, "/" }, { 0xC0, "`" }, { 0xDB, "[" }, { 0xDC, "\\" },
		{ 0xDD, "]" }, { 0xDE, "'" },
	};
	unsigned i;
	if (vk == 0)
		return "None";
	if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) {
		snprintf(buf, (size_t)size, "%c", vk);
		return buf;
	}
	if (vk >= 0x70 && vk <= 0x87) {
		snprintf(buf, (size_t)size, "F%d", vk - 0x6F);
		return buf;
	}
	if (vk >= 0x60 && vk <= 0x69) {
		snprintf(buf, (size_t)size, "Num %d", vk - 0x60);
		return buf;
	}
	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		if (names[i].vk == vk)
			return names[i].name;
	snprintf(buf, (size_t)size, "Key %02X", vk);
	return buf;
}

static int family(int code)
{
	return s_host.pad_family ? s_host.pad_family(code) : 1;
}

static int shown_families(void)
{
	return s_host.pad_shown ? s_host.pad_shown() : ~0;
}

static const char *input_name(const gdo_entry *e, int c, char *buf, int size)
{
	const char *(*fn)(int) = e->kind == GDO_PAD ? s_host.pad_name : e->kind == GDO_VR ? s_host.vr_name : NULL;
	if (e->kind == GDO_KEY)
		return key_name(c, buf, size);
	if (fn && fn(c))
		return fn(c);
	snprintf(buf, (size_t)size, "Button %d", c);
	return buf;
}

/* a binding's inputs as the player reads them, "Z, Space"; on the gamepad page those of the kind of pad in use */
static const char *bound_names(const gdo_entry *e, int value, char *buf, int size)
{
	unsigned v = (unsigned)value;
	int i, n = 0;
	char one[32];
	buf[0] = 0;
	for (i = 0; i < 4; i++, v >>= 8) {
		const int c = (int)(v & 0xFFu), len = (int)strlen(buf);
		if (c == 0 || (e->kind == GDO_PAD && !(family(c) & shown_families())))
			continue;
		snprintf(buf + len, (size_t)(size - len), "%s%s", n++ ? ", " : "", input_name(e, c, one, sizeof(one)));
	}
	return n ? buf : "None";
}

/* the same action's row of another kind */
static const gdo_entry *bound_as(const char *label, int kind)
{
	int i;
	for (i = 0; i < s_nentry; i++)
		if (s_entry[i]->kind == kind && !hidden(s_entry[i]) && !strcmp(s_entry[i]->label, label))
			return s_entry[i];
	return NULL;
}

int gdo_controls(int n, const char **action, char *keys, int keys_size, char *pad, int pad_size)
{
	char one[128];
	int i;
	for (i = 0; i < s_nentry; i++) {
		const gdo_entry *e = s_entry[i], *k, *p;
		if ((e->kind != GDO_KEY && e->kind != GDO_PAD) || hidden(e) || bound_as(e->label, e->kind) != e)
			continue;
		k = bound_as(e->label, GDO_KEY);
		p = bound_as(e->label, GDO_PAD);
		if ((e->kind == GDO_PAD && k) || n-- > 0)
			continue;
		*action = e->label;
		snprintf(keys, (size_t)keys_size, "%s", k ? bound_names(k, gdo_value(k), one, sizeof(one)) : "");
		snprintf(pad, (size_t)pad_size, "%s", p ? bound_names(p, gdo_value(p), one, sizeof(one)) : "");
		return 1;
	}
	return 0;
}

int gdo_choice_count(const gdo_entry *e)
{
	int n = 1;
	const char *p;
	for (p = e->opts ? e->opts : ""; *p; p++)
		n += *p == '|';
	return n;
}

static const char *choice_name(const gdo_entry *e, int i, char *buf, int size)
{
	const char *p = e->opts ? e->opts : "", *end;
	while (i-- > 0 && (p = strchr(p, '|')) != NULL)
		p++;
	if (!p)
		p = "?";
	end = strchr(p, '|');
	snprintf(buf, (size_t)size, "%.*s", end ? (int)(end - p) : (int)strlen(p), p);
	return buf;
}

/* a slider's unit: the house's for a standard row, else what stands after the three numbers ("25 100 5 %") */
static const char *unit_of(const gdo_entry *e)
{
	const char *u = gdo_standard_unit(e);
	int at = 0;
	if (*u || !e->opts)
		return u;
	sscanf(e->opts, "%*d %*d %*d%n", &at);
	return e->opts + at;
}

const char *gdo_value_text(const gdo_entry *e, char *buf, int size)
{
	const int v = gdo_value(e);
	switch (e->kind) {
	case GDO_TOGGLE:
		return v ? "On" : "Off";
	case GDO_CHOICE:
		return choice_name(e, v, buf, size);
	case GDO_SLIDER:
		snprintf(buf, (size_t)size, "%d%s", v, unit_of(e));
		return buf;
	case GDO_KEY:
	case GDO_PAD:
	case GDO_VR:
		if (s_v.capture && s_v.focus == 1 && gdo_nth_selectable(s_v.page, s_v.sel) >= 0 &&
			s_entry[gdo_nth_selectable(s_v.page, s_v.sel)] == e)
			return e->kind == GDO_KEY ? "Press a key..." : "Press a button...";
		return bound_names(e, v, buf, size);
	case GDO_ACTION:
		return s_v.confirm == e ? "Sure? Choose again" : e->text ? e->text() : "";
	default:
		return "";
	}
}

/* --- binding ------------------------------------------------------------------------------------------------- */
static int bound_without(int value, int code, int put)
{
	unsigned v = (unsigned)value, out = 0;
	int i, n = 0, has = 0;
	for (i = 0; i < 4; i++)
		has |= (int)((v >> (8 * i)) & 0xFFu) == put;
	for (i = 0; i < 4; i++, v >>= 8) {
		int c = (int)(v & 0xFFu);
		if (c == code && put != 0 && !has) {
			c = put;
			has = 1;
		} else if (c == code)
			continue;
		if (c)
			out |= (unsigned)c << (8 * n++);
	}
	return (int)out;
}

static int bound_has(int value, int code)
{
	unsigned v = (unsigned)value;
	int i;
	for (i = 0; i < 4; i++, v >>= 8)
		if ((int)(v & 0xFFu) == code)
			return 1;
	return 0;
}

/* The input just pressed becomes the row's.  A gamepad row keeps the inputs it has on the other kind of pad.  Any other
 * row on the page that had it gets this row's old one instead, so nothing is left without an input by a change. */
static void bind(const gdo_entry *e, int code)
{
	unsigned old = (unsigned)gdo_value(e), v;
	const int fam = e->kind == GDO_PAD ? family(code) : 1;
	int nv = code, slot = 1, given = 0, i;
	for (v = old, i = 0; i < 4; i++, v >>= 8) {
		const int c = (int)(v & 0xFFu);
		const int same = e->kind != GDO_PAD || (family(c) & fam);
		if (c == 0 || c == code)
			continue;
		if (same && !given)
			given = c;
		else if (!same && slot < 4)
			nv |= c << (8 * slot++);
	}
	for (i = 0; i < s_nentry; i++) {
		const gdo_entry *f = s_entry[i];
		if (f != e && f->kind == e->kind && !strcmp(f->page, e->page) && bound_has(gdo_value(f), code))
			gdo_set_value(f, bound_without(gdo_value(f), code, given));
	}
	gdo_set_value(e, nv);
}

void gdo_pressed_key(int vk) { if (vk) s_key = vk; }
void gdo_pressed_pad(int code) { if (code) s_pad = code; }
void gdo_pressed_vr(int code) { if (code) s_vr = code; }

/* waiting for the new input: Esc, the menu button or ten seconds cancel; on a keyboard row B cancels too, on a gamepad
 * row it is a button like any other */
static void capture(const gdo_entry *e, unsigned press)
{
	if (!e || s_key == 0x1B || s_key == 0x70 || (press & (GDO_CLOSE | GDO_MENU)) || ++s_capture_frames > 600)
		s_v.capture = 0;
	else if (e->kind == GDO_KEY && s_key) {
		bind(e, s_key);
		s_v.capture = 0;
	} else if (e->kind == GDO_KEY && (press & GDO_BACK))
		s_v.capture = 0;
	else if (e->kind == GDO_PAD && s_pad) {
		bind(e, s_pad);
		s_v.capture = 0;
	} else if (e->kind == GDO_VR && s_vr) {
		bind(e, s_vr);
		s_v.capture = 0;
	}
}

/* --- the buttons --------------------------------------------------------------------------------------------- */
static void adjust(const gdo_entry *e, int dir)
{
	int v = gdo_value(e), lo = 0, hi = 100, step = 1;
	switch (e->kind) {
	case GDO_TOGGLE:
		gdo_set_value(e, !v);
		break;
	case GDO_CHOICE:
		for (lo = gdo_choice_count(e), hi = 0; hi < lo; hi++) {	/* past the choices this game or machine has not */
			v = ((v + dir) % lo + lo) % lo;
			if (gdo_standard_allowed(e, v))
				break;
		}
		gdo_set_value(e, v);
		break;
	case GDO_SLIDER:
		if (e->opts)
			sscanf(e->opts, "%d %d %d", &lo, &hi, &step);
		v += dir * (step > 0 ? step : 1);
		gdo_set_value(e, v < lo ? lo : v > hi ? hi : v);
		break;
	default:
		break;
	}
}

static void move_sel(int dir)
{
	const int n = gdo_selectable_count(s_v.page);
	if (n > 0)
		s_v.sel = ((s_v.sel + dir) % n + n) % n;
}

/* out of a page that a row opened, back on that row */
static void leave_sub(void)
{
	const int n = (s_v.sub = NULL, gdo_selectable_count(s_v.page));
	s_v.sel = s_v.sub_sel < n ? s_v.sub_sel : n > 0 ? n - 1 : 0;
	s_v.confirm = NULL;
}

static void handle(unsigned cur)
{
	unsigned press = cur & ~s_prev;
	const unsigned dirs = cur & (GDO_UP | GDO_DOWN | GDO_LEFT | GDO_RIGHT);
	const int pages = gdo_page_count();
	const gdo_entry *e;
	if (dirs && (int)dirs == s_held) {	/* a held direction repeats: after 18 frames, then every 4 */
		if (++s_held_frames >= 18 && (s_held_frames - 18) % 4 == 0)
			press |= dirs;
	} else {
		s_held = (int)dirs;
		s_held_frames = 0;
	}
	s_prev = cur;
	e = s_v.focus == 1 && gdo_nth_selectable(s_v.page, s_v.sel) >= 0 ? s_entry[gdo_nth_selectable(s_v.page, s_v.sel)] : NULL;
	if (press && !((press & GDO_OK) && e == s_v.confirm))
		s_v.confirm = NULL;	/* anything but choosing it again: not done */
	if (press)
		s_v.note_frames = 0;	/* read; what is chosen now may make its own */
	if (s_v.capture) {
		capture(e, press);
		s_key = s_pad = s_vr = 0;
		return;
	}
	s_key = s_pad = s_vr = 0;
	if (press & (GDO_MENU | GDO_CLOSE)) {
		gdo_close();
		return;
	}
	if (s_v.focus == 0) {
		if (pages <= 0) {
			if (press & GDO_BACK)
				gdo_close();
			return;
		}
		if (s_v.narrow) {	/* one page at a time, "< Display >": Left/Right turn them, Down or A goes in (test63) */
			if (press & GDO_LEFT)
				s_v.page = (s_v.page + pages - 1) % pages;
			else if (press & GDO_RIGHT)
				s_v.page = (s_v.page + 1) % pages;
			else if ((press & (GDO_DOWN | GDO_OK)) && gdo_selectable_count(s_v.page) > 0) {
				s_v.focus = 1;
				s_v.sel = 0;
			} else if (press & GDO_BACK)
				gdo_close();
			return;
		}
		if (press & GDO_UP)
			s_v.page = (s_v.page + pages - 1) % pages;
		else if (press & GDO_DOWN)
			s_v.page = (s_v.page + 1) % pages;
		else if ((press & GDO_OK) && gdo_page_opens(s_v.page)) {
			gdo_log("options: %s", gdo_page_name(s_v.page));
			s_tome.changed(0);
		}
		else if ((press & (GDO_RIGHT | GDO_OK)) && gdo_selectable_count(s_v.page) > 0) {
			s_v.focus = 1;
			s_v.sel = 0;
		} else if (press & GDO_BACK)
			gdo_close();
		return;
	}
	if (s_v.sub && (!e || (press & GDO_BACK))) {	/* (no row to choose: a page to read, as About) */
		if (press & (GDO_BACK | GDO_LEFT | (s_v.narrow ? GDO_UP : 0)))
			leave_sub();
		return;
	}
	if (!e || (press & GDO_BACK)) {
		s_v.focus = 0;
		return;
	}
	if (gdo_sub_of(e) && (press & (GDO_OK | GDO_RIGHT))) {
		s_v.sub_sel = s_v.sel;
		s_v.sub = gdo_sub_of(e);
		s_v.sel = 0;
		return;
	}
	if (press & GDO_UP) {
		if (s_v.narrow && s_v.sel == 0 && s_v.sub)
			leave_sub();
		else if (s_v.narrow && s_v.sel == 0)
			s_v.focus = 0;	/* up from the first row: back to the page's name */
		else
			move_sel(-1);
	} else if (press & GDO_DOWN) {
		if (!s_v.narrow || s_v.sel < gdo_selectable_count(s_v.page) - 1)
			move_sel(1);
	} else if (press & (GDO_LEFT | GDO_RIGHT)) {
		if (e->kind == GDO_TOGGLE || e->kind == GDO_CHOICE || e->kind == GDO_SLIDER)
			adjust(e, (press & GDO_LEFT) ? -1 : 1);
		else if ((press & GDO_LEFT) && s_v.sub)
			leave_sub();
		else if ((press & GDO_LEFT) && !s_v.narrow)
			s_v.focus = 0;
	} else if (press & GDO_OK) {
		if (e->kind == GDO_TOGGLE || e->kind == GDO_CHOICE)
			adjust(e, 1);
		else if (e->kind == GDO_ACTION && e->opts && s_v.confirm != e && gdo_standard_asks(e))
			s_v.confirm = e;	/* an action that asks first: choosing it again does it */
		else if (e->kind == GDO_ACTION && e->changed) {
			s_v.confirm = NULL;
			gdo_log("options: %s", e->label);
			e->changed(0);
		} else if (e->kind == GDO_KEY || e->kind == GDO_PAD || e->kind == GDO_VR) {
			s_v.capture = 1;
			s_capture_frames = 0;
		}
	}
}

/* the mouse (gdo.h): pointing selects, a left click is OK on the row (Left on a choice's "<" side), a right click Back */
static unsigned s_mouse_prev;
static int s_mouse_x = -1, s_mouse_y = -1;
void gdo_mouse(int x, int y, unsigned buttons, int wheel)
{
	const unsigned click = buttons & ~s_mouse_prev;
	const gdo_hit *h;
	const int moved = x != s_mouse_x || y != s_mouse_y;
	s_mouse_prev = buttons;
	s_mouse_x = x;
	s_mouse_y = y;
	if (!s_v.open || s_v.capture || x < 0 || y < 0)
		return;
	h = gdo_hit_at(x, y);
	if (h && h->kind == GDO_HIT_ROW && (moved || (click & GDO_MOUSE_LEFT)) && h->a < gdo_selectable_count(s_v.page)) {
		if (s_v.focus != 1 || s_v.sel != h->a)
			s_v.confirm = NULL;
		s_v.focus = 1;
		s_v.sel = h->a;
	}
	if (wheel) {
		if (s_v.focus == 1)
			move_sel(wheel > 0 ? -1 : 1);
		else if (gdo_page_count() > 0)
			s_v.page = (s_v.page + (wheel > 0 ? gdo_page_count() - 1 : 1)) % gdo_page_count();
	}
	if (click & GDO_MOUSE_RIGHT) {
		if (s_v.sub)
			leave_sub();
		else if (s_v.focus == 1)
			s_v.focus = 0;
		else
			gdo_close();
		return;
	}
	if (!(click & GDO_MOUSE_LEFT) || !h)
		return;
	switch (h->kind) {
	case GDO_HIT_CLOSE:
		gdo_close();
		break;
	case GDO_HIT_PAGE:
		if (h->a < gdo_page_count()) {
			s_v.sub = NULL;
			s_v.page = h->a;
			s_v.focus = 0;
			s_v.confirm = NULL;
		}
		break;
	case GDO_HIT_UP:
		leave_sub();
		break;
	case GDO_HIT_PREV_PAGE:
	case GDO_HIT_NEXT_PAGE:
		s_v.sub = NULL;
		if (gdo_page_count() > 0)
			s_v.page = (s_v.page + (h->kind == GDO_HIT_PREV_PAGE ? gdo_page_count() - 1 : 1)) % gdo_page_count();
		s_v.focus = 0;
		break;
	case GDO_HIT_ROW: {
		const int i = gdo_nth_selectable(s_v.page, s_v.sel);
		const gdo_entry *e = i >= 0 ? s_entry[i] : NULL;
		if (!e)
			break;
		if (e->kind == GDO_CHOICE || e->kind == GDO_SLIDER)
			adjust(e, x < h->value_x ? -1 : 1);	/* the row's left half goes back, the right half on */
		else {	/* a toggle, an action, a binding: as A on it */
			const unsigned keep = s_prev;
			s_prev = 0;
			handle(GDO_OK);
			s_prev = keep | GDO_OK;
		}
		break;
	}
	default:
		break;
	}
}

void gdo_open(void)
{
	int i;
	if (s_v.open || !s_started)
		return;
	s_v.open = 1;
	s_v.sub = NULL;
	s_frames = 0;
	s_v.focus = 0;
	s_v.capture = 0;
	s_v.confirm = NULL;
	if (s_v.page >= gdo_page_count())
		s_v.page = 0;
	s_prev = 0xFFu;	/* what opened it must be let go first */
	for (i = 0; i < 4; i++)
		s_hold_set[i] = 0;
	if (s_v.hint) {
		s_v.hint = 0;
		gdo_set_int("options.hint", 0);
	}
	gdo_log("options: open");
}

void gdo_open_on(const char *page)
{
	int i;
	gdo_open();
	for (i = 0; s_v.open && page && i < gdo_page_count(); i++)
		if (!strcmp(gdo_page_name(i), page)) {
			s_v.page = i;
			s_v.sub = NULL;
			s_v.sel = 0;
			break;
		}
}

void gdo_close(void)
{
	int i;
	if (!s_v.open)
		return;
	s_v.open = 0;
	s_v.capture = 0;
	s_v.confirm = NULL;
	gdo_log("options: closed after %d frame(s)", s_frames);
	s_frames = -1;
	s_prev = 0xFFu;
	for (i = 0; i < 4; i++)
		s_hold_set[i] = 1;	/* the buttons held now wait to be let go (gdo_filter takes them in) */
}

const char *gdo_open_page(void)
{
	return !s_v.open ? "" : s_v.sub ? s_v.sub : gdo_page_name(s_v.page);
}

int gdo_is_open(void)
{
	return s_v.open;
}

int gdo_frames(void)
{
	return s_v.open ? s_frames : -1;
}

int gdo_frame(unsigned held)
{
	if (!s_started)
		return 0;
	if (!s_v.open) {
		const unsigned press = held & ~s_prev;
		s_prev = held;
		if (press & GDO_MENU)
			gdo_open();
		return s_v.open;
	}
	handle(held);
	if (s_v.open) {
		s_frames++;
		gdo_note_tick();	/* (closed, gdo_draw counts it) */
	}
	return s_v.open;
}

uint32_t gdo_filter(int pad, uint32_t buttons)
{
	if (pad < 0 || pad > 3)
		return buttons;
	if (s_v.open) {
		s_hold[pad] = buttons;	/* everything held while open waits to be let go */
		return 0;
	}
	if (s_hold_set[pad]) {	/* just closed: what was held at the close, from what the game sees first */
		s_hold[pad] |= buttons;
		s_hold_set[pad] = 0;
	}
	s_hold[pad] &= buttons;
	return buttons & ~s_hold[pad];
}

void gdo_note(const char *text)
{
	snprintf(s_v.note, sizeof(s_v.note), "%s", text ? text : "");
	s_v.note_frames = 180;
}

void gdo_hint_tick(void)
{
	s_v.hint_frames++;
}

void gdo_note_tick(void)
{
	if (s_v.note_frames > 0)
		s_v.note_frames--;
}
