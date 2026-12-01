// ----------------------------------------------------------------------- //
//
// MODULE  : VRNav.cpp
//
// PURPOSE : AI navigation built from a multiplayer map's own geometry
//
// The AI walks only inside AIVolumes, boxes a level designer drew over the
// floor. The multiplayer maps have almost none that are floor: what they have
// are thin ledge and stairs strips for the player's movement (of 37 maps only
// Club Dead has plain ones, 12 of 68). So the bots (VRBots.cpp) could see and
// shoot but never walk.
//
// This builds the boxes when the map loads, from the world itself, with the
// engine's own ray casts - nothing is shipped per map and it works for any map:
//
//   1. A grid of columns 32 units apart over the world box. Down each column,
//      every upward-facing surface with headroom for a standing character and
//      no wall within 16 units is a floor cell.
//   2. Two neighbouring cells join if the step between them is small and two
//      level rays between them (at knee and chest height) hit nothing.
//   3. Only the cells joined to a start point are kept: that drops roof tops,
//      wall tops and the outside of the level.
//   4. The kept cells are merged into rectangles of nearly level floor, and
//      each rectangle becomes a thin box at floor height, like the designers'.
//   5. Two boxes are neighbours only where a joined pair of cells crosses
//      between them (VRNav_Linked) - touching is not enough across a wall.
//
// The map's own volumes stay as they are; the generated boxes are added after
// them (CAIVolumeMgr::Init).
//
// ----------------------------------------------------------------------- //

#include "stdafx.h"
#include "VRNav.h"
#include "GameServerShell.h"
#include "CVarTrack.h"
#include "ServerUtilities.h"
#include "CRC32.h"
#include "VolumeBrush.h"
#include <vector>
#include <algorithm>
#include <stdio.h>
#include <direct.h>

static const LTFLOAT	kCell		= 32.0f;	// grid spacing, on all but the largest maps
static const int		kMaxColumns	= 600;		// per side; a larger map gets a wider spacing
static const LTFLOAT	kHeadroom	= 110.0f;	// a standing character is 106 tall
static const LTFLOAT	kWall		= 16.0f;	// clear space around a cell's centre
static const LTFLOAT	kStep		= 20.0f;	// highest step between joined cells
static const LTFLOAT	kStairs		= 40.0f;	// ... or this, with a step halfway (stairs)
static const LTFLOAT	kBand		= 24.0f;	// most height spread inside one box
static const LTFLOAT	kMinNormalY	= 0.7f;		// steeper than ~45 degrees is wall
static const int		kMaxFloors	= 6;		// per column
static const int		kMaxBoxSide	= 16;		// cells; keeps box and neighbour counts down

enum { DIR_PX, DIR_NX, DIR_PZ, DIR_NZ };

struct NavCell
{
	LTFLOAT	h;
	int		nbr[4];		// joined neighbour cell per direction, -1 if none
	int		comp;		// connected component
	int		box;		// box it was merged into, -1 if none
};

struct NavBox
{
	LTVector vMin, vMax;
	int		 nArea;		// the cells' connected component
};

static std::vector<NavCell>				s_aCells;
static std::vector<int>					s_aColStart;	// per column: first cell; s_aColStart[c+1] ends it
static std::vector<NavBox>				s_aBoxes;
static std::vector<std::pair<int,int> >	s_aLinks;		// sorted, first < second
static int		s_nx = 0, s_nz = 0;
static LTFLOAT	s_fCell = kCell;
static int		s_nMainArea = -1;
static int		s_iFirstVolume = 0;	// index of box 0 in the AI volume manager
static LTFLOAT	s_x0 = 0.0f, s_z0 = 0.0f;
static CVarTrack s_vtNav;

// ----------------------------------------------------------------------- //

// What a ray stops on: the world, and solid world models and props. Not
// characters (they move), not doors (they open), not pickups or volumes (not
// solid, IGNORE_NONSOLID drops those).
static LTBOOL RayFilter(HOBJECT hObj, void*)
{
	if (!hObj) return LTFALSE;
	if (IsCharacter(hObj)) return LTFALSE;
	if (IsKindOf(hObj, "Door")) return LTFALSE;
	return LTTRUE;
}

