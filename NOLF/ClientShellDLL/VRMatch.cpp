// VRMatch.cpp: see VRMatch.h.

#include "stdafx.h"
#include "VRMatch.h"
#include "VRLog.h"
#include "GameClientShell.h"
#include "InterfaceMgr.h"
#include "InterfaceResMgr.h"
#include "WeaponModel.h"
#include "WeaponMgr.h"
#include "ClientRes.h"
#include "ClientUtilities.h"
#include "VRShared.h"

extern CGameClientShell* g_pGameClientShell;

#include <windows.h>
#include <stdio.h>
#include <string.h>

namespace
{
	// ------------------------------------------------------------------
	// The record, as saved.
	// ------------------------------------------------------------------
	const int kGuns = 48;

	struct Record
	{
		int		nKills, nDeaths, nSuicides, nMatches, nWins, nBestSpree;
		double	fSeconds;
		char	szGun[kGuns][40];
		int		nGunKills[kGuns];
		int		nGuns;
	};

	Record	g_R;
	bool	g_bLoaded = false;

	// The match in play.
	bool	g_bInMatch = false;
	bool	g_bFirstBlood = false;	// somebody has drawn it this match
	int		g_nMatchKills = 0, g_nMatchDeaths = 0;
	int		g_nSpree = 0;			// kills since the last death
	int		g_nChain = 0;			// kills each within kChain of the last
	float	g_fLastKill = -100.0f;
	int		g_nRankAtStart = 0;
	uint32	g_nLastKiller = 0xFFFFFFFF;
	DWORD	g_nLastTick = 0;

	// ------------------------------------------------------------------
	// THE SERVICE RECORD IN THE BOOK: the Game Tome's diary writes each day
	// of play onto its own page, and a game adds counts and events through
	// the layer's diary block (Local\GameOrDie.GameTome.Diary.<host pid>).
	// Counts are totals since the game started; the layer adds what is new
	// to the day. No layer, no book, no diary: nothing happens.
	// ------------------------------------------------------------------
#pragma pack(push, 4)
	struct DiaryBlock
	{
		unsigned	magic;			// "GTD1", the layer's
		unsigned	size;
		struct { char label[40]; volatile int count; } stat[16];
		volatile int event_seq;
		char		event[8][96];
	};
#pragma pack(pop)
	typedef char CheckDiary[sizeof(DiaryBlock) == 8 + 16 * 44 + 4 + 8 * 96 ? 1 : -1];

	DiaryBlock*	g_pDiary = LTNULL;
	HANDLE		g_hDiary = NULL;
	unsigned long g_nDiaryPid = 0;
	DWORD		g_nDiaryTried = 0;
	int			g_nSesKills = 0, g_nSesDeaths = 0, g_nSesMatches = 0, g_nSesWins = 0;
	int			g_nDiarySlot[4] = { -1, -1, -1, -1 };
	const char* const kDiaryLabel[4] = { "Kills online", "Deaths online", "Matches played", "Matches won" };

