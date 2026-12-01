// ----------------------------------------------------------------------- //
//
// MODULE  : VRServices.cpp
//
// PURPOSE : Autosaves, the update notice and the Discord status. See
//           VRServices.h.
//
// ----------------------------------------------------------------------- //
#include "stdafx.h"
#include "VRServices.h"
#include "VRLog.h"
#include "VRShared.h"
#include "GameClientShell.h"
#include "InterfaceMgr.h"
#include "MissionMgr.h"
#include "CMoveMgr.h"
#include "ClientUtilities.h"
#include "WinUtil.h"
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <string>

#pragma comment(lib, "winhttp.lib")

extern CGameClientShell* g_pGameClientShell;

namespace
{
	// ------------------------------------------------------------------
	// Where things are. The game runs from VR\game\lithtech.exe, so the VR
	// folder is two levels up from the exe (the dev tree has the same shape).
	// ------------------------------------------------------------------
	const char* VRRoot()
	{
		static char s_sz[MAX_PATH] = "";
		if (!s_sz[0])
		{
			char sz[MAX_PATH] = "";
			GetModuleFileNameA(NULL, sz, MAX_PATH);
			for (int k = 0; k < 2; ++k) { char* p = strrchr(sz, '\\'); if (p) *p = 0; }
			strncpy(s_sz, sz, MAX_PATH - 1);
		}
		return s_sz;
	}

	// The installed version: version.txt is "No One Lives Forever VR 1.4.0.47".
	void InstalledVersion(char* pOut, int nOut)
	{
		pOut[0] = 0;
		char szPath[MAX_PATH];
		_snprintf(szPath, MAX_PATH, "%s\\version.txt", VRRoot());
		FILE* f = fopen(szPath, "r");
		if (!f) return;
		char szLine[128] = "";
		fgets(szLine, sizeof(szLine), f);
		fclose(f);
		const char* p = strrchr(szLine, ' ');
		p = p ? p + 1 : szLine;
		int n = 0;
		while (*p && n < nOut - 1 && ((*p >= '0' && *p <= '9') || *p == '.')) pOut[n++] = *p++;
		pOut[n] = 0;
	}

	// a > b, numbers compared part by part ("1.10" > "1.9", "1.4.0.47" > "1.4").
	bool NewerThan(const char* a, const char* b)
	{
		while (*a || *b)
		{
			const int na = atoi(a), nb = atoi(b);
			if (na != nb) return na > nb;
			while (*a && *a != '.') ++a;
			while (*b && *b != '.') ++b;
			if (*a == '.') ++a;
			if (*b == '.') ++b;
		}
		return false;
	}

	// ------------------------------------------------------------------
	// AUTOSAVES
	// ------------------------------------------------------------------
	float s_fPlaySinceSave = 0.0f;		// seconds of play since the last save or load
	DWORD s_dwDangerAt = 0;				// tick of the last damage taken or shot fired
	bool  s_bObjectivePending = false;
	const int kAutoSlots = 3;

	bool Quiet(const char** ppWhy)
	{
		CGameClientShell* g = g_pGameClientShell;
		if (!g || !g_pInterfaceMgr) { *ppWhy = "no shell"; return false; }
		if (g_pInterfaceMgr->GetGameState() != GS_PLAYING) { *ppWhy = "not playing"; return false; }
		if (!g->CanSaveGame()) { *ppWhy = "cannot save here (cutscene or not in a world)"; return false; }
		if (g->IsPlayerDead()) { *ppWhy = "dead or dying"; return false; }
		CMoveMgr* pMove = g->GetMoveMgr();
		if (pMove && !pMove->IsOnGround()) { *ppWhy = "in the air"; return false; }
		if (pMove && pMove->IsBodyInLiquid()) { *ppWhy = "in water"; return false; }
		if (s_dwDangerAt && GetTickCount() - s_dwDangerAt < 15000) { *ppWhy = "a fight in the last 15 s"; return false; }
		return true;
	}