static LTBOOL Ray(const LTVector& vFrom, const LTVector& vTo, IntersectInfo& ii)
{
	IntersectQuery q;
	q.m_From = vFrom;
	q.m_To = vTo;
	q.m_Flags = INTERSECT_OBJECTS | IGNORE_NONSOLID;
	q.m_FilterFn = RayFilter;
	return g_pLTServer->IntersectSegment(&q, &ii);
}

static LTBOOL Clear(const LTVector& vFrom, const LTVector& vTo)
{
	IntersectInfo ii;
	return !Ray(vFrom, vTo, ii);
}

// OPEN AIR, NOT INSIDE A BRUSH. A ray that starts inside solid meets no face
// (it sees only backs), so every Clear() test passed for a "floor" that was
// the top of a brush buried in a ceiling slab or a wall: cells inside the
// level's solid, joined to each other and, at their edges, to real floors.
// Bots walked into them and stood in the ceiling, firing down (headset and
// desk, 25 Nov). The engine knows which side of the world a point is on.
static LTBOOL OpenAir(LTFLOAT x, LTFLOAT y, LTFLOAT z)
{
	LTVector v(x, y, z);
	return g_pLTServer->Common()->GetPointStatus(&v) == LT_INSIDE;
}

static LTVector ColumnCentre(int ix, int iz)
{
	return LTVector(s_x0 + (ix + 0.5f) * s_fCell, 0.0f, s_z0 + (iz + 0.5f) * s_fCell);
}

static int ColumnOf(int ix, int iz) { return iz * s_nx + ix; }

// NO FLOOR WHERE THE MAP KILLS. Castle guards its out-of-bounds corners with
// volumes named CHEATERS that do 500 damage, and the first bots walked into
// them; water drowns them too. Every volume that hurts, and every liquid or
// bottomless one, is a place no floor cell may be.
//
// TWO TESTS, measured on Castle. A liquid is tested by the engine's own
// containers at the point: its bounding box is not its shape, and the water's
// boxes took in the bridges and a third of the floor. A volume that DAMAGES is
// tested by its bounding box: the engine's container query never reports the
// CHEATERS volumes, and every bot that died to one died inside its box.
static std::vector<HOBJECT> s_aHazards;		// liquids etc., by shape
static std::vector<NavBox>  s_aHurtBoxes;	// damage volumes, by box

static void FindHazards()
{
	s_aHazards.clear();
	s_aHurtBoxes.clear();
	static const char* aszDeadly[] = { "Water", "CorrosiveFluid", "FreezingWater", "PoisonGas", "Electricity", "EndlessFall" };
	HCLASS hVolume = g_pLTServer->GetClass("VolumeBrush");
	for (int nPass = 0; nPass < 2; nPass++)
	{
		HOBJECT hObj = LTNULL;
		while ((hObj = nPass ? g_pLTServer->GetNextInactiveObject(hObj) : g_pLTServer->GetNextObject(hObj)) != LTNULL)
		{
			if (!g_pLTServer->IsKindOf(g_pLTServer->GetObjectClass(hObj), hVolume)) continue;
			VolumeBrush* pVol = (VolumeBrush*)g_pLTServer->HandleToObject(hObj);
			LTBOOL bDeadly = pVol && pVol->GetDamage() > 0.0f;
			for (int k = 0; k < (int)(sizeof(aszDeadly) / sizeof(aszDeadly[0])) && !bDeadly; k++)
				bDeadly = IsKindOf(hObj, aszDeadly[k]);
			if (bDeadly)
			{
				LTVector vC, vD;
				g_pLTServer->GetObjectPos(hObj, &vC);
				g_pLTServer->GetObjectDims(hObj, &vD);
				if (pVol && pVol->GetDamage() > 0.0f)
				{
					NavBox box;
					box.vMin = vC - vD;
					box.vMax = vC + vD;
					box.nArea = -1;
					s_aHurtBoxes.push_back(box);
				}
				else
				{
					s_aHazards.push_back(hObj);
				}
				char szName[64];
				g_pLTServer->GetObjectName(hObj, szName, sizeof(szName));
				LTVector vPos, vDims;
				g_pLTServer->GetObjectPos(hObj, &vPos);
				g_pLTServer->GetObjectDims(hObj, &vDims);
				g_pLTServer->CPrint("VRNav: hazard %s at (%.0f, %.0f, %.0f) half size (%.0f, %.0f, %.0f), damage %.0f", szName,
					vPos.x, vPos.y, vPos.z, vDims.x, vDims.y, vDims.z, pVol ? pVol->GetDamage() : -1.0f);
			}
		}
	}
	std::sort(s_aHazards.begin(), s_aHazards.end());
}