	DiaryBlock* Diary()
	{
		const unsigned long nPid = VRShared::State().nHostPid;
		if (!nPid) return LTNULL;
		if (g_pDiary && g_nDiaryPid == nPid) return g_pDiary;
		if (g_pDiary) { UnmapViewOfFile(g_pDiary); g_pDiary = LTNULL; }
		if (g_hDiary) { CloseHandle(g_hDiary); g_hDiary = NULL; }
		for (int i = 0; i < 4; ++i) g_nDiarySlot[i] = -1;
		const DWORD now = GetTickCount();
		if (g_nDiaryTried && now - g_nDiaryTried < 2000) return LTNULL;
		g_nDiaryTried = now;
		char szName[96];
		_snprintf(szName, sizeof(szName), "Local\\GameOrDie.GameTome.Diary.%lu", nPid);
		szName[sizeof(szName) - 1] = 0;
		HANDLE h = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, szName);
		if (!h) return LTNULL;
		DiaryBlock* p = (DiaryBlock*)MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(DiaryBlock));
		if (!p || p->magic != 0x31445447u || p->size < sizeof(DiaryBlock))
		{
			if (p) UnmapViewOfFile(p);
			CloseHandle(h);
			return LTNULL;
		}
		g_hDiary = h; g_pDiary = p; g_nDiaryPid = nPid;
		VRLog::Msg("VRMatch: the book's diary is open; the day's page gets the online record");
		return p;
	}

	// The four counts, each in its own slot (found by label, else the first
	// empty one), written as this session's totals.
	void DiaryCounts()
	{
		DiaryBlock* d = Diary();
		if (!d) return;
		const int v[4] = { g_nSesKills, g_nSesDeaths, g_nSesMatches, g_nSesWins };
		for (int i = 0; i < 4; ++i)
		{
			if (g_nDiarySlot[i] < 0)
			{
				for (int s = 0; s < 16 && g_nDiarySlot[i] < 0; ++s)
					if (!strcmp(d->stat[s].label, kDiaryLabel[i])) g_nDiarySlot[i] = s;
				for (int s = 0; s < 16 && g_nDiarySlot[i] < 0; ++s)
					if (!d->stat[s].label[0])
					{
						strncpy(d->stat[s].label, kDiaryLabel[i], sizeof(d->stat[s].label) - 1);
						g_nDiarySlot[i] = s;
					}
			}
			if (g_nDiarySlot[i] >= 0 && v[i] > 0) d->stat[g_nDiarySlot[i]].count = v[i];
		}
	}

	void DiaryEvent(const char* pWords)
	{
		DiaryBlock* d = Diary();
		if (!d || !pWords || !pWords[0]) return;
		const int n = d->event_seq;
		char* e = d->event[(n % 8 + 8) % 8];
		strncpy(e, pWords, 95);
		e[95] = 0;
		d->event_seq = n + 1;
	}

	// What the next level shows: the last match's line and any promotion.
	char	g_szPending[2][96] = { "", "" };

	// The callout on screen.
	char	g_szCall[2][64] = { "", "" };
	float	g_fCallUntil = 0.0f;

	const float kChain    = 4.0f;	// seconds between kills for Double / Multi Kill
	const float kCallTime = 3.0f;

	// THE RANK, in the game's own mission ranking words (ClientRes.rc).
	struct Rank { int nKills; int nId; };
	const Rank kRanks[] =
	{
		{    0, IDS_AMATEURRANKING   },
		{   25, IDS_TRAINEERANKING   },
		{  100, IDS_AGENTRANKING     },
		{  250, IDS_SPYRANKING       },
		{  500, IDS_MASTERSPYRANKING },
		{ 1000, IDS_SUPERSPYRANKING  },
	};
	const int kRankCount = sizeof(kRanks) / sizeof(kRanks[0]);

	int RankOf(int nKills)
	{
		int r = 0;
		for (int i = 0; i < kRankCount; ++i)
			if (nKills >= kRanks[i].nKills) r = i;
		return r;
	}

	void RankName(int r, char* pOut, int nOut)
	{
		pOut[0] = 0;
		HSTRING h = g_pLTClient ? g_pLTClient->FormatString(kRanks[r].nId) : LTNULL;
		if (!h) return;
		_snprintf(pOut, nOut, "%s", g_pLTClient->GetStringData(h));
		pOut[nOut - 1] = 0;
		g_pLTClient->FreeString(h);
	}

	// Save\online-record.txt beside the game's own saves (Setup keeps them).
	const char* RecordPath()
	{
		static char s_sz[MAX_PATH] = "";
		if (!s_sz[0])
		{
			char sz[MAX_PATH] = "";
			GetModuleFileNameA(NULL, sz, MAX_PATH);
			char* p = strrchr(sz, '\\');
			if (p) *p = 0;
			_snprintf(s_sz, MAX_PATH, "%s\\Save", sz);
			CreateDirectoryA(s_sz, NULL);
			strncat(s_sz, "\\online-record.txt", MAX_PATH - strlen(s_sz) - 1);
		}
		return s_sz;
	}

	void Load()
	{
		if (g_bLoaded) return;
		g_bLoaded = true;
		memset(&g_R, 0, sizeof(g_R));
		FILE* f = fopen(RecordPath(), "r");
		if (!f) return;
		char szLine[128];
		while (fgets(szLine, sizeof(szLine), f))
		{
			char* pEq = strchr(szLine, '=');
			if (!pEq) continue;
			*pEq = 0;
			const char* v = pEq + 1;
			if      (!strcmp(szLine, "kills"))      g_R.nKills     = atoi(v);
			else if (!strcmp(szLine, "deaths"))     g_R.nDeaths    = atoi(v);
			else if (!strcmp(szLine, "suicides"))   g_R.nSuicides  = atoi(v);
			else if (!strcmp(szLine, "matches"))    g_R.nMatches   = atoi(v);
			else if (!strcmp(szLine, "wins"))       g_R.nWins      = atoi(v);
			else if (!strcmp(szLine, "bestspree"))  g_R.nBestSpree = atoi(v);
			else if (!strcmp(szLine, "seconds"))    g_R.fSeconds   = atof(v);
			else if (!strncmp(szLine, "gun.", 4) && g_R.nGuns < kGuns)
			{
				_snprintf(g_R.szGun[g_R.nGuns], sizeof(g_R.szGun[0]), "%s", szLine + 4);
				g_R.szGun[g_R.nGuns][sizeof(g_R.szGun[0]) - 1] = 0;
				g_R.nGunKills[g_R.nGuns] = atoi(v);
				++g_R.nGuns;
			}
		}
		fclose(f);
		VRLog::Msg("VRMatch: record loaded: %d kills, %d deaths, %d matches, %d wins",
			g_R.nKills, g_R.nDeaths, g_R.nMatches, g_R.nWins);
	}

	void Save()
	{
		FILE* f = fopen(RecordPath(), "w");
		if (!f) { VRLog::Msg("VRMatch: cannot write %s", RecordPath()); return; }
		fprintf(f, "kills=%d\ndeaths=%d\nsuicides=%d\nmatches=%d\nwins=%d\nbestspree=%d\nseconds=%.0f\n",
			g_R.nKills, g_R.nDeaths, g_R.nSuicides, g_R.nMatches, g_R.nWins, g_R.nBestSpree, g_R.fSeconds);
		for (int i = 0; i < g_R.nGuns; ++i)
			fprintf(f, "gun.%s=%d\n", g_R.szGun[i], g_R.nGunKills[i]);
		fclose(f);
	}

	// The gun in the hand when the kill landed (the message does not say).
	void CountGun()
	{
		CWeaponModel* pWM = g_pGameClientShell ? g_pGameClientShell->GetWeaponModel() : LTNULL;
		if (!pWM || !g_pWeaponMgr) return;
		WEAPON* pW = g_pWeaponMgr->GetWeapon(pWM->GetWeaponId());
		if (!pW || !pW->szName[0]) return;
		for (int i = 0; i < g_R.nGuns; ++i)
			if (!strcmp(g_R.szGun[i], pW->szName)) { ++g_R.nGunKills[i]; return; }
		if (g_R.nGuns >= kGuns || strchr(pW->szName, '=')) return;
		_snprintf(g_R.szGun[g_R.nGuns], sizeof(g_R.szGun[0]), "%s", pW->szName);
		g_R.szGun[g_R.nGuns][sizeof(g_R.szGun[0]) - 1] = 0;
		g_R.nGunKills[g_R.nGuns] = 1;
		++g_R.nGuns;
	}

	void Callout(const char* pMain, const char* pSub)
	{
		if (GetConsoleInt("VRCallouts", 1) == 0) return;
		_snprintf(g_szCall[0], sizeof(g_szCall[0]), "%s", pMain ? pMain : "");
		_snprintf(g_szCall[1], sizeof(g_szCall[1]), "%s", pSub ? pSub : "");
		g_szCall[0][sizeof(g_szCall[0]) - 1] = g_szCall[1][sizeof(g_szCall[1]) - 1] = 0;
		g_fCallUntil = g_pLTClient->GetTime() + kCallTime;
		VRLog::Msg("VRMatch: callout \"%s\" \"%s\"", g_szCall[0], g_szCall[1]);
	}

	const char* SpreeName(int n)
	{
		switch (n)
		{
			case 5:  return "Killing Spree";
			case 10: return "Rampage";
			case 15: return "Dominating";
			case 20: return "Unstoppable";
		}
		return (n >= 25 && n % 5 == 0) ? "Godlike" : LTNULL;
	}

	void StartMatch()
	{
		g_bInMatch = true;
		g_bFirstBlood = false;
		g_nMatchKills = g_nMatchDeaths = 0;
		g_nSpree = g_nChain = 0;
		g_fLastKill = -100.0f;
		g_nRankAtStart = RankOf(g_R.nKills);
		g_nLastTick = GetTickCount();
		VRLog::Msg("VRMatch: a match starts");
		// The last match's line, now that a screen is up to show it.
		for (int i = 0; i < 2; ++i)
		{
			if (g_szPending[i][0] && g_pGameClientShell)
				g_pGameClientShell->CSPrint(g_szPending[i]);
			g_szPending[i][0] = 0;
		}
	}
}

