/* Game Or Die Options: the standard rows (see gdo.h).  One table for every port, so a row has the same name, choices,
 * place, starting value and settings.ini key in every game; the port only connects what the row does. */
#include <stdio.h>
#include <string.h>

#include "gdo.h"
#include "gdo_internal.h"

#define SAME	(-1)	/* orig: nothing original to go back to; online: the same online */
#define NONE	(-1)	/* needs: always shown */

typedef struct std_row {
	gdo_entry e;
	int orig;		/* the value that is the game's own, for Everything original */
	int online;		/* the value the game gets while online (the row is hidden then) */
	int needs, needs_value;	/* shown only while another row has this value */
	const char *unit;	/* after a slider's number */
} std_row;

#define ROW(page, kind, label, key, def, opts, help) { page, kind, label, key, def, opts, help, NULL, NULL }

/* in gdo.h's order, which is the order on the page */
static const std_row k_std[GDO_STD_COUNT] = {
	{ ROW("Display", GDO_TOGGLE, "G-Sync / FreeSync", "display.vrr", 0, NULL,
		"On: for a monitor with G-Sync or FreeSync. Frames show as they are ready, evenly, with no tearing."), SAME, SAME, NONE, 0, NULL },
	{ ROW("Display", GDO_TOGGLE, "Show frame rate", "display.showfps", 0, NULL,
		"The frame rate in a corner of the screen."), 0, SAME, NONE, 0, NULL },
	{ ROW("Display", GDO_TOGGLE, "Run in background", "display.background", 0, NULL,
		"On: the game keeps going while another window is in front."), SAME, SAME, NONE, 0, NULL },

	{ ROW("Graphics", GDO_CHOICE, "Frame rate", "picture.rate", 1, "Original|Monitor|Limit",
		"Monitor: as smooth as your screen goes. The game's own speed never changes."), 0, SAME, NONE, 0, NULL },
	{ ROW("Graphics", GDO_SLIDER, "Frame limit", "picture.limit", 120, "30 360 10",
		"The most frames a second."), SAME, SAME, GDO_STD_FRAME_RATE, 2, " fps" },
	{ ROW("Graphics", GDO_CHOICE, "Picture shape", "picture.shape", 0, "Original 4:3|Stretch|Expand",
		"Expand: more of the game at the sides, on any wide screen. Stretch: the original picture pulled wide."), 0, SAME, NONE, 0, NULL },
	{ ROW("Graphics", GDO_CHOICE, "HUD position", "picture.hud", 0, "Edges|16:9|4:3",
		"How far out the score, gauges and text sit on a wide screen."), SAME, SAME, GDO_STD_SHAPE, 2, NULL },
	{ ROW("Graphics", GDO_CHOICE, "Resolution", "picture.resolution", 0, "Window|Original x1|Original x2|Original x3|Original x4|Original x8",
		"Window: as sharp as your screen. Original x1: the game's own pixels."), 1, SAME, NONE, 0, NULL },
	{ ROW("Graphics", GDO_CHOICE, "Anti-aliasing", "picture.aa", 2, "Off|2x|4x|8x|16x",
		"Smooths jagged edges. Higher is smoother and works the graphics card harder."), 0, SAME, NONE, 0, NULL },
	{ ROW("Graphics", GDO_CHOICE, "Texture filter", "picture.filter", 0, "Original|Bilinear|Sharp",
		"Original: as the console drew them. Bilinear: smooth. Sharp: crisp pixels."), 0, SAME, NONE, 0, NULL },
	{ ROW("Graphics", GDO_SLIDER, "Field of view", "picture.fov", 100, "70 140 5",
		"How much the camera sees. 100 % is the game's own view."), 100, SAME, NONE, 0, " %" },
	{ ROW("Graphics", GDO_CHOICE, "Draw distance", "picture.distance", 0, "Original|Far",
		"Far: everything in full detail, all the way out."), 0, SAME, NONE, 0, NULL },
	{ ROW("Graphics", GDO_CHOICE, "Fog", "picture.fog", 0, "Original|Less|Off",
		"The haze the game hides its far distance with."), 0, SAME, NONE, 0, NULL },
	{ ROW("Graphics", GDO_TOGGLE, "Console wobble", "picture.wobble", 0, NULL,
		"On: edges jitter as they did on the console."), 1, SAME, NONE, 0, NULL },
	{ ROW("Graphics", GDO_TOGGLE, "Console pixels", "picture.pixels", 0, NULL,
		"On: the 3D picture in the console's big pixels."), 1, SAME, NONE, 0, NULL },
	{ ROW("Graphics", GDO_TOGGLE, "Console texture warp", "picture.warp", 0, NULL,
		"On: textures bend as the camera moves, as they did on the console."), 1, SAME, NONE, 0, NULL },
	{ ROW("Graphics", GDO_TOGGLE, "Console dithering", "picture.dither", 0, NULL,
		"On: the console's fine dot pattern in place of smooth colors."), 1, SAME, NONE, 0, NULL },

	{ ROW("Controls", GDO_CHOICE, "Control style", "control.style", 0, "Original|Modern",
		"Modern: full analog movement on the left stick, the camera on the right stick."), 0, SAME, NONE, 0, NULL },
	{ ROW("Controls", GDO_SLIDER, "Camera speed", "control.camspeed", 100, "20 300 10",
		"How fast the right stick turns the camera."), SAME, SAME, GDO_STD_CONTROL_STYLE, 1, " %" },
	{ ROW("Controls", GDO_TOGGLE, "Invert camera up/down", "control.inverty", 0, NULL,
		"On: pushing the right stick up looks down."), SAME, SAME, GDO_STD_CONTROL_STYLE, 1, NULL },
	{ ROW("Controls", GDO_TOGGLE, "Invert camera left/right", "control.invertx", 0, NULL,
		"On: pushing the right stick left looks right."), SAME, SAME, GDO_STD_CONTROL_STYLE, 1, NULL },
	{ ROW("Controls", GDO_SLIDER, "Stick dead zone", "control.deadzone", 15, "0 50 1",
		"How far a stick moves before the game feels it. Higher if yours drifts."), SAME, SAME, NONE, 0, " %" },
	{ ROW("Controls", GDO_CHOICE, "Rumble", "control.rumble", 2, "Off|Light|Normal|Strong",
		"How hard the controller shakes."), SAME, SAME, NONE, 0, NULL },
	{ ROW("Controls", GDO_TOGGLE, "Less input lag", "control.lesslag", 0, NULL,
		"On: the game works slightly ahead, so your buttons answer sooner. Uses more processor."), 0, 0, NONE, 0, NULL },
	{ ROW("Keyboard", GDO_KEY, "Fast-forward (hold)", "key.fastforward", 0x09, NULL,
		"Hold to run the game faster. Enter: change it."), SAME, 0, NONE, 0, NULL },
	{ ROW("Keyboard", GDO_KEY, "Rewind (hold)", "key.rewind", 0x08, NULL,
		"Hold to run the game back, with Rewind on (Saves page). Enter: change it."), SAME, 0, NONE, 0, NULL },
	{ ROW("Keyboard", GDO_KEY, "Save state", "key.savestate", 0x74, NULL,
		"Saves this exact moment to the slot picked on the Saves page. Enter: change it."), SAME, 0, NONE, 0, NULL },
	{ ROW("Keyboard", GDO_KEY, "Load state", "key.loadstate", 0x77, NULL,
		"Back to the moment in the slot picked on the Saves page. Enter: change it."), SAME, 0, NONE, 0, NULL },

	{ ROW("Game", GDO_SLIDER, "Game speed", "game.speedpercent", 100, "25 100 5",
		"Slow motion. 100 % is the game's own speed."), 100, 100, NONE, 0, " %" },
	{ ROW("Game", GDO_TOGGLE, "Skip intros", "game.skipintros", 0, NULL,
		"On: past the logos, straight to the game."), 0, SAME, NONE, 0, NULL },
	{ ROW("Game", GDO_ACTION, "Everything original", NULL, 0,
		"The picture, controls and extras all go back to the original game's way. A / Enter again: do it.",
		"One press: the game as it was. Your buttons, sound and saves stay as they are."), SAME, SAME, NONE, 0, NULL },

	{ ROW("Saves", GDO_CHOICE, "State slot", "saves.slot", 0, "1|2|3|4",
		"Which slot Save state and Load state use."), SAME, 0, NONE, 0, NULL },
	{ ROW("Saves", GDO_INFO, "In that slot", NULL, 0, NULL, NULL), SAME, 0, NONE, 0, NULL },
	{ ROW("Saves", GDO_ACTION, "Save state", NULL, 0, "That slot has a state in it. A / Enter again: save over it.",
		"Saves this exact moment. The game's own saves are never touched."), SAME, 0, NONE, 0, NULL },
	{ ROW("Saves", GDO_ACTION, "Load state", NULL, 0, "You lose what you did since then. A / Enter again: load it.",
		"Back to the moment in that slot."), SAME, 0, NONE, 0, NULL },
	{ ROW("Saves", GDO_CHOICE, "Rewind", "saves.rewind", 0, "Off|10 seconds|20 seconds|30 seconds|60 seconds",
		"How far back you can run the game by holding the rewind key."), 0, 0, NONE, 0, NULL },
	{ ROW("Saves", GDO_TOGGLE, "Autosave", "saves.autosave", 1, NULL,
		"Saves at the game's natural stopping points, beside your own saves, never over them."), SAME, SAME, NONE, 0, NULL },
	{ ROW("Saves", GDO_INFO, "Newest backup", NULL, 0, NULL, NULL), SAME, SAME, NONE, 0, NULL },
	{ ROW("Saves", GDO_ACTION, "Back up now", NULL, 0, NULL,
		"Copies every save to a dated folder."), SAME, SAME, NONE, 0, NULL },
	{ ROW("Saves", GDO_ACTION, "Restore newest backup", NULL, 0,
		"Today's saves are backed up first, then the newest backup comes back. A / Enter again: do it.",
		"Puts the saves from your newest backup back."), SAME, SAME, NONE, 0, NULL },

	{ ROW("Photo", GDO_ACTION, "Photo mode", NULL, 0, NULL,
		"The game waits, the HUD goes away, and the camera is yours."), SAME, 0, NONE, 0, NULL },

	{ ROW("Mods", GDO_TOGGLE, "Texture packs", "mods.texturepacks", 1, NULL,
		"New textures from the mods folder. Drop a pack's zip on the window to add it."), 0, SAME, NONE, 0, NULL },
	{ ROW("Mods", GDO_TOGGLE, "Music and sound packs", "mods.soundpacks", 1, NULL,
		"New music and sounds from the mods folder. Drop a pack's zip on the window to add it."), 0, SAME, NONE, 0, NULL },
	{ ROW("Mods", GDO_ACTION, "Save the game's textures", NULL, 0, NULL,
		"Writes the game's own textures out on this PC, for making a pack."), SAME, SAME, NONE, 0, NULL },
	{ ROW("Mods", GDO_ACTION, "Save the game's sounds", NULL, 0, NULL,
		"Writes the game's own music and sounds out on this PC, for making a pack."), SAME, SAME, NONE, 0, NULL },
};

