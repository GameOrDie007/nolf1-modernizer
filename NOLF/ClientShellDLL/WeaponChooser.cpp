// WeaponChooser.cpp: implementation of the CWeaponChooser class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "WeaponChooser.h"
#include "InterfaceMgr.h"
#include "GameClientShell.h"
#include "WinUtil.h"
#include "SoundMgr.h"
#include "LayoutMgr.h"

extern CGameClientShell* g_pGameClientShell;


namespace
{
	const int kLastWeapon = (NUM_WEAPON_ICONS - 1);
	const int kLastAmmo = (NUM_AMMO_ICONS - 1);
	const int kCurrWeapon = 1;
	const int kCurrAmmo = 0;
	const int kIconWidth	= 48;
	const int kIconSpacing  = 16;
    const float kfIconY     = 400.0f;
	const float kfDelayTime	= 3.0f;
}


//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CWeaponChooser::CWeaponChooser()
{
    memset(m_hWeaponSurf, LTNULL, sizeof(m_hWeaponSurf));
	memset(m_nWeapons, -1, sizeof(m_nWeapons));
    m_hWeaponStr = LTNULL;
    m_szWeaponCommand[0] = LTNULL;
    m_bIsOpen = LTFALSE;
	m_fStartTime = 0.0f;
}

CWeaponChooser::~CWeaponChooser()
{
}

void CWeaponChooser::Term()
{
	if (m_bIsOpen)
		Close();
}

LTBOOL CWeaponChooser::Open()
{
	if (m_bIsOpen)
        return LTTRUE;

	m_nWeapons[0] = g_pGameClientShell->GetWeaponModel()->PrevWeapon();
	m_nWeapons[1] = g_pGameClientShell->GetWeaponModel()->GetWeaponId();
	m_nWeapons[2] = g_pGameClientShell->GetWeaponModel()->NextWeapon();

	if (m_nWeapons[1] == m_nWeapons[2])
	{
		for (int i = 0; i < NUM_WEAPON_ICONS; i++)
			m_nWeapons[i] = -1;
        m_bIsOpen = LTFALSE;
        return LTFALSE;
	}
    m_bIsOpen = LTTRUE;

    WEAPON* pWeapon = LTNULL;
	for (int i = 0; i < NUM_WEAPON_ICONS; i++)
	{
		pWeapon = g_pWeaponMgr->GetWeapon(m_nWeapons[i]);
        if (pWeapon)
		{
            m_hWeaponSurf[i] = g_pLTClient->CreateSurfaceFromBitmap(pWeapon->szIcon);
            g_pLTClient->OptimizeSurface(m_hWeaponSurf[i],SETRGB_T(255,0,255));
		}
	}

	pWeapon = g_pWeaponMgr->GetWeapon(m_nWeapons[1]);
	if (pWeapon)
	{
        m_hWeaponStr = g_pLTClient->FormatString(pWeapon->nNameId);
        SetCommandStr(m_nWeapons[1]);
        g_pLTClient->SetSurfaceAlpha(m_hWeaponSurf[0],0.5f);
        g_pLTClient->SetSurfaceAlpha(m_hWeaponSurf[1],1.0f);
        g_pLTClient->SetSurfaceAlpha(m_hWeaponSurf[2],0.5f);
	}

    m_fStartTime = g_pLTClient->GetTime();

    return LTTRUE;

}

void CWeaponChooser::Close()
{
	if (!m_bIsOpen)
		return;
	for (int i = 0; i < NUM_WEAPON_ICONS; i++)
	{
		m_nWeapons[i] = -1;
		if (m_hWeaponSurf[i])
		{
            g_pLTClient->DeleteSurface(m_hWeaponSurf[i]);
            m_hWeaponSurf[i] = LTNULL;
		}
	}
	if (m_hWeaponStr)
	{
        g_pLTClient->FreeString(m_hWeaponStr);
        m_hWeaponStr = LTNULL;
	}
	m_szWeaponCommand[0] = LTNULL;

    m_bIsOpen = LTFALSE;
	m_fStartTime = 0.0f;
}

void CWeaponChooser::NextWeapon()
{
	if (m_hWeaponSurf[0])
	{
        g_pLTClient->DeleteSurface(m_hWeaponSurf[0]);
        m_hWeaponSurf[0] = LTNULL;
	}
    int i;
    for (i = 0; i < kLastWeapon; i++)
	{
		m_nWeapons[i] = m_nWeapons[i+1];
		m_hWeaponSurf[i] = m_hWeaponSurf[i+1];
	}
	m_nWeapons[kLastWeapon] = g_pGameClientShell->GetWeaponModel()->NextWeapon(m_nWeapons[kLastWeapon-1]);

	WEAPON* pWeapon = g_pWeaponMgr->GetWeapon(m_nWeapons[kLastWeapon]);
	if (pWeapon)
	{
        m_hWeaponSurf[kLastWeapon] = g_pLTClient->CreateSurfaceFromBitmap(pWeapon->szIcon);
        g_pLTClient->OptimizeSurface(m_hWeaponSurf[kLastWeapon],SETRGB_T(255,0,255));
	}
	if (m_hWeaponStr)
	{
        g_pLTClient->FreeString(m_hWeaponStr);
        m_hWeaponStr = LTNULL;
	}
	m_szWeaponCommand[0] = LTNULL;

	pWeapon = g_pWeaponMgr->GetWeapon(m_nWeapons[1]);
	if (pWeapon)
	{
        m_hWeaponStr = g_pLTClient->FormatString(pWeapon->nNameId);
		SetCommandStr(m_nWeapons[1]);
        g_pLTClient->SetSurfaceAlpha(m_hWeaponSurf[0],0.5f);
        g_pLTClient->SetSurfaceAlpha(m_hWeaponSurf[1],1.0f);
        g_pLTClient->SetSurfaceAlpha(m_hWeaponSurf[2],0.5f);
	}

    g_pClientSoundMgr->PlayInterfaceSound((char*)g_pInterfaceResMgr->GetSoundSelect());

    m_fStartTime = g_pLTClient->GetTime();

}