// A character standing on a floor at (x, h, z) would be in a hazard: at the
// feet, the waist, or a step to any side at the feet.
static LTBOOL InHazard(LTFLOAT x, LTFLOAT h, LTFLOAT z)
{
	for (int i = 0; i < (int)s_aHurtBoxes.size(); i++)
	{
		const NavBox& b = s_aHurtBoxes[i];
		if (x + kWall >= b.vMin.x && x - kWall <= b.vMax.x && z + kWall >= b.vMin.z && z - kWall <= b.vMax.z &&
			h + kHeadroom >= b.vMin.y && h <= b.vMax.y)
			return LTTRUE;
	}
	if (s_aHazards.empty()) return LTFALSE;
	const LTVector av[] = {
		LTVector(x, h + 4.0f, z), LTVector(x, h + 50.0f, z),
		LTVector(x + kWall, h + 4.0f, z), LTVector(x - kWall, h + 4.0f, z),
		LTVector(x, h + 4.0f, z + kWall), LTVector(x, h + 4.0f, z - kWall) };
	for (int p = 0; p < 6; p++)
	{
		HOBJECT ahIn[16];
		LTVector v = av[p];
		uint32 n = g_pLTServer->GetPointContainers(&v, ahIn, 16);
		for (uint32 i = 0; i < n && i < 16; i++)
			if (std::binary_search(s_aHazards.begin(), s_aHazards.end(), ahIn[i])) return LTTRUE;
	}
	return LTFALSE;
}

// ----------------------------------------------------------------------- //

// Every floor down one column, highest first.
static int ScanColumn(const LTVector& vC, LTFLOAT fTop, LTFLOAT fBottom, LTFLOAT* afFloors)
{
	int nFloors = 0;
	LTFLOAT y = fTop;
	for (int nRay = 0; nRay < kMaxFloors * 3 && nFloors < kMaxFloors && y > fBottom; nRay++)
	{
		IntersectInfo ii;
		if (!Ray(LTVector(vC.x, y, vC.z), LTVector(vC.x, fBottom, vC.z), ii)) break;

		LTFLOAT h = ii.m_Point.y;
		if (ii.m_Plane.m_Normal.y >= kMinNormalY)
		{
			LTBOOL bOk = OpenAir(vC.x, h + 8.0f, vC.z) && OpenAir(vC.x, h + 53.0f, vC.z)
				&& OpenAir(vC.x, h + kHeadroom - 8.0f, vC.z)
				&& Clear(LTVector(vC.x, h + 1.0f, vC.z), LTVector(vC.x, h + kHeadroom, vC.z));
			LTFLOAT yWall = h + 36.0f;
			if (bOk) bOk = Clear(LTVector(vC.x, yWall, vC.z), LTVector(vC.x + kWall, yWall, vC.z));
			if (bOk) bOk = Clear(LTVector(vC.x, yWall, vC.z), LTVector(vC.x - kWall, yWall, vC.z));
			if (bOk) bOk = Clear(LTVector(vC.x, yWall, vC.z), LTVector(vC.x, yWall, vC.z + kWall));
			if (bOk) bOk = Clear(LTVector(vC.x, yWall, vC.z), LTVector(vC.x, yWall, vC.z - kWall));
			if (bOk && !InHazard(vC.x, h, vC.z)) afFloors[nFloors++] = h;
		}

		// On down past this surface. A ray that starts inside a floor brush
		// meets its underside (facing down, so not a floor) or nothing, and
		// goes on to the floor below either way.
		y = h - 1.0f;
	}
	return nFloors;
}

