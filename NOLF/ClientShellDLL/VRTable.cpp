// VRTable.cpp: see VRTable.h.

#include "stdafx.h"
#include "VRTable.h"
#include "VRMatch.h"
#include "VRShared.h"
#include "VRLog.h"
#include "GameClientShell.h"
#include "InterfaceMgr.h"
#include "InterfaceResMgr.h"
#include "CharacterFX.h"
#include "SFXMgr.h"
#include "ClientUtilities.h"

extern CGameClientShell* g_pGameClientShell;

#include <windows.h>
#include <math.h>

namespace
{
	const float kUnitsPerM  = 58.75f;	// the world's scale (the body's arms use the same)
	const float kTableWide  = 0.80f;	// metres across the map's wider side
	const float kTableAhead = 0.55f;
	const float kTableBelow = 0.60f;
	const float kPinM       = 0.07f;	// a pin's height on the table
	const float kOutDelay   = 1.0f;		// seconds after the death
	const float kOutTime    = 2.0f;
	const float kBackTime   = 1.2f;
	const float kPauseTime  = 0.8f;		// out and back behind the menu

	float	g_fW = 0.0f;			// 0 life size .. 1 the table
	float	g_fDead = 0.0f;			// seconds dead
	bool	g_bPlaced = false;
	LTVector g_vT, g_vM;			// the table's middle, the map's middle at its lowest floor
	float	g_fK0 = 1.0f, g_fK = 1.0f;	// world units on the table per world unit: as placed, now
	float	g_fTurn = 0.0f;			// radians the stick turned it
	float	g_fKNow = 1.0f;			// this frame's scale (1 at life size, riding along)
	float	g_fTopY = 0.0f;			// the map's highest point that matters (level units)
	float	g_fEyeY0 = 0.0f;		// where the head was when the table came up

	// WHERE PLAYERS HAVE BEEN this level (every player seen, sampled twice a
	// second): the table always takes them in, whatever the level's box says.
	bool	g_bSeen = false;
	float	g_fSeenMin[3], g_fSeenMax[3];
	float	g_fSeenBox[6];			// the box they were gathered under; a new level resets them
	float	g_fSeenNext = 0.0f;
	DWORD	g_nLast = 0;

	typedef void (__cdecl *TableFn)(int, const float*, int, const float*, float);
	typedef void (__cdecl *MarksFn)(int, const float*);
	typedef int  (__cdecl *BoxFn)(float*);
	typedef void (__cdecl *CutFn)(int, float);
	TableFn	g_pfnTable = NULL;
	CutFn	g_pfnCut = NULL;
	// THE ROOFS COME OFF: the map is cut at this height (world units), a
	// little over the head of the highest place a player has been, so the
	// rooms where the match is show from above (see R3D_PublishTableCut).
	float	g_fCutY = 0.0f;
	bool	g_bCut = false;
	MarksFn	g_pfnMarks = NULL;
	BoxFn	g_pfnBox = NULL;
	bool	g_bPublished = false;

	// THE KILLS: a line from killer to victim for 5 s, a cross where each
	// player fell for a minute. Kept whether or not the table is up, so the
	// table lands with the fight that killed you already on it.
	struct Kill { LTVector vFrom, vTo, vFloor; float fAt; bool bLine; };
	const int kKills = 24;
	Kill	g_Kills[kKills];
	int		g_nKills = 0;
	const float kLineTime = 5.0f, kMarkTime = 60.0f;
	int		g_nBuzz = 0;			// the second hand's buzz, a frame later

	// RIDE ALONG: in that player's eyes, life size, until A/B again or his death.
	uint32	g_nRide = 0xFFFFFFFF;
	uint32	g_nGaze = 0xFFFFFFFF;	// the pin being looked at (its name shows)
	LTVector g_vRideEye;
	uint32	g_nBtnWas = 0;
	// This frame's table, kept for the ears: p' = T + k R (p - M).
	bool	g_bEars = false;
	LTVector g_vEarT, g_vEarM;
	float	g_fEarK = 1.0f, g_fEarA = 0.0f;
	bool	g_bPause = false;		// up behind the menu (not the death view)

	void Bind()
	{
		static HMODULE s_hSeen = (HMODULE)(uintptr_t)1;
		HMODULE hR = GetModuleHandleA("d3dstub.ren");
		if (hR == s_hSeen) return;
		s_hSeen = hR;
		g_pfnTable = hR ? (TableFn)GetProcAddress(hR, "R3D_PublishTable") : NULL;
		g_pfnMarks = hR ? (MarksFn)GetProcAddress(hR, "R3D_PublishTableMarks") : NULL;
		g_pfnBox   = hR ? (BoxFn)GetProcAddress(hR, "R3D_GetWorldBox") : NULL;
		g_pfnCut   = hR ? (CutFn)GetProcAddress(hR, "R3D_PublishTableCut") : NULL;
	}

