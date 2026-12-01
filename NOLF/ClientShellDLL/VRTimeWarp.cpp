// ----------------------------------------------------------------------- //
//
// MODULE  : VRTimeWarp.cpp
//
// PURPOSE : Slows the game's clock. See VRTimeWarp.h.
//
// ----------------------------------------------------------------------- //

#include "stdafx.h"
#include "VRTimeWarp.h"
#include "VRLog.h"
#include <windows.h>

namespace
{
	typedef BOOL  (WINAPI *PFN_QPC)(LARGE_INTEGER*);
	typedef DWORD (WINAPI *PFN_Ms)(void);

	// The real clocks, straight from their own DLLs.
	PFN_QPC s_pRealQPC = NULL;
	PFN_Ms  s_pRealTGT = NULL;		// timeGetTime
	PFN_Ms  s_pRealGTC = NULL;		// GetTickCount

	CRITICAL_SECTION s_cs;
	bool     s_bInit = false;
	bool     s_bWarped = false;		// left real time at least once: the made clocks are in use
	double   s_fScale = 1.0;
	LONGLONG s_qFreq = 1;
	// The made performance counter: s_qVirt0 + (real - s_qReal0) * scale.
	LONGLONG s_qReal0 = 0, s_qVirt0 = 0;
	// The made millisecond clocks: their real readings at the first warp, plus the made
	// counter's time since then.
	LONGLONG s_qWarpStart = 0;
	DWORD    s_msTGT0 = 0, s_msGTC0 = 0;
	bool     s_bServerDone = false;

	LONGLONG RealNow()
	{
		LARGE_INTEGER q; q.QuadPart = 0;
		if (s_pRealQPC) s_pRealQPC(&q); else QueryPerformanceCounter(&q);
		return q.QuadPart;
	}

	// Under s_cs.
	LONGLONG VirtNowLocked()
	{
		const LONGLONG r = RealNow();
		return s_qVirt0 + (LONGLONG)((double)(r - s_qReal0) * s_fScale);
	}

	BOOL WINAPI WarpQPC(LARGE_INTEGER* p)
	{
		if (!p) return FALSE;
		if (!s_bWarped) return s_pRealQPC(p);
		EnterCriticalSection(&s_cs);
		p->QuadPart = VirtNowLocked();
		LeaveCriticalSection(&s_cs);
		return TRUE;
	}

	DWORD MadeMs(DWORD ms0)
	{
		EnterCriticalSection(&s_cs);
		const LONGLONG v = VirtNowLocked();
		LeaveCriticalSection(&s_cs);
		return ms0 + (DWORD)((v - s_qWarpStart) * 1000 / s_qFreq);
	}

	DWORD WINAPI WarpTGT()
	{
		if (!s_bWarped) return s_pRealTGT();
		return MadeMs(s_msTGT0);
	}

	DWORD WINAPI WarpGTC()
	{
		if (!s_bWarped) return s_pRealGTC();
		return MadeMs(s_msGTC0);
	}

	bool PatchPointer(void** ppSlot, void* pNew)
	{
		DWORD dwOld = 0;
		if (!VirtualProtect(ppSlot, sizeof(void*), PAGE_READWRITE, &dwOld)) return false;
		*ppSlot = pNew;
		DWORD dwDummy = 0;
		VirtualProtect(ppSlot, sizeof(void*), dwOld, &dwDummy);
		return true;
	}

