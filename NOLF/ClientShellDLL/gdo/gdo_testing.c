/* Game Or Die Options: the private Testing page (see gdo.h, gdo_house_testing).  Its values live here, in memory:
 * off at every start, never in settings.ini. */
#include <string.h>

#include "gdo.h"
#include "gdo_internal.h"
#include "gdo_testing.h"

#define PAGE "Testing"
#define MAX_KEPT 32

static int s_run, s_online;
static struct { const gdo_entry *e; int value; } s_kept[MAX_KEPT];
static int s_nkept;
static void (*s_go)(int level);
static int s_level;

static void on_level(int v) { s_level = v; }
static void on_go(int unused) { (void)unused; if (s_go) s_go(s_level); }

static const gdo_entry s_note = { PAGE, GDO_INFO, "", NULL, 0,
	"Only for testing: players never see this page. Everything is off again at the next start.", NULL, NULL, NULL };
static gdo_entry s_god = { PAGE, GDO_TOGGLE, "God mode", "testing.god", 0, NULL, "Nothing can hurt you.", NULL, NULL };
static gdo_entry s_ammo = { PAGE, GDO_TOGGLE, "Unlimited ammo", "testing.ammo", 0, NULL, "Weapons never run out.", NULL, NULL };
static gdo_entry s_weapons = { PAGE, GDO_ACTION, "All weapons", NULL, 0, NULL, "Gives you every weapon the game has, loaded.", NULL, NULL };
static gdo_entry s_skip = { PAGE, GDO_ACTION, "Skip this level", NULL, 0, NULL, "Ends this level as won and goes to the next.", NULL, NULL };
static gdo_entry s_pick = { PAGE, GDO_CHOICE, "Level", "testing.level", 0, NULL, "Pick one, then choose Go to that level.", on_level, NULL };
static const gdo_entry s_goto = { PAGE, GDO_ACTION, "Go to that level", NULL, 0, NULL, "Starts the level picked above.", on_go, NULL };

void gdo_testing_reset(void)
{
	s_run = gdo_testing_run();
	s_online = s_nkept = s_level = 0;
	s_go = NULL;
}

int gdo_testing(void)
{
	return s_run && !s_online;
}

int gdo_testing_row(const gdo_entry *e)
{
	return !strcmp(e->page, PAGE);
}

/* not on for this run: the row is never in the menu at all */
int gdo_testing_refused(const gdo_entry *e)
{
	return gdo_testing_row(e) && !s_run;
}

int gdo_testing_hidden(const gdo_entry *e)
{
	return gdo_testing_row(e) && s_online;
}

int gdo_testing_value(const gdo_entry *e)
{
	int i;
	for (i = 0; i < s_nkept; i++)
		if (s_kept[i].e == e)
			return s_kept[i].value;
	return e->def;
}

int gdo_testing_keep(const gdo_entry *e, int v)
{
	int i;
	for (i = 0; i < s_nkept && s_kept[i].e != e; i++)
		;
	if (i >= MAX_KEPT)
		return 0;
	s_kept[i].e = e;
	s_kept[i].value = v;
	if (i == s_nkept)
		s_nkept++;
	return 1;
}

/* online: every cheat that is on goes off, through its callback, and stays off after */
void gdo_testing_online(int on)
{
	int i;
	if (on && !s_online && s_run)
		for (i = 0; i < s_nkept; i++)
			if (s_kept[i].e->kind == GDO_TOGGLE && s_kept[i].value != s_kept[i].e->def)
				gdo_set_value(s_kept[i].e, s_kept[i].e->def);
	s_online = on != 0;
}

void gdo_house_testing(const gdo_testing_calls *c)
{
	if (!c || !s_run)
		return;
	gdo_log("testing: the Testing page is ON for this run (never in a player's)");
	gdo_add(&s_note);
	if ((s_god.changed = c->god) != NULL)
		gdo_add(&s_god);
	if ((s_ammo.changed = c->ammo) != NULL)
		gdo_add(&s_ammo);
	if ((s_weapons.changed = c->weapons) != NULL)
		gdo_add(&s_weapons);
	if ((s_skip.changed = c->skip) != NULL)
		gdo_add(&s_skip);
	if (c->levels && c->levels[0] && c->go) {
		s_go = c->go;
		s_pick.opts = c->levels;
		gdo_add(&s_pick);
		gdo_add(&s_goto);
	}
}