	// A player by client id: where he stands (his middle) and his half size.
	bool FindPlayer(uint32 nId, LTVector& vPos, LTVector& vDims)
	{
		uint32 nLocal = 0;
		g_pLTClient->GetLocalClientID(&nLocal);
		HOBJECT hObj = LTNULL;
		if (nId == nLocal) hObj = g_pLTClient->GetClientObject();
		else
		{
			CSFXMgr* pSFX = g_pGameClientShell ? g_pGameClientShell->GetSFXMgr() : LTNULL;
			CSpecialFXList* pList = pSFX ? pSFX->GetFXList(SFX_CHARACTER_ID) : LTNULL;
			for (int i = 0; pList && i < pList->GetSize() && !hObj; ++i)
			{
				CCharacterFX* pC = (CCharacterFX*)(*pList)[i];
				if (pC && pC->VRIsPlayer() && pC->VRClientID() == nId) hObj = pC->GetServerObj();
			}
		}
		if (!hObj) return false;
		g_pLTClient->GetObjectPos(hObj, &vPos);
		vDims.Init(16.0f, 50.0f, 16.0f);
		if (g_pPhysicsLT) g_pPhysicsLT->GetObjectDims(hObj, &vDims);
		return true;
	}

	// The view the player is shown (head included), or the camera object.
	bool View(LTVector& vPos, LTRotation& r)
	{
		if (g_pGameClientShell && g_pGameClientShell->VRGetViewRay(vPos, r)) return true;
		HLOCALOBJ hCam = g_pGameClientShell ? g_pGameClientShell->GetCamera() : LTNULL;
		if (!hCam) return false;
		g_pLTClient->GetObjectPos(hCam, &vPos);
		g_pLTClient->GetObjectRotation(hCam, &r);
		return true;
	}

	bool Camera(LTVector& vPos, LTVector& vFwd, LTVector& vRight)
	{
		LTRotation r;
		if (!View(vPos, r)) return false;
		LTVector vU, vR, vF;
		g_pLTClient->GetRotationVectors(&r, &vU, &vR, &vF);
		vF.y = 0.0f;
		const float l = (float)sqrt(vF.x * vF.x + vF.z * vF.z);
		if (l < 0.01f) { vF.Init(0.0f, 0.0f, 1.0f); } else { vF /= l; }
		vFwd = vF;
		vRight.Init(vF.z, 0.0f, -vF.x);
		return true;
	}

	// Placed once, as it comes up: from the head's yaw, the map's own size.
	bool Place()
	{
		LTVector vC, vF, vR;
		if (!Camera(vC, vF, vR) || !g_pfnBox) return false;
		float b[6];
		if (!g_pfnBox(b)) return false;
		// WHERE PLAYERS HAVE BEEN, when they have been around enough of it (15 m
		// each way), with a margin of a tenth and 5 m: the level's own box is the
		// shell sealing it (The Pad came out 4096 x 4698, its lowest floor far
		// under the play, test52), so the map sat small and low on the table.
		// Early in a match, the level's box (trimmed) as before.
		if (g_bSeen && memcmp(b, g_fSeenBox, sizeof(b)) == 0
			&& g_fSeenMax[0] - g_fSeenMin[0] > 15.0f * kUnitsPerM
			&& g_fSeenMax[2] - g_fSeenMin[2] > 15.0f * kUnitsPerM)
		{
			float s[6];
			for (int a = 0; a < 3; ++a)
			{
				const float m = 0.1f * (g_fSeenMax[a] - g_fSeenMin[a]) + 5.0f * kUnitsPerM;
				s[a] = g_fSeenMin[a] - m;
				s[3 + a] = g_fSeenMax[a] + m;
				if (s[a] < b[a]) s[a] = b[a];
				if (s[3 + a] > b[3 + a]) s[3 + a] = b[3 + a];
			}
			// The floor: the lowest a player stood, less a body (their place is
			// their middle) - not the bottom of the level.
			s[1] = g_fSeenMin[1] - 1.0f * kUnitsPerM;
			if (s[1] < b[1]) s[1] = b[1];
			VRLog::Msg("VRTable: sized from where players have been: %.0f x %.0f (level box %.0f x %.0f)",
				s[3] - s[0], s[5] - s[2], b[3] - b[0], b[5] - b[2]);
			memcpy(b, s, sizeof(s));
		}
		const float dx = b[3] - b[0], dz = b[5] - b[2];
		float wide = dx > dz ? dx : dz;
		if (wide < 200.0f) wide = 200.0f;
		g_vM.Init(0.5f * (b[0] + b[3]), b[1], 0.5f * (b[2] + b[5]));
		g_vT = vC + vF * (kTableAhead * kUnitsPerM) - LTVector(0.0f, kTableBelow * kUnitsPerM, 0.0f);
		g_fK0 = g_fK = (kTableWide * kUnitsPerM) / wide;
		if (g_fK > 1.0f) g_fK0 = g_fK = 1.0f;
		g_fTurn = 0.0f;
		// The top of the map: a storey over the highest place a player has been
		// (two over the floor early in a match), never over the level's box. The
		// level's box alone is its sealing shell, far over the play.
		g_fTopY = (g_bSeen ? g_fSeenMax[1] : b[1] + 3.0f * kUnitsPerM) + 3.0f * kUnitsPerM;
		if (g_fTopY > b[4]) g_fTopY = b[4];
		// THE CUT: 1.2 m over the middle of the highest place a player has been
		// (or of where this head is, if higher, or early in a match): over
		// every head, under a room's ceiling (a player's middle is about 0.9 m
		// up, a ceiling 2.5 m or more). Nothing over it is drawn, so the top of
		// the map is the cut and the head may come down to it.
		{
			const bool bSeenY = g_bSeen && g_fSeenMax[1] > -1e29f;
			float fHigh = bSeenY ? g_fSeenMax[1] : vC.y;
			if (vC.y > fHigh && vC.y < b[4]) fHigh = vC.y;
			g_fCutY = fHigh + 1.2f * kUnitsPerM;
			g_bCut = g_fCutY < b[4] && GetConsoleInt("VRTableCut", 1) != 0;
			if (g_bCut && g_fCutY < g_fTopY) g_fTopY = g_fCutY;
			VRLog::Msg("VRTable: the roofs come off - the map cut at %.0f (%s %.0f), %s",
				g_fCutY, bSeenY ? "highest player" : "the head", fHigh, g_bCut ? "on" : "off (over the level, or VRTableCut 0)");
		}
		g_fEyeY0 = vC.y;
		VRLog::Msg("VRTable: the map's top %.0f (floor %.0f), kept under the head", g_fTopY, b[1]);
		VRLog::Msg("VRTable: placed - map %.0f x %.0f units (lowest %.0f), %.4f of life size, table at %.0f %.0f %.0f",
			dx, dz, b[1], g_fK, g_vT.x, g_vT.y, g_vT.z);
		return true;
	}

