// WeaponChooser.h: interface for the CWeaponChooser class.
//
//////////////////////////////////////////////////////////////////////

#if !defined(AFX_WEAPONCHOOSER_H__1762B140_8553_11D3_B2DB_006097097C7B__INCLUDED_)
#define AFX_WEAPONCHOOSER_H__1762B140_8553_11D3_B2DB_006097097C7B__INCLUDED_

#if _MSC_VER > 1000
#pragma once
#endif // _MSC_VER > 1000

#include "stdlith.h"

#define NUM_WEAPON_ICONS	3
#define NUM_AMMO_ICONS		2

class CWeaponChooser
{
public:
	CWeaponChooser();
	virtual ~CWeaponChooser();

	void	Term();

    LTBOOL   Open();
	void	Close();
    LTBOOL   IsOpen()    {return m_bIsOpen;}

	void	NextWeapon();
	void	PrevWeapon();

	void	Draw();


    uint8   GetCurrentSelection() {return m_nWeapons[1];}

private:
	void		SetCommandStr(int nWeaponId);

	HSURFACE	m_hWeaponSurf[NUM_WEAPON_ICONS];
    uint8       m_nWeapons[NUM_WEAPON_ICONS];
    LTBOOL       m_bIsOpen;
	HSTRING		m_hWeaponStr;
	float		m_fStartTime;

	char		m_szWeaponCommand[8];
};

class CAmmoChooser
{
public:
	CAmmoChooser();
	virtual ~CAmmoChooser();

	void	Term();

    LTBOOL   Open();
	void	Close();
    LTBOOL   IsOpen()    {return m_bIsOpen;}

	void	NextAmmo();

	void	Draw();


    uint8   GetCurrentSelection() {return m_nAmmo[0];}

private:
	HSURFACE	m_hAmmoSurf[NUM_AMMO_ICONS];
    uint8       m_nAmmo[NUM_AMMO_ICONS];
    LTBOOL       m_bIsOpen;
	HSTRING		m_hAmmoStr;
	float		m_fStartTime;
};

// THE VR WEAPON WHEEL (Doom VR's, the house weapon ring). Every weapon the
// player carries, as the game's own 3D models in a ring in the room around the
// gun hand, upright and facing the player, the highlighted one bigger on a lit
// slice. The game runs at VRWheelSlowmo (0.3) of its speed while it is open
// (single player only).
//
// HOLD the right stick click: the ring opens round the hand. Move the hand
// toward a weapon (it lights, with a tick in the controller) and let go to take
// it; let go with the hand back in the middle to take nothing. The stick works
// too: point it at a weapon and let it spring back. A quick click with nothing
// chosen leaves the ring open, and then a flick of the stick, the trigger or a
// second click chooses. Flat (no headset) it is drawn on the HUD as before.
// NOLF has 36 player weapons, gadgets included; a late mission can carry 25 or
// more. 16 dropped the gadgets (they come last in id order) off the wheel.
#define VRWHEEL_MAX_SLOTS	40

class CVRWeaponWheel
{
public:
	CVRWeaponWheel();
	~CVRWeaponWheel();

	void	Init();
	void	Term();

	LTBOOL	Open();
	// bSelect: change to the highlighted weapon (if any) on the way out.
	void	Close(LTBOOL bSelect);
	LTBOOL	IsOpen() const { return m_bIsOpen; }

	// The right stick, every frame while open. Deflection highlights the
	// nearest slot; a return to centre after a highlight selects it.
	void	Update(float fStickX, float fStickY);
	// Every frame while open, with the click held or not: the hand's reach, the
	// let-go that chooses, and the ring placed in the room.
	void	UpdateReach(LTBOOL bClickHeld);
	// The HUD ring (flat play only; in the headset the ring is in the room).
	void	Draw();

private:
	void	FreeSurfaces();
	void	FreeModels();
	void	SetHighlight(int k, bool bTick);
	void	Place3D();
	// Two rings past VRWheelOneRing (12) items: guns inside, gadgets outside.
	void	SplitRings();
	float	RingRadius(int nRing) const;
	int		SlotAt(int nRing, float fAng) const;

	LTBOOL		m_bIsOpen;
	int			m_nSlots;
	uint8		m_nWeapon[VRWHEEL_MAX_SLOTS];
	HSURFACE	m_hSurf[VRWHEEL_MAX_SLOTS];
	uint32		m_nSurfW[VRWHEEL_MAX_SLOTS], m_nSurfH[VRWHEEL_MAX_SLOTS];
	int			m_nHighlight;			// -1 none
	bool		m_bTwoRings;
	int			m_nRingOf[VRWHEEL_MAX_SLOTS];	// 0 inner (guns), 1 outer (gadgets)
	int			m_nRingIdx[VRWHEEL_MAX_SLOTS];	// its place round its ring
	int			m_nRingCount[2];
	LTBOOL		m_bDeflected;			// the stick has been out since opening
	HSTRING		m_hName;				// the highlighted weapon's name
	float		m_fOpenTime;

	// IN THE ROOM (headset): the ring's centre, across and toward-the-player
	// directions in tracking space, fixed when it opened.
	bool		m_b3D;
	float		m_fCentre[3], m_fAcross[3], m_fToward[3];
	double		m_fOpenReal;			// real seconds (the game's clock is slowed)
	bool		m_bClickWas;			// the click was held last frame
	bool		m_bToggled;				// a quick click left it open
	bool		m_bReached;				// the hand has been out of the middle
	HOBJECT		m_hModel[VRWHEEL_MAX_SLOTS];	// each weapon's interface model
	float		m_fBoxC[VRWHEEL_MAX_SLOTS][3];	// its box's centre, model units
	float		m_fBoxLen[VRWHEEL_MAX_SLOTS];	// its longest side, model units
	HSURFACE	m_hNameSurf;			// the highlighted weapon's name, for the room
	int			m_nNameW, m_nNameH, m_nNameFor;
};

#endif // !defined(AFX_WEAPONCHOOSER_H__1762B140_8553_11D3_B2DB_006097097C7B__INCLUDED_)