// The cell in column iCol whose floor is nearest h and within fMax of it, or -1.
static int CellNear(int iCol, LTFLOAT h, LTFLOAT fMax)
{
	int iBest = -1;
	LTFLOAT fBest = fMax + 1.0f;
	for (int c = s_aColStart[iCol]; c < s_aColStart[iCol + 1]; c++)
	{
		LTFLOAT d = (LTFLOAT)fabs(s_aCells[c].h - h);
		if (d <= fMax && d < fBest) { fBest = d; iBest = c; }
	}
	return iBest;
}

// STAIRS rise faster than kStep per cell. Between two cells up to kStairs
// apart in height, a floor halfway that splits the rise into two small steps
// makes them joined.
static LTBOOL StepHalfway(const LTVector& a, LTFLOAT ha, const LTVector& b, LTFLOAT hb)
{
	LTFLOAT hLo = Min<LTFLOAT>(ha, hb), hHi = Max<LTFLOAT>(ha, hb);
	LTVector m = (a + b) * 0.5f;
	IntersectInfo ii;
	if (!Ray(LTVector(m.x, hHi + 40.0f, m.z), LTVector(m.x, hLo - 8.0f, m.z), ii)) return LTFALSE;
	if (ii.m_Plane.m_Normal.y < kMinNormalY) return LTFALSE;
	LTFLOAT hm = ii.m_Point.y;
	return (hm - hLo) <= kStep + 0.5f && (hHi - hm) <= kStep + 0.5f;
}

static void JoinIfWalkable(int iCell, int iCol, int ixN, int izN, int nDir, int nBack)
{
	if (ixN < 0 || izN < 0 || ixN >= s_nx || izN >= s_nz) return;
	int iColN = ColumnOf(ixN, izN);
	int iN = CellNear(iColN, s_aCells[iCell].h, kStairs);
	if (iN < 0) return;

	int ix = iCol % s_nx, iz = iCol / s_nx;
	LTVector a = ColumnCentre(ix, iz), b = ColumnCentre(ixN, izN);
	LTFLOAT hTop = Max<LTFLOAT>(s_aCells[iCell].h, s_aCells[iN].h);

	if (fabs(s_aCells[iCell].h - s_aCells[iN].h) > kStep && !StepHalfway(a, s_aCells[iCell].h, b, s_aCells[iN].h)) return;

	a.y = b.y = hTop + 24.0f;
	if (!OpenAir((a.x + b.x) * 0.5f, hTop + 24.0f, (a.z + b.z) * 0.5f)) return;
	if (!OpenAir((a.x + b.x) * 0.5f, hTop + 60.0f, (a.z + b.z) * 0.5f)) return;
	if (!Clear(a, b)) return;
	a.y = b.y = hTop + 60.0f;
	if (!Clear(a, b)) return;

	s_aCells[iCell].nbr[nDir] = iN;
	s_aCells[iN].nbr[nBack] = iCell;
}

// ----------------------------------------------------------------------- //

static void MarkComponents()
{
	int nComp = 0;
	std::vector<int> stack;
	for (int i = 0; i < (int)s_aCells.size(); i++)
	{
		if (s_aCells[i].comp >= 0) continue;
		stack.clear();
		stack.push_back(i);
		s_aCells[i].comp = nComp;
		while (!stack.empty())
		{
			int c = stack.back();
			stack.pop_back();
			for (int d = 0; d < 4; d++)
			{
				int n = s_aCells[c].nbr[d];
				if (n >= 0 && s_aCells[n].comp < 0)
				{
					s_aCells[n].comp = nComp;
					stack.push_back(n);
				}
			}
		}
		nComp++;
	}
}