static gdo_entry s_e[GDO_STD_COUNT];		/* what the menu holds: the table's row with the port's callbacks */
static unsigned s_choices[GDO_STD_COUNT];	/* the choices this game and machine can do, a bit each; 0: the usual ones */
static char s_range[GDO_STD_COUNT][40];		/* a slider's ends in this game, as its opts; "": the house's */
static const char *s_help[GDO_STD_COUNT];	/* the port's own help line; NULL: the house's */
static int s_on[GDO_STD_COUNT], s_online;
static const char *s_why[GDO_STD_COUNT];
static void (*s_original)(int);

void gdo_standard_reset(void)
{
	memset(s_on, 0, sizeof(s_on));
	memset(s_choices, 0, sizeof(s_choices));
	memset(s_range, 0, sizeof(s_range));
	memset((void *)s_help, 0, sizeof(s_help));
	memset((void *)s_why, 0, sizeof(s_why));
	s_original = NULL;
	s_online = 0;
}

static int row_of(const gdo_entry *e)
{
	return e >= s_e && e < s_e + GDO_STD_COUNT ? (int)(e - s_e) : -1;
}

/* every connected row with an original value gets it, then the port's own rows */
static void everything_original(int unused)
{
	int r;
	for (r = 0; r < GDO_STD_COUNT; r++)
		if (s_on[r] && k_std[r].orig != SAME && s_e[r].key && gdo_standard_allowed(&s_e[r], k_std[r].orig))
			gdo_set_value(&s_e[r], gdo_standard_fix(&s_e[r], k_std[r].orig));
	if (s_original)
		s_original(unused);
	gdo_note("Everything original");
}

