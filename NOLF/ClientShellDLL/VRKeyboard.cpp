// ----------------------------------------------------------------------- //
//
// MODULE  : VRKeyboard.cpp
//
// PURPOSE : A keyboard in the headset (house standard 34). See VRKeyboard.h.
//
// HOW A KEY REACHES THE BOX. The game's text boxes are CLTGUIEditCtrl, and a
// folder that is typing has handed its capture to one (CBaseFolder::SetCapture,
// on the box's click or Enter). A real keyboard's character arrives through
// WM_CHAR -> CGameClientShell::OnChar -> CInterfaceMgr::OnChar -> the folder ->
// the capture; its Backspace, Enter, arrows, Home and End through OnKeyDown.
// The keys here take exactly those two roads, in a real key's order (down,
// character, up), so the box cannot tell them from a keyboard's.
//
// ----------------------------------------------------------------------- //
#include "stdafx.h"
#include "VRKeyboard.h"
#include "VRLog.h"
#include "InterfaceMgr.h"
#include "FolderMgr.h"
#include "BaseFolder.h"
#include "GameClientShell.h"
#include "ltguimgr.h"
#include <windows.h>
#include <string.h>
#include <stdio.h>

extern CGameClientShell* g_pGameClientShell;

namespace
{
	// A key: what it shows, what it types (a character, or a VK_ code when
	// nVK is set), its width in key units, and a controller button's name
	// for its corner.
	struct Key
	{
		const char* pLabel;		// as shown; for letters the lower case
		char        cNormal;	// the character, 0 when it is a control key
		char        cShift;
		int         nVK;		// a control key's VK_ code (or one of ours below)
		float       fUnits;
		const char* pBadge;		// the button that also types it, or null
	};
	enum { KVK_SHIFT = 0x10000, KVK_CAPS, KVK_DONE };

	const Key kRow0[] = {
		{ "`", '`', '~', 0, 1 }, { "1", '1', '!', 0, 1 }, { "2", '2', '@', 0, 1 }, { "3", '3', '#', 0, 1 },
		{ "4", '4', '$', 0, 1 }, { "5", '5', '%', 0, 1 }, { "6", '6', '^', 0, 1 }, { "7", '7', '&', 0, 1 },
		{ "8", '8', '*', 0, 1 }, { "9", '9', '(', 0, 1 }, { "0", '0', ')', 0, 1 }, { "-", '-', '_', 0, 1 },
		{ "=", '=', '+', 0, 1 }, { "Back", 0, 0, VK_BACK, 2, "B" } };
	const Key kRow1[] = {
		{ "Home", 0, 0, VK_HOME, 1 },
		{ "q", 'q', 'Q', 0, 1 }, { "w", 'w', 'W', 0, 1 }, { "e", 'e', 'E', 0, 1 }, { "r", 'r', 'R', 0, 1 },
		{ "t", 't', 'T', 0, 1 }, { "y", 'y', 'Y', 0, 1 }, { "u", 'u', 'U', 0, 1 }, { "i", 'i', 'I', 0, 1 },
		{ "o", 'o', 'O', 0, 1 }, { "p", 'p', 'P', 0, 1 }, { "[", '[', '{', 0, 1 }, { "]", ']', '}', 0, 1 },
		{ "\\", '\\', '|', 0, 1 }, { "End", 0, 0, VK_END, 1 } };
	const Key kRow2[] = {
		{ "Caps", 0, 0, KVK_CAPS, 1.5f },
		{ "a", 'a', 'A', 0, 1 }, { "s", 's', 'S', 0, 1 }, { "d", 'd', 'D', 0, 1 }, { "f", 'f', 'F', 0, 1 },
		{ "g", 'g', 'G', 0, 1 }, { "h", 'h', 'H', 0, 1 }, { "j", 'j', 'J', 0, 1 }, { "k", 'k', 'K', 0, 1 },
		{ "l", 'l', 'L', 0, 1 }, { ";", ';', ':', 0, 1 }, { "'", '\'', '"', 0, 1 },
		{ "Enter", 0, 0, VK_RETURN, 2.5f, "Stick" } };
	const Key kRow3[] = {
		{ "Shift", 0, 0, KVK_SHIFT, 2 },
		{ "z", 'z', 'Z', 0, 1 }, { "x", 'x', 'X', 0, 1 }, { "c", 'c', 'C', 0, 1 }, { "v", 'v', 'V', 0, 1 },
		{ "b", 'b', 'B', 0, 1 }, { "n", 'n', 'N', 0, 1 }, { "m", 'm', 'M', 0, 1 }, { ",", ',', '<', 0, 1 },
		{ ".", '.', '>', 0, 1 }, { "/", '/', '?', 0, 1 }, { "Shift", 0, 0, KVK_SHIFT, 3 } };
	const Key kRow4[] = {
		{ "Esc", 0, 0, VK_ESCAPE, 1.5f }, { "Space", ' ', ' ', 0, 7.5f, "A" },
		{ "<", 0, 0, VK_LEFT, 1 }, { ">", 0, 0, VK_RIGHT, 1 }, { "Done", 0, 0, KVK_DONE, 4 } };