	// The world-to-world matrix, row-vector form: p' = T + k R (p - M).
	void Matrix(const LTVector& vT, const LTVector& vM, float k, float a, float* x)
	{
		const float c = (float)cos(a), s = (float)sin(a);
		x[0]  = k * c;  x[1]  = 0.0f; x[2]  = -k * s; x[3]  = 0.0f;
		x[4]  = 0.0f;   x[5]  = k;    x[6]  = 0.0f;   x[7]  = 0.0f;
		x[8]  = k * s;  x[9]  = 0.0f; x[10] = k * c;  x[11] = 0.0f;
		x[12] = vT.x - k * ( c * vM.x + s * vM.z);
		x[13] = vT.y - k * vM.y;
		x[14] = vT.z - k * (-s * vM.x + c * vM.z);
		x[15] = 1.0f;
	}

	// A pin over each player: the team's color, white with no teams, the
	// killer's flashing red.
	int Pins(float* p, int nMax, float k)
	{
		CSFXMgr* pSFX = g_pGameClientShell ? g_pGameClientShell->GetSFXMgr() : LTNULL;
		CSpecialFXList* pList = pSFX ? pSFX->GetFXList(SFX_CHARACTER_ID) : LTNULL;
		if (!pList) return 0;
		CClientInfoMgr* pCI = g_pInterfaceMgr ? g_pInterfaceMgr->GetClientInfoMgr() : LTNULL;
		const bool bTeams = g_pGameClientShell->GetGameType() == COOPERATIVE_ASSAULT;
		HOBJECT hMe = g_pLTClient->GetClientObject();
		const uint32 nKiller = VRMatch::LastKiller();
		const bool bFlash = fmod(g_pLTClient->GetTime(), 0.5f) < 0.25f;
		const float h = kPinM * kUnitsPerM / (k > 0.0001f ? k : 0.0001f);
		int n = 0;
		// His own pin, taller and turquoise, while he is alive in the match.
		if (hMe && !g_pGameClientShell->IsPlayerDead() && n < nMax)
		{
			LTVector vPos, vDims;
			g_pLTClient->GetObjectPos(hMe, &vPos);
			vDims.Init(16.0f, 50.0f, 16.0f);
			g_pPhysicsLT->GetObjectDims(hMe, &vDims);
			float* q = &p[n * 7];
			q[0] = vPos.x; q[1] = vPos.y + vDims.y; q[2] = vPos.z;
			q[3] = 0.25f; q[4] = 0.95f; q[5] = 0.85f; q[6] = h * 1.5f;
			++n;
		}
		for (int i = 0; i < pList->GetSize() && n < nMax; ++i)
		{
			CCharacterFX* pC = (CCharacterFX*)(*pList)[i];
			if (!pC || !pC->VRIsPlayer()) continue;
			HOBJECT hObj = pC->GetServerObj();
			if (!hObj || hObj == hMe) continue;
			LTVector vPos, vDims;
			g_pLTClient->GetObjectPos(hObj, &vPos);
			g_pPhysicsLT->GetObjectDims(hObj, &vDims);
			float r = 1.0f, g = 1.0f, b = 1.0f;
			const uint32 nId = pC->VRClientID();
			CLIENT_INFO* pInfo = pCI ? pCI->GetClientByID(nId) : LTNULL;
			if (bTeams && pInfo)
			{
				TEAM_INFO* pTeam = pCI->GetTeam(pInfo->team);
				if (pTeam)
				{
					r = GETR(pTeam->hColor) / 255.0f; g = GETG(pTeam->hColor) / 255.0f; b = GETB(pTeam->hColor) / 255.0f;
				}
			}
			if (nId == nKiller && bFlash) { r = 1.0f; g = 0.1f; b = 0.1f; }
			float* q = &p[n * 7];
			q[0] = vPos.x; q[1] = vPos.y + vDims.y; q[2] = vPos.z;
			q[3] = r; q[4] = g; q[5] = b; q[6] = h;
			++n;
		}
		return n;
	}