void VRMatch::OnFrag(uint32 nVictim, uint32 nKiller, uint32 nLocal)
{
	Load();
	if (!g_bInMatch) StartMatch();
	const float fNow = g_pLTClient->GetTime();
	const bool bSuicide = (nVictim == nKiller);

	if (nVictim == nLocal)
	{
		g_nLastKiller = bSuicide ? 0xFFFFFFFF : nKiller;
		++g_R.nDeaths;
		++g_nMatchDeaths;
		++g_nSesDeaths;
		DiaryCounts();
		if (bSuicide) ++g_R.nSuicides;
		g_nSpree = g_nChain = 0;
		if (!bSuicide) g_bFirstBlood = true;
		Save();
		return;
	}
	if (bSuicide) return;

	const bool bFirst = !g_bFirstBlood;
	g_bFirstBlood = true;
	if (nKiller != nLocal) return;

	const int nRankBefore = RankOf(g_R.nKills);
	++g_R.nKills;
	++g_nMatchKills;
	++g_nSesKills;
	DiaryCounts();
	++g_nSpree;
	if (g_nSpree > g_R.nBestSpree)
	{
		g_R.nBestSpree = g_nSpree;
		if (g_nSpree >= 5)
		{
			char sz[96];
			_snprintf(sz, sizeof(sz), "Best spree yet online: %d kills without dying", g_nSpree);
			sz[sizeof(sz) - 1] = 0;
			if (g_nSpree == 5 || g_nSpree % 5 == 0) DiaryEvent(sz);
		}
	}
	g_nChain = (fNow - g_fLastKill <= kChain) ? g_nChain + 1 : 1;
	g_fLastKill = fNow;
	CountGun();
	Save();

	// The biggest thing that just happened, and a promotion under it.
	const char* pMain = LTNULL;
	if (SpreeName(g_nSpree))  pMain = SpreeName(g_nSpree);
	else if (g_nChain >= 3)   pMain = "Multi Kill";
	else if (g_nChain == 2)   pMain = "Double Kill";
	else if (bFirst)          pMain = "First Blood";
	char szSub[64] = "";
	const int nRank = RankOf(g_R.nKills);
	if (nRank > nRankBefore)
	{
		char szRank[32];
		RankName(nRank, szRank, sizeof(szRank));
		_snprintf(szSub, sizeof(szSub), "Promoted: %s", szRank);
		szSub[sizeof(szSub) - 1] = 0;
		char szDay[96];
		_snprintf(szDay, sizeof(szDay), "Promoted to %s online, at %d kills", szRank, g_R.nKills);
		szDay[sizeof(szDay) - 1] = 0;
		DiaryEvent(szDay);
	}
	if (pMain || szSub[0])
		Callout(pMain ? pMain : szSub, pMain ? szSub : "");
}

