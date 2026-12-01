// VRFeatures.cpp: see VRFeatures.h.

#include "stdafx.h"
#include "VRFeatures.h"
#include "VRShared.h"
#include "VRLog.h"
#include "GameClientShell.h"
#include "WeaponModel.h"
#include "PlayerStats.h"
#include "InterfaceMgr.h"

extern CGameClientShell* g_pGameClientShell;

#include <windows.h>
#include <stdio.h>
#include <stddef.h>
#include "gof_signal.h"

namespace
{
	// The fields this file uses end at profile; the block only grows at its
	// end, so a newer layer is fine. The holster fields (gun_kind, gun_have)
	// are written only when the block has them.
	const size_t kNeed = offsetof(gof_signal, profile) + sizeof(((gof_signal*)0)->profile);
	const size_t kNeedGuns = offsetof(gof_signal, gun_have) + sizeof(((gof_signal*)0)->gun_have);

	HANDLE			g_hMap = NULL;
	gof_signal*		g_pSig = NULL;
	unsigned long	g_nPid = 0;
	DWORD			g_nTried = 0;
	int				g_nInstalled = -1;

	// gun[] index -> the game's weapon id. The guns are the ones a hand
	// holds and shoots: sidearms and long guns, not the fists, the gadgets
	// or what is thrown.
	int				g_nGunWeapon[GOF_GUNS];
	int				g_nGuns = -1;			// -1: not listed yet

	bool			g_bShowing = false;
	bool			g_bWePaused = false;
	int				g_nWeaponBefore = -1;	// what was in the hand when the room opened
	long			g_nRangeAsked = -2;		// the range's gun last put in the hand

	gof_signal* Signal()
	{
		const unsigned long nPid = VRShared::State().nHostPid;
		if (!nPid) return NULL;
		if (g_pSig && g_nPid == nPid) return g_pSig;
		if (g_pSig) { UnmapViewOfFile(g_pSig); g_pSig = NULL; }
		if (g_hMap) { CloseHandle(g_hMap); g_hMap = NULL; }
		g_nGuns = -1;

		const DWORD now = GetTickCount();
		if (g_nTried && now - g_nTried < 1000) return NULL;
		g_nTried = now;

		char szName[96];
		_snprintf(szName, sizeof(szName), GOF_SIGNAL_NAME, nPid);
		szName[sizeof(szName) - 1] = 0;
		HANDLE h = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, szName);
		if (!h) return NULL;
		gof_signal* p = (gof_signal*)MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, 0);
		if (!p || p->magic != GOF_SIGNAL_MAGIC || p->size < kNeed)
		{
			VRLog::Msg("VRFeatures: %s is not a block this game reads (%u bytes, needs %u) - no Holodeck",
				szName, p ? p->size : 0u, (unsigned)kNeed);
			if (p) UnmapViewOfFile(p);
			CloseHandle(h);
			return NULL;
		}
		g_hMap = h;
		g_pSig = p;
		g_nPid = nPid;
		p->gun_in_hand = -1;
		VRLog::Msg("VRFeatures: the Holodeck's block is open (%u bytes, ready %ld)", p->size, (long)p->ready);
		return p;
	}

	// 0 not a gun the room fits, 1 a sidearm (the hip), 2 a long gun (the shoulder).
	int GunKind(int nId)
	{
		if (!g_pWeaponMgr || !g_pWeaponMgr->IsPlayerWeapon(nId)) return 0;
		WEAPON* pW = g_pWeaponMgr->GetWeapon(nId);
		if (!pW) return 0;
		AMMO* pA = g_pWeaponMgr->GetAmmo(pW->nDefaultAmmoType);
		if (pA && pA->eInstDamageType == DT_MELEE) return 0;
		if (pW->bGadget || !_strnicmp(pW->szName, "Perfume", 7)) return 0;
		if (pW->nAniType == 3) return 0;
		if (pW->nAniType == 0 || !_stricmp(pW->szName, "Rocket Launcher")) return 2;
		if (pW->nAniType == 1) return 1;
		return 0;
	}

	// Once the weapons are loaded: the guns, by the game's own names.
	void ListGuns(gof_signal* p)
	{
		if (g_nGuns >= 0 || !g_pWeaponMgr) return;
		const int nAll = g_pWeaponMgr->GetNumWeapons();
		if (nAll <= 0) return;
		const bool bKinds = p->size >= kNeedGuns;
		int n = 0;
		char szList[1024] = "";
		for (int i = 0; i < nAll && n < GOF_GUNS; ++i)
		{
			const int k = GunKind(i);
			if (!k) continue;
			WEAPON* pW = g_pWeaponMgr->GetWeapon(i);
			_snprintf(p->gun[n].name, sizeof(p->gun[n].name), "%s", pW->szName);
			p->gun[n].name[sizeof(p->gun[n].name) - 1] = 0;
			if (bKinds) { p->gun_kind[n] = k; p->gun_have[n] = 0; }
			g_nGunWeapon[n] = i;
			const size_t l = strlen(szList);
			if (l + 40 < sizeof(szList))
				_snprintf(szList + l, sizeof(szList) - l, "%s%s", n ? ", " : "", pW->szName);
			++n;
		}
		p->ngun = n;
		g_nGuns = n;
		VRLog::Msg("VRFeatures: %d guns named for the Holodeck: %s", n, szList);
	}

	int GunOfWeapon(int nId)
	{
		for (int g = 0; g < g_nGuns; ++g)
			if (g_nGunWeapon[g] == nId) return g;
		return -1;
	}

	bool CanOpenNow()
	{
		CGameClientShell* pShell = g_pGameClientShell;
		return pShell && pShell->IsInWorld() && g_pLTClient->GetClientObject() && !pShell->IsPlayerDead()
			&& !pShell->IsMultiplayerGame();
	}

	void PublishToRenderer(bool bOn)
	{
		typedef void (__cdecl *HoloFn)(int);
		static HoloFn s_pfn = NULL;
		static HMODULE s_hSeen = (HMODULE)(uintptr_t)1;
		HMODULE hR = GetModuleHandleA("d3dstub.ren");
		if (hR != s_hSeen)
		{
			s_hSeen = hR;
			s_pfn = hR ? (HoloFn)GetProcAddress(hR, "R3D_PublishHolodeck") : NULL;
		}
		if (s_pfn) s_pfn(bOn ? 1 : 0);
	}
}