void CWeaponChooser::PrevWeapon()
{
	if (m_hWeaponSurf[kLastWeapon])
	{
        g_pLTClient->DeleteSurface(m_hWeaponSurf[kLastWeapon]);
        m_hWeaponSurf[kLastWeapon] = LTNULL;
	}
    int i;
    for (i = kLastWeapon; i > 0; i--)
	{
		m_nWeapons[i] = m_nWeapons[i-1];
		m_hWeaponSurf[i] = m_hWeaponSurf[i-1];
	}
	m_nWeapons[0] = g_pGameClientShell->GetWeaponModel()->PrevWeapon(m_nWeapons[1]);

	WEAPON* pWeapon = g_pWeaponMgr->GetWeapon(m_nWeapons[0]);
	if (pWeapon)
	{
        m_hWeaponSurf[0] = g_pLTClient->CreateSurfaceFromBitmap(pWeapon->szIcon);
        g_pLTClient->OptimizeSurface(m_hWeaponSurf[0],SETRGB_T(255,0,255));
	}
	if (m_hWeaponStr)
	{
        g_pLTClient->FreeString(m_hWeaponStr);
        m_hWeaponStr = LTNULL;
	}
	m_szWeaponCommand[0] = LTNULL;


	pWeapon = g_pWeaponMgr->GetWeapon(m_nWeapons[1]);
	if (pWeapon)
	{
        m_hWeaponStr = g_pLTClient->FormatString(pWeapon->nNameId);
		SetCommandStr(m_nWeapons[1]);
        g_pLTClient->SetSurfaceAlpha(m_hWeaponSurf[0],0.5f);
        g_pLTClient->SetSurfaceAlpha(m_hWeaponSurf[1],1.0f);
        g_pLTClient->SetSurfaceAlpha(m_hWeaponSurf[2],0.5f);
	}

    g_pClientSoundMgr->PlayInterfaceSound((char*)g_pInterfaceResMgr->GetSoundSelect());

    m_fStartTime = g_pLTClient->GetTime();

}

void CWeaponChooser::Draw()
{
    float fTime = g_pLTClient->GetTime() - m_fStartTime;
	if (m_fStartTime > 0.0f && fTime > kfDelayTime)
	{
        g_pClientSoundMgr->PlayInterfaceSound((char*)g_pInterfaceResMgr->GetSoundSelect());
		Close();
		return;
	}


    HSURFACE hScreen = g_pLTClient->GetScreenSurface();
    uint32 nScreenHeight, nScreenWidth;
    g_pLTClient->GetSurfaceDims (hScreen, &nScreenWidth, &nScreenHeight);
	float yRatio = (float)nScreenHeight / 480.0f;

	int x = (int)nScreenWidth / 2;
	int y = (int) (yRatio * kfIconY);

	CLTGUIFont* pFont = g_pInterfaceResMgr->GetChooserFont();
	if (pFont)
	{
		pFont->Draw(m_hWeaponStr,hScreen,x,y+(kIconWidth + kIconSpacing),LTF_JUSTIFY_CENTER,kWhite);
	}

	x -= (NUM_WEAPON_ICONS * (kIconWidth + kIconSpacing)) / 2;

	if (m_hWeaponSurf[0] && m_nWeapons[0] != m_nWeapons[kLastWeapon])
        g_pLTClient->DrawSurfaceToSurfaceTransparent(hScreen, m_hWeaponSurf[0], LTNULL, x, y,SETRGB_T(255,0,255));

	x += (kIconWidth + kIconSpacing);
	if (m_hWeaponSurf[1])
	{
        LTVector vColor = g_pLayoutMgr->GetChooserHighlightColor();

        LTRect rect(x-3,y-3,x+kIconWidth+3,y+kIconWidth+3);
        g_pOptimizedRenderer->FillRect(hScreen,&rect,SETRGB_T(vColor.x,vColor.y,vColor.z));
        g_pLTClient->DrawSurfaceToSurface(hScreen, m_hWeaponSurf[1], LTNULL, x, y);
	}

// commented out drawing of weapon command - jrg 9/22
	if (pFont && m_szWeaponCommand[0])
	{
		pFont->Draw(m_szWeaponCommand,hScreen,x,y,LTF_JUSTIFY_LEFT,SETRGB(255,255,0));
	}

	x += (kIconWidth + kIconSpacing);


	if (m_hWeaponSurf[2] && m_nWeapons[2] != m_nWeapons[1])
        g_pLTClient->DrawSurfaceToSurfaceTransparent(hScreen, m_hWeaponSurf[2], LTNULL, x, y,SETRGB_T(255,0,255));

}

void CWeaponChooser::SetCommandStr(int nWeaponId)
{
	int commandId = g_pWeaponMgr->GetCommandId(nWeaponId);
	GetCommandKeyStr(commandId,m_szWeaponCommand,sizeof(m_szWeaponCommand));

}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CAmmoChooser::CAmmoChooser()
{
    memset(m_hAmmoSurf, LTNULL, sizeof(m_hAmmoSurf));
	memset(m_nAmmo, -1, sizeof(m_nAmmo));
    m_hAmmoStr = LTNULL;
    m_bIsOpen = LTFALSE;
	m_fStartTime = 0.0f;
}

CAmmoChooser::~CAmmoChooser()
{
}

void CAmmoChooser::Term()
{
	if (m_bIsOpen)
		Close();
}