	void Publish(bool bOn, const float* x, int nPins, const float* pins, float fNear)
	{
		Bind();
		if (!g_pfnTable) return;
		if (!bOn && !g_bPublished) return;
		// Not while riding along: that is life size, under his ceilings.
		if (g_pfnCut) g_pfnCut((bOn && g_bCut && g_nRide == 0xFFFFFFFF) ? 1 : 0, g_fCutY);
		g_pfnTable(bOn ? 1 : 0, x, nPins, pins, fNear);
		g_bPublished = bOn;
	}

	// The marks for this frame: yellow kill lines, white crosses on the floor.
	int Marks(float* g, int nMax, float k)
	{
		const float fNow = g_pLTClient->GetTime();
		const float fPer = kUnitsPerM / (k > 0.0001f ? k : 0.0001f);	// world units per table metre
		int n = 0;
		auto Seg = [&](const LTVector& a, const LTVector& b, float r, float gg, float bb, float w)
		{
			if (n >= nMax) return;
			float* q = &g[n * 10];
			q[0] = a.x; q[1] = a.y; q[2] = a.z; q[3] = b.x; q[4] = b.y; q[5] = b.z;
			q[6] = r; q[7] = gg; q[8] = bb; q[9] = w;
			++n;
		};
		for (int i = 0; i < g_nKills; ++i)
		{
			const Kill& kl = g_Kills[i];
			const float fAge = fNow - kl.fAt;
			if (fAge < 0.0f || fAge > kMarkTime) continue;
			if (kl.bLine && fAge < kLineTime)
				Seg(kl.vFrom, kl.vTo, 1.0f, 0.85f, 0.2f, 0.004f * fPer);
			const float c = 0.012f * fPer;
			const LTVector f = kl.vFloor + LTVector(0.0f, 0.002f * fPer, 0.0f);
			Seg(f + LTVector(-c, 0.0f, -c), f + LTVector(c, 0.0f, c), 0.95f, 0.95f, 0.95f, 0.004f * fPer);
			Seg(f + LTVector(-c, 0.0f, c), f + LTVector(c, 0.0f, -c), 0.95f, 0.95f, 0.95f, 0.004f * fPer);
		}
		return n;
	}

	void PublishMarks(int n, const float* g)
	{
		Bind();
		if (g_pfnMarks) g_pfnMarks(n, g);
	}

	// The pin nearest the middle of the view, within 10 degrees: its player's
	// client id, or none.
	uint32 GazePin(const float* x, float k)
	{
		LTVector vEye; LTRotation rView;
		if (!View(vEye, rView)) return 0xFFFFFFFF;
		LTVector vU, vRt, vGaze;
		g_pLTClient->GetRotationVectors(&rView, &vU, &vRt, &vGaze);
		float fBest = (float)cos(10.0f * 0.01745329f);
		uint32 nPick = 0xFFFFFFFF;
		float pins[32 * 7];
		const int nP = Pins(pins, 32, k);
		uint32 ids[32];
		int nIds = 0;
		if (!g_pGameClientShell->IsPlayerDead() && g_pLTClient->GetClientObject() && nIds < 32)
			ids[nIds++] = 0xFFFFFFFF;		// his own pin comes first: never picked
		CSFXMgr* pSFX = g_pGameClientShell->GetSFXMgr();
		CSpecialFXList* pList = pSFX ? pSFX->GetFXList(SFX_CHARACTER_ID) : LTNULL;
		HOBJECT hMe = g_pLTClient->GetClientObject();
		for (int i = 0; pList && i < pList->GetSize() && nIds < 32; ++i)
		{
			CCharacterFX* pC = (CCharacterFX*)(*pList)[i];
			if (!pC || !pC->VRIsPlayer() || !pC->GetServerObj() || pC->GetServerObj() == hMe) continue;
			ids[nIds++] = pC->VRClientID();		// the same order Pins walks
		}
		for (int i = 0; i < nP && i < nIds; ++i)
		{
			// The pin's head, through the table's matrix.
			const float* q = &pins[i * 7];
			const LTVector w(q[0], q[1] + q[6] * 0.9f, q[2]);
			const LTVector t(w.x * x[0] + w.y * x[4] + w.z * x[8] + x[12],
							 w.x * x[1] + w.y * x[5] + w.z * x[9] + x[13],
							 w.x * x[2] + w.y * x[6] + w.z * x[10] + x[14]);
			LTVector d = t - vEye;
			const float l = d.Mag();
			if (l < 0.001f) continue;
			d /= l;
			const float c = d.Dot(vGaze);
			if (c > fBest && ids[i] != 0xFFFFFFFF) { fBest = c; nPick = ids[i]; }
		}
		return nPick;
	}
}