bool VRFeatures::Installed()
{
	if (g_nInstalled < 0)
	{
		// lithtech.exe runs from game\; the layer is in host\features beside it.
		char szExe[MAX_PATH] = "";
		GetModuleFileNameA(NULL, szExe, MAX_PATH);
		char* p = strrchr(szExe, '\\');
		if (p) *p = 0;
		char szJson[MAX_PATH + 64];
		_snprintf(szJson, sizeof(szJson), "%s\\..\\host\\features\\GameOrDieFeatures.json", szExe);
		szJson[sizeof(szJson) - 1] = 0;
		g_nInstalled = GetFileAttributesA(szJson) != INVALID_FILE_ATTRIBUTES ? 1 : 0;
		VRLog::Msg("VRFeatures: the Holodeck's layer %s", g_nInstalled ? "is here" : "is not here - no Holodeck rows");
	}
	return g_nInstalled == 1;
}

bool VRFeatures::Ready()
{
	if (!Installed()) return false;
	gof_signal* p = Signal();
	return p && p->ready && CanOpenNow();
}

bool VRFeatures::Open(int nWhich)
{
	gof_signal* p = Installed() ? Signal() : NULL;
	if (!p || !p->ready || !CanOpenNow())
	{
		VRLog::Msg("VRFeatures: asked for the Holodeck (%d), but it cannot open now (layer %s, %s)", nWhich,
			p ? (p->ready ? "ready" : "not ready") : "absent", CanOpenNow() ? "in a level" : "not in a level");
		return false;
	}
	ListGuns(p);
	InterlockedExchange(&p->open, nWhich == 2 ? GOF_ROOM_GUN : GOF_ROOM_HANDS);
	VRLog::Msg("VRFeatures: the Holodeck asked open (%s)", nWhich == 2 ? "the Firing Range" : "the Grip station");
	return true;
}

bool VRFeatures::Reset()
{
	gof_signal* p = Installed() ? Signal() : NULL;
	if (!p || !p->ready) return false;
	InterlockedExchange(&p->reset, 1);
	VRLog::Msg("VRFeatures: the Holodeck's fits reset");
	return true;
}

bool VRFeatures::RoomShowing()
{
	return g_bShowing;
}

