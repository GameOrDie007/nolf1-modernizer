// FolderVR.h: the VR options page.
//
// Everything on it is a cvar this port already had. They were reachable only
// by typing them on a command line, which meant that in practice nobody
// changed any of them - requested in a VR
// options page on the pause menu, with a head bob toggle.
//
// Labels are literal strings rather than IDS_ ids on purpose: the menu text
// lives in CRes.dll and adding a string there is a resource rebuild, while
// every control in CBaseFolder already has a char* overload.

#ifndef _FOLDER_VR_H_
#define _FOLDER_VR_H_

#include "BaseFolder.h"
#include "CycleCtrl.h"
#include "VRBinds.h"

// A row on the Controls page: a cycle control that skips buttons another row
// already uses (FolderVR.cpp).
class CVRBindCtrl : public CCycleCtrl
{
public:
	CVRBindCtrl() : m_ppRows(LTNULL), m_nRow(0) {}
	virtual LTBOOL OnLeft();
	virtual LTBOOL OnRight();
	CVRBindCtrl**	m_ppRows;		// every row on the page, VRBinds::ACT_COUNT of them
	int				m_nRow;			// which one this is
private:
	LTBOOL			Step(int nDir);
};

class CFolderVR;

// PHYSICAL PLAY's first row: Buttons (simple) or Physical sets every row below
// it at once; Custom is what it says when the rows differ, and is only shown.
class CVRPhysPresetCtrl : public CCycleCtrl
{
public:
	CVRPhysPresetCtrl() : m_pFolder(LTNULL) {}
	virtual LTBOOL OnLeft();
	virtual LTBOOL OnRight();
	CFolderVR*		m_pFolder;
};

class CFolderVR : public CBaseFolder
{
public:
	CFolderVR();
	virtual ~CFolderVR();

	LTBOOL	Build();
	void	OnFocus(LTBOOL bFocus);
	uint32	OnCommand(uint32 dwCommand, uint32 dwParam1, uint32 dwParam2);

protected:
	void	AddOnOff(char* pLabel, LTBOOL* pb);
	void	AddRange(char* pLabel, int* pn, int nMin, int nMax, int nStep, int nDefault,
					 int nOffset = 0, float fScale = 1.0f, int nDecimals = 0, const char* pSuffix = "");
	void	FillBindRows();
public:
	// PHYSICAL PLAY (FOLDER_ID_VR_PHYSICAL): every part on (1) or off (0).
	void	ApplyPhysicalPreset(int nPreset);
protected:
	int		PhysicalPresetNow() const;
	int		m_nHolsterRow;		// the Holsters row: 0 off (VRHolsters 0), 1 hip, 2 shoulder rig
	int		m_nHolsterLayout;	// VRHolsterLayout: 0 hip, 1 shoulder rig (kept while Off)
	int		m_nHolsterHeight;	// VRHolsterHeight + 15, cm
	LTBOOL	m_bManualReload;	// VRManualReload
	LTBOOL	m_bSwingMelee;		// VRSwingMelee
	LTBOOL	m_bWristHud;		// VRWristHud
	LTBOOL	m_bStreamDeck;		// VRStreamDeck
	LTBOOL	m_bGlassesToFace;	// VRGlassesToFace
	LTBOOL	m_bThrowByHand;		// VRThrowByHand
	LTBOOL	m_bTwoHanded;		// VRTwoHanded
	LTBOOL	m_bRackSlide;		// VRRackSlide
	LTBOOL	m_bRoomScale;		// VRRoomScale
	LTBOOL	m_bWallFade;		// VRWallFade
	LTBOOL	m_bAmmoOnGun;		// VRAmmoOnGun
	// HANDS IN THE WORLD (FOLDER_ID_VR_WORLD)
	LTBOOL	m_bPassGun;			// VRPassGun
	int		m_nGunWeight;		// VRGunWeight: 0 off, 1 light, 2 heavy
	int		m_nReloadHints;		// row: 0 until learned (1), 1 always (2), 2 off (0)
	LTBOOL	m_bMagazines;		// VRMagazines
	LTBOOL	m_bGrabFar;			// VRGrabFar
	LTBOOL	m_bCatchGrenade;	// VRCatchGrenade
	LTBOOL	m_bUseByHand;		// VRUseByHand
	LTBOOL	m_bClimbByHand;		// VRClimbByHand
	LTBOOL	m_bSwimByArms;		// VRSwimByArms
	int		m_nPhysPreset;		// 0 buttons, 1 physical, 2 custom (shown only)

	// CONTROLS (FOLDER_ID_VR_CONTROLS only)
	CLTGUITextItemCtrl*	m_pBindHeader;
	CLTGUITextItemCtrl*	m_pHolo[3];		// the Holodeck rows (VRFeatures), greyed out of a level
	CVRBindCtrl*		m_pBindRows[VRBinds::ACT_COUNT];
	int					m_nBind[VRBinds::ACT_COUNT];	// Pad per action, as shown
	bool				m_bBindFrame;					// the map shown is the Frame's