static bool  s_bHelpDead = false;		// Draw: dead last time it was asked
static DWORD s_nHelpDiedAt = 0;		// Draw: when this death began

void VRTable::Draw()
{
	if (!g_pGameClientShell || !g_pGameClientShell->IsPlayerDead()) { s_bHelpDead = false; return; }
	if (g_fW < 1.0f || !g_pLTClient || !g_pInterfaceResMgr || !g_pInterfaceMgr) return;
	CClientInfoMgr* pCI = g_pInterfaceMgr->GetClientInfoMgr();
	char sz1[96] = "", sz2[96] = "";
	if (g_nRide != 0xFFFFFFFF)
	{
		_snprintf(sz1, sizeof(sz1), "%s", pCI ? pCI->GetPlayerName(g_nRide) : "");
		_snprintf(sz2, sizeof(sz2), "A or B: back to the table.  Trigger: respawn.");
	}
	else
	{
		if (g_nGaze != 0xFFFFFFFF && pCI)
			_snprintf(sz1, sizeof(sz1), "%s%s", pCI->GetPlayerName(g_nGaze),
				g_nGaze == VRMatch::LastKiller() ? "  (killed you)" : "");
		_snprintf(sz2, sizeof(sz2), g_nGaze != 0xFFFFFFFF ? "A: ride along.  Trigger: respawn."
														  : "Look at a pin to see who it is.  Trigger: respawn.");
	}
	sz1[sizeof(sz1) - 1] = sz2[sizeof(sz2) - 1] = 0;
	// THE HELP LINE GETS OUT OF THE WAY. It sat over the middle of the table the
	// whole time the player was dead. Now it shows for the first 6 seconds of
	// each death, and while a pin is looked at or ridden with (then it says
	// what A does); the name of the looked-at player always shows.
	{
		const DWORD nNow = GetTickCount();
		if (!s_bHelpDead) s_nHelpDiedAt = nNow;
		s_bHelpDead = true;
		if (g_nRide == 0xFFFFFFFF && g_nGaze == 0xFFFFFFFF && nNow - s_nHelpDiedAt > 6000) sz2[0] = 0;
	}
	HSURFACE hScreen = g_pLTClient->GetScreenSurface();
	uint32 w = 0, h = 0;
	g_pLTClient->GetSurfaceDims(hScreen, &w, &h);
	CLTGUIFont* pBig = g_pInterfaceResMgr->GetMediumFont();
	CLTGUIFont* pSmall = g_pInterfaceResMgr->GetHelpFont();
	if (!pBig || !pSmall) return;
	int y = (int)(0.80f * (float)h);	// below the table, not across it
	if (sz1[0])
	{
		const bool bKiller = (g_nRide == 0xFFFFFFFF && g_nGaze == VRMatch::LastKiller());
		pBig->Draw(sz1, hScreen, (int)(w / 2), y, LTF_JUSTIFY_CENTER, bKiller ? SETRGB(255, 70, 60) : SETRGB(255, 210, 90));
	}
	y += pBig->GetHeight() + 4;
	if (sz2[0]) pSmall->Draw(sz2, hScreen, (int)(w / 2), y, LTF_JUSTIFY_CENTER, SETRGB(220, 220, 220));
}

bool VRTable::Showing()
{
	return g_fW > 0.001f;
}