LTBOOL CAmmoChooser::Open()
{
	// Don't allow the chooser to be opened if we're selecting/deselecting a
	// weapon...

	WeaponState eState = g_pGameClientShell->GetWeaponModel()->GetState();
	if (W_DESELECT == eState || W_SELECT == eState) return LTFALSE;


	if (m_bIsOpen)
        return LTTRUE;

	m_nAmmo[kCurrAmmo] = g_pGameClientShell->GetWeaponModel()->GetAmmoId();
	m_nAmmo[kLastAmmo] = g_pGameClientShell->GetWeaponModel()->NextAmmo();

	if (m_nAmmo[kCurrAmmo] == m_nAmmo[kLastAmmo])
	{
		for (int i = 0; i < NUM_AMMO_ICONS; i++)
			m_nAmmo[i] = -1;
        m_bIsOpen = LTFALSE;
        return LTFALSE;
	}
    m_bIsOpen = LTTRUE;

    AMMO* pAmmo = LTNULL;

	for (int i = 0; i < NUM_AMMO_ICONS; i++)
	{
		pAmmo = g_pWeaponMgr->GetAmmo(m_nAmmo[i]);
		if (pAmmo)
		{
            m_hAmmoSurf[i] = g_pLTClient->CreateSurfaceFromBitmap(pAmmo->szIcon);
            g_pLTClient->OptimizeSurface(m_hAmmoSurf[i],SETRGB_T(255,0,255));
		}
	}

	pAmmo = g_pWeaponMgr->GetAmmo(m_nAmmo[kLastAmmo]);
	if (pAmmo)
	{
        m_hAmmoStr = g_pLTClient->FormatString(pAmmo->nNameId);
        g_pLTClient->SetSurfaceAlpha(m_hAmmoSurf[kCurrAmmo],1.0f);
        g_pLTClient->SetSurfaceAlpha(m_hAmmoSurf[kLastAmmo],0.5f);
	}

    m_fStartTime = g_pLTClient->GetTime();

    return LTTRUE;
}

void CAmmoChooser::Close()
{
	if (!m_bIsOpen)
		return;
	for (int i = 0; i < NUM_AMMO_ICONS; i++)
	{
		m_nAmmo[i] = -1;
		if (m_hAmmoSurf[i])
		{
            g_pLTClient->DeleteSurface(m_hAmmoSurf[i]);
            m_hAmmoSurf[i] = LTNULL;
		}
	}
	if (m_hAmmoStr)
	{
        g_pLTClient->FreeString(m_hAmmoStr);
        m_hAmmoStr = LTNULL;
	}
    m_bIsOpen = LTFALSE;
	m_fStartTime = 0.0f;
}

void CAmmoChooser::NextAmmo()
{
	if (m_hAmmoSurf[kCurrAmmo])
	{
        g_pLTClient->DeleteSurface(m_hAmmoSurf[kCurrAmmo]);
        m_hAmmoSurf[kCurrAmmo] = LTNULL;
	}
	m_nAmmo[kCurrAmmo] = m_nAmmo[kLastAmmo];
	m_hAmmoSurf[kCurrAmmo] = m_hAmmoSurf[kLastAmmo];

	m_nAmmo[kLastAmmo] = g_pGameClientShell->GetWeaponModel()->NextAmmo(m_nAmmo[kCurrAmmo]);

	AMMO* pAmmo = g_pWeaponMgr->GetAmmo(m_nAmmo[kLastAmmo]);
	if (pAmmo)
	{
        m_hAmmoSurf[kLastAmmo] = g_pLTClient->CreateSurfaceFromBitmap(pAmmo->szIcon);
        g_pLTClient->OptimizeSurface(m_hAmmoSurf[kLastAmmo],SETRGB_T(255,0,255));
	}
	if (m_hAmmoStr)
	{
        g_pLTClient->FreeString(m_hAmmoStr);
        m_hAmmoStr = LTNULL;
	}

	pAmmo = g_pWeaponMgr->GetAmmo(m_nAmmo[kCurrAmmo]);
	if (pAmmo)
	{
        m_hAmmoStr = g_pLTClient->FormatString(pAmmo->nNameId);
        g_pLTClient->SetSurfaceAlpha(m_hAmmoSurf[kCurrAmmo],1.0f);
        g_pLTClient->SetSurfaceAlpha(m_hAmmoSurf[kLastAmmo],0.5f);
	}

	g_pClientSoundMgr->PlayInterfaceSound((char*)g_pInterfaceResMgr->GetSoundSelect());

    m_fStartTime = g_pLTClient->GetTime();

}


void CAmmoChooser::Draw()
{
    float fTime = g_pLTClient->GetTime() - m_fStartTime;
	if (m_fStartTime > 0.0f && fTime > kfDelayTime)
	{
		g_pClientSoundMgr->PlayInterfaceSound((char*)g_pInterfaceResMgr->GetSoundSelect());
		Close();
		return;
	}

	CPlayerStats *pStats = g_pInterfaceMgr->GetPlayerStats();

    HSURFACE hScreen = g_pLTClient->GetScreenSurface();
    uint32 nScreenHeight, nScreenWidth;
    g_pLTClient->GetSurfaceDims (hScreen, &nScreenWidth, &nScreenHeight);
	float yRatio = (float)nScreenHeight / 480.0f;

	int x = (int)nScreenWidth / 2;
	int y = (int) (yRatio * kfIconY);

	CLTGUIFont *pFont = g_pInterfaceResMgr->GetChooserFont();
	pFont->Draw(m_hAmmoStr,hScreen,x,y+(kIconWidth + kIconSpacing),LTF_JUSTIFY_CENTER,kWhite);

	x -= (NUM_AMMO_ICONS * (kIconWidth + kIconSpacing)) / 2;
	x -= kIconWidth / 2;

	if (m_hAmmoSurf[kCurrAmmo])
	{
        LTRect rect(x-3,y-3,x+kIconWidth+3,y+kIconWidth+3);
        g_pOptimizedRenderer->FillRect(hScreen,&rect,SETRGB_T(220,192,255));
        g_pLTClient->DrawSurfaceToSurface(hScreen, m_hAmmoSurf[kCurrAmmo], LTNULL, x, y);
		int count = pStats->GetAmmoCount(m_nAmmo[kCurrAmmo]);
		if (count > 0 && count < 1000)
		{
			char szStr[5] = "";
			sprintf(szStr,"%d",count);
			pFont->Draw(szStr,hScreen,(x+kIconWidth/2),y + kIconWidth - 16,LTF_JUSTIFY_CENTER,kWhite);
		}
	}
	x += (kIconWidth + kIconSpacing);

	if (m_hAmmoSurf[kLastAmmo])
	{
        g_pLTClient->DrawSurfaceToSurfaceTransparent(hScreen, m_hAmmoSurf[kLastAmmo], LTNULL, x, y,SETRGB_T(255,0,255));
		int count = pStats->GetAmmoCount(m_nAmmo[kLastAmmo]);
		if (count > 0 && count < 1000)
		{
			char szStr[5] = "";
			sprintf(szStr,"%d",count);
			pFont->Draw(szStr,hScreen,(x+kIconWidth/2),y + kIconWidth - 16,LTF_JUSTIFY_CENTER);
		}
	}

}