void VRFeatures::Tick()
{
	gof_signal* p = Installed() ? Signal() : NULL;
	if (!p)
	{
		if (g_bShowing) { g_bShowing = false; PublishToRenderer(false); }
		return;
	}
	ListGuns(p);

	CGameClientShell* pShell = g_pGameClientShell;
	CWeaponModel* pWM = pShell ? pShell->GetWeaponModel() : LTNULL;
	CPlayerStats* pStats = pShell ? pShell->GetPlayerStats() : LTNULL;
	const int nCur = (pWM && pShell->IsInWorld()) ? pWM->GetWeaponId() : -1;

	// Each frame: the gun in the hand, the hand it is in, what the player has.
	p->gun_in_hand = (nCur >= 0 && pWM && !pWM->IsDisabled()) ? GunOfWeapon(nCur) : -1;
	p->left_handed = VRShared::SwapHands() ? 1 : 0;
	if (p->size >= kNeedGuns && pStats && pWM)
		for (int g = 0; g < g_nGuns; ++g)
		{
			const int id = g_nGunWeapon[g];
			long bits = 0;
			if (pStats->HaveWeapon((uint8)id)) bits |= 1;
			if (bits && !pWM->IsOutOfAmmo((uint8)id)) bits |= 2;
			p->gun_have[g] = bits;
		}

	const long nRoom = p->room;
	const bool bShow = (nRoom != GOF_ROOM_CLOSED);
	if (bShow != g_bShowing)
	{
		g_bShowing = bShow;
		if (bShow)
		{
			// Out of the menus and into the paused game: the room is drawn
			// behind the hands and the gun, and nothing moves meanwhile.
			if (g_pInterfaceMgr && g_pInterfaceMgr->GetGameState() != GS_PLAYING && CanOpenNow())
				g_pInterfaceMgr->ChangeState(GS_PLAYING);
			if (pShell && pShell->IsInWorld() && !pShell->IsGamePaused())
			{
				pShell->PauseGame(LTTRUE, LTTRUE);
				g_bWePaused = true;
			}
			g_nWeaponBefore = nCur;
			g_nRangeAsked = -2;
			VRLog::Msg("VRFeatures: the Holodeck opened (%s) - the game is paused, weapon %d in the hand",
				nRoom == GOF_ROOM_GUN ? "the Firing Range" : "the Grip station", nCur);
		}
		else
		{
			// The gun the player went in with, back in the hand.
			if (pWM && g_nWeaponBefore >= 0 && nCur != g_nWeaponBefore && pStats
				&& pStats->HaveWeapon((uint8)g_nWeaponBefore) && g_pWeaponMgr->IsValidWeapon(g_nWeaponBefore))
				pWM->ChangeWeapon((uint8)g_pWeaponMgr->GetCommandId(g_nWeaponBefore), LTFALSE, LTTRUE);
			if (g_bWePaused && pShell && pShell->IsGamePaused()) pShell->PauseGame(LTFALSE, LTTRUE);
			g_bWePaused = false;
			// The layer keeps the controllers until every button is let go; a
			// button still held then must not act in the game either.
			VRShared::RequireRelease(false);
			VRLog::Msg("VRFeatures: the Holodeck closed - the game goes on with weapon %d", g_nWeaponBefore);
		}
	}

	// THE FIRING RANGE: the gun it wants, in the hand, when the player has it.
	if (bShow && nRoom == GOF_ROOM_GUN && pWM && pStats && g_pWeaponMgr)
	{
		const long rg = p->room_gun;
		if (rg != g_nRangeAsked)
		{
			g_nRangeAsked = rg;
			const int id = (rg >= 0 && rg < g_nGuns) ? g_nGunWeapon[rg] : -1;
			if (id < 0)
				VRLog::Msg("VRFeatures: the range asked for gun %ld, which is not one of ours", rg);
			else if (!pStats->HaveWeapon((uint8)id))
				VRLog::Msg("VRFeatures: the range asked for the %s, which the player does not have yet - the hand keeps weapon %d",
					p->gun[rg].name, nCur);
			else if (id != nCur)
			{
				pWM->ChangeWeapon((uint8)g_pWeaponMgr->GetCommandId(id), LTFALSE, LTTRUE);
				VRLog::Msg("VRFeatures: the range put the %s (weapon %d) in the hand", p->gun[rg].name, id);
			}
		}
	}

	PublishToRenderer(g_bShowing);
}