	struct Row { const Key* pKeys; int n; };
	const Row kRows[5] = {
		{ kRow0, sizeof(kRow0) / sizeof(Key) }, { kRow1, sizeof(kRow1) / sizeof(Key) },
		{ kRow2, sizeof(kRow2) / sizeof(Key) }, { kRow3, sizeof(kRow3) / sizeof(Key) },
		{ kRow4, sizeof(kRow4) / sizeof(Key) } };
	const float kUnitsWide = 15.0f;

	// State
	bool  s_bOpen = false;
	CLTGUIEditCtrl* s_pBox = LTNULL;		// the box being typed into
	int   s_nX = 0, s_nY = 0, s_nW = 0, s_nH = 0;	// the keyboard, in menu coordinates
	bool  s_bShift = false, s_bCaps = false;
	const Key* s_pHover[2] = { LTNULL, LTNULL };	// under each hand's pointer
	const Key* s_pHeld[2]  = { LTNULL, LTNULL };	// held down by each hand's trigger
	DWORD s_dwHeldAt[2] = { 0, 0 }, s_dwRepeatAt[2] = { 0, 0 };
	const Key* s_pSunk = LTNULL;			// drawn pressed for a moment
	DWORD s_dwSunkUntil = 0;
	int   s_nPtrX[2] = { 0, 0 }, s_nPtrY[2] = { 0, 0 };
	bool  s_bPtr[2] = { false, false };
	// controller buttons held for repeat (Backspace)
	DWORD s_dwBackAt = 0, s_dwBackRepeat = 0;

	typedef int (__cdecl *PtrFn)(int, float, float, int*, int*);
	PtrFn PointerFn()
	{
		static PtrFn s_pfn = LTNULL;
		static HMODULE s_hSeen = (HMODULE)(uintptr_t)1;
		HMODULE h = GetModuleHandleA("d3dstub.ren");
		if (h != s_hSeen) { s_hSeen = h; s_pfn = h ? (PtrFn)GetProcAddress(h, "R2D_PointerToCanvas") : LTNULL; }
		return s_pfn;
	}

	// The box the current folder is typing into, or null.
	CLTGUIEditCtrl* TypingBox()
	{
		if (!g_pInterfaceMgr || g_pInterfaceMgr->GetGameState() != GS_FOLDER) return LTNULL;
		CFolderMgr* pFM = g_pInterfaceMgr->GetFolderMgr();
		if (!pFM) return LTNULL;
		CBaseFolder* pF = pFM->GetFolderFromID(pFM->GetCurrentFolderID());
		if (!pF) return LTNULL;
		// THE SAME CLASS, BY ITS VTABLE: the GUI library is prebuilt and may
		// carry no type information, so dynamic_cast is not safe on it. Every
		// text box in the game is a plain CLTGUIEditCtrl (none derive from it).
		CLTGUICtrl* pCap = pF->GetCapture();
		if (!pCap) return LTNULL;
		static CLTGUIEditCtrl s_Sample;
		return (*(void**)pCap == *(void**)&s_Sample) ? (CLTGUIEditCtrl*)pCap : LTNULL;
	}