// ----------------------------------------------------------------------- //
//
//	CVRWeaponWheel - see WeaponChooser.h.
//
// ----------------------------------------------------------------------- //

#include "PlayerStats.h"
#include "VRLog.h"
#include "VRShared.h"
#include "VRPhysical.h"
#include "VRPrims.h"
#include "VRTimeWarp.h"
#include "VRWheelSizes.h"
#include <math.h>

extern VarTrack g_vtVRMenuBigSubs;
extern VarTrack g_vtVRWheelSize;

namespace
{
	const float kWheelWorldPerMetre = 58.75f;

	double WheelRealSeconds()
	{
		LARGE_INTEGER q, f;
		QueryPerformanceCounter(&q); QueryPerformanceFrequency(&f);
		return (double)q.QuadPart / (double)(f.QuadPart ? f.QuadPart : 1);
	}

	const VRWheelSize* WheelSizeOf(const char* szModel)
	{
		if (!szModel || !szModel[0]) return LTNULL;
		for (int i = 0; i < (int)(sizeof(kVRWheelSizes) / sizeof(kVRWheelSizes[0])); ++i)
			if (!_stricmp(kVRWheelSizes[i].szModel, szModel)) return &kVRWheelSizes[i];
		return LTNULL;
	}

	// The ring's radius in metres: room for eight at 12 cm, wider past that (Doom VR's rule).
	float WheelRadius(int nSlots)
	{
		const float fSize = (g_vtVRWheelSize.GetFloat(1.0f) > 0.1f) ? g_vtVRWheelSize.GetFloat(1.0f) : 1.0f;
		return (0.12f + 0.014f * (float)(nSlots > 8 ? nSlots - 8 : 0)) * fSize;
	}
}

CVRWeaponWheel::CVRWeaponWheel()
{
	m_bIsOpen = LTFALSE;
	m_nSlots = 0;
	m_nHighlight = -1;
	m_bTwoRings = false;
	m_nRingCount[0] = m_nRingCount[1] = 0;
	m_bDeflected = LTFALSE;
	m_hName = LTNULL;
	m_fOpenTime = 0.0f;
	m_b3D = false;
	m_fOpenReal = 0.0;
	m_bClickWas = m_bToggled = m_bReached = false;
	m_hNameSurf = LTNULL;
	m_nNameW = m_nNameH = 0;
	m_nNameFor = -1;
	for (int a = 0; a < 3; ++a) m_fCentre[a] = m_fAcross[a] = m_fToward[a] = 0.0f;
	for (int i = 0; i < VRWHEEL_MAX_SLOTS; i++)
	{
		m_nWeapon[i] = 0; m_hSurf[i] = LTNULL; m_nSurfW[i] = m_nSurfH[i] = 0;
		m_hModel[i] = LTNULL; m_fBoxLen[i] = 0.0f;
		m_fBoxC[i][0] = m_fBoxC[i][1] = m_fBoxC[i][2] = 0.0f;
	}
}

CVRWeaponWheel::~CVRWeaponWheel()
{
	Term();
}

void CVRWeaponWheel::Init()
{
}

void CVRWeaponWheel::Term()
{
	if (m_bIsOpen) VRTimeWarp_SetScale(1.0f);
	FreeSurfaces();
	FreeModels();
	if (m_hName) { g_pLTClient->FreeString(m_hName); m_hName = LTNULL; }
	if (m_hNameSurf) { g_pLTClient->DeleteSurface(m_hNameSurf); m_hNameSurf = LTNULL; }
	m_nNameFor = -1;
	m_bIsOpen = LTFALSE;
}

void CVRWeaponWheel::FreeSurfaces()
{
	for (int i = 0; i < VRWHEEL_MAX_SLOTS; i++)
	{
		if (m_hSurf[i]) { g_pLTClient->DeleteSurface(m_hSurf[i]); m_hSurf[i] = LTNULL; }
	}
	m_nSlots = 0;
}

void CVRWeaponWheel::FreeModels()
{
	for (int i = 0; i < VRWHEEL_MAX_SLOTS; i++)
	{
		if (m_hModel[i]) { g_pLTClient->DeleteObject(m_hModel[i]); m_hModel[i] = LTNULL; }
	}
}

