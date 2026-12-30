// FolderGameOrDie.cpp: the Game Or Die Options page. See the header.

#include "stdafx.h"
#include "FolderGameOrDie.h"
#include "FolderMgr.h"
#include "InterfaceMgr.h"
#include "InterfaceResMgr.h"
#include "GameOrDieOptions.h"
#include "VRLog.h"

extern "C"
{
#include "gdo\gdo.h"
}

namespace
{
	typedef int (__cdecl *SurfacePixelsFn)(void*, void**, int*, int*, int*);
	typedef int (__cdecl *SurfaceChangedFn)(void*);

	SurfacePixelsFn  s_pfnPixels  = LTNULL;
	SurfaceChangedFn s_pfnChanged = LTNULL;

	// Looked up again whenever the renderer module changes (a renderer change
	// at the display page reloads it).
	bool Bind()
	{
		static HMODULE s_hSeen = (HMODULE)(uintptr_t)1;
		HMODULE h = GetModuleHandleA("d3dstub.ren");
		if (h != s_hSeen)
		{
			s_hSeen = h;
			s_pfnPixels  = h ? (SurfacePixelsFn)GetProcAddress(h, "R2D_SurfacePixels") : LTNULL;
			s_pfnChanged = h ? (SurfaceChangedFn)GetProcAddress(h, "R2D_SurfaceChanged") : LTNULL;
			VRLog::Msg("GameOrDieOptions: renderer picture entries %s", (s_pfnPixels && s_pfnChanged) ? "resolved" : "MISSING - the row opens VR Fine-Tuning");
		}
		return s_pfnPixels && s_pfnChanged;
	}

	// The picture is painted no taller than this and stretched to the page: the
	// lettering is drawn at about the size the headset's menu screen shows it,
	// and a repaint stays a few milliseconds.
	const int kMaxPictureH = 1080;
}

bool CFolderGameOrDie::Available()
{
	return Bind();
}

namespace { CFolderGameOrDie* s_pThis = LTNULL; }

bool CFolderGameOrDie::SavePicture(const char* pPath)
{
	if (!s_pThis || !s_pThis->m_pBits || s_pThis->m_nPicW <= 0 || s_pThis->m_nPicH <= 0) return false;
	FILE* f = fopen(pPath, "wb");
	if (!f) return false;
	const int w = s_pThis->m_nPicW, h = s_pThis->m_nPicH;
	unsigned char hdr[18] = { 0 };
	hdr[2] = 2;							// uncompressed true colour
	hdr[12] = (unsigned char)(w & 0xFF); hdr[13] = (unsigned char)(w >> 8);
	hdr[14] = (unsigned char)(h & 0xFF); hdr[15] = (unsigned char)(h >> 8);
	hdr[16] = 32;
	hdr[17] = 0x28;						// top-left origin, 8 bits of alpha
	fwrite(hdr, 1, 18, f);
	for (int y = 0; y < h; ++y) fwrite(s_pThis->m_pBits + (size_t)y * s_pThis->m_nPitch, 4, (size_t)w, f);
	fclose(f);
	return true;
}

CFolderGameOrDie::CFolderGameOrDie()
{
	m_hPicture = LTNULL;
	m_pBits = LTNULL;
	m_nPitch = 0;
	m_nPicW = m_nPicH = 0;
	m_nAreaX = m_nAreaY = m_nAreaW = m_nAreaH = 0;
	m_nHeld = 0;
	m_szReturn[0] = 0;
	m_bOpen = false;
	s_pThis = this;
}

CFolderGameOrDie::~CFolderGameOrDie()
{
	FreePicture();
	if (s_pThis == this) s_pThis = LTNULL;
}

LTBOOL CFolderGameOrDie::Build()
{
	if (!CBaseFolder::Build()) return LTFALSE;
	UseArrows(LTFALSE);
	UseBack(LTFALSE);
	return LTTRUE;
}

void CFolderGameOrDie::Term()
{
	FreePicture();
	CBaseFolder::Term();
}

void CFolderGameOrDie::FreePicture()
{
	if (m_hPicture && g_pLTClient) g_pLTClient->DeleteSurface(m_hPicture);
	m_hPicture = LTNULL;
	m_pBits = LTNULL;
	m_nPicW = m_nPicH = m_nPitch = 0;
}