// The components a start point stands in. Without any start points every
// component of a fair size is kept.
static void KeepReachable(std::vector<char>& abKeep, int& nSeeds)
{
	int nComps = 0;
	for (int i = 0; i < (int)s_aCells.size(); i++) nComps = Max<int>(nComps, s_aCells[i].comp + 1);
	abKeep.assign(nComps, 0);
	nSeeds = 0;

	ObjArray <HOBJECT, MAX_OBJECT_ARRAY_SIZE> objArray;
	g_pLTServer->FindNamedObjects("GameStartPoint", objArray);
	for (int i = 0; i < (int)objArray.NumObjects(); i++)
	{
		LTVector vPos;
		g_pLTServer->GetObjectPos(objArray.GetObject(i), &vPos);
		int ix = (int)floor((vPos.x - s_x0) / s_fCell), iz = (int)floor((vPos.z - s_z0) / s_fCell);
		if (ix < 0 || iz < 0 || ix >= s_nx || iz >= s_nz) continue;

		// The highest floor at or below the point, within a fall of 200.
		int iCol = ColumnOf(ix, iz), iBest = -1;
		for (int c = s_aColStart[iCol]; c < s_aColStart[iCol + 1]; c++)
		{
			LTFLOAT h = s_aCells[c].h;
			if (h <= vPos.y + 16.0f && h >= vPos.y - 200.0f && (iBest < 0 || h > s_aCells[iBest].h)) iBest = c;
		}
		if (iBest >= 0) { abKeep[s_aCells[iBest].comp] = 1; nSeeds++; }
	}

	if (!nSeeds)
	{
		std::vector<int> aSize(nComps, 0);
		for (int i = 0; i < (int)s_aCells.size(); i++) aSize[s_aCells[i].comp]++;
		for (int c = 0; c < nComps; c++) abKeep[c] = aSize[c] >= 40;
	}
}

// Rectangles of joined, nearly level, kept cells, growing +x then +z.
static void MergeBoxes(const std::vector<char>& abKeep)
{
	for (int iz = 0; iz < s_nz; iz++)
	{
		for (int ix = 0; ix < s_nx; ix++)
		{
			int iCol = ColumnOf(ix, iz);
			for (int c = s_aColStart[iCol]; c < s_aColStart[iCol + 1]; c++)
			{
				NavCell& start = s_aCells[c];
				if (start.box >= 0 || !abKeep[start.comp]) continue;

				LTFLOAT h0 = start.h;
				std::vector<int> row;
				row.push_back(c);
				while ((int)row.size() < kMaxBoxSide)
				{
					int n = s_aCells[row.back()].nbr[DIR_PX];
					if (n < 0 || s_aCells[n].box >= 0 || fabs(s_aCells[n].h - h0) > kBand) break;
					row.push_back(n);
				}

				std::vector<int> all(row);
				int nRows = 1;
				while (nRows < kMaxBoxSide)
				{
					std::vector<int> next;
					for (int k = 0; k < (int)row.size(); k++)
					{
						int n = s_aCells[row[k]].nbr[DIR_PZ];
						if (n < 0 || s_aCells[n].box >= 0 || fabs(s_aCells[n].h - h0) > kBand) break;
						if (k > 0 && s_aCells[next.back()].nbr[DIR_PX] != n) break;
						next.push_back(n);
					}
					if (next.size() != row.size()) break;
					all.insert(all.end(), next.begin(), next.end());
					row.swap(next);
					nRows++;
				}

				int iBox = (int)s_aBoxes.size();
				LTFLOAT hLo = h0, hHi = h0;
				for (int k = 0; k < (int)all.size(); k++)
				{
					s_aCells[all[k]].box = iBox;
					hLo = Min<LTFLOAT>(hLo, s_aCells[all[k]].h);
					hHi = Max<LTFLOAT>(hHi, s_aCells[all[k]].h);
				}

				NavBox box;
				box.nArea = start.comp;
				box.vMin = LTVector(s_x0 + ix * s_fCell, hLo - 8.0f, s_z0 + iz * s_fCell);
				box.vMax = LTVector(s_x0 + (ix + (int)row.size()) * s_fCell, hHi + 8.0f, s_z0 + (iz + nRows) * s_fCell);
				s_aBoxes.push_back(box);
			}
		}
	}
}