void VRMatch::OnMatchEnd()
{
	if (!g_bInMatch) return;
	Load();
	g_bInMatch = false;

	// A win: the most kills in a free-for-all, the higher score in a team game.
	bool bWin = false;
	CClientInfoMgr* pCI = g_pInterfaceMgr ? g_pInterfaceMgr->GetClientInfoMgr() : LTNULL;
	CLIENT_INFO* pMe = pCI ? pCI->GetLocalClient() : LTNULL;
	if (pMe && g_pGameClientShell)
	{
		if (g_pGameClientShell->GetGameType() == COOPERATIVE_ASSAULT)
		{
			TEAM_INFO* pMine = pCI->GetTeam(pMe->team);
			TEAM_INFO* pThem = pCI->GetTeam(pMe->team == 1 ? 2 : 1);
			bWin = pMine && pThem && pMine->nScore > pThem->nScore;
		}
		else
		{
			bWin = pMe->nFrags > 0;
			for (CLIENT_INFO* p = pCI->GetFirstClient(); p; p = p->pNext)
				if (p != pMe && p->nFrags >= pMe->nFrags) bWin = false;
		}
	}
	++g_R.nMatches;
	if (bWin) ++g_R.nWins;
	Save();
	++g_nSesMatches;
	if (bWin) ++g_nSesWins;
	DiaryCounts();
	if (bWin)
	{
		char szDay[96];
		_snprintf(szDay, sizeof(szDay), "Won a match online: %d kill%s, %d death%s",
			g_nMatchKills, g_nMatchKills == 1 ? "" : "s", g_nMatchDeaths, g_nMatchDeaths == 1 ? "" : "s");
		szDay[sizeof(szDay) - 1] = 0;
		DiaryEvent(szDay);
	}

	_snprintf(g_szPending[0], sizeof(g_szPending[0]), "Last match: %d kill%s, %d death%s%s",
		g_nMatchKills, g_nMatchKills == 1 ? "" : "s", g_nMatchDeaths, g_nMatchDeaths == 1 ? "" : "s",
		bWin ? ". A win." : ".");
	g_szPending[1][0] = 0;
	const int nRank = RankOf(g_R.nKills);
	if (nRank > g_nRankAtStart)
	{
		char szRank[32];
		RankName(nRank, szRank, sizeof(szRank));
		_snprintf(g_szPending[1], sizeof(g_szPending[1]), "Promoted: %s", szRank);
	}
	g_szPending[0][sizeof(g_szPending[0]) - 1] = g_szPending[1][sizeof(g_szPending[1]) - 1] = 0;
	VRLog::Msg("VRMatch: match over: %d kills, %d deaths, win %d; record %d matches, %d wins",
		g_nMatchKills, g_nMatchDeaths, (int)bWin, g_R.nMatches, g_R.nWins);
}

