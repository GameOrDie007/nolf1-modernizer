/* The private Testing page for test builds (23 Dec 2026: level skips and cheats such as god mode and unlimited ammo):
 * is it on for this run?  By itself, with nothing else of the menu's, so a game with its own Options
 * menu (or a mod's DLL, C or C++) can ask too.  His Workbench turns it on, one of these ways:
 *
 *   PC          the environment variable GAMEORDIE_TESTING is 1, for the games it starts itself.
 *   PC, Steam   a game that Steam starts never sees that variable, so the Workbench also writes a time (seconds since 1970)
 *               a few minutes ahead into %LOCALAPPDATA%\Game Or Die\testing-until.txt.  On while that time has not come; a
 *               time more than an hour ahead is not believed, so a file left behind does nothing.
 *   Quest       the system property debug.gameordie.testing is 1, set over adb; gone when the headset restarts.
 *   Steam Frame every start there is a fresh Android, so the property is lost: a file gameordie-testing.txt holding 1 in the
 *               app's own files folder (/sdcard/Android/data/<package>/files/); gone when the app is uninstalled.
 *
 * Ask once at start and keep the answer.  Off means nothing of the page exists: no row, no key, no cheat code reached. */
#ifndef GDO_TESTING_H
#define GDO_TESTING_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996)	/* getenv, fopen */
#endif

/* the number a small file starts with, 0 with no such file */
static inline long long gdo_testing_number(const char *path)
{
	char b[32];
	size_t n;
	FILE *f = fopen(path, "rb");
	if (!f)
		return 0;
	n = fread(b, 1, sizeof(b) - 1, f);
	fclose(f);
	b[n] = 0;
	return strtoll(b, NULL, 10);
}

static inline int gdo_testing_run(void)
{
	const char *v = getenv("GAMEORDIE_TESTING");
	char path[600];
	if (v && v[0] == '1' && !v[1])
		return 1;
#ifdef _WIN32
	v = getenv("LOCALAPPDATA");
	if (v && v[0] && strlen(v) < 500) {
		long long until, now = (long long)time(NULL);
		snprintf(path, sizeof(path), "%s\\Game Or Die\\testing-until.txt", v);
		until = gdo_testing_number(path);
		return until > now && until - now <= 3600;
	}
#endif
#ifdef __ANDROID__
	{
		char p[PROP_VALUE_MAX] = "", name[256] = "";
		FILE *f;
		if (__system_property_get("debug.gameordie.testing", p) > 0 && p[0] == '1' && !p[1])
			return 1;
		f = fopen("/proc/self/cmdline", "rb");	/* the app's package, ":name" after it in a second process */
		if (f) {
			name[fread(name, 1, sizeof(name) - 1, f)] = 0;
			fclose(f);
			name[strcspn(name, ":")] = 0;
			snprintf(path, sizeof(path), "/sdcard/Android/data/%s/files/gameordie-testing.txt", name);
			return name[0] && gdo_testing_number(path) == 1;
		}
	}
#endif
	(void)path;
	return 0;
}

#ifdef _MSC_VER
#pragma warning(pop)
#endif

#endif