static void BuildLinks()
{
	for (int i = 0; i < (int)s_aCells.size(); i++)
	{
		int a = s_aCells[i].box;
		if (a < 0) continue;
		for (int d = 0; d < 4; d++)
		{
			int n = s_aCells[i].nbr[d];
			if (n < 0) continue;
			int b = s_aCells[n].box;
			if (b < 0 || b == a) continue;
			s_aLinks.push_back(std::make_pair(Min<int>(a, b), Max<int>(a, b)));
		}
	}
	std::sort(s_aLinks.begin(), s_aLinks.end());
	s_aLinks.erase(std::unique(s_aLinks.begin(), s_aLinks.end()), s_aLinks.end());
}

// ----------------------------------------------------------------------- //

// THE SAVED NAVIGATION. Building it is a quarter of a second on most maps
// and 17 on the largest (Castle), every time the map loads, so each map's
// result is kept in VRNav\<fingerprint>.nav beside the game. The fingerprint
// is the world box and the start points: the map's name is not set yet when
// the volumes are built, and these differ between any two maps.

static const uint32 kCacheMagic = 0x314E5256;	// "VRN1"
static const uint32 kCacheVersion = 8;			// bump when the generator changes

static uint32 MapFingerprint(const LTVector& vMin, const LTVector& vMax)
{
	std::vector<LTFLOAT> a;
	a.push_back(vMin.x); a.push_back(vMin.y); a.push_back(vMin.z);
	a.push_back(vMax.x); a.push_back(vMax.y); a.push_back(vMax.z);
	ObjArray <HOBJECT, MAX_OBJECT_ARRAY_SIZE> objArray;
	g_pLTServer->FindNamedObjects("GameStartPoint", objArray);
	for (int i = 0; i < (int)objArray.NumObjects(); i++)
	{
		LTVector v;
		g_pLTServer->GetObjectPos(objArray.GetObject(i), &v);
		a.push_back(v.x); a.push_back(v.y); a.push_back(v.z);
	}
	return CRC32::CalcDataCRC(&a[0], (uint32)(a.size() * sizeof(LTFLOAT)));
}

static void CachePath(uint32 nKey, char* szPath)
{
	sprintf(szPath, "VRNav\\%08X.nav", nKey);
}

static LTBOOL LoadCache(uint32 nKey)
{
	char szPath[64];
	CachePath(nKey, szPath);
	FILE* f = fopen(szPath, "rb");
	if (!f) return LTFALSE;

	uint32 hdr[5] = { 0 };
	LTBOOL bOk = fread(hdr, sizeof(hdr), 1, f) == 1 && hdr[0] == kCacheMagic && hdr[1] == kCacheVersion && hdr[2] == nKey;
	if (bOk)
	{
		s_aBoxes.resize(hdr[3]);
		s_aLinks.resize(hdr[4]);
		bOk = (hdr[3] == 0 || fread(&s_aBoxes[0], sizeof(NavBox), hdr[3], f) == hdr[3]) &&
			  (hdr[4] == 0 || fread(&s_aLinks[0], sizeof(s_aLinks[0]), hdr[4], f) == hdr[4]) &&
			  fread(&s_nMainArea, sizeof(s_nMainArea), 1, f) == 1;
	}
	fclose(f);
	if (!bOk) { s_aBoxes.clear(); s_aLinks.clear(); s_nMainArea = -1; }
	return bOk;
}