bool VRTable::Listener(LTVector& vPos, LTRotation& rRot)
{
	if (!g_bEars || g_fW < 0.5f || GetConsoleInt("VRTableEars", 1) == 0) return false;
	LTVector vEye; LTRotation rView;
	if (!View(vEye, rView)) return false;
	if (g_nRide != 0xFFFFFFFF)
	{
		vPos = g_vRideEye;
		rRot = rView;
		return true;
	}
	LTVector vU, vRt, vF;
	g_pLTClient->GetRotationVectors(&rView, &vU, &vRt, &vF);
	// Where the eyes meet the table (the map's lowest floor), else its middle.
	LTVector q = g_vEarT;
	if (vF.y < -0.08f)
	{
		const float t = (g_vEarT.y - vEye.y) / vF.y;
		if (t > 0.0f && t < 3.0f * kUnitsPerM) q = vEye + vF * t;
	}
	const float c = (float)cos(g_fEarA), s = (float)sin(g_fEarA);
	const float k = g_fEarK > 0.0001f ? g_fEarK : 0.0001f;
	const LTVector d = q - g_vEarT;
	LTVector vWant(g_vEarM.x + (c * d.x - s * d.z) / k,
				   g_vEarM.y + d.y / k + 1.6f * kUnitsPerM,
				   g_vEarM.z + (s * d.x + c * d.z) / k);
	// Glided, not jumped, as the eyes cross the table (about a quarter second).
	static LTVector s_vEar;
	static DWORD s_nEarAt = 0;
	const DWORD nNow = GetTickCount();
	if (!s_nEarAt || nNow - s_nEarAt > 500) s_vEar = vWant;
	else
	{
		float f = (nNow - s_nEarAt) * 0.001f / 0.25f;
		if (f > 1.0f) f = 1.0f;
		s_vEar += (vWant - s_vEar) * f;
	}
	s_nEarAt = nNow;
	vPos = s_vEar;
	// The head's facing with the table's turn undone (directions only).
	LTVector f2(c * vF.x - s * vF.z, vF.y, s * vF.x + c * vF.z);
	LTVector u2(c * vU.x - s * vU.z, vU.y, s * vU.x + c * vU.z);
	g_pLTClient->AlignRotation(&rRot, &f2, &u2);
	return true;
}

float VRTable::Scale()
{
	return (g_fW > 0.001f && g_nRide == 0xFFFFFFFF) ? g_fKNow : 1.0f;
}

namespace
{
	// Twice a second online: where every player stands, into the seen box.
	void Gather()
	{
		if (!g_pGameClientShell || !g_pGameClientShell->IsMultiplayerGame() || !g_pGameClientShell->IsInWorld()) return;
		const float fNow = g_pLTClient->GetTime();
		if (fNow < g_fSeenNext && fNow > g_fSeenNext - 1.0f) return;
		g_fSeenNext = fNow + 0.5f;
		Bind();
		float b[6];
		if (!g_pfnBox || !g_pfnBox(b)) return;
		if (!g_bSeen || memcmp(b, g_fSeenBox, sizeof(b)) != 0)
		{
			memcpy(g_fSeenBox, b, sizeof(b));
			for (int a = 0; a < 3; ++a) { g_fSeenMin[a] = 1e30f; g_fSeenMax[a] = -1e30f; }
			g_bSeen = true;
		}
		auto Take = [](const LTVector& v)
		{
			const float f[3] = { v.x, v.y, v.z };
			for (int a = 0; a < 3; ++a)
			{
				if (f[a] < g_fSeenMin[a]) g_fSeenMin[a] = f[a];
				if (f[a] > g_fSeenMax[a]) g_fSeenMax[a] = f[a];
			}
		};
		HOBJECT hMe = g_pLTClient->GetClientObject();
		if (hMe && !g_pGameClientShell->IsPlayerDead()) { LTVector v; g_pLTClient->GetObjectPos(hMe, &v); Take(v); }
		CSFXMgr* pSFX = g_pGameClientShell->GetSFXMgr();
		CSpecialFXList* pList = pSFX ? pSFX->GetFXList(SFX_CHARACTER_ID) : LTNULL;
		for (int i = 0; pList && i < pList->GetSize(); ++i)
		{
			CCharacterFX* pC = (CCharacterFX*)(*pList)[i];
			if (!pC || !pC->VRIsPlayer() || !pC->GetServerObj() || pC->GetServerObj() == hMe) continue;
			LTVector v; g_pLTClient->GetObjectPos(pC->GetServerObj(), &v);
			if (v.x == 0.0f && v.y == 0.0f && v.z == 0.0f) continue;	// not placed yet
			Take(v);
		}
	}
}

void VRTable::OnKill(uint32 nVictim, uint32 nKiller)
{
	LTVector vV, vVd, vK, vKd;
	if (!FindPlayer(nVictim, vV, vVd)) return;
	Kill kl;
	kl.fAt = g_pLTClient->GetTime();
	kl.vTo = vV;
	kl.vFloor = vV - LTVector(0.0f, vVd.y, 0.0f);
	kl.bLine = (nKiller != nVictim) && FindPlayer(nKiller, vK, vKd);
	kl.vFrom = kl.bLine ? vK : vV;
	if (g_nKills == kKills) { memmove(&g_Kills[0], &g_Kills[1], sizeof(Kill) * (kKills - 1)); --g_nKills; }
	g_Kills[g_nKills++] = kl;
	// A small buzz in both hands when it lands on the table in front of you.
	if (g_fW >= 1.0f && kl.bLine && GetConsoleFloat("VRHaptics", 1.0f) > 0.0f)
	{
		VRShared::Haptic(0, 0.35f, 40.0f);
		g_nBuzz = 2;
	}
	if (nVictim == g_nRide)
	{
		g_nRide = 0xFFFFFFFF;
		VRLog::Msg("VRTable: the ridden player died, back to the table");
	}
}