	// COMFORT
	int		m_nHeadBob;
	int		m_nWeaponSway;
	LTBOOL	m_bSnapTurn;
	int		m_nTurnRate;
	LTBOOL	m_bSteerHands;		// VRVehicleSteer: hold both grips to steer a vehicle
	LTBOOL	m_bLeftorium;		// VRLeftorium: left-handed play (the hands swap)
	LTBOOL	m_bSwapSticks;		// VRSwapSticks: move on the right, turn on the left
	int		m_nTriggerPull;		// VRTriggerPull x100
	int		m_nStickDead;		// VRStickDeadzone x100
	int		m_nStickFull;		// VRStickFull x100
	int		m_nWalkDir;			// VRWalkDir: 0 body, 1 head, 2 off hand (VRWalk.h)
	LTBOOL	m_bAnalogWalk;		// VRAnalogWalk: the stick's push sets the speed

	// THE WEAPON
	LTBOOL	m_bGunAtHand;
	int		m_nGunScale;		// tenths
	int		m_nHandTravel;		// units per metre of real hand movement
	LTBOOL	m_bRumble;			// VRHaptics: the controllers buzz on firing and on being hit
	LTBOOL	m_bHudHide;			// VRHudHide: no health/armor/ammo readout (they are on her hand)
	LTBOOL	m_bMatchRefresh;	// VRMatchRefresh: run at the headset's refresh rate, next launch
	// GRAPHICS (FOLDER_ID_VR_GRAPHICS)
	int		m_nRefreshIdx;		// the Refresh rate row: an index into m_fRefreshList
	int		m_nRefreshCount;	// the rates the headset offers, lowest first (0: no choice)
	float	m_fRefreshList[8];
	class CCycleCtrl* m_pRefreshCtrl;	// that row, on the Graphics page only
	int		m_nAntiAlias;		// row: 0 off, 1 2x, 2 4x, 3 8x (StubMSAA 1/2/4/8, next launch)
	LTBOOL	m_bShowStats;		// VRShowStats: frame rate, missed frames, eye size
	LTBOOL	m_bScopeObserver;	// VRScopeObserver: the desktop view through a scope at the eye
	int		m_nVignette;		// VRVignette: 0 off, 1 light, 2 strong
	int		m_nDamageDir;		// row: 0 Directional (VRDamageDir 1), 1 Classic (0)
	int		m_nRumbleStrength;	// VRHapticsStrength: percent of the game's own pulses
	int		m_nGunPos[3];		// VRGunPosForward/Up/Right + 10: the player's nudge, cm
	LTBOOL	m_bCateHands;		// VRCateHands: Cate's own articulated hands (VRHands.cpp)
	int		m_nPaintball;		// VRPaintball: 0 off, 1 Modern, 2 Classic (SurfaceFunctions.cpp)
	int		m_nHandsOutfit;		// VRHandsOutfit: 0 painted, 1 Action .. 5 Winter (VRHands.cpp)

	// AIM
	LTBOOL	m_bAimDot;
	// VR_DEBUG_TOOLS - remove these six with the rest
	LTBOOL	m_bDebugSkip;
	LTBOOL	m_bDebugGod;
	LTBOOL	m_bDebugClip;
	LTBOOL	m_bDebugNoAI;
	LTBOOL	m_bDebugMissions;
	LTBOOL	m_bDebugArsenal;
	LTBOOL	m_bDebugPos;
	LTBOOL	m_bVRCaptions;
	int		m_nHudFollow;	// HUD row: 0 follows you, 1 fixed in the room, 2 locked to your view
	LTBOOL	m_bNameTag;		// "[VR] " in front of the online name
	LTBOOL	m_bCallouts;	// First Blood, Double Kill, sprees online (VRMatch.h)
	LTBOOL	m_bMatchTable;	// the match on a table when the player dies online (VRTable.h)
	LTBOOL	m_bMatchPause;	// and behind the menu online, where the match keeps running
	int		m_nAimDotSize;		// hundredths

	// THE PICTURE
	LTBOOL	m_bBigMenuText;
	LTBOOL	m_bShowBody;
	LTBOOL	m_bRealCrouch;		// VRRealCrouch: the head going down crouches the body
	LTBOOL	m_bMirrorBody;		// the player's body in mirrors, next launch
	int		m_nResolution;		// percent of the headset's size, next launch
	int		m_nResIdx;			// the Resolution row's step: 0 = 60%, each step 5% more
	int		m_nMenuSize;		// the menu screen's width, percent of 3.2 m, next launch
	int		m_nMenuDist;		// the menu screen's distance, cm, next launch
	LTBOOL	m_bSpectator;		// the steadied desktop view, next launch

	// SAVES AND UPDATES (FOLDER_ID_VR_SAVES, VRServices.h)
	int		m_nAutosave;		// row: 0 off, 1 every 5 min, 2 every 10, 3 every 15 (VRAutosave minutes)
	LTBOOL	m_bUpdateCheck;		// VRUpdateCheck
	LTBOOL	m_bDiscord;			// VRDiscord: the Discord status

};

#endif
