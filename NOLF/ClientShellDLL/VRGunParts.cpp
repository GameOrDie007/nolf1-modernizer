// VRGunParts.cpp: see VRGunParts.h.

#include "stdafx.h"
#include "VRGunParts.h"

#include <string.h>

namespace VRGunParts
{
namespace
{
	struct GunDef
	{
		const char*	pszGun;
		const char*	apSlide[4];
		float		fTravel;
		const char*	apMag[6];
		float		afMid[3];	// the magazine's middle in its first part's own frame (model units)
		float		fThin;		// half its thinnest size (model units)
		bool		bAverage;	// several loose rounds: the middle is the mean of the parts
		bool		bRound;		// the "magazine" is the round itself (fired, it is gone)
	};
	// Slides from the desk measurement of the game's own animations (13 Oct 2026).
	// Magazines from the reload animations, 22 Nov 2026: the parts each gun's own
	// reload takes off and puts back, the middle and size from their vertices
	// (lod 0, mostly bound to those parts). The M79's reload moves a part that
	// carries the barrel, and the skydive SMG's moves the whole gun: neither has
	// a magazine of its own to take, so those two keep the drawn box.
	const GunDef kGuns[] = {
		{ "p38",             { "cube7", "cube8", "cyl4", 0 },                       0.29f,
			{ "cube2", "cube3", 0, 0, 0, 0 },                                { 0.034f, 0.195f, -0.096f }, 0.148f, false, false },
		{ "luger",           { "cyl7", "cyl8", 0, 0 },                              0.28f,
			{ "cube3", "cyl5_1", 0, 0, 0, 0 },                               { 0.001f, 0.170f, -0.101f }, 0.118f, false, false },
		{ "delisle",         { "Delisle_bolt2", "Delisle_bolthandle2", "cyl2", 0 }, 0.40f,
			{ "Delisle_magazine2", 0, 0, 0, 0, 0 },                          { 0.000f, 0.482f, -0.395f }, 0.206f, false, false },
		{ "sterling",        { "cyl129", 0, 0, 0 },                                 0.36f,
			{ "clip3", 0, 0, 0, 0, 0 },                                      { -0.693f, -0.117f, -0.015f }, 0.143f, false, false },
		{ "walther_smg",     { "cube54", "cyl142", 0, 0 },                          0.34f,
			{ "cube51", 0, 0, 0, 0, 0 },                                     { 0.0f, 0.0f, 0.0f }, 0.094f, false, false },
		{ "heli_machinegun", { "cube54", "cyl142", 0, 0 },                          0.34f,
			{ "cube51", 0, 0, 0, 0, 0 },                                     { 0.0f, 0.0f, 0.0f }, 0.094f, false, false },
		{ "ak47",            { "extru15_2_1", "extru16_2_1", 0, 0 },                0.21f,
			{ "extru2_2_1", 0, 0, 0, 0, 0 },                                 { 0.000f, 1.007f, 1.527f }, 0.187f, false, false },
		{ "dragunov",        { 0, 0, 0, 0 },                                        0.0f,
			{ "cube20", 0, 0, 0, 0, 0 },                                     { 0.000f, 0.229f, 0.333f }, 0.220f, false, false },
		{ "crossbow",        { 0, 0, 0, 0 },                                        0.0f,
			{ "cyl10_1", "extru13_1", 0, 0, 0, 0 },                          { -0.001f, -0.235f, 1.218f }, 0.094f, false, true },
		{ "contender",       { 0, 0, 0, 0 },                                        0.0f,
			{ "cyl6", 0, 0, 0, 0, 0 },                                       { 0.0f, -0.006f, -0.008f }, 0.042f, false, true },
		{ "speargun",        { 0, 0, 0, 0 },                                        0.0f,
			{ "spear2", 0, 0, 0, 0, 0 },                                     { 0.000f, 0.000f, 0.610f }, 0.622f, false, true },
		{ "revolver",        { 0, 0, 0, 0 },                                        0.0f,
			{ "cyl24_2", "cyl26_2", "cyl28", "cyl29", "cyl30", 0 },          { 0.0f, 0.0f, 0.0f }, 0.126f, true, false },
	};

	const GunDef* Find(const char* pszGun)
	{
		if (!pszGun || !pszGun[0]) return 0;
		for (int g = 0; g < (int)(sizeof(kGuns) / sizeof(kGuns[0])); ++g)
			if (_stricmp(kGuns[g].pszGun, pszGun) == 0) return &kGuns[g];
		return 0;
	}
}

Role RoleOf(const char* pszGun, const char* pszNode, float* pfTravel, int* pnPart)
{
	if (!pszNode || !pszNode[0]) return NONE;
	const GunDef* d = Find(pszGun);
	if (!d) return NONE;
	for (int k = 0; k < 4 && d->apSlide[k]; ++k)
		if (_stricmp(d->apSlide[k], pszNode) == 0)
		{
			if (pfTravel) *pfTravel = d->fTravel;
			return SLIDE;
		}
	for (int k = 0; k < 6 && d->apMag[k]; ++k)
		if (_stricmp(d->apMag[k], pszNode) == 0)
		{
			if (pnPart) *pnPart = k;
			return MAGAZINE;
		}
	return NONE;
}

bool HasMagazine(const char* pszGun)
{
	const GunDef* d = Find(pszGun);
	return d && d->apMag[0];
}

bool MagShape(const char* pszGun, float* pMid, float* pfThin, bool* pbAverage)
{
	const GunDef* d = Find(pszGun);
	if (!d || !d->apMag[0]) return false;
	if (pMid) { pMid[0] = d->afMid[0]; pMid[1] = d->afMid[1]; pMid[2] = d->afMid[2]; }
	if (pfThin) *pfThin = d->fThin;
	if (pbAverage) *pbAverage = d->bAverage;
	return true;
}

bool MagIsTheRound(const char* pszGun)
{
	const GunDef* d = Find(pszGun);
	return d && d->bRound;
}

}	// namespace VRGunParts