static void SaveCache(uint32 nKey)
{
	_mkdir("VRNav");
	char szPath[64];
	CachePath(nKey, szPath);
	FILE* f = fopen(szPath, "wb");
	if (!f) return;
	uint32 hdr[5] = { kCacheMagic, kCacheVersion, nKey, (uint32)s_aBoxes.size(), (uint32)s_aLinks.size() };
	fwrite(hdr, sizeof(hdr), 1, f);
	if (!s_aBoxes.empty()) fwrite(&s_aBoxes[0], sizeof(NavBox), s_aBoxes.size(), f);
	if (!s_aLinks.empty()) fwrite(&s_aLinks[0], sizeof(s_aLinks[0]), s_aLinks.size(), f);
	fwrite(&s_nMainArea, sizeof(s_nMainArea), 1, f);
	fclose(f);
}

int VRNav_Generate(int iFirstVolume)
{
	s_iFirstVolume = iFirstVolume;
	s_aCells.clear();
	s_aColStart.clear();
	s_aBoxes.clear();
	s_aLinks.clear();
	s_nMainArea = -1;

	if (!g_pGameServerShell || g_pGameServerShell->GetGameType() == SINGLE) return 0;
	if (!s_vtNav.IsInitted()) s_vtNav.Init(g_pLTServer, "VRNav", LTNULL, 1.0f);
	if (s_vtNav.GetFloat() == 0.0f) return 0;

	DWORD tStart = GetTickCount();

	LTVector vMin, vMax;
	if (g_pLTServer->GetWorldBox(vMin, vMax) != LT_OK) return 0;

	uint32 nKey = MapFingerprint(vMin, vMax);
	if (LoadCache(nKey))
	{
		g_pLTServer->CPrint("VRNav: %d boxes, %d links from VRNav\\%08X.nav; %lu ms", (int)s_aBoxes.size(), (int)s_aLinks.size(), nKey, GetTickCount() - tStart);
		return (int)s_aBoxes.size();
	}

	s_x0 = vMin.x;
	s_z0 = vMin.z;
	// THE LARGEST MAPS (Highlands, Blizzard, Beaujolais, Great Wall: 19000 to
	// 39000 units across) would need over 600 columns a side at 32 units, so
	// their spacing widens to keep 600, in steps of 8. Open ground, so a coarser
	// grid loses little.
	LTFLOAT fExtent = Max<LTFLOAT>(vMax.x - vMin.x, vMax.z - vMin.z);
	s_fCell = kCell;
	if (fExtent / s_fCell > kMaxColumns) s_fCell = (LTFLOAT)(8 * (int)ceil(fExtent / kMaxColumns / 8.0f));
	s_nx = (int)ceil((vMax.x - vMin.x) / s_fCell);
	s_nz = (int)ceil((vMax.z - vMin.z) / s_fCell);
	if (s_nx <= 0 || s_nz <= 0 || s_nx * s_nz > (kMaxColumns + 1) * (kMaxColumns + 1))
	{
		g_pLTServer->CPrint("VRNav: world box %.0f x %.0f is out of range, no navigation", vMax.x - vMin.x, vMax.z - vMin.z);
		return 0;
	}

	// 1. Floors.
	FindHazards();
	s_aColStart.reserve(s_nx * s_nz + 1);
	for (int iz = 0; iz < s_nz; iz++)
	{
		for (int ix = 0; ix < s_nx; ix++)
		{
			s_aColStart.push_back((int)s_aCells.size());
			LTFLOAT afFloors[kMaxFloors];
			int n = ScanColumn(ColumnCentre(ix, iz), vMax.y + 16.0f, vMin.y - 16.0f, afFloors);
			for (int f = 0; f < n; f++)
			{
				NavCell cell;
				cell.h = afFloors[f];
				cell.nbr[0] = cell.nbr[1] = cell.nbr[2] = cell.nbr[3] = -1;
				cell.comp = -1;
				cell.box = -1;
				s_aCells.push_back(cell);
			}
		}
	}
	s_aColStart.push_back((int)s_aCells.size());
	DWORD tFloors = GetTickCount();

	// 2. Joins, each pair once (+x and +z).
	for (int iz = 0; iz < s_nz; iz++)
	{
		for (int ix = 0; ix < s_nx; ix++)
		{
			int iCol = ColumnOf(ix, iz);
			for (int c = s_aColStart[iCol]; c < s_aColStart[iCol + 1]; c++)
			{
				JoinIfWalkable(c, iCol, ix + 1, iz, DIR_PX, DIR_NX);
				JoinIfWalkable(c, iCol, ix, iz + 1, DIR_PZ, DIR_NZ);
			}
		}
	}
	DWORD tJoins = GetTickCount();

	// 3. Reachable from a start point.
	MarkComponents();
	std::vector<char> abKeep;
	int nSeeds = 0;
	KeepReachable(abKeep, nSeeds);
	int nKept = 0, nKeptComps = 0;
	for (int i = 0; i < (int)s_aCells.size(); i++) if (abKeep[s_aCells[i].comp]) nKept++;
	for (int c = 0; c < (int)abKeep.size(); c++) if (abKeep[c]) nKeptComps++;

	// 4 and 5.
	MergeBoxes(abKeep);
	BuildLinks();

	{
		std::vector<int> aSize(abKeep.size(), 0);
		for (int i = 0; i < (int)s_aCells.size(); i++) if (abKeep[s_aCells[i].comp]) aSize[s_aCells[i].comp]++;
		s_nMainArea = -1;
		for (int c = 0; c < (int)aSize.size(); c++) if (aSize[c] && (s_nMainArea < 0 || aSize[c] > aSize[s_nMainArea])) s_nMainArea = c;
	}

	g_pLTServer->CPrint("VRNav: %d x %d columns, %d floor cells, %d kept in %d separate areas (%d start points), %d boxes, %d links; %lu ms (floors %lu, joins %lu)",
		s_nx, s_nz, (int)s_aCells.size(), nKept, nKeptComps, nSeeds, (int)s_aBoxes.size(), (int)s_aLinks.size(),
		GetTickCount() - tStart, tFloors - tStart, tJoins - tFloors);

	SaveCache(nKey);

	// The cells are only needed to build the boxes.
	std::vector<NavCell>().swap(s_aCells);
	std::vector<int>().swap(s_aColStart);

	return (int)s_aBoxes.size();
}