LTBOOL CVRWeaponWheel::Open()
{
	if (m_bIsOpen) return LTTRUE;
	if (!g_pWeaponMgr || !g_pInterfaceMgr) return LTFALSE;
	CPlayerStats* pStats = g_pInterfaceMgr->GetPlayerStats();
	if (!pStats) return LTFALSE;

	FreeSurfaces();
	FreeModels();

	// IN THE ROOM when the headset is live: round the gun hand, across the way the head
	// faces, upright, facing the player.
	m_b3D = false;
	const VRSharedState& st = VRShared::State();
	if (VRShared::IsLive() && st.Hands[1].nActive && GetConsoleFloat("VRWheel3D", 1.0f) > 0.0f)
	{
		m_fCentre[0] = st.Hands[1].fPosX; m_fCentre[1] = st.Hands[1].fPosY; m_fCentre[2] = st.Hands[1].fPosZ;
		float n[3] = { st.fHeadPosX - m_fCentre[0], 0.0f, st.fHeadPosZ - m_fCentre[2] };
		float fL = (float)sqrt(n[0] * n[0] + n[2] * n[2]);
		if (fL < 0.05f)
		{
			// the hand right under the eyes: face the way the head looks instead
			const float y = st.fHeadYawDeg * 0.01745329f;
			n[0] = (float)sin(y); n[2] = (float)cos(y); fL = 1.0f;
		}
		m_fToward[0] = n[0] / fL; m_fToward[1] = 0.0f; m_fToward[2] = n[2] / fL;
		// the player's right, looking along -toward with the room's up: (up x toward)
		m_fAcross[0] = m_fToward[2]; m_fAcross[1] = 0.0f; m_fAcross[2] = -m_fToward[0];
		m_b3D = true;
	}

	// Every weapon the player carries that has a command id, in id order -
	// the same set the chooser walks with next/previous.
	const int nNum = g_pWeaponMgr->GetNumWeapons();
	int nModels = 0;
	for (int id = 0; id < nNum && m_nSlots < VRWHEEL_MAX_SLOTS; id++)
	{
		if (!pStats->HaveWeapon((uint8)id)) continue;
		if (g_pWeaponMgr->GetCommandId(id) < 0) continue;
		WEAPON* pW = g_pWeaponMgr->GetWeapon(id);
		if (!pW) continue;
		const int k = m_nSlots++;
		m_nWeapon[k] = (uint8)id;
		m_hSurf[k] = g_pLTClient->CreateSurfaceFromBitmap(pW->szIcon);
		if (m_hSurf[k])
		{
			g_pLTClient->OptimizeSurface(m_hSurf[k], SETRGB_T(255,0,255));
			g_pLTClient->GetSurfaceDims(m_hSurf[k], &m_nSurfW[k], &m_nSurfH[k]);
		}
		// ITS OWN 3D MODEL, the one the inventory screens show, sized from the box measured
		// from the game's files (the engine cannot say how big a model is).
		const VRWheelSize* pSz = m_b3D ? WheelSizeOf(pW->szInterfaceModel) : LTNULL;
		if (pSz)
		{
			float fLen = 0.0f;
			for (int a = 0; a < 3; ++a)
			{
				m_fBoxC[k][a] = 0.5f * (pSz->lo[a] + pSz->hi[a]);
				if (pSz->hi[a] - pSz->lo[a] > fLen) fLen = pSz->hi[a] - pSz->lo[a];
			}
			m_fBoxLen[k] = fLen;
			ObjectCreateStruct cs;
			INIT_OBJECTCREATESTRUCT(cs);
			cs.m_ObjectType = OT_MODEL;
			SAFE_STRCPY(cs.m_Filename, pW->szInterfaceModel);
			SAFE_STRCPY(cs.m_SkinName, pW->szInterfaceSkin);
			cs.m_Flags = FLAG_VISIBLE | FLAG_NOLIGHT | FLAG_FOGDISABLE;
			m_hModel[k] = (fLen > 0.01f) ? g_pLTClient->CreateObject(&cs) : LTNULL;
			if (m_hModel[k])
			{
				// The hand-held models open on their "World" animation, which turns them 90
				// degrees onto their side (the pose for lying on the floor). The inventory
				// screens play "Interface" - the bind pose, upright - and so does the wheel.
				const uint32 dwAni = g_pLTClient->GetAnimIndex(m_hModel[k], "Interface");
				if (dwAni != INVALID_MODEL_ANIM) g_pLTClient->SetModelAnimation(m_hModel[k], dwAni);
				++nModels;
			}
		}
	}

	if (m_nSlots < 1) { VRLog::Msg("VR wheel: nothing to choose from"); return LTFALSE; }
	SplitRings();

	// In the room nothing is chosen until the hand or the stick says so (a let-go in
	// place takes nothing); on the HUD it starts on the weapon in hand, so a
	// click-click is a no-op.
	m_nHighlight = -1;
	const int nCur = g_pGameClientShell->GetWeaponModel()->GetWeaponId();
	if (!m_b3D)
		for (int k = 0; k < m_nSlots; k++)
			if (m_nWeapon[k] == nCur) m_nHighlight = k;
	m_bDeflected = LTFALSE;
	m_bIsOpen = LTTRUE;
	m_fOpenTime = g_pLTClient->GetTime();
	m_fOpenReal = WheelRealSeconds();
	m_bClickWas = true;
	m_bToggled = m_bReached = false;
	m_nNameFor = -1;
	if (m_hName) { g_pLTClient->FreeString(m_hName); m_hName = LTNULL; }
	if (m_nHighlight >= 0)
	{
		WEAPON* pW = g_pWeaponMgr->GetWeapon(m_nWeapon[m_nHighlight]);
		if (pW) m_hName = g_pLTClient->FormatString(pW->nNameId);
	}
	g_pClientSoundMgr->PlayInterfaceSound((char*)g_pInterfaceResMgr->GetSoundSelect());

	// SLOW MOTION while it is open, as Doom VR's (single player only: a client
	// cannot slow a server it does not run).
	const float fSlow = GetConsoleFloat("VRWheelSlowmo", 0.3f);
	const bool bSlow = !g_pGameClientShell->IsMultiplayerGame() && fSlow < 0.999f;
	if (bSlow) VRTimeWarp_SetScale(fSlow);

	if (m_bTwoRings) VRLog::Msg("VR wheel: two rings, %d guns inside and %d gadgets outside", m_nRingCount[0], m_nRingCount[1]);
	VRLog::Msg("VR wheel: open with %d weapons (%d as 3D models), in hand %d, %s, %s", m_nSlots, nModels, nCur,
		m_b3D ? "in the room round the gun hand" : "on the HUD", bSlow ? "game slowed" : "game at full speed");
	if (m_b3D) Place3D();
	return LTTRUE;
}

void CVRWeaponWheel::Close(LTBOOL bSelect)
{
	if (!m_bIsOpen) return;
	m_bIsOpen = LTFALSE;
	VRTimeWarp_SetScale(1.0f);
	if (bSelect && m_nHighlight >= 0 && m_nHighlight < m_nSlots)
	{
		const int nId = m_nWeapon[m_nHighlight];
		const int nCmd = g_pWeaponMgr->GetCommandId(nId);
		VRLog::Msg("VR wheel: selected weapon %d (command %d)", nId, nCmd);
		if (nCmd >= 0 && nId != g_pGameClientShell->GetWeaponModel()->GetWeaponId())
			g_pGameClientShell->GetWeaponModel()->ChangeWeapon((uint8)nCmd);
	}
	else VRLog::Msg("VR wheel: closed without a choice");
	FreeSurfaces();
	FreeModels();
	if (m_hName) { g_pLTClient->FreeString(m_hName); m_hName = LTNULL; }
}