void VRMatch::Tick()
{
	CGameClientShell* pShell = g_pGameClientShell;
	const bool bOnline = pShell && pShell->IsMultiplayerGame() && pShell->IsInWorld();
	if (!bOnline)
	{
		// Left mid-match: the kills and deaths are saved, the match does not count.
		if (g_bInMatch && !(pShell && pShell->IsMultiplayerGame()))
		{
			g_bInMatch = false;
			Save();
			VRLog::Msg("VRMatch: left the match before its end");
		}
		return;
	}
	Load();
	if (!g_bInMatch) StartMatch();
	const DWORD nNow = GetTickCount();
	const DWORD nStep = nNow - g_nLastTick;
	g_nLastTick = nNow;
	if (nStep < 1000) g_R.fSeconds += 0.001 * (double)nStep;
}

void VRMatch::Draw()
{
	if (!g_szCall[0][0] || !g_pLTClient || !g_pInterfaceResMgr) return;
	const float fNow = g_pLTClient->GetTime();
	if (fNow >= g_fCallUntil) { g_szCall[0][0] = 0; return; }
	if (!g_pGameClientShell || !g_pGameClientShell->IsMultiplayerGame()) return;

	HSURFACE hScreen = g_pLTClient->GetScreenSurface();
	uint32 w = 0, h = 0;
	g_pLTClient->GetSurfaceDims(hScreen, &w, &h);
	CLTGUIFont* pBig = g_pInterfaceResMgr->GetLargeFont();
	CLTGUIFont* pSmall = g_pInterfaceResMgr->GetMediumFont();
	if (!pBig || !pSmall) return;
	// Gold, the color of the game's own titles; fading over the last half second.
	const float fLeft = g_fCallUntil - fNow;
	const float a = fLeft < 0.5f ? fLeft / 0.5f : 1.0f;
	const HLTCOLOR cMain = SETRGB((uint8)(255 * a), (uint8)(210 * a), (uint8)(90 * a));
	const HLTCOLOR cSub  = SETRGB((uint8)(235 * a), (uint8)(235 * a), (uint8)(235 * a));
	int y = (int)(0.24f * (float)h);
	pBig->Draw(g_szCall[0], hScreen, (int)(w / 2), y, LTF_JUSTIFY_CENTER, cMain);
	if (g_szCall[1][0])
	{
		y += pBig->GetHeight() + 4;
		pSmall->Draw(g_szCall[1], hScreen, (int)(w / 2), y, LTF_JUSTIFY_CENTER, cSub);
	}
}