	void Place()
	{
		const int nSW = (int)g_pInterfaceResMgr->GetScreenWidth();
		const int nSH = (int)g_pInterfaceResMgr->GetScreenHeight();
		s_nW = nSW * 7 / 10;
		s_nH = nSH * 3 / 10;
		s_nX = (nSW - s_nW) / 2;
		const LTIntPt p = s_pBox->GetPos();
		const int nBoxBottom = p.y + s_pBox->GetHeight();
		const int nGap = nSH / 60;
		if (nBoxBottom + nGap + s_nH <= nSH) s_nY = nBoxBottom + nGap;			// below the box
		else if (p.y - nGap - s_nH >= 0)      s_nY = p.y - nGap - s_nH;			// or above it
		else                                  s_nY = nSH - s_nH;
	}

	// Each key's rectangle, walked in order; returns the key at (x, y) or null.
	const Key* KeyAt(int x, int y, LTRect* pOut = LTNULL, const Key* pFind = LTNULL)
	{
		const int nPad = s_nW / 120 + 1;
		const float fUnit = (float)(s_nW - 2 * nPad) / kUnitsWide;
		const int nRowH = (s_nH - 2 * nPad) / 5;
		for (int r = 0; r < 5; ++r)
		{
			float fx = (float)(s_nX + nPad);
			const int y0 = s_nY + nPad + r * nRowH;
			for (int k = 0; k < kRows[r].n; ++k)
			{
				const Key& key = kRows[r].pKeys[k];
				const int x0 = (int)fx, x1 = (int)(fx + key.fUnits * fUnit);
				fx += key.fUnits * fUnit;
				const bool bHit = pFind ? (pFind == &key) : (x >= x0 && x < x1 && y >= y0 && y < y0 + nRowH);
				if (bHit)
				{
					if (pOut) { pOut->left = x0 + 2; pOut->top = y0 + 2; pOut->right = x1 - 2; pOut->bottom = y0 + nRowH - 2; }
					return &key;
				}
			}
		}
		return LTNULL;
	}

	bool OnKeyboard(int x, int y)
	{
		return x >= s_nX && x < s_nX + s_nW && y >= s_nY && y < s_nY + s_nH;
	}

	void SendVK(int nVK)
	{
		g_pInterfaceMgr->OnKeyDown(nVK, 0);
		g_pInterfaceMgr->OnKeyUp(nVK);
	}

	// One key, as a real one would arrive. Logs whether the box took it.
	void Press(const Key* pKey, int nHand)
	{
		if (!pKey) return;
		s_pSunk = pKey; s_dwSunkUntil = GetTickCount() + 110;
		VRShared::Haptic(nHand, 0.22f, 12.0f);
		CLTGUIEditCtrl* pBox = TypingBox();
		char szBefore[128] = "";
		if (pBox && pBox->GetText()) strncpy(szBefore, pBox->GetText(), sizeof(szBefore) - 1);
		const char* pWhat = pKey->pLabel;
		char szCh[2] = { 0, 0 };
		if (pKey->nVK == KVK_SHIFT) { s_bShift = !s_bShift; return; }
		if (pKey->nVK == KVK_CAPS)  { s_bCaps = !s_bCaps; return; }
		if (pKey->nVK == KVK_DONE)  { SendVK(VK_RETURN); pWhat = "Done (Enter)"; }
		else if (pKey->nVK)         SendVK(pKey->nVK);
		else
		{
			bool bUpper = s_bShift;
			if (s_bCaps && pKey->cNormal >= 'a' && pKey->cNormal <= 'z') bUpper = !bUpper;
			const char c = bUpper ? pKey->cShift : pKey->cNormal;
			szCh[0] = c; pWhat = szCh;
			// down, character, up - with Shift held round a capital
			const short vk = VkKeyScanA(c);
			const int nVK = (vk == -1) ? 0 : (vk & 0xFF);
			if (bUpper) g_pInterfaceMgr->OnKeyDown(VK_SHIFT, 0);
			if (nVK && !(c >= ' ' && c <= '~')) g_pInterfaceMgr->OnKeyDown(nVK, 0);
			g_pInterfaceMgr->OnChar(c);
			if (bUpper) g_pInterfaceMgr->OnKeyUp(VK_SHIFT);
			s_bShift = false;		// one character, as on a phone
		}
		CLTGUIEditCtrl* pAfter = TypingBox();
		const char* pNow = (pAfter && pAfter->GetText()) ? pAfter->GetText() : "";
		VRLog::Msg("VRKeyboard: '%s' -> %s (box \"%s\" -> \"%s\")", pWhat,
			!pAfter ? "the box closed" : strcmp(szBefore, pNow) ? "taken" : "NOT TAKEN (box unchanged)",
			szBefore, pNow);
	}