	void DoAutosave(const char* pReason)
	{
		CGameClientShell* g = g_pGameClientShell;
		// The slot to use: an empty one, else the oldest.
		int nSlot = 1;
		long nOldest = 0x7fffffff;
		for (int k = 1; k <= kAutoSlots; ++k)
		{
			char szKey[16], szVal[256] = "", szFile[64];
			sprintf(szKey, "Auto%d", k);
			sprintf(szFile, "Save\\Auto%d.sav", k);
			CWinUtil::WinGetPrivateProfileString(GAME_NAME, szKey, "", szVal, sizeof(szVal), SAVEGAMEINI_FILENAME);
			if (!szVal[0] || !CWinUtil::FileExist(szFile)) { nSlot = k; nOldest = -1; break; }
			const char* pTime = strrchr(szVal, '|');
			const long nTime = pTime ? atol(pTime + 1) : 0;
			if (nTime < nOldest) { nOldest = nTime; nSlot = k; }
		}
		int nMission = -1, nScene = -1;
		if (!g->IsCustomLevel()) { nMission = g->GetCurrentMission(); nScene = g->GetCurrentLevel(); }
		time_t now; time(&now);
		char szKey[16], szVal[256], szFile[64];
		sprintf(szKey, "Auto%d", nSlot);
		sprintf(szFile, "Save\\Auto%d.sav", nSlot);
		_snprintf(szVal, sizeof(szVal), "%s|%d,%d|%ld", g->GetCurrentWorldName(), nMission, nScene, (long)now);
		CWinUtil::WinWritePrivateProfileString(GAME_NAME, szKey, szVal, SAVEGAMEINI_FILENAME);
		g->SaveGame(szFile);
		char szSaid[] = "Autosaved";
		g->CSPrint(szSaid);
		VRLog::Msg("VRAutosave: slot %d (%s), %s", nSlot, pReason, g->GetCurrentWorldName());
	}

	void AutosaveTick()
	{
		CGameClientShell* g = g_pGameClientShell;
		if (!g || !g_pInterfaceMgr || g->GetGameType() != SINGLE || !g->IsInWorld()) return;
		if (g_pInterfaceMgr->GetGameState() != GS_PLAYING) return;
		float dt = g_pLTClient->GetFrameTime();
		if (dt < 0.0f) dt = 0.0f;
		if (dt > 0.25f) dt = 0.25f;
		s_fPlaySinceSave += dt;
		// Off (0) is off for both: no timer and no objective saves.
		const float fMin = GetConsoleFloat("VRAutosave", 5.0f);
		if (fMin <= 0.0f) { s_bObjectivePending = false; return; }
		const bool bTimer = s_fPlaySinceSave >= fMin * 60.0f;
		const bool bObjective = s_bObjectivePending && s_fPlaySinceSave >= 30.0f;
		if (!bTimer && !bObjective) return;
		const char* pWhy = "";
		if (!Quiet(&pWhy))
		{
			static DWORD s_dwSaid = 0;
			if (GetTickCount() - s_dwSaid > 30000) { s_dwSaid = GetTickCount(); VRLog::Msg("VRAutosave: due, waiting (%s)", pWhy); }
			return;
		}
		DoAutosave(bObjective ? "objective" : "timer");
		s_bObjectivePending = false;
	}

	// ------------------------------------------------------------------
	// THE UPDATE NOTICE
	// ------------------------------------------------------------------
	volatile LONG s_nUpdateState = 0;		// 0 not started, 1 asking, 2 done
	char s_szUpdate[24] = "";