void CVRWeaponWheel::SetHighlight(int k, bool bTick)
{
	if (k == m_nHighlight) return;
	m_nHighlight = k;
	if (m_hName) { g_pLTClient->FreeString(m_hName); m_hName = LTNULL; }
	if (k >= 0)
	{
		WEAPON* pW = g_pWeaponMgr->GetWeapon(m_nWeapon[k]);
		if (pW) m_hName = g_pLTClient->FormatString(pW->nNameId);
		g_pClientSoundMgr->PlayInterfaceSound((char*)g_pInterfaceResMgr->GetSoundChange());
		if (bTick && GetConsoleFloat("VRHaptics", 1.0f) > 0.0f) VRShared::Haptic(1, 0.3f, 15.0f);
	}
}

void CVRWeaponWheel::Update(float fStickX, float fStickY)
{
	if (!m_bIsOpen || m_nSlots < 1) return;
	const float fMag = (float)sqrt(fStickX * fStickX + fStickY * fStickY);
	{
		// The stick as the wheel sees it, on every crossing of its thresholds.
		static int s_nZone = -1;
		const int nZone = (fMag > 0.5f) ? 2 : (fMag < 0.25f) ? 0 : 1;
		if (nZone != s_nZone)
		{
			s_nZone = nZone;
			VRLog::Msg("VR wheel: stick %.2f,%.2f mag %.2f -> zone %d (deflected %d, highlight %d)",
				fStickX, fStickY, fMag, nZone, (int)m_bDeflected, m_nHighlight);
		}
	}
	if (fMag > 0.5f)
	{
		// Slot 0 at the top, clockwise. OpenXR sticks: +Y is up, +X right.
		float fAng = (float)atan2((double)fStickX, (double)fStickY);	// 0 = up, +ve = right
		if (fAng < 0.0f) fAng += 6.2831853f;
		const float fStep = 6.2831853f / (float)m_nSlots;
		int k = (int)floor((fAng + fStep * 0.5f) / fStep) % m_nSlots;
		if (k < 0) k += m_nSlots;
		SetHighlight(k, true);
		m_bDeflected = LTTRUE;
	}
	else if (fMag < 0.25f && m_bDeflected)
	{
		// The flick: out to a slot and back to centre is the choice.
		Close(LTTRUE);
	}
}

void CVRWeaponWheel::UpdateReach(LTBOOL bClickHeld)
{
	if (!m_bIsOpen) return;
	if (m_b3D)
	{
		// THE HAND'S REACH: toward a weapon lights it; back in the middle (6 cm) takes
		// nothing, once the hand has been out.
		const VRSharedState& st = VRShared::State();
		if (st.Hands[1].nActive)
		{
			const float d[3] = { st.Hands[1].fPosX - m_fCentre[0], st.Hands[1].fPosY - m_fCentre[1], st.Hands[1].fPosZ - m_fCentre[2] };
			const float x = d[0] * m_fAcross[0] + d[2] * m_fAcross[2], y = d[1];
			const float r = (float)sqrt(x * x + y * y);
			const float fDead = GetConsoleFloat("VRWheelDead", 0.06f);
			if (r >= fDead)
			{
				m_bReached = true;
				float fAng = (float)atan2((double)x, (double)y);		// 0 = up, +ve = the player's right
				if (fAng < 0.0f) fAng += 6.2831853f;
				// TWO RINGS: past the middle of the gap between them is the outer one.
				const int nRing = (m_bTwoRings && r > 0.5f * (RingRadius(0) + RingRadius(1))) ? 1 : 0;
				const int k = SlotAt(nRing, fAng);
				if (k >= 0) SetHighlight(k, true);
			}
			else if (m_bReached && !m_bDeflected) SetHighlight(-1, false);
		}
	}
	// THE LET-GO: after a hold, or once the hand or the stick has chosen, it takes the
	// lit weapon (or nothing). A quick click with nothing chosen leaves the ring open.
	if (m_bClickWas && !bClickHeld)
	{
		const double fHeld = WheelRealSeconds() - m_fOpenReal;
		if (m_bToggled) { /* the second click's own release: nothing more */ }
		else if (fHeld >= 0.3 || m_bReached || m_nHighlight >= 0) { m_bClickWas = false; Close(LTTRUE); return; }
		else
		{
			m_bToggled = true;
			VRLog::Msg("VR wheel: a quick click - left open (choose with the hand, the stick, the trigger or a click)");
		}
	}
	m_bClickWas = bClickHeld ? true : false;
	if (m_bIsOpen && m_b3D) Place3D();
}

void CVRWeaponWheel::SplitRings()
{
	m_bTwoRings = false;
	m_nRingCount[0] = m_nRingCount[1] = 0;
	int nGadgets = 0;
	bool bGadget[VRWHEEL_MAX_SLOTS];
	for (int k = 0; k < m_nSlots; ++k)
	{
		// The same split as the holsters (VRPhysical CategoryOf): gadgets, perfumes, and
		// the thrown things (the coin, the lipsticks).
		WEAPON* pW = g_pWeaponMgr->GetWeapon(m_nWeapon[k]);
		bGadget[k] = pW && (pW->bGadget || pW->nAniType == 3 || !_strnicmp(pW->szName, "Perfume", 7));
		if (bGadget[k]) ++nGadgets;
	}
	const int nOne = (int)GetConsoleFloat("VRWheelOneRing", 12.0f);
	m_bTwoRings = m_b3D && m_nSlots > nOne && nGadgets > 0 && nGadgets < m_nSlots;
	for (int k = 0; k < m_nSlots; ++k)
	{
		const int g = (m_bTwoRings && bGadget[k]) ? 1 : 0;
		m_nRingOf[k] = g;
		m_nRingIdx[k] = m_nRingCount[g]++;
	}
}