	const Key* FindByVK(int nVK, char c)
	{
		for (int r = 0; r < 5; ++r)
			for (int k = 0; k < kRows[r].n; ++k)
			{
				const Key& key = kRows[r].pKeys[k];
				if ((nVK && key.nVK == nVK) || (!nVK && c && key.cNormal == c)) return &key;
			}
		return LTNULL;
	}
}

namespace VRKeyboard
{

uint32_t Update(const VRSharedState& s, uint32_t nWentL, uint32_t nWentR)
{
	CLTGUIEditCtrl* pBox = VRShared::IsLive() ? TypingBox() : LTNULL;
	if (!pBox)
	{
		if (s_bOpen) VRLog::Msg("VRKeyboard: closed (the box let go)");
		s_bOpen = false; s_pBox = LTNULL;
		s_pHeld[0] = s_pHeld[1] = LTNULL;
		return 0;
	}
	if (!s_bOpen || pBox != s_pBox)
	{
		VRLog::Msg(s_bOpen ? "VRKeyboard: moved to the next box" : "VRKeyboard: open (a text box was chosen)");
		s_bOpen = true; s_pBox = pBox; s_bShift = false;
	}
	Place();		// follows the box if it moves

	uint32_t nOut = KB_OPEN;
	const DWORD dwNow = GetTickCount();
	const uint32_t nWent[2] = { nWentL, nWentR };
	for (int h = 0; h < 2; ++h)
	{
		s_bPtr[h] = false; s_pHover[h] = LTNULL;
		int x = 0, y = 0;
		PtrFn pfn = PointerFn();
		if (s.Hands[h].nActive && pfn && (s.nPointer[h] == 1 || s.nPointer[h] == 2)
			&& pfn((int)s.nPointer[h], s.fPointer[h][0], s.fPointer[h][1], &x, &y))
		{
			s_nPtrX[h] = x; s_nPtrY[h] = y;
			if (OnKeyboard(x, y))
			{
				s_bPtr[h] = true;
				nOut |= (h ? KB_HAND1 : KB_HAND0);
				s_pHover[h] = KeyAt(x, y);
			}
		}
		const bool bTrig = (s.Hands[h].nButtons & VRBTN_TRIGGER) != 0;
		if ((nWent[h] & VRBTN_TRIGGER) && s_pHover[h])
		{
			s_pHeld[h] = s_pHover[h];
			s_dwHeldAt[h] = dwNow; s_dwRepeatAt[h] = dwNow + 450;
			Press(s_pHeld[h], h);
			if (!s_bOpen || !TypingBox()) return nOut;
		}
		else if (bTrig && s_pHeld[h])
		{
			// HOLDING REPEATS, as on a PC: after 0.45 s, twenty a second -
			// only while still on the same key, and never Shift, Caps or Done.
			if (s_pHover[h] != s_pHeld[h]) s_pHeld[h] = LTNULL;
			else if (dwNow >= s_dwRepeatAt[h] && s_pHeld[h]->nVK != KVK_SHIFT && s_pHeld[h]->nVK != KVK_CAPS
					 && s_pHeld[h]->nVK != KVK_DONE && s_pHeld[h]->nVK != VK_RETURN && s_pHeld[h]->nVK != VK_ESCAPE)
			{
				s_dwRepeatAt[h] = dwNow + 50;
				Press(s_pHeld[h], h);
			}
		}
		if (!bTrig) s_pHeld[h] = LTNULL;
	}

	// THE CONTROLLER'S BUTTONS: A or X types Space, B or Y Backspace (repeats
	// while held), a stick click Enter. On the Steam Frame the face buttons are
	// all on the right controller; its Touch-style bits say A and B there.
	const uint32_t nAll = nWentL | nWentR;
	if (nAll & VRBTN_PRIMARY)    Press(FindByVK(0, ' '), (nWentR & VRBTN_PRIMARY) ? 1 : 0);
	if (nAll & VRBTN_THUMBCLICK) Press(FindByVK(VK_RETURN, 0), (nWentR & VRBTN_THUMBCLICK) ? 1 : 0);
	const bool bBackHeld = ((s.Hands[0].nButtons | s.Hands[1].nButtons) & VRBTN_SECONDARY) != 0;
	if (nAll & VRBTN_SECONDARY)
	{
		Press(FindByVK(VK_BACK, 0), (nWentR & VRBTN_SECONDARY) ? 1 : 0);
		s_dwBackAt = dwNow; s_dwBackRepeat = dwNow + 450;
	}
	else if (bBackHeld && s_dwBackAt && dwNow >= s_dwBackRepeat)
	{
		s_dwBackRepeat = dwNow + 50;
		Press(FindByVK(VK_BACK, 0), 1);
	}
	if (!bBackHeld) s_dwBackAt = 0;
	return nOut;
}

void Draw()
{
	if (!s_bOpen || !s_pBox || !TypingBox() || !g_pOptimizedRenderer) return;
	HSURFACE hScreen = g_pLTClient->GetScreenSurface();
	CLTGUIFont* pFont = g_pInterfaceResMgr->GetSmallFont();
	CLTGUIFont* pTiny = g_pInterfaceResMgr->GetHelpFont();
	g_pLTClient->Start3D();
	g_pLTClient->StartOptimized2D();
	LTRect rcBack(s_nX, s_nY, s_nX + s_nW, s_nY + s_nH);
	g_pOptimizedRenderer->FillRect(hScreen, &rcBack, SETRGB(14, 14, 18));
	const DWORD dwNow = GetTickCount();
	for (int r = 0; r < 5; ++r)
		for (int k = 0; k < kRows[r].n; ++k)
		{
			const Key* pKey = &kRows[r].pKeys[k];
			LTRect rc;
			if (!KeyAt(0, 0, &rc, pKey)) continue;
			const bool bHover = (pKey == s_pHover[0] || pKey == s_pHover[1]);
			const bool bSunk  = (pKey == s_pSunk && dwNow < s_dwSunkUntil) || pKey == s_pHeld[0] || pKey == s_pHeld[1];
			const bool bLit   = (pKey->nVK == KVK_SHIFT && s_bShift) || (pKey->nVK == KVK_CAPS && s_bCaps);
			// a pressed key sinks: a darker face, two pixels down and in
			if (bSunk) { rc.left += 2; rc.top += 3; rc.right -= 2; rc.bottom += 1; }
			const HLTCOLOR col = bSunk ? SETRGB(150, 120, 40) : bHover ? SETRGB(229, 192, 81)
							   : bLit ? SETRGB(110, 92, 40) : SETRGB(58, 58, 64);
			g_pOptimizedRenderer->FillRect(hScreen, &rc, col);
			char szLabel[16];
			const char* pText = pKey->pLabel;
			if (!pKey->nVK && pKey->cNormal >= 'a' && pKey->cNormal <= 'z' && (s_bShift != s_bCaps))
			{ szLabel[0] = pKey->cShift; szLabel[1] = 0; pText = szLabel; }
			else if (!pKey->nVK && s_bShift && pKey->cShift && !(pKey->cNormal >= 'a' && pKey->cNormal <= 'z'))
			{ szLabel[0] = pKey->cShift; szLabel[1] = 0; pText = szLabel; }
			if (pFont)
			{
				const int nTextH = pFont->GetHeight();
				pFont->Draw((char*)pText, hScreen, (rc.left + rc.right) / 2, (rc.top + rc.bottom - nTextH) / 2, LTF_JUSTIFY_CENTER,
							bHover ? SETRGB(20, 20, 24) : SETRGB(235, 235, 235));
			}
			// the controller button that also types it, small, in the corner
			if (pKey->pBadge && pTiny)
				pTiny->Draw((char*)pKey->pBadge, hScreen, rc.right - 4, rc.top + 2, LTF_JUSTIFY_RIGHT,
							bHover ? SETRGB(60, 40, 0) : SETRGB(229, 192, 81));
		}
	// A pool of light where each hand points on the keys.
	for (int h = 0; h < 2; ++h)
		if (s_bPtr[h])
		{
			const int R = s_nH / 40 + 2;
			LTRect rc(s_nPtrX[h] - R, s_nPtrY[h] - R, s_nPtrX[h] + R, s_nPtrY[h] + R);
			g_pOptimizedRenderer->FillRect(hScreen, &rc, h ? SETRGB(255, 255, 255) : SETRGB(170, 210, 255));
		}
	g_pLTClient->EndOptimized2D();
	g_pLTClient->End3D();
}

}	// namespace VRKeyboard