int VRNav_AreaOfVolume(int iVolume)
{
	int i = iVolume - s_iFirstVolume;
	return (i >= 0 && i < (int)s_aBoxes.size()) ? s_aBoxes[i].nArea : -1;
}

void VRNav_HazardAt(const LTVector& vPos, LTBOOL& bByShape, LTBOOL& bByBox)
{
	if (s_aHazards.empty() && s_aHurtBoxes.empty()) FindHazards();
	LTFLOAT h = vPos.y - 53.0f;
	bByShape = InHazard(vPos.x, h, vPos.z);
	bByBox = LTFALSE;
	for (int i = 0; i < (int)s_aHurtBoxes.size() && !bByBox; i++)
	{
		const NavBox& b = s_aHurtBoxes[i];
		bByBox = vPos.x >= b.vMin.x && vPos.x <= b.vMax.x && vPos.y >= b.vMin.y && vPos.y <= b.vMax.y &&
				 vPos.z >= b.vMin.z && vPos.z <= b.vMax.z;
	}
}

int VRNav_MainArea()
{
	return s_nMainArea;
}

void VRNav_GetBox(int i, LTVector& vMin, LTVector& vMax)
{
	if (i < 0 || i >= (int)s_aBoxes.size()) { vMin.Init(); vMax.Init(); return; }
	vMin = s_aBoxes[i].vMin;
	vMax = s_aBoxes[i].vMax;
}

LTBOOL VRNav_Linked(int iA, int iB)
{
	std::pair<int,int> key(Min<int>(iA, iB), Max<int>(iA, iB));
	return std::binary_search(s_aLinks.begin(), s_aLinks.end(), key);
}