void gdo_standard(int row, void (*changed)(int value))
{
	if (row < 0 || row >= GDO_STD_COUNT || s_on[row])
		return;
	s_e[row] = k_std[row].e;
	if (s_range[row][0])
		s_e[row].opts = s_range[row];
	if (s_help[row])
		s_e[row].help = s_help[row];
	s_e[row].changed = changed;
	if (row == GDO_STD_EVERYTHING_ORIGINAL) {
		s_original = changed;
		s_e[row].changed = everything_original;
	}
	s_on[row] = 1;
	gdo_add(&s_e[row]);
}

void gdo_standard_text(int row, const char *(*text)(void))
{
	if (row < 0 || row >= GDO_STD_COUNT || k_std[row].e.kind != GDO_INFO)
		return;
	gdo_standard(row, NULL);
	s_e[row].text = text;
}

void gdo_standard_choices(int row, unsigned choices)
{
	int before;
	if (row < 0 || row >= GDO_STD_COUNT || k_std[row].e.kind != GDO_CHOICE || s_choices[row] == choices)
		return;
	if (!s_on[row] || !gdo_started()) {
		s_choices[row] = choices;
		return;
	}
	before = gdo_standard_value(row);
	s_choices[row] = choices;
	if (gdo_standard_value(row) != before && s_e[row].changed)
		s_e[row].changed(gdo_standard_value(row));
}