// The inner ring as one ring always was (Doom VR's rule); the outer one at least
// 9 cm further out, wider again for many gadgets.
float CVRWeaponWheel::RingRadius(int nRing) const
{
	if (!m_bTwoRings) return WheelRadius(m_nSlots);
	const float fIn = WheelRadius(m_nRingCount[0]);
	if (nRing == 0) return fIn;
	const float fSize = (g_vtVRWheelSize.GetFloat(1.0f) > 0.1f) ? g_vtVRWheelSize.GetFloat(1.0f) : 1.0f;
	const float fOut = WheelRadius(m_nRingCount[1]) + 0.03f * fSize;
	return (fOut > fIn + 0.09f * fSize) ? fOut : fIn + 0.09f * fSize;
}

// The slot round one ring at an angle (0 up, clockwise), as a slot number.
int CVRWeaponWheel::SlotAt(int nRing, float fAng) const
{
	const int n = m_bTwoRings ? m_nRingCount[nRing] : m_nSlots;
	if (n < 1) return -1;
	const float fStep = 6.2831853f / (float)n;
	int i = (int)floor((fAng + fStep * 0.5f) / fStep) % n;
	if (i < 0) i += n;
	if (!m_bTwoRings) return i;
	for (int k = 0; k < m_nSlots; ++k)
		if (m_nRingOf[k] == nRing && m_nRingIdx[k] == i) return k;
	return -1;
}

void CVRWeaponWheel::Place3D()
{
	const float fROuter = RingRadius(m_bTwoRings ? 1 : 0);
	const float fRMid = m_bTwoRings ? 0.5f * (RingRadius(0) + RingRadius(1)) : 0.0f;
	const float up[3] = { 0.0f, 1.0f, 0.0f };
	const LTVector vAcross = VRPhysical::RoomDirToWorld(m_fAcross);
	const LTVector vUp = VRPhysical::RoomDirToWorld(up);
	const float fModelLen = GetConsoleFloat("VRWheelModelLength", 0.11f) * kWheelWorldPerMetre;

	// THE DISC behind the weapons, the lit slice, the hub: a few centimetres back from
	// the ring's plane so the models stand in front of them.
	{
		float p[3];
		for (int a = 0; a < 3; ++a) p[a] = m_fCentre[a] - m_fToward[a] * 0.03f;
		LTVector vC;
		if (VRPhysical::RoomToWorld(p, vC))
		{
			static const float kDisc[3] = { 0.04f, 0.05f, 0.07f }, kHub[3] = { 0.22f, 0.24f, 0.28f };
			const float fOut = (fROuter + 0.065f) * kWheelWorldPerMetre;
			VRPrims_SetDisc(vC, vAcross, vUp, fOut, kDisc, 0.55f);
			if (m_nHighlight >= 0)
			{
				const LTVector vHi = g_pLayoutMgr->GetChooserHighlightColor();
				const float rgb[3] = { vHi.x / 255.0f, vHi.y / 255.0f, vHi.z / 255.0f };
				// The lit slice: its own ring's share, from the hub (or the gap between the
				// rings) out to its ring's edge.
				const int g = m_bTwoRings ? m_nRingOf[m_nHighlight] : 0;
				const float n = (float)(m_bTwoRings ? m_nRingCount[g] : m_nSlots);
				const int nIdx = m_bTwoRings ? m_nRingIdx[m_nHighlight] : m_nHighlight;
				const float fSpan = 360.0f / n;
				const float fMid = 90.0f - 360.0f * (float)nIdx / n;	// slot 0 at the top, clockwise
				const float fSIn = (m_bTwoRings && g == 1) ? fRMid * kWheelWorldPerMetre : 0.045f * kWheelWorldPerMetre;
				const float fSOut = (m_bTwoRings && g == 0) ? fRMid * kWheelWorldPerMetre : fOut;
				for (int a = 0; a < 3; ++a) p[a] = m_fCentre[a] - m_fToward[a] * 0.025f;
				LTVector vS;
				if (VRPhysical::RoomToWorld(p, vS))
					VRPrims_SetSector(vS, vAcross, vUp, fSIn,
									  fSOut, fMid + fSpan * 0.5f, -fSpan, rgb, 0.55f);
			}
			for (int a = 0; a < 3; ++a) p[a] = m_fCentre[a] - m_fToward[a] * 0.02f;
			LTVector vH;
			if (VRPhysical::RoomToWorld(p, vH)) VRPrims_SetDisc(vH, vAcross, vUp, 0.022f * kWheelWorldPerMetre, kHub, 0.8f);
		}
	}

	// EACH WEAPON, side on, barrel across the ring, upright; the lit one a third bigger.
	for (int k = 0; k < m_nSlots; ++k)
	{
		if (!m_hModel[k]) continue;
		const int g = m_bTwoRings ? m_nRingOf[k] : 0;
		const float n = (float)(m_bTwoRings ? m_nRingCount[g] : m_nSlots);
		const float fR = RingRadius(g);
		const float fAng = 6.2831853f * (float)(m_bTwoRings ? m_nRingIdx[k] : k) / n;		// 0 = up, clockwise
		float p[3];
		for (int a = 0; a < 3; ++a)
			p[a] = m_fCentre[a] + m_fAcross[a] * (float)sin(fAng) * fR + up[a] * (float)cos(fAng) * fR;
		LTVector vW;
		if (!VRPhysical::RoomToWorld(p, vW)) continue;
		LTVector vF = vAcross, vU = vUp;
		LTRotation rRot;
		g_pLTClient->AlignRotation(&rRot, &vF, &vU);
		LTVector mU, mR, mF;
		g_pLTClient->GetRotationVectors(&rRot, &mU, &mR, &mF);
		const float s = fModelLen / m_fBoxLen[k] * ((k == m_nHighlight) ? 1.35f : 1.0f);
		// the box's centre on the slot
		const LTVector vPos = vW - (mR * m_fBoxC[k][0] + mU * m_fBoxC[k][1] + mF * m_fBoxC[k][2]) * s;
		g_pLTClient->SetObjectPos(m_hModel[k], (LTVector*)&vPos);
		g_pLTClient->SetObjectRotation(m_hModel[k], &rRot);
		LTVector vScale(s, s, s);
		g_pLTClient->SetObjectScale(m_hModel[k], &vScale);
		VRPrims_AddExtra(m_hModel[k]);
	}

	// THE NAME of the lit weapon, under the ring.
	if (m_nHighlight >= 0 && m_hName)
	{
		if (m_nNameFor != m_nHighlight || !m_hNameSurf)
		{
			CLTGUIFont* pFont = g_pInterfaceResMgr->GetLargeFont();
			if (pFont)
			{
				const LTIntPt sz = pFont->GetTextExtents(m_hName);
				const int nW = sz.x + 16, nH = sz.y + 8;
				if (m_hNameSurf && (m_nNameW != nW || m_nNameH != nH)) { g_pLTClient->DeleteSurface(m_hNameSurf); m_hNameSurf = LTNULL; }
				if (!m_hNameSurf) m_hNameSurf = g_pLTClient->CreateSurface(nW, nH);
				if (m_hNameSurf)
				{
					LTRect rc(0, 0, nW, nH);
					g_pOptimizedRenderer->FillRect(m_hNameSurf, &rc, SETRGB(0, 0, 0));
					pFont->Draw(m_hName, m_hNameSurf, nW / 2, 4, LTF_JUSTIFY_CENTER, kWhite);
					m_nNameW = nW; m_nNameH = nH; m_nNameFor = m_nHighlight;
				}
			}
		}
		if (m_hNameSurf && m_nNameW > 0)
		{
			const float fH = 0.028f * kWheelWorldPerMetre;
			const float fW = fH * (float)m_nNameW / (float)m_nNameH;
			float p[3];
			for (int a = 0; a < 3; ++a) p[a] = m_fCentre[a] - up[a] * (fROuter + 0.10f);
			LTVector vC;
			if (VRPhysical::RoomToWorld(p, vC))
			{
				const float sx[4] = { -0.5f, 0.5f, 0.5f, -0.5f }, sy[4] = { 0.5f, 0.5f, -0.5f, -0.5f };
				LTVector vQ[4];
				for (int i = 0; i < 4; ++i) vQ[i] = vC + vAcross * (sx[i] * fW) + vUp * (sy[i] * fH);
				VRPrims_SetSurfaceQuad(m_hNameSurf, vQ, 1.0f);
			}
		}
	}
}