	DWORD WINAPI UpdateThread(LPVOID)
	{
		std::string body;
		HINTERNET hS = WinHttpOpen(L"NOLF-VR-update-check", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
		if (hS)
		{
			WinHttpSetTimeouts(hS, 5000, 5000, 5000, 5000);
			HINTERNET hC = WinHttpConnect(hS, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
			HINTERNET hR = hC ? WinHttpOpenRequest(hC, L"GET", L"/repos/GameOrDie007/No-One-Lives-Forever-VR/releases/latest",
				NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : NULL;
			if (hR && WinHttpSendRequest(hR, L"Accept: application/vnd.github+json\r\n", (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
				&& WinHttpReceiveResponse(hR, NULL))
			{
				DWORD dwStatus = 0, dwLen = sizeof(dwStatus);
				WinHttpQueryHeaders(hR, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &dwStatus, &dwLen, NULL);
				if (dwStatus == 200)
				{
					char buf[4096];
					DWORD dwRead = 0;
					while (body.size() < 65536 && WinHttpReadData(hR, buf, sizeof(buf), &dwRead) && dwRead)
						body.append(buf, dwRead);
				}
				else VRLog::Msg("VRUpdate: the release list answered %u", dwStatus);
			}
			if (hR) WinHttpCloseHandle(hR);
			if (hC) WinHttpCloseHandle(hC);
			WinHttpCloseHandle(hS);
		}
		char szTag[24] = "";
		const size_t at = body.find("\"tag_name\"");
		if (at != std::string::npos)
		{
			size_t q = body.find('"', body.find(':', at) + 1);
			if (q != std::string::npos)
			{
				++q;
				if (q < body.size() && (body[q] == 'v' || body[q] == 'V')) ++q;
				int n = 0;
				while (q < body.size() && n < 23 && ((body[q] >= '0' && body[q] <= '9') || body[q] == '.')) szTag[n++] = body[q++];
				szTag[n] = 0;
			}
		}
		char szHave[24];
		InstalledVersion(szHave, sizeof(szHave));
		if (szTag[0] && szHave[0] && NewerThan(szTag, szHave))
		{
			strcpy(s_szUpdate, szTag);
			VRLog::Msg("VRUpdate: version %s is out (this is %s)", szTag, szHave);
		}
		else VRLog::Msg("VRUpdate: %s (this is %s, latest %s)", szTag[0] ? "up to date" : "no answer, nothing shown",
						szHave[0] ? szHave : "?", szTag[0] ? szTag : "-");
		InterlockedExchange(&s_nUpdateState, 2);
		return 0;
	}

	// ------------------------------------------------------------------
	// DISCORD STATUS, through Discord's local pipe (no library): a frame is
	// an opcode, a length and JSON. Handshake first, then SET_ACTIVITY.
	// ------------------------------------------------------------------
	CRITICAL_SECTION s_csDiscord;
	bool   s_bDiscordStarted = false;
	HANDLE s_hDiscordWake = NULL;
	std::string s_sActivity;				// the JSON of the activity to show
	LONG   s_nActivitySerial = 0;

	bool PipeWrite(HANDLE h, int nOp, const std::string& s)
	{
		std::string frame(8, '\0');
		const int nLen = (int)s.size();
		memcpy(&frame[0], &nOp, 4);
		memcpy(&frame[4], &nLen, 4);
		frame += s;
		DWORD dw = 0;
		return WriteFile(h, frame.data(), (DWORD)frame.size(), &dw, NULL) && dw == frame.size();
	}

	bool PipeRead(HANDLE h, std::string* pOut)
	{
		int hdr[2] = { 0, 0 };
		DWORD dw = 0;
		if (!ReadFile(h, hdr, 8, &dw, NULL) || dw != 8 || hdr[1] < 0 || hdr[1] > 65536) return false;
		std::string s((size_t)hdr[1], '\0');
		DWORD got = 0;
		while (got < (DWORD)hdr[1])
		{
			if (!ReadFile(h, &s[got], (DWORD)hdr[1] - got, &dw, NULL) || !dw) return false;
			got += dw;
		}
		if (pOut) *pOut = s;
		return true;
	}

	DWORD WINAPI DiscordThread(LPVOID pApp)
	{
		const std::string sApp((const char*)pApp);
		HANDLE hPipe = INVALID_HANDLE_VALUE;
		LONG nSent = -1;
		bool bSaidMissing = false;
		for (;;)
		{
			if (hPipe == INVALID_HANDLE_VALUE)
			{
				for (int k = 0; k < 10 && hPipe == INVALID_HANDLE_VALUE; ++k)
				{
					char sz[32];
					sprintf(sz, "\\\\.\\pipe\\discord-ipc-%d", k);
					hPipe = CreateFileA(sz, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
				}
				if (hPipe == INVALID_HANDLE_VALUE)
				{
					if (!bSaidMissing) { VRLog::Msg("VRDiscord: Discord is not running - no status shown"); bSaidMissing = true; }
					WaitForSingleObject(s_hDiscordWake, 30000);
					continue;
				}
				std::string sReply;
				if (!PipeWrite(hPipe, 0, "{\"v\":1,\"client_id\":\"" + sApp + "\"}") || !PipeRead(hPipe, &sReply)
					|| sReply.find("READY") == std::string::npos)
				{
					VRLog::Msg("VRDiscord: Discord refused the connection (%.120s)", sReply.c_str());
					CloseHandle(hPipe); hPipe = INVALID_HANDLE_VALUE;
					WaitForSingleObject(s_hDiscordWake, 60000);
					continue;
				}
				VRLog::Msg("VRDiscord: connected");
				bSaidMissing = false;
				nSent = -1;
			}
			std::string sAct;
			LONG nSerial;
			EnterCriticalSection(&s_csDiscord);
			sAct = s_sActivity; nSerial = s_nActivitySerial;
			LeaveCriticalSection(&s_csDiscord);
			if (nSerial != nSent && !sAct.empty())
			{
				char szNonce[32];
				sprintf(szNonce, "%ld", (long)nSerial);
				const std::string sCmd = "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" + std::to_string((unsigned long)GetCurrentProcessId())
					+ ",\"activity\":" + sAct + "},\"nonce\":\"" + szNonce + "\"}";
				std::string sReply;
				if (!PipeWrite(hPipe, 1, sCmd) || !PipeRead(hPipe, &sReply))
				{
					VRLog::Msg("VRDiscord: lost Discord");
					CloseHandle(hPipe); hPipe = INVALID_HANDLE_VALUE;
					continue;
				}
				if (sReply.find("\"ERROR\"") != std::string::npos) VRLog::Msg("VRDiscord: Discord said %.200s", sReply.c_str());
				nSent = nSerial;
			}
			// at most every 15 s; woken early only to retry a connection
			Sleep(15000);
		}
		return 0;
	}

	std::string JsonStr(const char* p)
	{
		std::string s = "\"";
		for (; p && *p; ++p)
		{
			const unsigned char c = (unsigned char)*p;
			if (c == '"' || c == '\\') { s += '\\'; s += (char)c; }
			else if (c < 0x20) s += ' ';
			else if (c < 0x80) s += (char)c;
		}
		return s + "\"";
	}

	void DiscordTick()
	{
		if (GetConsoleFloat("VRDiscord", 1.0f) <= 0.0f) return;
		static char s_szApp[32] = "";
		if (!s_bDiscordStarted)
		{
			GetConsoleString("VRDiscordApp", s_szApp, "");
			s_bDiscordStarted = true;
			bool bDigits = s_szApp[0] != 0;
			for (const char* p = s_szApp; *p; ++p) if (*p < '0' || *p > '9') bDigits = false;
			if (!bDigits) { VRLog::Msg("VRDiscord: no Discord application set (VRDiscordApp) - no status shown"); s_szApp[0] = 0; return; }
			InitializeCriticalSection(&s_csDiscord);
			s_hDiscordWake = CreateEventA(NULL, FALSE, FALSE, NULL);
			HANDLE h = CreateThread(NULL, 0, DiscordThread, s_szApp, 0, NULL);
			if (h) CloseHandle(h);
			VRLog::Msg("VRDiscord: started");
		}
		if (!s_szApp[0]) return;

		// What the player is doing, in plain words. Checked twice a second;
		// sent only when it changes (and the thread keeps to 15 s).
		static DWORD s_dwLook = 0;
		if (GetTickCount() - s_dwLook < 500) return;
		s_dwLook = GetTickCount();
		CGameClientShell* g = g_pGameClientShell;
		char szDetails[128] = "In the menus";
		if (g && g_pInterfaceMgr)
		{
			const GameState eState = g_pInterfaceMgr->GetGameState();
			if (g->IsInWorld() && g->IsUsingExternalCamera())
				strcpy(szDetails, "Watching a cutscene");
			else if (g->IsInWorld() && (eState == GS_PLAYING || eState == GS_FOLDER || eState == GS_POPUP))
			{
				if (g->GetGameType() != SINGLE) strcpy(szDetails, "Playing online");
				else
				{
					strcpy(szDetails, "Playing");
					MISSION* pM = (g_pMissionMgr && !g->IsCustomLevel()) ? g_pMissionMgr->GetMission(g->GetCurrentMission()) : LTNULL;
					if (pM && pM->nNameId)
					{
						HSTRING h = g_pLTClient->FormatString(pM->nNameId);
						const char* pName = h ? g_pLTClient->GetStringData(h) : LTNULL;
						if (pName && *pName) _snprintf(szDetails, sizeof(szDetails), "Playing: %s", pName);
						if (h) g_pLTClient->FreeString(h);
					}
				}
			}
		}
		static time_t s_tStart = 0;
		if (!s_tStart) time(&s_tStart);
		const std::string sAct = std::string("{\"details\":") + JsonStr(szDetails)
			+ ",\"state\":" + JsonStr(VRShared::IsLive() ? "In VR" : "Flat")
			+ ",\"timestamps\":{\"start\":" + std::to_string((long long)s_tStart) + "}"
			+ ",\"assets\":{\"large_image\":\"cover\",\"large_text\":\"No One Lives Forever VR\",\"small_image\":\"skull\",\"small_text\":\"Game Or Die\"}"
			+ ",\"buttons\":[{\"label\":\"Get No One Lives Forever VR\",\"url\":\"https://gameordie.net/mods\"},"
			  "{\"label\":\"Join the Game Or Die Discord\",\"url\":\"https://discord.com/invite/tZdccWFpAc\"}]}";
		EnterCriticalSection(&s_csDiscord);
		if (sAct != s_sActivity) { s_sActivity = sAct; ++s_nActivitySerial; }
		LeaveCriticalSection(&s_csDiscord);
	}
}

namespace VRServices
{

void Tick()
{
	// The update check: once, at start, when allowed.
	if (s_nUpdateState == 0)
	{
		if (GetConsoleFloat("VRUpdateCheck", 1.0f) > 0.0f)
		{
			InterlockedExchange(&s_nUpdateState, 1);
			HANDLE h = CreateThread(NULL, 0, UpdateThread, NULL, 0, NULL);
			if (h) CloseHandle(h);
			else InterlockedExchange(&s_nUpdateState, 2);
		}
		else
		{
			InterlockedExchange(&s_nUpdateState, 2);
			VRLog::Msg("VRUpdate: the check is off (VRUpdateCheck 0)");
		}
	}
	AutosaveTick();
	DiscordTick();
}

void NoteDanger()    { s_dwDangerAt = GetTickCount(); if (!s_dwDangerAt) s_dwDangerAt = 1; }
void NoteObjective() { s_bObjectivePending = true; }
void NoteSaved()     { s_fPlaySinceSave = 0.0f; }

const char* UpdateAvailable() { return (s_nUpdateState == 2) ? s_szUpdate : ""; }

}	// namespace VRServices