void gdo_standard_range(int row, int lo, int hi)
{
	int l, h, step, before;
	if (row < 0 || row >= GDO_STD_COUNT || k_std[row].e.kind != GDO_SLIDER || sscanf(k_std[row].e.opts, "%d %d %d", &l, &h, &step) != 3)
		return;
	lo = lo < l ? l : lo;
	hi = hi > h ? h : hi;
	if (lo > hi)
		return;
	before = gdo_standard_value(row);
	snprintf(s_range[row], sizeof(s_range[row]), "%d %d %d", lo, hi, step);
	if (!s_on[row])
		return;
	s_e[row].opts = s_range[row];
	if (gdo_started() && gdo_standard_value(row) != before && s_e[row].changed)
		s_e[row].changed(gdo_standard_value(row));
}

void gdo_standard_help(int row, const char *help)
{
	if (row < 0 || row >= GDO_STD_COUNT || !help)
		return;
	s_help[row] = help;
	if (s_on[row])
		s_e[row].help = help;
}

void gdo_standard_skip(int row, const char *why)
{
	if (row >= 0 && row < GDO_STD_COUNT)
		s_why[row] = why ? why : "";
}

void gdo_standard_carry(int row, const char *old_key, const int *map, int n)
{
	const char *key;
	int v;
	if (row < 0 || row >= GDO_STD_COUNT || !old_key || (key = k_std[row].e.key) == NULL || gdo_has(key) || !gdo_has(old_key))
		return;
	v = gdo_get_int(old_key, 0);
	if (map) {
		if (v < 0 || v >= n || map[v] < 0)
			return;
		v = map[v];
	}
	gdo_set_int(key, v);
	gdo_log("options: %s = %d, from the older %s", key, v, old_key);
}

int gdo_standard_value(int row)
{
	if (row < 0 || row >= GDO_STD_COUNT || !s_on[row])
		return 0;
	return s_online && k_std[row].online != SAME ? k_std[row].online : gdo_value(&s_e[row]);
}

void gdo_set_online(int on)
{
	int r, before[GDO_STD_COUNT];
	on = on != 0;
	if (on == s_online)
		return;
	for (r = 0; r < GDO_STD_COUNT; r++)
		before[r] = gdo_standard_value(r);
	gdo_testing_online(on);	/* before the rows go: what is on goes off */
	s_online = on;
	gdo_log("options: online %d", on);
	for (r = 0; r < GDO_STD_COUNT; r++)
		if (s_on[r] && s_e[r].key && s_e[r].changed && gdo_started() && gdo_standard_value(r) != before[r])
			s_e[r].changed(gdo_standard_value(r));
	gdo_rows_changed();
}