void CFolderGameOrDie::ReturnTo(const char* pPage)
{
	strncpy(m_szReturn, pPage ? pPage : "", sizeof(m_szReturn) - 1);
	m_szReturn[sizeof(m_szReturn) - 1] = 0;
}

void CFolderGameOrDie::OnFocus(LTBOOL bFocus)
{
	if (bFocus)
	{
		GameOrDieOptions::Opened(m_szReturn[0] ? m_szReturn : LTNULL);
		m_szReturn[0] = 0;
		m_nHeld = 0;
		m_bOpen = true;
		VRLog::Msg("GameOrDieOptions: opened on \"%s\"", GameOrDieOptions::PageNow());
	}
	else
	{
		m_bOpen = false;
		GameOrDieOptions::Closed();
		// The engine writes the config on exit; a crash before then should
		// not lose what was set here.
		g_pLTClient->WriteConfigFile("autoexec.cfg");
	}
	CBaseFolder::OnFocus(bFocus);
}

// The way out: to the page that opened it (the main menu, or the pause menu
// over the game), as the game's own Back does.
void CFolderGameOrDie::Leave()
{
	m_bOpen = false;
	CBaseFolder::Escape();
}

// A press done: its sound, and wherever it asked to go.
void CFolderGameOrDie::After(int nWhat)
{
	const int nGo = GameOrDieOptions::TakeFolder();
	if (nGo > 0)
	{
		// Back from the game's page comes back here, on the page it was opened from.
		ReturnTo(GameOrDieOptions::PageNow());
		g_pInterfaceMgr->RequestInterfaceSound(IS_SELECT);
		m_pFolderMgr->SetCurrentFolder((eFolderID)nGo);
		return;
	}
	switch (nWhat)
	{
	case GameOrDieOptions::CLOSED:		Leave(); return;
	case GameOrDieOptions::MOVED:		g_pInterfaceMgr->RequestInterfaceSound(IS_CHANGE); break;
	case GameOrDieOptions::CHANGED:		g_pInterfaceMgr->RequestInterfaceSound(IS_CHANGE); break;
	case GameOrDieOptions::CHOSEN:		g_pInterfaceMgr->RequestInterfaceSound(IS_SELECT); break;
	case GameOrDieOptions::WENT_BACK:	g_pInterfaceMgr->RequestInterfaceSound(IS_PAGE); break;
	default: break;
	}
}

LTBOOL CFolderGameOrDie::HandleKeyDown(int key, int rep)
{
	unsigned nBit = 0;
	switch (key)
	{
	case VK_UP:		nBit = GDO_UP; break;
	case VK_DOWN:	nBit = GDO_DOWN; break;
	case VK_LEFT:	nBit = GDO_LEFT; break;
	case VK_RIGHT:	nBit = GDO_RIGHT; break;
	case VK_RETURN:	nBit = GDO_OK; break;
	case VK_BACK:	nBit = GDO_BACK; break;
	default: return LTFALSE;
	}
	if (!m_bOpen) return LTTRUE;
	After(GameOrDieOptions::Press(nBit));
	return LTTRUE;
}

// B, Y and Esc (the folder manager sends Escape here, never as a key): back a
// level, and out of the page from its list of pages.
void CFolderGameOrDie::Escape()
{
	if (!m_bOpen) { CBaseFolder::Escape(); return; }
	After(GameOrDieOptions::Press(GDO_BACK));
}

bool CFolderGameOrDie::ToPicture(int x, int y, int* pX, int* pY) const
{
	if (m_nAreaW <= 0 || m_nAreaH <= 0 || m_nPicW <= 0 || m_nPicH <= 0) return false;
	if (x < m_nAreaX || y < m_nAreaY || x >= m_nAreaX + m_nAreaW || y >= m_nAreaY + m_nAreaH) return false;
	*pX = (x - m_nAreaX) * m_nPicW / m_nAreaW;
	*pY = (y - m_nAreaY) * m_nPicH / m_nAreaH;
	return true;
}

LTBOOL CFolderGameOrDie::OnMouseMove(int x, int y)
{
	if (!m_bOpen) return LTTRUE;
	int px = -1, py = -1;
	if (!ToPicture(x, y, &px, &py)) px = py = -1;
	After(GameOrDieOptions::Pointer(px, py, m_nHeld));
	return LTTRUE;
}