	// One module's import of szDll!szFunc, pointed at pNew. The number patched (0 or 1).
	int PatchImport(HMODULE hMod, const char* szDll, const char* szFunc, void* pNew)
	{
		if (!hMod) return 0;
		BYTE* pBase = (BYTE*)hMod;
		IMAGE_DOS_HEADER* pDos = (IMAGE_DOS_HEADER*)pBase;
		IMAGE_NT_HEADERS* pNt = (IMAGE_NT_HEADERS*)(pBase + pDos->e_lfanew);
		IMAGE_DATA_DIRECTORY& dirImp = pNt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
		if (!dirImp.VirtualAddress) return 0;
		for (IMAGE_IMPORT_DESCRIPTOR* pImp = (IMAGE_IMPORT_DESCRIPTOR*)(pBase + dirImp.VirtualAddress); pImp->Name; pImp++)
		{
			if (_stricmp((const char*)(pBase + pImp->Name), szDll) != 0) continue;
			if (!pImp->OriginalFirstThunk) continue;		// no names to match by
			IMAGE_THUNK_DATA* pNames = (IMAGE_THUNK_DATA*)(pBase + pImp->OriginalFirstThunk);
			IMAGE_THUNK_DATA* pAddrs = (IMAGE_THUNK_DATA*)(pBase + pImp->FirstThunk);
			for (; pNames->u1.AddressOfData; pNames++, pAddrs++)
			{
				if (IMAGE_SNAP_BY_ORDINAL(pNames->u1.Ordinal)) continue;
				IMAGE_IMPORT_BY_NAME* pName = (IMAGE_IMPORT_BY_NAME*)(pBase + pNames->u1.AddressOfData);
				if (strcmp((const char*)pName->Name, szFunc) != 0) continue;
				if ((void*)pAddrs->u1.Function == pNew) return 1;
				return PatchPointer((void**)&pAddrs->u1.Function, pNew) ? 1 : 0;
			}
		}
		return 0;
	}

	int PatchModule(HMODULE hMod)
	{
		int n = 0;
		n += PatchImport(hMod, "KERNEL32.dll", "QueryPerformanceCounter", (void*)WarpQPC);
		n += PatchImport(hMod, "WINMM.dll", "timeGetTime", (void*)WarpTGT);
		n += PatchImport(hMod, "KERNEL32.dll", "GetTickCount", (void*)WarpGTC);
		return n;
	}

	void PatchServer()
	{
		if (s_bServerDone) return;
		HMODULE hSrv = GetModuleHandleA("server.dll");
		if (!hSrv) return;
		s_bServerDone = true;
		const int n = PatchModule(hSrv);
		VRLog::Msg("VRTimeWarp: server.dll's clocks patched (%d of 2)", n);
	}
}

void VRTimeWarp_Install()
{
	if (s_bInit) return;
	HMODULE hK = GetModuleHandleA("kernel32.dll");
	HMODULE hW = LoadLibraryA("winmm.dll");
	s_pRealQPC = hK ? (PFN_QPC)GetProcAddress(hK, "QueryPerformanceCounter") : NULL;
	s_pRealGTC = hK ? (PFN_Ms)GetProcAddress(hK, "GetTickCount") : NULL;
	s_pRealTGT = hW ? (PFN_Ms)GetProcAddress(hW, "timeGetTime") : NULL;
	if (!s_pRealQPC || !s_pRealGTC || !s_pRealTGT)
	{
		VRLog::Msg("VRTimeWarp: the real clocks were not found - no slow motion");
		return;
	}
	LARGE_INTEGER f;
	if (!QueryPerformanceFrequency(&f) || f.QuadPart <= 0) { VRLog::Msg("VRTimeWarp: no performance counter - no slow motion"); return; }
	s_qFreq = f.QuadPart;
	InitializeCriticalSection(&s_cs);
	s_bInit = true;
	const int n = PatchModule(GetModuleHandleA(NULL));
	VRLog::Msg("VRTimeWarp: lithtech.exe's clocks patched (%d of 3)", n);
	PatchServer();
}

void VRTimeWarp_SetScale(float fScale)
{
	if (!s_bInit) return;
	PatchServer();
	if (fScale < 0.05f) fScale = 0.05f;
	if (fScale > 1.0f) fScale = 1.0f;
	EnterCriticalSection(&s_cs);
	if ((double)fScale != s_fScale)
	{
		const LONGLONG r = RealNow();
		if (!s_bWarped)
		{
			// The first warp: the made clocks start from the real readings now.
			s_qReal0 = s_qVirt0 = s_qWarpStart = r;
			s_msTGT0 = s_pRealTGT();
			s_msGTC0 = s_pRealGTC();
			s_bWarped = true;
		}
		else
		{
			s_qVirt0 = s_qVirt0 + (LONGLONG)((double)(r - s_qReal0) * s_fScale);
			s_qReal0 = r;
		}
		VRLog::Msg("VRTimeWarp: the game runs at %.2f of real time", fScale);
		s_fScale = (double)fScale;
	}
	LeaveCriticalSection(&s_cs);
}

float VRTimeWarp_GetScale()
{
	return (float)s_fScale;
}