bool VRTable::Hidden(HOBJECT hObj, const LTVector& vPos)
{
	(void)hObj;
	if (g_nRide == 0xFFFFFFFF || g_fW <= 0.0f) return false;
	// His body (and whatever he carries) is around the eyes: not drawn.
	const float dx = vPos.x - g_vRideEye.x, dz = vPos.z - g_vRideEye.z;
	return dx * dx + dz * dz < (0.5f * kUnitsPerM) * (0.5f * kUnitsPerM)
		&& fabsf(vPos.y - g_vRideEye.y) < 2.2f * kUnitsPerM;
}

void VRTable::Tick()
{
	const DWORD nNow = GetTickCount();
	float dt = (nNow - g_nLast) * 0.001f;
	g_nLast = nNow;
	if (dt < 0.0f || dt > 0.25f) dt = 0.0f;

	CGameClientShell* pShell = g_pGameClientShell;
	const bool bOnline = pShell && VRShared::IsLive()
		&& pShell->IsMultiplayerGame() && pShell->IsInWorld() && g_pInterfaceMgr;
	// VRTableTest 1 (desk): the death view's table while alive, to photograph it.
	const bool bDeadWant = bOnline && (pShell->IsPlayerDead() || GetConsoleInt("VRTableTest", 0) != 0)
		&& GetConsoleInt("VRMatchTable", 1) != 0
		&& g_pInterfaceMgr->GetGameState() == GS_PLAYING;
	// Behind the menu: the pause family only (a full card hides the level).
	const bool bPauseWant = bOnline && g_pInterfaceMgr->GetGameState() == GS_FOLDER
		&& !pShell->VRCardSceneNow() && GetConsoleInt("VRMatchTablePause", 1) != 0;
	const bool bWant = bDeadWant || bPauseWant;
	g_fDead = bDeadWant ? g_fDead + dt : 0.0f;
	Gather();

	// Placed again when it changes between the death view and the menu.
	if (bWant && g_bPlaced && g_bPause != bPauseWant && g_fW <= 0.0f) g_bPlaced = false;
	const bool bUp = bPauseWant || (bDeadWant && g_fDead >= kOutDelay);
	if (bUp && !g_bPlaced)
	{
		Bind();
		g_bPlaced = Place();
		if (!g_bPlaced) { static int s_n = 0; if (s_n++ < 3) VRLog::Msg("VRTable: no map size from the renderer, no table"); }
	}
	if (bUp && g_fW <= 0.0f) g_bPause = bPauseWant;
	const float fWas = g_fW;
	if (bUp && g_bPlaced) g_fW += dt / (g_bPause ? kPauseTime : kOutTime);
	else                  g_fW -= dt / (g_bPause ? kPauseTime : kBackTime);
	if (g_fW > 1.0f) g_fW = 1.0f;
	if (g_fW <= 0.0f)
	{
		g_fW = 0.0f;
		if (!bWant) g_bPlaced = false;		// placed again at the next death
	}
	if ((fWas <= 0.0f) != (g_fW <= 0.0f))
		VRLog::Msg("VRTable: %s%s", g_fW > 0.0f ? "the match goes onto the table" : "back to life size",
			g_bPause ? " (behind the menu)" : "");

	if (g_fW <= 0.0f || !g_bPlaced)
	{
		g_fKNow = 1.0f;
		g_bEars = false;
		Publish(false, NULL, 0, NULL, 0.0f);
		return;
	}

	LTVector vC, vF, vR;
	if (!Camera(vC, vF, vR)) { Publish(false, NULL, 0, NULL, 0.0f); return; }

	// THE STICKS, once it is up: the walking stick flies, the turning stick
	// turns (left and right) and lifts (up and down); a grip held and the
	// walking stick sizes it.
	if (bUp && g_fW >= 1.0f && !g_bPause)
	{
		const VRSharedState& st = VRShared::State();
		const VRHandState& L = st.Hands[0];
		const VRHandState& R = st.Hands[1];
		const float dz = 0.2f;
		const float lx = fabsf(L.fStickX) > dz ? L.fStickX : 0.0f;
		const float ly = fabsf(L.fStickY) > dz ? L.fStickY : 0.0f;
		const float rx = fabsf(R.fStickX) > dz ? R.fStickX : 0.0f;
		const float ry = fabsf(R.fStickY) > dz ? R.fStickY : 0.0f;
		if (L.fGrip > 0.6f || R.fGrip > 0.6f)
		{
			g_fK *= (float)exp(ly * dt * 1.2f);
			if (g_fK > 1.0f) g_fK = 1.0f;
			if (g_fK < g_fK0 * 0.25f) g_fK = g_fK0 * 0.25f;
		}
		else
			g_vT -= (vR * lx + vF * ly) * (0.6f * kUnitsPerM * dt);
		g_fTurn += rx * dt * 1.5708f;		// 90 degrees a second
		g_vT.y += ry * dt * 0.4f * kUnitsPerM;
		// THE MAP STAYS BELOW THE HEAD. Lifting the table (or sizing it up)
		// could bring the map up round the eyes: rooms inside the near cut, walls
		// a few centimetres away that the eyes cannot fuse (headset, test59).
		// Its top stays a hand's width under where the head was when the table
		// came up; leaning in by body is still the player's own.
		const float fMaxT = g_fEyeY0 - g_fK * (g_fTopY - g_vM.y) - 0.15f * kUnitsPerM;
		if (g_vT.y > fMaxT) g_vT.y = fMaxT;
	}

	if (g_nBuzz > 0 && --g_nBuzz == 0) VRShared::Haptic(1, 0.35f, 40.0f);

	// Eased between life size (the camera itself) and the table, the scale in
	// log space, so neither end jumps.
	//
	// THE EYES GO IN A STRAIGHT LINE from where he stood to the place over the
	// map that the table view looks from. Easing the table's middle and the
	// map's middle each in a straight line (test52) swung that place DOWN
	// through the floor halfway (the map's lowest floor pulls it down before
	// the shrink lifts it), and the zoom went under the level. Now the place
	// the eyes are at is eased, and the table's middle follows from it.
	const float s = g_fW * g_fW * (3.0f - 2.0f * g_fW);
	const float k = (float)exp(s * log(g_fK));
	const float a = s * g_fTurn;
	const LTVector vM = vC + (g_vM - vC) * s;
	LTVector vT;
	{
		const float c1 = (float)cos(g_fTurn), s1 = (float)sin(g_fTurn);
		const LTVector q = (vC - g_vT) / (g_fK > 0.0001f ? g_fK : 0.0001f);
		// Where the table view looks from, in the level: p1 = M + R^-1 (C - T) / k.
		const LTVector vP1(g_vM.x + c1 * q.x - s1 * q.z, g_vM.y + q.y, g_vM.z + s1 * q.x + c1 * q.z);
		const LTVector vP = vC + (vP1 - vC) * s;
		// T = C - k R (p - M), so p sits at the eyes.
		const float c = (float)cos(a), sn = (float)sin(a);
		const LTVector d = vP - vM;
		vT.Init(vC.x - k * (c * d.x + sn * d.z), vC.y - k * d.y, vC.z - k * (-sn * d.x + c * d.z));
	}
	g_fKNow = k;
	g_bEars = true; g_vEarT = vT; g_vEarM = vM; g_fEarK = k; g_fEarA = a;
	float x[16];
	Matrix(vT, vM, k, a, x);

	// The pin being looked at: its name shows, and A rides along with him.
	g_nGaze = (bUp && g_fW >= 1.0f && g_nRide == 0xFFFFFFFF && !g_bPause) ? GazePin(x, k) : 0xFFFFFFFF;

	// RIDE ALONG: look at a pin and press A (or X); A or B again comes back.
	{
		const VRSharedState& st = VRShared::State();
		const uint32 nBtn = st.Hands[0].nButtons | st.Hands[1].nButtons;
		const uint32 nWent = nBtn & ~g_nBtnWas;
		g_nBtnWas = nBtn;
		if (!bUp || g_fW < 1.0f || g_bPause) g_nRide = 0xFFFFFFFF;
		else if (g_nRide != 0xFFFFFFFF && (nWent & (VRBTN_PRIMARY | VRBTN_SECONDARY)))
		{
			g_nRide = 0xFFFFFFFF;
			VRLog::Msg("VRTable: back to the table");
		}
		else if (g_nRide == 0xFFFFFFFF && (nWent & VRBTN_PRIMARY) && g_nGaze != 0xFFFFFFFF)
		{
			g_nRide = g_nGaze;
			VRLog::Msg("VRTable: riding along with client %u", g_nRide);
		}
	}

	if (g_nRide != 0xFFFFFFFF)
	{
		// In the eyes, life size: only his place is followed, never his turn.
		LTVector vP, vD;
		if (FindPlayer(g_nRide, vP, vD))
		{
			g_vRideEye = vP + LTVector(0.0f, vD.y - 0.10f * kUnitsPerM, 0.0f);
			float r[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
			r[12] = vC.x - g_vRideEye.x; r[13] = vC.y - g_vRideEye.y; r[14] = vC.z - g_vRideEye.z;
			PublishMarks(0, NULL);
			Publish(true, r, 0, NULL, 0.25f * kUnitsPerM);
			return;
		}
		g_nRide = 0xFFFFFFFF;
		VRLog::Msg("VRTable: the ridden player is gone, back to the table");
	}

	float pins[32 * 7];
	const int nPins = (s > 0.6f) ? Pins(pins, 32, k) : 0;
	float marks[64 * 10];
	const int nMarks = (s > 0.6f) ? Marks(marks, 64, k) : 0;
	// A hand's width (0.15 m) in front of the eyes, eased in with the table.
	const float fNear = 0.15f * kUnitsPerM * s;
	PublishMarks(nMarks, marks);
	Publish(true, x, nPins, pins, fNear);
}