/* --- for the menu -------------------------------------------------------------------------------------------- */
int gdo_standard_allowed(const gdo_entry *e, int choice)
{
	const int r = row_of(e);
	if (r < 0 || e->kind != GDO_CHOICE)
		return 1;
	if (!s_choices[r])	/* x8 and 16x only where the port says it has them */
		return !(r == GDO_STD_RESOLUTION && choice == 5) && !(r == GDO_STD_AA && choice == 4);
	return choice >= 0 && choice < 32 && (s_choices[r] >> choice) & 1u;
}

/* a value from settings.ini this row can have: its own, else the starting value, else the first choice there is */
int gdo_standard_fix(const gdo_entry *e, int v)
{
	const int r = row_of(e);
	int lo, hi, step, n, i;
	if (r < 0)
		return v;
	if (e->kind == GDO_TOGGLE)
		return v != 0;
	if (e->kind == GDO_SLIDER && sscanf(e->opts, "%d %d %d", &lo, &hi, &step) == 3)
		return v < lo ? lo : v > hi ? hi : v;
	if (e->kind != GDO_CHOICE)
		return v;
	n = gdo_choice_count(e);
	if (v >= 0 && v < n && gdo_standard_allowed(e, v))
		return v;
	if (r == GDO_STD_AA)	/* more than this card or game has: the most it does have */
		for (i = v >= 0 && v < n ? v : e->def; i >= 0; i--)
			if (gdo_standard_allowed(e, i))
				return i;
	if (gdo_standard_allowed(e, e->def))
		return e->def;
	for (i = 0; i < n; i++)
		if (gdo_standard_allowed(e, i))
			return i;
	return e->def;
}

int gdo_standard_hidden(const gdo_entry *e)
{
	const int r = row_of(e);
	if (r < 0)
		return 0;
	if (s_online && k_std[r].online != SAME)
		return 1;
	if (k_std[r].needs != NONE && s_on[k_std[r].needs] && gdo_standard_value(k_std[r].needs) != k_std[r].needs_value)
		return 1;
	if (gdo_host_now()->platform != GDO_PLAT_PC && (r == GDO_STD_VRR || r == GDO_STD_BACKGROUND || e->kind == GDO_KEY))
		return 1;	/* the headset and Android pace themselves, and have no keyboard */
	return r == GDO_STD_SHOW_FPS && gdo_host_now()->platform == GDO_PLAT_VR;
}

const char *gdo_standard_unit(const gdo_entry *e)
{
	const int r = row_of(e);
	return r >= 0 && k_std[r].unit ? k_std[r].unit : "";
}

/* an action that asks first; Save state only where the slot has something in it */
int gdo_standard_asks(const gdo_entry *e)
{
	const char *t;
	if (row_of(e) != GDO_STD_SAVE_STATE || !s_on[GDO_STD_SLOT_INFO] || !s_e[GDO_STD_SLOT_INFO].text)
		return 1;
	t = s_e[GDO_STD_SLOT_INFO].text();
	return !t || strcmp(t, "Empty") != 0;
}

/* where a row goes among its page's: full screen and VSync, then these in gdo.h's order, then the port's own */
int gdo_standard_rank(const gdo_entry *e)
{
	const int r = row_of(e);
	return r >= 0 ? 1 + r : 1 + GDO_STD_COUNT;
}

/* the log says which of the standard rows this game leaves out, and why, so none goes missing unseen */
void gdo_standard_report(void)
{
	int r, on = 0;
	for (r = 0; r < GDO_STD_COUNT; r++)
		on += s_on[r];
	if (!on)
		return;
	gdo_log("options: %d of %d standard rows", on, GDO_STD_COUNT);
	for (r = 0; r < GDO_STD_COUNT; r++)
		if (!s_on[r])
			gdo_log("options: no \"%s\" (%s): %s", k_std[r].e.label, k_std[r].e.page, s_why[r] ? s_why[r] : "NO REASON GIVEN");
}