LTBOOL CFolderGameOrDie::OnLButtonDown(int x, int y)
{
	if (!m_bOpen) return LTTRUE;
	m_nHeld |= 1u;
	int px = -1, py = -1;
	if (!ToPicture(x, y, &px, &py)) px = py = -1;
	After(GameOrDieOptions::Pointer(px, py, m_nHeld));
	return LTTRUE;
}

LTBOOL CFolderGameOrDie::OnLButtonUp(int x, int y)
{
	if (!m_bOpen) return LTTRUE;
	m_nHeld &= ~1u;
	int px = -1, py = -1;
	if (!ToPicture(x, y, &px, &py)) px = py = -1;
	After(GameOrDieOptions::Pointer(px, py, m_nHeld));
	return LTTRUE;
}

LTBOOL CFolderGameOrDie::OnRButtonDown(int x, int y)
{
	if (!m_bOpen) return LTTRUE;
	m_nHeld |= 2u;
	int px = -1, py = -1;
	if (!ToPicture(x, y, &px, &py)) px = py = -1;
	After(GameOrDieOptions::Pointer(px, py, m_nHeld));
	return LTTRUE;
}

LTBOOL CFolderGameOrDie::OnRButtonUp(int x, int y)
{
	if (!m_bOpen) return LTTRUE;
	m_nHeld &= ~2u;
	int px = -1, py = -1;
	if (!ToPicture(x, y, &px, &py)) px = py = -1;
	GameOrDieOptions::Pointer(px, py, m_nHeld);
	return LTTRUE;
}

LTBOOL CFolderGameOrDie::Render(HSURFACE hDestSurf)
{
	if (!hDestSurf) return LTFALSE;
	if (!m_bOpen || !Bind()) return LTTRUE;

	// THE PAGE every other folder lays out in: 640 x 480 at the screen's
	// height, in the middle of its width.
	const float yr = g_pInterfaceResMgr->GetYRatio();
	m_nAreaX = g_pInterfaceResMgr->Get4x3Offset();
	m_nAreaY = 0;
	m_nAreaW = (int)(640.0f * yr + 0.5f);
	m_nAreaH = (int)(480.0f * yr + 0.5f);
	if (m_nAreaW <= 0 || m_nAreaH <= 0) return LTTRUE;

	int nH = m_nAreaH > kMaxPictureH ? kMaxPictureH : m_nAreaH;
	int nW = (nH * 4 + 1) / 3;
	if (!m_hPicture || nW != m_nPicW || nH != m_nPicH)
	{
		FreePicture();
		m_hPicture = g_pLTClient->CreateSurface((uint32)nW, (uint32)nH);
		void* pBits = LTNULL; int nPitch = 0, nSW = 0, nSH = 0;
		if (!m_hPicture || !s_pfnPixels(m_hPicture, &pBits, &nPitch, &nSW, &nSH) || !pBits || nSW < nW || nSH < nH || nPitch < nW * 4)
		{
			VRLog::Msg("GameOrDieOptions: NO PICTURE - surface %p, its pixels %p %dx%d pitch %d", m_hPicture, pBits, nSW, nSH, nPitch);
			FreePicture();
			return LTTRUE;
		}
		m_pBits = (uint32*)pBits;
		m_nPitch = nPitch / 4;
		m_nPicW = nW;
		m_nPicH = nH;
		VRLog::Msg("GameOrDieOptions: picture %dx%d for a page %dx%d at %d,%d", nW, nH, m_nAreaW, m_nAreaH, m_nAreaX, m_nAreaY);
	}

	if (GameOrDieOptions::Paint(m_pBits, m_nPicW, m_nPicH, m_nPitch))
		s_pfnChanged(m_hPicture);

	LTRect rcSrc(0, 0, m_nPicW, m_nPicH);
	if (m_nPicW == m_nAreaW && m_nPicH == m_nAreaH)
		g_pLTClient->DrawSurfaceToSurface(hDestSurf, m_hPicture, &rcSrc, m_nAreaX, m_nAreaY);
	else
	{
		LTRect rcDst(m_nAreaX, m_nAreaY, m_nAreaX + m_nAreaW, m_nAreaY + m_nAreaH);
		g_pLTClient->ScaleSurfaceToSurface(hDestSurf, m_hPicture, &rcDst, &rcSrc);
	}
	return LTTRUE;
}