uint32 VRMatch::LastKiller()
{
	return g_nLastKiller;
}

void VRMatch::RecordLines(char* pLine1, int n1, char* pLine2, int n2)
{
	pLine1[0] = pLine2[0] = 0;
	Load();
	if (!g_R.nKills && !g_R.nDeaths && !g_R.nMatches) return;
	const int r = RankOf(g_R.nKills);
	char szRank[32];
	RankName(r, szRank, sizeof(szRank));
	_snprintf(pLine1, n1, "Online record: %s. %d kills, %d deaths, %d wins in %d matches, best spree %d.",
		szRank, g_R.nKills, g_R.nDeaths, g_R.nWins, g_R.nMatches, g_R.nBestSpree);
	pLine1[n1 - 1] = 0;

	int nFav = -1;
	for (int i = 0; i < g_R.nGuns; ++i)
		if (nFav < 0 || g_R.nGunKills[i] > g_R.nGunKills[nFav]) nFav = i;
	char szNext[64] = "";
	if (r + 1 < kRankCount)
	{
		char szN[32];
		RankName(r + 1, szN, sizeof(szN));
		_snprintf(szNext, sizeof(szNext), " Next rank, %s, at %d kills.", szN, kRanks[r + 1].nKills);
		szNext[sizeof(szNext) - 1] = 0;
	}
	const int nMin = (int)(g_R.fSeconds / 60.0);
	char szFav[64] = "";
	if (nFav >= 0)
	{
		_snprintf(szFav, sizeof(szFav), "Favorite gun: %s. ", g_R.szGun[nFav]);
		szFav[sizeof(szFav) - 1] = 0;
	}
	_snprintf(pLine2, n2, "%s%dh %02dm played.%s", szFav, nMin / 60, nMin % 60, szNext);
	pLine2[n2 - 1] = 0;
}
