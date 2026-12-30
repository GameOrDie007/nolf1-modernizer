/* Game Or Die Options: settings.ini (see gdo.h).  A small key = value file: blank lines and lines starting with ; or #
 * are comments; everything is kept in the order read, so the player's own notes and options this build does not know
 * stay where they were.  From SWE1R N64's settings.c (21 Oct 2026), made the house's. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gdo.h"
#include "gdo_internal.h"

#define MAX_LINES	256
#define MAX_DEFAULTS	64

typedef struct line {
	char key[64];		/* empty: a comment or a line kept as it was */
	char value[512];	/* the value, or the whole line when there is no key */
} line;

static line s_lines[MAX_LINES];
static int s_count, s_loaded, s_dirty;
static line s_defaults[MAX_DEFAULTS];
static int s_ndefault = -1;
static char s_path[1100];

void gdo_settings_reset(void)
{
	s_count = s_loaded = s_dirty = 0;
	s_ndefault = -1;
	s_path[0] = 0;
	if (gdo_host_now()->user_dir && gdo_host_now()->user_dir[0])
		snprintf(s_path, sizeof(s_path), "%ssettings.ini", gdo_host_now()->user_dir);
}

const char *gdo_settings_path(void)
{
	return s_path[0] ? s_path : NULL;
}

static char *trim(char *s)
{
	char *e;
	while (*s == ' ' || *s == '\t')
		s++;
	e = s + strlen(s);
	while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n'))
		*--e = 0;
	return s;
}

static void load(void)
{
	FILE *f;
	char buf[640];
	if (s_loaded)
		return;
	s_loaded = 1;
	if (!gdo_settings_path()) {
		gdo_log("settings: a desk run, the defaults in memory (no settings.ini)");
		return;
	}
	f = fopen(s_path, "r");
	if (!f) {	/* the first start: a file with a heading; each option adds its default as it is read */
		snprintf(s_lines[0].value, sizeof(s_lines[0].value), "; %s: Game Or Die Options. One option per line: key = value",
			gdo_host_now()->game ? gdo_host_now()->game : "Game");
		s_count = 1;
		s_dirty = 1;
		gdo_save();
		gdo_log("settings: made %s with the defaults", s_path);
		return;
	}
	while (s_count < MAX_LINES && fgets(buf, sizeof(buf), f)) {
		line *l = &s_lines[s_count++];
		char *s = trim(buf), *eq = strchr(s, '=');
		l->key[0] = 0;
		if (*s == 0 || *s == ';' || *s == '#' || !eq || eq == s) {
			snprintf(l->value, sizeof(l->value), "%s", s);
			continue;
		}
		*eq = 0;
		snprintf(l->key, sizeof(l->key), "%s", trim(s));
		snprintf(l->value, sizeof(l->value), "%s", trim(eq + 1));
	}
	fclose(f);
	gdo_log("settings: %s (%d lines)", s_path, s_count);
}

static line *find(const char *key)
{
	int i;
	load();
	for (i = 0; i < s_count; i++)
		if (s_lines[i].key[0] && !strcmp(s_lines[i].key, key))
			return &s_lines[i];
	return NULL;
}

static line *add(const char *key, const char *value)
{
	line *l;
	if (s_count >= MAX_LINES)
		return NULL;
	l = &s_lines[s_count++];
	snprintf(l->key, sizeof(l->key), "%s", key);
	snprintf(l->value, sizeof(l->value), "%s", value);
	s_dirty = 1;
	gdo_save();
	return l;
}

/* defaults.ini beside the program (a test build's, or a pack's): starting values for options settings.ini does not
 * have yet.  Once read, an option is the player's own in settings.ini, so what they change in the menu wins. */
static const char *pack_default(const char *key)
{
	int i;
	if (s_ndefault < 0) {
		char path[1100], buf[640];
		FILE *f;
		s_ndefault = 0;
		if (!gdo_settings_path() || !gdo_host_now()->exe_dir)
			return NULL;
		snprintf(path, sizeof(path), "%sdefaults.ini", gdo_host_now()->exe_dir);
		f = fopen(path, "r");
		if (!f)
			return NULL;
		while (s_ndefault < MAX_DEFAULTS && fgets(buf, sizeof(buf), f)) {
			char *s = trim(buf), *eq = strchr(s, '=');
			if (*s == 0 || *s == ';' || *s == '#' || !eq || eq == s)
				continue;
			*eq = 0;
			snprintf(s_defaults[s_ndefault].key, sizeof(s_defaults[0].key), "%s", trim(s));
			snprintf(s_defaults[s_ndefault].value, sizeof(s_defaults[0].value), "%s", trim(eq + 1));
			s_ndefault++;
		}
		fclose(f);
		gdo_log("settings: %s (%d starting values)", path, s_ndefault);
	}
	for (i = 0; i < s_ndefault; i++)
		if (!strcmp(s_defaults[i].key, key))
			return s_defaults[i].value;
	return NULL;
}

int gdo_has(const char *key)
{
	return find(key) != NULL;
}

const char *gdo_get_str(const char *key, const char *def)
{
	line *l = find(key);
	if (!l) {
		const char *pack = pack_default(key);
		l = add(key, pack ? pack : def);
	}
	return l ? l->value : def;
}

int gdo_get_int(const char *key, int def)
{
	char num[16], *end;
	const char *v;
	long n;
	snprintf(num, sizeof(num), "%d", def);
	v = gdo_get_str(key, num);
	n = strtol(v, &end, 10);
	return end != v ? (int)n : def;	/* not a number: the default */
}

void gdo_set_str(const char *key, const char *value)
{
	line *l = find(key);
	if (!l)
		add(key, value);
	else if (strcmp(l->value, value)) {
		snprintf(l->value, sizeof(l->value), "%s", value);
		s_dirty = 1;
		gdo_save();
	}
}

void gdo_set_int(const char *key, int value)
{
	char num[16];
	snprintf(num, sizeof(num), "%d", value);
	gdo_set_str(key, num);
}

int gdo_item(int i, const char **key, const char **value)
{
	int j;
	load();
	for (j = 0; j < s_count; j++)
		if (s_lines[j].key[0] && i-- == 0) {
			*key = s_lines[j].key;
			*value = s_lines[j].value;
			return 1;
		}
	return 0;
}

void gdo_save(void)
{
	char tmp[1110];
	FILE *f;
	int i, swap = 0;
	if (!s_dirty || !gdo_settings_path())
		return;
	f = fopen(s_path, "w");
	if (!f) {	/* a copy someone else put there may not be the game's to write; the folder is: write anew and swap */
		snprintf(tmp, sizeof(tmp), "%s.tmp", s_path);
		f = fopen(tmp, "w");
		swap = f != NULL;
	}
	if (!f) {
		gdo_log("settings: cannot write %s", s_path);
		return;
	}
	for (i = 0; i < s_count; i++) {
		if (s_lines[i].key[0])
			fprintf(f, "%s = %s\n", s_lines[i].key, s_lines[i].value);
		else
			fprintf(f, "%s\n", s_lines[i].value);
	}
	fclose(f);
	if (swap) {
		remove(s_path);
		if (rename(tmp, s_path)) {
			gdo_log("settings: cannot write %s (nor put a new one in its place)", s_path);
			return;
		}
		gdo_log("settings: %s written anew (the old copy was not the game's to write)", s_path);
	}
	s_dirty = 0;
}