void CVRWeaponWheel::Draw()
{
	if (!m_bIsOpen || m_nSlots < 1 || m_b3D) return;		// in the headset the ring is in the room

	HSURFACE hScreen = g_pLTClient->GetScreenSurface();
	uint32 nScreenW = 0, nScreenH = 0;
	g_pLTClient->GetSurfaceDims(hScreen, &nScreenW, &nScreenH);
	if (!nScreenW || !nScreenH) return;
	const float yRatio = (float)nScreenH / 480.0f;
	{
		static int s_nSaidDims = 0;
		if (s_nSaidDims++ < 2)
			VRLog::Msg("VR wheel: screen surface %ux%u, interface says %ux%u (ratio %.2f)",
				nScreenW, nScreenH, g_pInterfaceResMgr->GetScreenWidth(),
				g_pInterfaceResMgr->GetScreenHeight(), g_pInterfaceResMgr->GetYRatio());
	}

	// SIZED FOR THE EYE, NOT THE SCREEN. The HUD is drawn on the logical
	// screen (2560x1384, both eyes wide) and the renderer fits that width
	// into the room each eye has beside its optical centre - about 0.38 of
	// logical size (render2d: fKx = room * eyeW / screenW). A ring a quarter
	// of the height here came out a tenth in the headset (desk-measured).
	// ...and the ring cannot leave the logical screen: anything past its top
	// or bottom edge is clipped before the eye ever sees it (desk: the top
	// and bottom slots of a six-slot wheel simply missing). So the ring is as
	// large as the logical height allows - radius 0.36 with icons 0.22, the
	// highlighted one 0.27 - which lands at about a seventh of the eye. A
	// bigger wheel needs a bigger HUD layer, which is the renderer's fit and
	// not this file's. VRWheelSize scales all of it.
	const float fSize = (g_vtVRWheelSize.GetFloat(1.0f) > 0.1f) ? g_vtVRWheelSize.GetFloat(1.0f) : 1.0f;
	const int cx = (int)nScreenW / 2;
	const int cy = (int)nScreenH / 2;
	const int nRadius = (int)(nScreenH * 0.36f * fSize);
	const int nIcon   = (int)(nScreenH * 0.22f * fSize);
	const int nIconHi = (int)(nScreenH * 0.27f * fSize);

	const LTVector vHi = g_pLayoutMgr->GetChooserHighlightColor();

	for (int k = 0; k < m_nSlots; k++)
	{
		const float fAng = 6.2831853f * (float)k / (float)m_nSlots;	// 0 = up, clockwise
		const int x = cx + (int)(nRadius * sin(fAng));
		const int y = cy - (int)(nRadius * cos(fAng));
		const int n = (k == m_nHighlight) ? nIconHi : nIcon;
		LTRect rc(x - n / 2, y - n / 2, x + n / 2, y + n / 2);
		if (k == m_nHighlight)
		{
			LTRect rb(rc.left - 4, rc.top - 4, rc.right + 4, rc.bottom + 4);
			g_pOptimizedRenderer->FillRect(hScreen, &rb, SETRGB_T(vHi.x, vHi.y, vHi.z));
		}
		if (m_hSurf[k])
			g_pLTClient->ScaleSurfaceToSurfaceTransparent(hScreen, m_hSurf[k], &rc, LTNULL, SETRGB_T(255,0,255));
	}

	// The centre dot, and the highlighted weapon's name under it.
	{
		const int d = (int)(nScreenH * 0.008f * fSize);
		LTRect rd(cx - d, cy - d, cx + d, cy + d);
		g_pOptimizedRenderer->FillRect(hScreen, &rd, SETRGB_T(255, 255, 255));
	}
	CLTGUIFont* pFont = (g_vtVRMenuBigSubs.GetFloat(1.0f) > 0.0f)
		? g_pInterfaceResMgr->GetLargeFont() : g_pInterfaceResMgr->GetChooserFont();
	if (pFont && m_hName)
		pFont->Draw(m_hName, hScreen, cx, cy + (int)(nScreenH * 0.06f * fSize), LTF_JUSTIFY_CENTER, kWhite);
}
