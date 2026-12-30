// VRPhysical.cpp: physical play, see VRPhysical.h.
//
// Three spaces meet here, so every quantity says which it is in:
//   TRACKING  the host's OpenXR LOCAL space, metres, +Y up, -Z forward, where
//             the controllers and the head are measured (VRShared).
//   BODY      the slots' frame: from the neck point, x toward the GUN hand's
//             side, y up, z FORWARD (positive in front), metres.
//   WORLD     the game's units (58.75 to the metre), for anything that meets a
//             character: the hand placed from the camera eye along the camera's
//             body basis, exactly as the drawn body's arms are (GameClientShell).

#include "stdafx.h"
#include "VRPhysical.h"
#include "VRShared.h"
#include "VRLog.h"
#include "VRWeaponVar.h"
#include "GameClientShell.h"
#include "WeaponModel.h"
#include "PlayerStats.h"
#include "ClientUtilities.h"
#include "CharacterFX.h"
#include "SFXMgr.h"
#include "ModelButeMgr.h"
#include "MsgIDs.h"
#include "ClientSoundMgr.h"
#include "FXButeMgr.h"
#include "VRPrims.h"
#include "VRHands.h"
#include "VRGunParts.h"
#include "VRMagModels.h"
#include "InterfaceMgr.h"
#include "Overlays.h"
#include "ContainerCodes.h"
#include "ProjectileFX.h"

#include <math.h>
#include <vector>

extern CGameClientShell* g_pGameClientShell;

namespace VRPhysical
{
namespace
{
	const float kWorldPerMetre = 58.75f;
	const float kD2R = 0.01745329f;

	// --- the slots ---------------------------------------------------------
	enum { SLOT_HIP, SLOT_SHOULDER, SLOT_CHEST, SLOT_BELT, SLOT_POUCH, SLOT_COUNT };
	enum { CAT_NONE = -1, CAT_SIDEARM, CAT_LONG, CAT_GADGET, CAT_THROWN, CAT_COUNT };

	struct SlotDef
	{
		const char*	pName;
		float		x, y, z;	// BODY frame, metres from the neck point
		float		r;			// reach radius, metres
		int			nHand;		// 1 gun hand, 0 off hand
		int			nCat;		// what it holds (CAT_NONE: the ammo pouch)
		bool		bBelow;		// moves with VRHolsterHeight
	};
	// Where a person wears these, measured from under the head. The neck point
	// sits 8 cm behind and 10 cm below the eyes, turned with the head, so it
	// stays over the shoulders when the head looks down at a holster.
	const SlotDef kSlots[SLOT_COUNT] = {
		{ "hip",           0.30f, -0.64f,  0.08f, 0.20f, 1, CAT_SIDEARM, true  },
		{ "shoulder",      0.15f, -0.08f, -0.12f, 0.16f, 1, CAT_LONG,    false },
		{ "chest",        -0.10f, -0.28f,  0.12f, 0.13f, 1, CAT_GADGET,  true  },
		{ "belt",          0.02f, -0.48f,  0.15f, 0.13f, 1, CAT_THROWN,  true  },
		{ "ammo pouch",   -0.32f, -0.62f,  0.10f, 0.20f, 0, CAT_NONE,    true  },
	};
	const char* const kCatName[CAT_COUNT] = { "sidearm", "long gun", "gadget", "throwable" };

	// THE SHOULDER RIG (his ask 30 Dec 2026, modeled on his own detective rig):
	// the pistol level under the OFF-side arm, its grip ahead, the gun hand
	// reaching across; the magazines under the GUN-side arm, the off hand
	// reaching across. The long gun stays over the gun shoulder. The numbers are
	// the Features layer's (core/gof_holster.c k_mid_rig), where the leather was
	// modeled; the height control does not move them. Grabbed in a box, not a
	// sphere: under the arm a reach lands anywhere from the ribs to the armpit.
	const SlotDef kRigSlots[2] = {
		{ "shoulder rig holster", -0.185f, -0.365f, 0.055f, 0.20f, 1, CAT_SIDEARM, false },
		{ "shoulder rig pouch",    0.190f, -0.305f, 0.050f, 0.20f, 0, CAT_NONE,    false },
	};
	// The box, from the neck: out to the slot's own side, down, ahead (behind < 0).
	const float kRigOut[2] = { 0.07f, 0.45f }, kRigDown[2] = { 0.12f, 0.56f }, kRigAhead[2] = { -0.14f, 0.30f };

	// --- one hand's track --------------------------------------------------
	struct Sample { double t; float p[3]; };
	const int kRing = 32;
	struct HandTrack
	{
		Sample	ring[kRing];
		int		nCount, nHead;			// nHead: the newest
		float	v[3];					// TRACKING m/s, over ~33 ms
		float	fSpeed;
		float	fPeak;					// the most over the last 80 ms
		double	tPeakWin[8]; float fPeakWin[8]; int nPeakWin;
		bool	bGripWas;
		bool	bTaken;					// the grip belongs to physical play until it opens
		int		nInSlot;				// the slot the hand is inside, -1 none
		LTVector vWorldPrev, vWorldNow;	// WORLD
		bool	bWorldValid;
		double	tLastHit;
		int		nSaidPass;				// the last node passed under speed, per pass
	};
	HandTrack	s_h[2];
	uint32_t	s_nLastHostFrame = 0xFFFFFFFF;
	bool		s_bSwapWas = false;
	double		s_tNow = 0.0;

	// --- the body ----------------------------------------------------------
	float		s_fBodyYawDeg = 0.0f;	// TRACKING yaw the slots face, degrees, OpenXR sign
	bool		s_bBodyInit = false;
	uint32_t	s_nRecenterWas = 0;
	float		s_vNeck[3] = { 0, 0, 0 };	// TRACKING

	// --- holsters ----------------------------------------------------------
	int			s_nAssigned[SLOT_COUNT] = { -1, -1, -1, -1, -1 };	// weapon ids put there by hand
	int			s_nLastUsed[CAT_COUNT] = { -1, -1, -1, -1 };
	int			s_nWantWeapon = -1;		// a draw asked for, to report when it lands
	double		s_tWantAt = 0.0;
	int			s_nWantFrom = -1;
	int			s_nWantSlot = -1;

	// --- manual reload -----------------------------------------------------
	bool		s_bClipInHand = false;
	int			s_nClipMem[256];		// the clip each weapon was put away with
	int			s_nClipMemAmmo[256];
	bool		s_bClipMemInit = false;
	// rack the slide
	bool		s_bRanDry = false;		// the gun in hand was fired empty (its slide is back)
	bool		s_bNeedRack = false;	// a clip went in with the slide back: pull it
	int			s_nRackWeapon = -1;
	bool		s_bRacking = false;		// the off hand has the gun and is pulling
	float		s_fRackFrom = 0.0f;		// where along the gun it took hold, metres
	float		s_fSlideBack = 0.0f;	// the drawn slide: 0 home .. 1 back
	bool		s_bMagOut = false;		// the drawn gun's own magazine is out

	// --- melee -------------------------------------------------------------
	HOBJECT		s_hHitTarget = LTNULL;	// the last character struck, watched to see it go down
	double		s_tHitAt = 0.0;
	int			s_nHitNode = -1;

	// --- switches, read once a frame --------------------------------------
	bool s_bHolsters = false, s_bManual = false, s_bMelee = false, s_bWrist = false;
	bool s_bRig = false;		// VRHolsterLayout 1 with holsters on: the shoulder rig
	// A slot as worn now: the hip and the pouch move to the rig with it on.
	const SlotDef& Slot(int n)
	{
		if (s_bRig && n == SLOT_HIP)   return kRigSlots[0];
		if (s_bRig && n == SLOT_POUCH) return kRigSlots[1];
		return kSlots[n];
	}
	bool RigSlot(int n) { return s_bRig && (n == SLOT_HIP || n == SLOT_POUCH); }
	bool s_bGlasses = false;	// VRGlassesToFace
	bool s_bThrow = false;		// VRThrowByHand
	bool s_bTwoHand = false;	// VRTwoHanded
	bool s_bRack = false;		// VRRackSlide
	bool s_bGunAmmo = false;	// VRAmmoOnGun
	bool s_bTwoHandOn = false;	// the off hand holds the long gun's front now
	// The throw: 0 nothing, 1 readied (trigger held), 2 thrown (the fire is
	// held until the weapon sends it, or 0.35 s).
	int      s_nThrowState = 0;
	double   s_tThrowAt = 0.0;
	bool     s_bThrowSent = false;
	LTVector s_vThrowDir(0.0f, 0.0f, 1.0f);
	float    s_fThrowSpeed = 0.0f;	// m/s, the hand's
	bool s_bGlassesOn = false;	// the sunglasses in hand are at the eyes, worn
	int  s_nSaidSwitches = -1;

	// --- round 2 of the last big update ------------------------------------
	int    s_nWeight = 0;			// VRGunWeight: 0 off, 1 light, 2 heavy
	bool   s_bPassGun = true;		// VRPassGun
	int    s_nHints = 1;			// VRReloadHints: 0 off, 1 until learned, 2 always
	// gun weight and the kick
	float  s_fWYaw = 0.0f, s_fWPitch = 0.0f, s_fWPrevYaw = 0.0f, s_fWPrevPitch = 0.0f;
	float  s_fWGate = 0.0f, s_fKick = 0.0f;
	bool   s_bWInit = false;
	double s_tWLast = 0.0, s_tWSaid = 0.0;
	int    s_nWWeapon = -1;
	// pass the gun
	bool   s_bPassed = false;		// the gun is in the other hand from the Leftorium's
	bool   s_bPassArmed = false;
	double s_tPassArm = 0.0, s_tPassAt = -10.0;
	int    s_nSwapSettle = 0;		// frames after the hands swap: no grip edges
	// reload hints: clean reloads in a row per weapon
	int    s_nInARow[256];
	bool   s_bInARowInit = false;
	// dropped magazines
	struct Mag { LTVector p, v, ax[3]; float h[3]; bool bRest, bLive, bRounds; double tBorn; int nWeapon; };
	const int kMags = 8;
	Mag    s_Mag[kMags];
	int    s_nMagNext = 0;
	double s_tMagLast = 0.0;
	// climbing and swimming by hand: the body's state from the move code, the
	// push back to it
	bool   s_bOnLadder = false, s_bInWater = false;
	bool   s_bClimbHold[2] = { false, false };
	int    s_nClimbLead = -1;		// the newest hand on the ladder, -1 none
	bool   s_bClimbing = false;
	float  s_fClimbVy = 0.0f;		// WORLD units a second, up
	LTVector s_vSwimAdd(0.0f, 0.0f, 0.0f);	// WORLD units a second, to add once
	bool   s_bSwimPush = false;
	double s_tSwimLast = 0.0;
	// grab from a distance
	HOBJECT s_hFarTarget = LTNULL;		// the pickup the hand points at
	int     s_nFarHand = -1;
	bool    s_bFarArmed = false;			// the grip closed on it
	double  s_tFarArm = 0.0;
	float   s_fFarArmReach = 0.0f;			// hand to head when the grip closed, metres
	HOBJECT s_hFarFlying = LTNULL;		// on its way to the palm
	LTVector s_vFarFrom(0.0f, 0.0f, 0.0f);
	double  s_tFarFly = 0.0;
	bool    s_bFarSent = false;
	// a caught grenade
	HOBJECT s_hHeldGrenade = LTNULL;
	int     s_nHeldHand = -1;

	double NowSec()
	{
		static LARGE_INTEGER s_f = { 0 };
		if (!s_f.QuadPart) QueryPerformanceFrequency(&s_f);
		LARGE_INTEGER c; QueryPerformanceCounter(&c);
		return (double)c.QuadPart / (double)s_f.QuadPart;
	}

	float Len3(const float* a) { return (float)sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

	// The textbook rotation of v by the unit quaternion q (x,y,z,w), written
	// out here, NOT LithTech's Cross, whose operands are the other way round.
	void QuatRotate(const float* q, const float* v, float* out)
	{
		const float qx = q[0], qy = q[1], qz = q[2], qw = q[3];
		// t = 2 * (q.xyz x v)
		const float tx = 2.0f * (qy * v[2] - qz * v[1]);
		const float ty = 2.0f * (qz * v[0] - qx * v[2]);
		const float tz = 2.0f * (qx * v[1] - qy * v[0]);
		// v' = v + w t + q.xyz x t
		out[0] = v[0] + qw * tx + (qy * tz - qz * ty);
		out[1] = v[1] + qw * ty + (qz * tx - qx * tz);
		out[2] = v[2] + qw * tz + (qx * ty - qy * tx);
	}

	// A controller's pointing direction in TRACKING space from the host's
	// angles: yaw about +Y (positive turns LEFT), then pitch about +X
	// (positive up), applied to -Z.
	void HandForward(const VRHandState& h, float* f)
	{
		const float y = h.fYawDeg * kD2R, p = h.fPitchDeg * kD2R;
		f[0] = -(float)sin(y) * (float)cos(p);
		f[1] =  (float)sin(p);
		f[2] = -(float)cos(y) * (float)cos(p);
	}

	// The gun hand's side: +1 when the gun is in the right hand, -1 in the
	// Leftorium. BODY x is multiplied by it, so every slot mirrors.
	float GunSide() { return VRShared::SwapHands() ? -1.0f : 1.0f; }

	// A slot's centre in TRACKING space.
	void SlotPoint(int nSlot, float* out)
	{
		const SlotDef& d = Slot(nSlot);
		const float b = s_fBodyYawDeg * kD2R;
		// Body axes in TRACKING: forward (-sin b, 0, -cos b), right (cos b, 0, -sin b).
		const float fx = -(float)sin(b), fz = -(float)cos(b);
		const float rx =  (float)cos(b), rz = -(float)sin(b);
		float y = d.y;
		if (d.bBelow) y += 0.01f * GetConsoleFloat("VRHolsterHeight", 0.0f);
		const float x = d.x * GunSide();
		out[0] = s_vNeck[0] + rx * x + fx * d.z;
		out[1] = s_vNeck[1] + y;
		out[2] = s_vNeck[2] + rz * x + fz * d.z;
	}

	float Dist3(const float* a, const float* b)
	{
		const float d[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
		return Len3(d);
	}

	// Distance from point p to the segment a-b (any space, same units).
	float SegDist(const LTVector& a, const LTVector& b, const LTVector& p, float* pT = LTNULL)
	{
		const LTVector ab = b - a;
		const float l2 = ab.x * ab.x + ab.y * ab.y + ab.z * ab.z;
		float t = 0.0f;
		if (l2 > 1e-6f) t = ((p.x - a.x) * ab.x + (p.y - a.y) * ab.y + (p.z - a.z) * ab.z) / l2;
		if (t < 0.0f) t = 0.0f;
		if (t > 1.0f) t = 1.0f;
		if (pT) *pT = t;
		const LTVector c = a + ab * t;
		return (p - c).Mag();
	}

	// --- weapons -----------------------------------------------------------
	int CategoryOf(int nWeaponId)
	{
		if (!g_pWeaponMgr) return CAT_NONE;
		WEAPON* pW = g_pWeaponMgr->GetWeapon(nWeaponId);
		if (!pW) return CAT_NONE;
		AMMO* pA = g_pWeaponMgr->GetAmmo(pW->nDefaultAmmoType);
		if (pA && pA->eInstDamageType == DT_MELEE) return CAT_NONE;	// the fists
		if (pW->nAniType == 3) return CAT_THROWN;		// the coin and the lipsticks
		if (pW->bGadget || !_strnicmp(pW->szName, "Perfume", 7)) return CAT_GADGET;
		if (pW->nAniType == 0 || !_stricmp(pW->szName, "Rocket Launcher")) return CAT_LONG;
		if (pW->nAniType == 1) return CAT_SIDEARM;
		return CAT_NONE;
	}

	bool Drawable(CWeaponModel* pWM, CPlayerStats* pStats, int nId)
	{
		if (nId < 0 || !g_pWeaponMgr || !pStats) return false;
		if (!g_pWeaponMgr->IsPlayerWeapon(nId)) return false;
		if (!pStats->HaveWeapon((uint8)nId)) return false;
		if (pWM->IsOutOfAmmo((uint8)nId)) return false;
		return true;
	}

	const char* WeaponName(int nId)
	{
		WEAPON* pW = (g_pWeaponMgr && nId >= 0) ? g_pWeaponMgr->GetWeapon(nId) : LTNULL;
		return pW ? pW->szName : "nothing";
	}

	bool AssignedElsewhere(int nId, int nSlot)
	{
		for (int s = 0; s < SLOT_COUNT; ++s)
			if (s != nSlot && s_nAssigned[s] == nId) return true;
		return false;
	}

	// What the slot holds: what was put there by hand, else the last used of
	// its kind, else the first of its kind in the game's weapon order.
	int PickForSlot(CWeaponModel* pWM, CPlayerStats* pStats, int nSlot)
	{
		const int a = s_nAssigned[nSlot];
		if (a >= 0 && Drawable(pWM, pStats, a)) return a;
		const int nCat = kSlots[nSlot].nCat;
		if (nCat < 0) return -1;
		const int l = s_nLastUsed[nCat];
		if (l >= 0 && Drawable(pWM, pStats, l) && !AssignedElsewhere(l, nSlot)) return l;
		// None used yet: the best of its kind the player owns, the highest in the
		// game's weapon order (the house standard).
		const int n = g_pWeaponMgr ? g_pWeaponMgr->GetNumWeapons() : 0;
		for (int i = n - 1; i >= 0; --i)
			if (CategoryOf(i) == nCat && Drawable(pWM, pStats, i) && !AssignedElsewhere(i, nSlot)) return i;
		return -1;
	}

	void Buzz(int nHand, float fAmp, float fMs)
	{
		if (GetConsoleFloat("VRHaptics", 1.0f) > 0.0f) VRShared::Haptic(nHand, fAmp, fMs);
	}

	// The real eye (the camera plus the head's offset, as the hands are drawn) and
	// the BODY basis in WORLD. False with no camera.
	bool CameraFrame(LTVector& vEye, LTVector& vR, LTVector& vU, LTVector& vF)
	{
		HLOCALOBJ hCam = g_pGameClientShell ? g_pGameClientShell->GetCamera() : LTNULL;
		if (!hCam) return false;
		LTRotation rC;
		g_pLTClient->GetObjectPos(hCam, &vEye);
		vEye += g_pGameClientShell->VRHeadOffsetNow();	// the real eye, as the hands are drawn
		g_pLTClient->GetObjectRotation(hCam, &rC);
		g_pLTClient->GetRotationVectors(&rC, &vU, &vR, &vF);
		return true;
	}

	// A TRACKING point in WORLD, measured from the head as the drawn arms are.
	LTVector TrackToWorld(const VRSharedState& s, const float* p, const LTVector& vEye,
						  const LTVector& vR, const LTVector& vU, const LTVector& vF)
	{
		const float dx = (p[0] - s.fHeadPosX) * kWorldPerMetre;
		const float dy = (p[1] - s.fHeadPosY) * kWorldPerMetre;
		const float dz = -(p[2] - s.fHeadPosZ) * kWorldPerMetre;
		return vEye + vR * dx + vU * dy + vF * dz;
	}
	LTVector TrackDirToWorld(const float* d, const LTVector& vR, const LTVector& vU, const LTVector& vF)
	{
		return vR * d[0] + vU * d[1] + vF * (-d[2]);
	}

	void ReadSwitches()
	{
		s_bHolsters = GetConsoleFloat("VRHolsters", 0.0f) > 0.0f;
		s_bRig      = s_bHolsters && GetConsoleFloat("VRHolsterLayout", 0.0f) > 0.5f;
		s_bManual   = GetConsoleFloat("VRManualReload", 0.0f) > 0.0f;
		s_bMelee    = GetConsoleFloat("VRSwingMelee", 0.0f) > 0.0f;
		s_bWrist    = GetConsoleFloat("VRWristHud", 1.0f) > 0.0f;
		s_bGlasses  = GetConsoleFloat("VRGlassesToFace", 0.0f) > 0.0f;
		s_bThrow    = GetConsoleFloat("VRThrowByHand", 0.0f) > 0.0f;
		s_bTwoHand  = GetConsoleFloat("VRTwoHanded", 1.0f) > 0.0f;
		s_bRack     = GetConsoleFloat("VRRackSlide", 0.0f) > 0.0f;
		s_bGunAmmo  = GetConsoleFloat("VRAmmoOnGun", 0.0f) > 0.0f;
		s_nWeight   = (int)(GetConsoleFloat("VRGunWeight", 0.0f) + 0.5f);
		s_bPassGun  = GetConsoleFloat("VRPassGun", 1.0f) > 0.0f;
		s_nHints    = (int)(GetConsoleFloat("VRReloadHints", 1.0f) + 0.5f);
		const int n = (s_bHolsters ? 1 : 0) | (s_bRig ? 512 : 0) | (s_bManual ? 2 : 0) | (s_bMelee ? 4 : 0) | (s_bWrist ? 8 : 0)
					| (s_bGlasses ? 16 : 0) | (s_bThrow ? 32 : 0) | (s_bTwoHand ? 64 : 0)
					| (s_bRack ? 128 : 0) | (s_bGunAmmo ? 256 : 0);
		if (n != s_nSaidSwitches)
		{
			s_nSaidSwitches = n;
			VRLog::Msg("VRPhysical: holsters %s%s, manual reload %s, swing to hit %s, wrist display %s,"
				" glasses to the eyes %s, throw by hand %s, two hands on long guns %s, rack the slide %s,"
				" ammo on the gun %s (holster height %+.0f cm, swing speed %.1f m/s)",
				s_bHolsters ? "ON" : "off", s_bRig ? " (SHOULDER RIG)" : (s_bHolsters ? " (hip)" : ""),
				s_bManual ? "ON" : "off", s_bMelee ? "ON" : "off",
				s_bWrist ? "ON" : "off", s_bGlasses ? "ON" : "off", s_bThrow ? "ON" : "off",
				s_bTwoHand ? "ON" : "off", s_bRack ? "ON" : "off", s_bGunAmmo ? "ON" : "off",
				GetConsoleFloat("VRHolsterHeight", 0.0f),
				GetConsoleFloat("VRSwingSpeed", 2.0f));
		}
	}

	// --- tracking ----------------------------------------------------------
	void TrackHands(const VRSharedState& s)
	{
		const bool bSwap = VRShared::SwapHands();
		if (bSwap != s_bSwapWas)
		{
			// The Leftorium changed which controller is which: old samples
			// belong to the other hand now.
			s_bSwapWas = bSwap;
			for (int h = 0; h < 2; ++h) { s_h[h].nCount = 0; s_h[h].nPeakWin = 0; }
			// The snapshot swaps at its next read, a frame after the flag: for three
			// frames no grip opens or closes, and a held grip stays taken until it
			// opens, so the hand that just took the gun does not also draw or run.
			s_nSwapSettle = 3;
		}
		if (s.nFrameCounter == s_nLastHostFrame) return;	// no new pose: speeds stand
		s_nLastHostFrame = s.nFrameCounter;

		for (int h = 0; h < 2; ++h)
		{
			HandTrack& t = s_h[h];
			const VRHandState& hs = s.Hands[h];
			if (!hs.nActive) { t.nCount = 0; t.fSpeed = 0.0f; t.nPeakWin = 0; continue; }
			t.nHead = (t.nHead + 1) % kRing;
			Sample& n = t.ring[t.nHead];
			n.t = s_tNow; n.p[0] = hs.fPosX; n.p[1] = hs.fPosY; n.p[2] = hs.fPosZ;
			if (t.nCount < kRing) ++t.nCount;

			// Back to the newest sample at least 30 ms older (or the oldest
			// kept), never across more than 150 ms of history.
			const Sample* k = LTNULL;
			for (int i = 1; i < t.nCount; ++i)
			{
				const Sample& c = t.ring[(t.nHead - i + kRing) % kRing];
				if (n.t - c.t > 0.15) break;
				k = &c;
				if (n.t - c.t >= 0.03) break;
			}
			if (k && n.t - k->t >= 0.02)
			{
				const float dt = (float)(n.t - k->t);
				for (int a = 0; a < 3; ++a) t.v[a] = (n.p[a] - k->p[a]) / dt;
				t.fSpeed = Len3(t.v);
			}
			else { t.v[0] = t.v[1] = t.v[2] = 0.0f; t.fSpeed = 0.0f; }

			// The peak over the last 80 ms: the hand is already slowing when
			// a grip opens or a blow lands.
			if (t.nPeakWin < 8) ++t.nPeakWin;
			for (int i = t.nPeakWin - 1; i > 0; --i) { t.tPeakWin[i] = t.tPeakWin[i - 1]; t.fPeakWin[i] = t.fPeakWin[i - 1]; }
			t.tPeakWin[0] = n.t; t.fPeakWin[0] = t.fSpeed;
			t.fPeak = 0.0f;
			for (int i = 0; i < t.nPeakWin; ++i)
				if (n.t - t.tPeakWin[i] <= 0.08 && t.fPeakWin[i] > t.fPeak) t.fPeak = t.fPeakWin[i];
		}
	}

	void TrackBody(const VRSharedState& s)
	{
		// The body faces where the head faces, dragged round only when the
		// head turns more than 45 degrees from it, a neck's allowance, the
		// same rule the drawn body stands by.
		const uint32_t nGen = VRShared::RecenterGeneration();
		if (!s_bBodyInit || nGen != s_nRecenterWas)
		{
			s_bBodyInit = true;
			s_nRecenterWas = nGen;
			s_fBodyYawDeg = s.fHeadYawDeg;
		}
		float d = s.fHeadYawDeg - s_fBodyYawDeg;
		while (d >  180.0f) d -= 360.0f;
		while (d < -180.0f) d += 360.0f;
		if (d >  45.0f) s_fBodyYawDeg += d - 45.0f;
		if (d < -45.0f) s_fBodyYawDeg += d + 45.0f;
		while (s_fBodyYawDeg >  180.0f) s_fBodyYawDeg -= 360.0f;
		while (s_fBodyYawDeg < -180.0f) s_fBodyYawDeg += 360.0f;

		// The neck: 8 cm behind and 10 cm below the eyes, in the HEAD's frame.
		const float q[4] = { s.fHeadQuatX, s.fHeadQuatY, s.fHeadQuatZ, s.fHeadQuatW };
		const float qn = Len3(q) * Len3(q) + q[3] * q[3];
		const float off[3] = { 0.0f, -0.10f, 0.08f };
		float r[3] = { off[0], off[1], off[2] };
		if (qn > 0.5f) QuatRotate(q, off, r);
		s_vNeck[0] = s.fHeadPosX + r[0];
		s_vNeck[1] = s.fHeadPosY + r[1];
		s_vNeck[2] = s.fHeadPosZ + r[2];

		static float s_fSaidYaw = -999.0f;
		if (fabsf(s_fBodyYawDeg - s_fSaidYaw) > 10.0f && (s_bHolsters || s_bManual))
		{
			s_fSaidYaw = s_fBodyYawDeg;
			float hip[3], pouch[3];
			SlotPoint(SLOT_HIP, hip);
			SlotPoint(SLOT_POUCH, pouch);
			VRLog::Msg("VRHolster: body faces %.0f deg (head %.0f), neck (%+.2f %+.2f %+.2f);"
				" %s %s (%+.2f %+.2f %+.2f), ammo pouch (%+.2f %+.2f %+.2f)",
				s_fBodyYawDeg, s.fHeadYawDeg, s_vNeck[0], s_vNeck[1], s_vNeck[2],
				VRShared::SwapHands() ? "LEFT (Leftorium)" : "right", s_bRig ? "shoulder rig holster" : "hip",
				hip[0], hip[1], hip[2], pouch[0], pouch[1], pouch[2]);
		}
	}

	// A rig slot's box: the hand measured from the neck in the body's frame,
	// out to the slot's own side, down, and ahead.
	bool InRigBox(int nSlot, const float* p)
	{
		const SlotDef& d = Slot(nSlot);
		const float b = s_fBodyYawDeg * kD2R;
		const float fx = -(float)sin(b), fz = -(float)cos(b);
		const float rx =  (float)cos(b), rz = -(float)sin(b);
		const float rel[3] = { p[0] - s_vNeck[0], p[1] - s_vNeck[1], p[2] - s_vNeck[2] };
		const float fSide = (d.x * GunSide() >= 0.0f) ? 1.0f : -1.0f;
		const float out   = (rel[0] * rx + rel[2] * rz) * fSide;
		const float down  = -rel[1];
		const float ahead = rel[0] * fx + rel[2] * fz;
		return out >= kRigOut[0] && out <= kRigOut[1] && down >= kRigDown[0] && down <= kRigDown[1]
			&& ahead >= kRigAhead[0] && ahead <= kRigAhead[1];
	}

	// Which of this hand's slots it is inside, nearest first; -1 none.
	int SlotAt(int nHand, const float* p, float* pDist)
	{
		int nBest = -1; float fBest = 1e9f;
		for (int sl = 0; sl < SLOT_COUNT; ++sl)
		{
			if (Slot(sl).nHand != nHand) continue;
			if (sl == SLOT_POUCH && !s_bManual) continue;
			if (sl != SLOT_POUCH && !s_bHolsters) continue;
			// THE HOUSE STANDARD: two holsters and the pouch, nothing else on the body.
			// The gadgets (chest) and the coin and lipsticks (belt) live in the wheel.
			if (sl == SLOT_CHEST || sl == SLOT_BELT) continue;
			float c[3]; SlotPoint(sl, c);
			const float d = Dist3(p, c);
			const bool bIn = RigSlot(sl) ? InRigBox(sl, p) : (d < Slot(sl).r);
			if (bIn && d < fBest) { fBest = d; nBest = sl; }
		}
		if (pDist) *pDist = fBest;
		return nBest;
	}

	// --- holsters ----------------------------------------------------------
	void HolsterGrab(CWeaponModel* pWM, CPlayerStats* pStats, int nSlot, float fDist)
	{
		const int nCur  = pWM->GetWeaponId();
		const int nPick = PickForSlot(pWM, pStats, nSlot);
		const int nMelee = (int)pWM->MeleeWeapon();
		const bool bFists = (nCur == nMelee) || CategoryOf(nCur) == CAT_NONE;
		const SlotDef& d = Slot(nSlot);

		if (nPick >= 0 && nPick == nCur)
		{
			// The slot of the weapon in the hand: it goes back.
			if (nMelee >= 0 && nMelee != nCur && g_pWeaponMgr->IsValidWeapon(nMelee))
			{
				pWM->SetHolster((uint8)nCur);
				pWM->ChangeWeapon((uint8)g_pWeaponMgr->GetCommandId(nMelee), LTFALSE, LTTRUE);
				VRLog::Msg("VRHolster: grip at the %s (%.2f m) - put the %s (weapon %d) away; weapon now %d (%s)",
					d.pName, fDist, WeaponName(nCur), nCur, pWM->GetWeaponId(), WeaponName(pWM->GetWeaponId()));
				Buzz(1, 0.35f, 25.0f);
			}
			return;
		}
		if (nPick >= 0)
		{
			pWM->ChangeWeapon((uint8)g_pWeaponMgr->GetCommandId(nPick), LTFALSE, LTTRUE);
			s_nWantWeapon = nPick; s_tWantAt = s_tNow; s_nWantFrom = nCur; s_nWantSlot = nSlot;
			VRLog::Msg("VRHolster: grip at the %s (%.2f m) - drew the %s (weapon %d%s); was %s (%d); weapon now %d",
				d.pName, fDist, WeaponName(nPick), nPick,
				s_nAssigned[nSlot] == nPick ? ", put there by hand" : "",
				WeaponName(nCur), nCur, pWM->GetWeaponId());
			Buzz(1, 0.5f, 30.0f);
			return;
		}
		// Nothing of its kind: the weapon in the hand is stowed here, if it is of the
		// holster's kind (a one-handed gun at the hip, a long gun at the shoulder).
		if (!bFists && nCur >= 0 && nMelee >= 0 && g_pWeaponMgr->IsValidWeapon(nMelee) && CategoryOf(nCur) == d.nCat)
		{
			for (int s = 0; s < SLOT_COUNT; ++s) if (s_nAssigned[s] == nCur) s_nAssigned[s] = -1;
			s_nAssigned[nSlot] = nCur;
			pWM->SetHolster((uint8)nCur);
			pWM->ChangeWeapon((uint8)g_pWeaponMgr->GetCommandId(nMelee), LTFALSE, LTTRUE);
			VRLog::Msg("VRHolster: grip at the empty %s (%.2f m) - stowed the %s (weapon %d) there; weapon now %d",
				d.pName, fDist, WeaponName(nCur), nCur, pWM->GetWeaponId());
			Buzz(1, 0.35f, 25.0f);
			return;
		}
		VRLog::Msg("VRHolster: grip at the %s (%.2f m) - it holds no %s the player has, and the hand is empty",
			d.pName, fDist, kCatName[d.nCat]);
		Buzz(1, 0.12f, 10.0f);		// the refused buzz: an empty holster
	}

	// --- manual reload -----------------------------------------------------
	// The gun, as a segment in TRACKING space: from the gun hand along its
	// pointing direction, 22 cm, a pistol's grip to a rifle's magazine well.
	float DistToGun(const VRSharedState& s, const float* p)
	{
		const VRHandState& g = s.Hands[1];
		float f[3]; HandForward(g, f);
		float dPalm[3]; VRShared::GunPalmShift(dPalm);
		const LTVector a(g.fPosX + dPalm[0], g.fPosY + dPalm[1], g.fPosZ + dPalm[2]);
		const LTVector b = a + LTVector(f[0], f[1], f[2]) * 0.22f;
		return SegDist(a, b, LTVector(p[0], p[1], p[2]));
	}

	// below
	void HandAxes(const VRHandState& h, float* r, float* u, float* f);
	void NoteReload(int nW, bool bClean);
	bool DropMag(const VRSharedState& s, int nHand, bool bLong, bool bRounds, const float* pAt, const float* pVel, int nWeapon);

	void UpdateReload(const VRSharedState& s, CWeaponModel* pWM, CPlayerStats* pStats, bool bGripDownOff,
					  bool bGripUpOff, int nOffSlot, float fOffSlotDist)
	{
		const bool bApplies = ManualReloadFor(pWM);
		const int  nWeapon = pWM->GetWeaponId();
		// The clip each weapon holds, remembered for when it comes back out.
		if (bApplies && nWeapon >= 0 && nWeapon < 256)
		{
			s_nClipMem[nWeapon] = pWM->GetAmmoInClip();
			s_nClipMemAmmo[nWeapon] = pWM->GetAmmoId();
		}
		const int  nRounds = (pStats && pWM->GetAmmoId() != WMGR_INVALID_ID)
			? pStats->GetAmmoCount((uint8)pWM->GetAmmoId()) : 0;
		const bool bClipOut = bApplies && pWM->GetAmmoInClip() <= 0 && nRounds > 0;
		const float op[3] = { s.Hands[0].fPosX, s.Hands[0].fPosY, s.Hands[0].fPosZ };

		if (!bClipOut && s_bClipInHand)
		{
			s_bClipInHand = false;
			VRLog::Msg("VRReload: the clip in the off hand is not needed any more (weapon %d, clip %d)",
				nWeapon, pWM->GetAmmoInClip());
		}
		if (bClipOut && !s_bClipInHand && bGripDownOff && nOffSlot == SLOT_POUCH)
		{
			s_bClipInHand = true;
			s_h[0].bTaken = true;
			AMMO* pA = g_pWeaponMgr->GetAmmo(pWM->GetAmmoId());
			VRLog::Msg("VRReload: off hand took a clip from the ammo pouch (%.2f m) - %s, %d rounds left;"
				" off hand %.2f m from the gun", fOffSlotDist, pA ? pA->szName : "?", nRounds, DistToGun(s, op));
			Buzz(0, 0.7f, 60.0f);
		}
		if (s_bClipInHand)
		{
			if (bGripUpOff)
			{
				s_bClipInHand = false;
				VRLog::Msg("VRReload: the off hand let go of the clip %.2f m from the gun - it fell; take another",
					DistToGun(s, op));
				NoteReload(nWeapon, false);
				{
					const VRHandState& o = s.Hands[0];
					float cr[3], cu[3], cf[3];
					HandAxes(o, cr, cu, cf);
					float dPalm[3]; VRShared::PalmShift(0, dPalm);
					float p[3];
					for (int a = 0; a < 3; ++a) p[a] = (&o.fPosX)[a] + dPalm[a] + cf[a] * 0.01f + cu[a] * 0.02f;
					DropMag(s, 0, CategoryOf(nWeapon) == CAT_LONG, true, p, s_h[0].v, nWeapon);
				}
				return;
			}
			const float fD = DistToGun(s, op);
			if (fD < GetConsoleFloat("VRClipReach", 0.18f))
			{
				s_bClipInHand = false;
				pWM->ReloadClip(LTFALSE, -1, LTTRUE);
				WEAPON* pW = pWM->GetWeapon();
				if (pW && pW->szReloadSounds[0][0])
					g_pClientSoundMgr->PlaySoundLocal(pW->szReloadSounds[0], SOUNDPRIORITY_PLAYER_HIGH);
				VRLog::Msg("VRReload: clip IN - %s now %d in the clip (%d rounds in all); the off hand reached"
					" %.2f m from the gun", pW ? pW->szName : "?", pWM->GetAmmoInClip(), nRounds, fD);
				NoteReload(nWeapon, true);
				Buzz(1, 0.7f, 50.0f);
				Buzz(0, 0.7f, 50.0f);
				// Fired empty, the slide stayed back: it has to be pulled before
				// the gun fires. A clip changed with rounds still in the gun
				// leaves one in the chamber, so that one fires at once.
				if (s_bRack && s_bRanDry)
				{
					s_bNeedRack = true;
					s_nRackWeapon = nWeapon;
					s_bRacking = false;
					VRLog::Msg("VRRack: the %s went dry, so its %s is back - the off hand grips the gun and pulls it",
						pW ? pW->szName : "?", CategoryOf(nWeapon) == CAT_LONG ? "action" : "slide");
				}
				s_bRanDry = false;
			}
		}
	}

	void HandAxes(const VRHandState& h, float* r, float* u, float* f);	// below

	// --- rack the slide ----------------------------------------------------
	// The off hand's grip closing on the gun (VRRackReach, 18 cm) takes hold;
	// pulled back along the gun by VRRackPull (4.5 cm) it racks. Measured from
	// the gun hand, so a gun hand moving with it does not count.
	// THE SLIDE AND THE MAGAZINE AS DRAWN: back with the off hand while it
	// pulls, back and held there once the gun has fired its clip empty, home
	// otherwise; the gun's own magazine gone while the clip is out.
	// LOCKED BACK after the last round: the slide held part way, where the slide
	// stop catches it, not the full stroke a hand gives it (the full stroke
	// read as too far back in the headset, test52). VRSlideLock, of the stroke.
	float LockBack()
	{
		const float f = GetConsoleFloat("VRSlideLock", 0.45f);
		return (f < 0.0f) ? 0.0f : (f > 1.0f) ? 1.0f : f;
	}

	void UpdateSlideState(const VRSharedState& s, CWeaponModel* pWM)
	{
		s_fSlideBack = 0.0f;
		s_bMagOut = false;
		if (!pWM || !ManualReloadFor(pWM)) return;
		s_bMagOut = pWM->GetAmmoInClip() <= 0;
		if (!s_bRack) return;
		if (s_bRacking && s.Hands[0].nActive && s.Hands[1].nActive)
		{
			const VRHandState& g = s.Hands[1];
			const VRHandState& o = s.Hands[0];
			float f[3]; HandForward(g, f);
			const float fAlong = (o.fPosX - g.fPosX) * f[0] + (o.fPosY - g.fPosY) * f[1] + (o.fPosZ - g.fPosZ) * f[2];
			const float fPull = GetConsoleFloat("VRRackPull", 0.045f);
			float t = (s_fRackFrom - fAlong) / (fPull > 0.005f ? fPull : 0.045f);
			s_fSlideBack = (t < 0.0f) ? 0.0f : (t > 1.0f) ? 1.0f : t;
			if (s_bNeedRack && s_fSlideBack < LockBack()) s_fSlideBack = LockBack();
		}
		else if (s_bNeedRack || (s_bRanDry && pWM->GetAmmoInClip() <= 0))
			s_fSlideBack = LockBack();
	}

	void UpdateRack(const VRSharedState& s, CWeaponModel* pWM, bool bGripDownOff, bool bGripUpOff)
	{
		if (!s_bNeedRack) return;
		if (!s_bRack || !ManualReloadFor(pWM) || pWM->GetWeaponId() != s_nRackWeapon || pWM->GetAmmoInClip() <= 0)
		{
			s_bNeedRack = false;
			s_bRacking = false;
			return;
		}
		const VRHandState& g = s.Hands[1];
		const VRHandState& o = s.Hands[0];
		if (!g.nActive || !o.nActive) return;
		float f[3]; HandForward(g, f);
		const float r[3] = { o.fPosX - g.fPosX, o.fPosY - g.fPosY, o.fPosZ - g.fPosZ };
		const float fAlong = r[0] * f[0] + r[1] * f[1] + r[2] * f[2];
		const float op[3] = { o.fPosX, o.fPosY, o.fPosZ };
		if (!s_bRacking)
		{
			if (bGripDownOff && !s_bClipInHand && DistToGun(s, op) < GetConsoleFloat("VRRackReach", 0.18f))
			{
				s_bRacking = true;
				s_fRackFrom = fAlong;
				s_h[0].bTaken = true;
				Buzz(0, 0.5f, 30.0f);
				VRLog::Msg("VRRack: the off hand took hold of the gun %.2f m along it", fAlong);
			}
			return;
		}
		if (bGripUpOff)
		{
			s_bRacking = false;
			VRLog::Msg("VRRack: let go %.3f m back - not far enough, take hold and pull again", s_fRackFrom - fAlong);
			return;
		}
		const float fPull = s_fRackFrom - fAlong;
		if (fPull >= GetConsoleFloat("VRRackPull", 0.045f))
		{
			s_bNeedRack = false;
			s_bRacking = false;
			WEAPON* pW = pWM->GetWeapon();
			// The weapon's last reload sound: the slide or the bolt going home.
			if (pW)
				for (int i = WMGR_MAX_RELOAD_SNDS - 1; i >= 0; --i)
					if (pW->szReloadSounds[i][0])
					{
						g_pClientSoundMgr->PlaySoundLocal(pW->szReloadSounds[i], SOUNDPRIORITY_PLAYER_HIGH);
						break;
					}
			Buzz(0, 0.9f, 60.0f);
			Buzz(1, 0.9f, 60.0f);
			VRLog::Msg("VRRack: RACKED - pulled %.3f m; the %s fires", fPull, pW ? pW->szName : "?");
		}
	}

	// --- the clip in the hand ----------------------------------------------
	// From the moment the off hand takes a clip from the pouch until it goes in
	// or is dropped, the gun's own magazine in the off hand's palm (the crossbow's
	// bolt, the revolver's rounds, the spear): VRMagModels. A gun whose model has
	// no magazine of its own gets a dark box with the brass of its top round
	// showing, a rifle's bigger. VRClipShow 0 hides it.
	void UpdateClipInHand(const VRSharedState& s, CWeaponModel* pWM)
	{
		VRMagModels::SetHeld(false, LTVector(0.0f, 0.0f, 0.0f), LTNULL);
		LTVector vEye, vR, vU, vF;
		if (!CameraFrame(vEye, vR, vU, vF)) return;
		// The gun hand's frame, which the gun's own magazine is read against.
		if (s.Hands[1].nActive)
		{
			float gr[3], gu[3], gf[3];
			HandAxes(s.Hands[1], gr, gu, gf);
			const LTVector ax[3] = { TrackDirToWorld(gr, vR, vU, vF), TrackDirToWorld(gu, vR, vU, vF),
									 TrackDirToWorld(gf, vR, vU, vF) };
			VRMagModels::SetGunHand(ax);
		}
		if (!s_bClipInHand || !pWM || GetConsoleFloat("VRClipShow", 1.0f) <= 0.0f) return;
		const VRHandState& o = s.Hands[0];
		if (!o.nActive) return;
		float cr[3], cu[3], cf[3];
		HandAxes(o, cr, cu, cf);
		float dPalm[3]; VRShared::PalmShift(0, dPalm);
		const bool bLong = CategoryOf(pWM->GetWeaponId()) == CAT_LONG;
		const float hw = bLong ? 0.016f : 0.012f;	// half: across the palm
		const float hl = bLong ? 0.090f : 0.058f;	// half: its length, up through the fist
		const float hd = bLong ? 0.032f : 0.016f;	// half: front to back
		float c[3];
		for (int a = 0; a < 3; ++a) c[a] = (&o.fPosX)[a] + dPalm[a] + cf[a] * 0.01f + cu[a] * 0.02f;
		// THE GUN'S OWN MAGAZINE, where the gun has one (VRMagModels): the drawn
		// gun's magazine parts move into this hand. The box is for the rest.
		{
			const LTVector ax[3] = { TrackDirToWorld(cr, vR, vU, vF), TrackDirToWorld(cu, vR, vU, vF),
									 TrackDirToWorld(cf, vR, vU, vF) };
			VRMagModels::SetHeld(true, TrackToWorld(s, c, vEye, vR, vU, vF), ax);
			if (VRMagModels::HaveShape(pWM->GetWeaponId())) return;
		}
		LTVector vW[8];
		for (int i = 0; i < 8; ++i)
		{
			const float sx = (i & 1) ? 1.0f : -1.0f, sy = (i & 2) ? 1.0f : -1.0f, sz = (i & 4) ? 1.0f : -1.0f;
			float p[3];
			for (int a = 0; a < 3; ++a) p[a] = c[a] + cr[a] * sx * hw + cu[a] * sy * hl + cf[a] * sz * hd;
			vW[i] = TrackToWorld(s, p, vEye, vR, vU, vF);
		}
		static const float kBody[3] = { 0.20f, 0.20f, 0.23f }, kBrass[3] = { 0.72f, 0.56f, 0.24f };
		VRPrims_SetSolidBox(vW, kBody, kBrass);
	}

	// --- gun weight and the game's kick (VRGunWeight) -----------------------
	// A real gun trails a fast swing a little and comes up when it fires. The
	// drawn gun and the shot both read the snapshot's gun hand, so turning that
	// aim is all it takes: the shot still goes where the gun is drawn. Slow
	// aiming is left alone (under 40 degrees a second the trail fades out), so a
	// careful aim lands where the hand points. Two hands on a long gun carry a
	// third of the weight and half the kick. The kick is the game's own number
	// for the weapon and its ammo (FireRecoilPitch x FireRecoilMult, degrees),
	// the pitch the flat game puts into the view. 0 off: the default, since it
	// changes how aiming feels; 1 light, 2 heavy.
	float WeightOf(int nId)
	{
		WEAPON* pW = (g_pWeaponMgr && nId >= 0) ? g_pWeaponMgr->GetWeapon(nId) : LTNULL;
		if (!pW) return 0.0f;
		if (strstr(pW->szName, "auncher")) return 1.0f;		// the rocket and grenade launchers
		switch (CategoryOf(nId))
		{
		case CAT_SIDEARM: return 0.35f;
		case CAT_LONG:    return 0.75f;
		default:          return 0.0f;	// gadgets, the thrown things and the fists weigh nothing
		}
	}

	float WrapDeg(float d)
	{
		while (d > 180.0f) d -= 360.0f;
		while (d < -180.0f) d += 360.0f;
		return d;
	}

	void UpdateWeight(const VRSharedState& s, int nCurW, bool bOn)
	{
		float dt = (float)(s_tNow - s_tWLast);
		s_tWLast = s_tNow;
		if (dt < 0.0f || dt > 0.1f) dt = 0.0f;
		const float fTarY = s.Hands[1].fYawDeg, fTarP = s.Hands[1].fPitchDeg;
		const float fW = WeightOf(nCurW);
		if (!bOn || s_nWeight <= 0 || !s.Hands[1].nActive || fW <= 0.0f)
		{
			s_bWInit = false;
			s_fKick = 0.0f;
			s_fWGate = 0.0f;
			return;
		}
		if (!s_bWInit || nCurW != s_nWWeapon || dt <= 0.0f)
		{
			s_bWInit = true;
			s_nWWeapon = nCurW;
			s_fWYaw = s_fWPrevYaw = fTarY;
			s_fWPitch = s_fWPrevPitch = fTarP;
			if (dt <= 0.0f) return;
		}
		// how fast the hand is turning, degrees a second
		const float dY = WrapDeg(fTarY - s_fWPrevYaw), dP = fTarP - s_fWPrevPitch;
		s_fWPrevYaw = fTarY;
		s_fWPrevPitch = fTarP;
		const float fRate = (float)sqrt(dY * dY + dP * dP) / dt;
		float g = (fRate - 40.0f) / 160.0f;
		g = (g < 0.0f) ? 0.0f : (g > 1.0f) ? 1.0f : g;
		s_fWGate += (g - s_fWGate) * (1.0f - (float)exp(-dt / 0.10f));
		float fTau = ((s_nWeight >= 2) ? 0.12f : 0.06f) * fW * s_fWGate;
		if (s_bTwoHandOn) fTau /= 3.0f;
		const float a = (fTau > 0.002f) ? 1.0f - (float)exp(-dt / fTau) : 1.0f;
		s_fWYaw = WrapDeg(s_fWYaw + WrapDeg(fTarY - s_fWYaw) * a);
		s_fWPitch += (fTarP - s_fWPitch) * a;
		// the kick comes back down in about a tenth of a second
		s_fKick *= (float)exp(-dt / 0.10f);
		if (s_fKick < 0.01f) s_fKick = 0.0f;
		const float fKick = s_bTwoHandOn ? s_fKick * 0.5f : s_fKick;
		float fP = s_fWPitch + fKick;
		if (fP > 89.0f) fP = 89.0f;
		VRShared::OverrideGunAim(s_fWYaw, fP);
		const float fTrail = (float)sqrt(WrapDeg(fTarY - s_fWYaw) * WrapDeg(fTarY - s_fWYaw)
										 + (fTarP - s_fWPitch) * (fTarP - s_fWPitch));
		if ((fTrail > 3.0f || fKick > 3.0f) && s_tNow - s_tWSaid > 2.0)
		{
			s_tWSaid = s_tNow;
			VRLog::Msg("VRGunWeight: %s %s trails the hand by %.1f deg turning at %.0f deg/s, kick %.1f deg%s",
				s_nWeight >= 2 ? "heavy" : "light", WeaponName(nCurW), fTrail, fRate, fKick,
				s_bTwoHandOn ? " (two hands)" : "");
		}
	}

	// --- pass the gun (VRPassGun) -------------------------------------------
	// The off hand takes the gun from the gun hand, the way a person does: its
	// grip closes ON the gun hand (within VRPassReach, 12 cm, and not out along
	// the barrel, where a long gun's front is) and pulls away 25 cm with the
	// grip still closed, quickly (inside a second, the hand moving). A grip
	// that stays on the gun is the pistol's support hand, as it always was.
	// The gun then lives in the other hand: the Leftorium, flipped for now, so
	// everything that follows the gun hand follows it (the holsters on the gun
	// hand's side, the ammo pouch on the other). The same move passes it back.
	// Dying, or a new level, puts it back in the hand the Leftorium names.
	void UpdatePass(const VRSharedState& s, int nCurW, bool bOn, bool bDownOff, int nOffSlot)
	{
		const VRHandState& g = s.Hands[1];
		const VRHandState& o = s.Hands[0];
		if (!s_bPassGun || !bOn || !g.nActive || !o.nActive || CategoryOf(nCurW) == CAT_NONE)
		{
			s_bPassArmed = false;
			return;
		}
		const bool bOffGrip = (o.nButtons & VRBTN_GRIP) != 0 || o.fGrip > 0.5f;
		float dPalm[3]; VRShared::GunPalmShift(dPalm);
		const float r[3] = { o.fPosX - (g.fPosX + dPalm[0]), o.fPosY - (g.fPosY + dPalm[1]),
							 o.fPosZ - (g.fPosZ + dPalm[2]) };
		const float fDist = Len3(r);
		if (!s_bPassArmed)
		{
			if (bDownOff && nOffSlot < 0 && !s_h[0].bTaken && !s_bTwoHandOn && !s_bClipInHand && !s_bRacking
				&& s_tNow - s_tPassAt > 0.5)
			{
				float f[3]; HandForward(g, f);
				const float fAlong = r[0] * f[0] + r[1] * f[1] + r[2] * f[2];
				if (fDist < GetConsoleFloat("VRPassReach", 0.12f) && fAlong < 0.07f)
				{
					s_bPassArmed = true;
					s_tPassArm = s_tNow;
				}
			}
			return;
		}
		if (!bOffGrip || s_h[0].bTaken || s_bTwoHandOn || s_tNow - s_tPassArm > 1.0)
		{
			s_bPassArmed = false;
			return;
		}
		if (fDist > GetConsoleFloat("VRPassPull", 0.25f) && s_h[0].fSpeed > 0.6f)
		{
			s_bPassArmed = false;
			s_bPassed = !s_bPassed;
			s_tPassAt = s_tNow;
			s_h[0].bTaken = true;
			Buzz(0, 0.6f, 40.0f);
			Buzz(1, 0.3f, 20.0f);
			const bool bLeft = (GetConsoleFloat("VRLeftorium", 0.0f) > 0.0f) != s_bPassed;
			VRLog::Msg("VRPassGun: the %s is now in the %s hand (%s; pulled %.2f m at %.1f m/s, %.2f s after the grip)",
				WeaponName(nCurW), bLeft ? "LEFT" : "right", s_bPassed ? "passed" : "back where the Leftorium has it",
				fDist, s_h[0].fSpeed, s_tNow - s_tPassArm);
		}
	}

	// --- reload hints (VRReloadHints) ---------------------------------------
	// A soft pulsing ring at the next step of a manual reload: the ammo pouch
	// while the clip is out, the gun's magazine well while a clip is in the off
	// hand, the slide while it is owed a pull. "Until learned": a weapon stops
	// showing them after five clean reloads in a row (no clip dropped), kept in
	// VRReloadLearnedA/B as one bit per weapon. The button reload shows none.
	bool Learned(int nW)
	{
		if (nW < 0 || nW >= 36) return false;
		const int nBits = (int)GetConsoleFloat(nW < 18 ? "VRReloadLearnedA" : "VRReloadLearnedB", 0.0f);
		return ((nBits >> (nW % 18)) & 1) != 0;
	}

	void NoteReload(int nW, bool bClean)
	{
		if (!s_bInARowInit) { for (int i = 0; i < 256; ++i) s_nInARow[i] = 0; s_bInARowInit = true; }
		if (nW < 0 || nW >= 256) return;
		if (!bClean) { s_nInARow[nW] = 0; return; }
		if (++s_nInARow[nW] < 5 || nW >= 36 || Learned(nW)) return;
		char* pKey = (char*)(nW < 18 ? "VRReloadLearnedA" : "VRReloadLearnedB");
		const int nBits = (int)GetConsoleFloat(pKey, 0.0f) | (1 << (nW % 18));
		WriteConsoleInt(pKey, nBits);
		VRLog::Msg("VRReloadHints: the %s is learned (five clean reloads in a row) - no more hints for it", WeaponName(nW));
	}

	void HintRing(const LTVector& vC, const LTVector& vR, const LTVector& vU, float fMetres, const float* pRGB)
	{
		const float fA = 0.55f + 0.30f * (float)sin(s_tNow * 6.0);
		const float r = fMetres * kWorldPerMetre;
		VRPrims_SetSector(vC, vR, vU, r * 0.80f, r, 0.0f, 360.0f, pRGB, fA);
	}

	void UpdateHints(const VRSharedState& s, CWeaponModel* pWM, CPlayerStats* pStats, bool bOn)
	{
		if (!bOn || s_nHints <= 0 || !ManualReloadFor(pWM) || !s.Hands[1].nActive) return;
		const int nW = pWM->GetWeaponId();
		if (s_nHints == 1 && Learned(nW)) return;
		LTVector vEye, vR, vU, vF;
		if (!CameraFrame(vEye, vR, vU, vF)) return;
		static const float kBrass[3] = { 229.0f / 255.0f, 192.0f / 255.0f, 81.0f / 255.0f };
		static const float kPale[3] = { 0.92f, 0.90f, 0.82f };
		const VRHandState& g = s.Hands[1];
		float f[3]; HandForward(g, f);
		float dPalm[3]; VRShared::GunPalmShift(dPalm);
		const float gp[3] = { g.fPosX + dPalm[0], g.fPosY + dPalm[1], g.fPosZ + dPalm[2] };
		const int nRounds = (pStats && pWM->GetAmmoId() != WMGR_INVALID_ID)
			? pStats->GetAmmoCount((uint8)pWM->GetAmmoId()) : 0;
		float p[3];
		if (s_bRack && s_bNeedRack && !s_bRacking && nW == s_nRackWeapon)
		{
			// the slide: along the top of the gun
			for (int a = 0; a < 3; ++a) p[a] = gp[a] + f[a] * 0.10f;
			p[1] += 0.03f;
			HintRing(TrackToWorld(s, p, vEye, vR, vU, vF), vR, vU, 0.035f, kPale);
		}
		else if (pWM->GetAmmoInClip() <= 0 && nRounds > 0)
		{
			if (s_bClipInHand)
			{
				// the magazine well, under the gun just ahead of the hand
				const bool bLong = CategoryOf(nW) == CAT_LONG;
				for (int a = 0; a < 3; ++a) p[a] = gp[a] + f[a] * (bLong ? 0.12f : 0.03f);
				p[1] -= 0.04f;
				HintRing(TrackToWorld(s, p, vEye, vR, vU, vF), vR, vU, 0.045f, kBrass);
			}
			else
			{
				SlotPoint(SLOT_POUCH, p);
				HintRing(TrackToWorld(s, p, vEye, vR, vU, vF), vR, vU, 0.07f, kBrass);
			}
		}
	}

	// --- dropped magazines (VRMagazines) -----------------------------------
	// The gun's own magazine (VRMagModels), or for a gun without one the same
	// dark box as the clip in the hand: out of the gun when the reload button ejects
	// it or a clip is fired empty, out of the off hand when it lets go of one
	// (so a clip can be thrown). It falls under gravity, comes to rest lying on
	// its side on whatever it lands on, and goes after 30 s; the newest 8 stay.
	// A picture only: nothing in the game knows it is there.
	bool DropMag(const VRSharedState& s, int nHand, bool bLong, bool bRounds, const float* pAt, const float* pVel, int nWeapon)
	{
		if (GetConsoleFloat("VRMagazines", 1.0f) <= 0.0f) return false;
		LTVector vEye, vR, vU, vF;
		if (!CameraFrame(vEye, vR, vU, vF)) return false;
		Mag& m = s_Mag[s_nMagNext];
		s_nMagNext = (s_nMagNext + 1) % kMags;
		m.p = TrackToWorld(s, pAt, vEye, vR, vU, vF);
		m.v = TrackDirToWorld(pVel, vR, vU, vF) * kWorldPerMetre;
		float cr[3], cu[3], cf[3];
		HandAxes(s.Hands[nHand], cr, cu, cf);
		m.ax[0] = TrackDirToWorld(cr, vR, vU, vF);
		m.ax[1] = TrackDirToWorld(cu, vR, vU, vF);
		m.ax[2] = TrackDirToWorld(cf, vR, vU, vF);
		m.h[0] = (bLong ? 0.016f : 0.012f) * kWorldPerMetre;
		m.h[1] = (bLong ? 0.090f : 0.058f) * kWorldPerMetre;
		m.h[2] = (bLong ? 0.032f : 0.016f) * kWorldPerMetre;
		m.bRest = false;
		m.bLive = true;
		m.bRounds = bRounds;
		m.tBorn = s_tNow;
		m.nWeapon = nWeapon;
		// The gun's own magazine lies as thick as it is.
		const float fThin = VRMagModels::Thin(nWeapon);
		if (fThin > 0.0f) m.h[0] = fThin;
		return true;
	}

	// Out of the gun: from the bottom of the grip (a pistol) or the well ahead
	// of the hand (a long gun), with the gun hand's motion and a push down.
	void DropFromGun(CWeaponModel* pWM, bool bRounds)
	{
		const VRSharedState& s = VRShared::State();
		const VRHandState& g = s.Hands[1];
		if (!g.nActive || !pWM) return;
		const bool bLong = CategoryOf(pWM->GetWeaponId()) == CAT_LONG;
		float cr[3], cu[3], cf[3];
		HandAxes(g, cr, cu, cf);
		float dPalm[3]; VRShared::GunPalmShift(dPalm);
		float p[3], v[3];
		for (int a = 0; a < 3; ++a)
		{
			p[a] = (&g.fPosX)[a] + dPalm[a] + cf[a] * (bLong ? 0.12f : 0.0f) - cu[a] * 0.07f;
			v[a] = s_h[1].v[a] - cu[a] * 0.8f;
		}
		// The gun's own magazine falls from where it was drawn.
		LTVector vMid;
		if (DropMag(s, 1, bLong, bRounds, p, v, pWM->GetWeaponId()) && VRMagModels::GunMid(pWM->GetWeaponId(), vMid))
			s_Mag[(s_nMagNext + kMags - 1) % kMags].p = vMid;
	}

	void UpdateMags()
	{
		float dt = (float)(s_tNow - s_tMagLast);
		s_tMagLast = s_tNow;
		if (dt < 0.0f || dt > 0.1f) dt = 0.0f;
		static const float kBody[3] = { 0.20f, 0.20f, 0.23f }, kBrass[3] = { 0.72f, 0.56f, 0.24f };
		for (int i = 0; i < kMags; ++i)
		{
			Mag& m = s_Mag[i];
			if (!m.bLive) continue;
			const float fAge = (float)(s_tNow - m.tBorn);
			if (fAge > 30.0f || fAge < 0.0f || (!m.bRest && fAge > 6.0f)) { m.bLive = false; VRMagModels::Hide(i); continue; }
			if (!m.bRest && dt > 0.0f)
			{
				m.v.y -= 9.8f * kWorldPerMetre * dt;
				const LTVector vTo = m.p + m.v * dt;
				ClientIntersectQuery q;
				ClientIntersectInfo ii;
				q.m_Flags = IGNORE_NONSOLID | INTERSECT_HPOLY;
				q.m_From = m.p;
				q.m_To = vTo;
				if (g_pLTClient->IntersectSegment(&q, &ii))
				{
					// at rest on its side: the thin axis along the surface's normal,
					// its length laid along the surface the way it was heading
					LTVector n = ii.m_Plane.m_Normal;
					LTVector u = m.ax[1] - n * m.ax[1].Dot(n);
					if (u.Mag() < 0.1f) u = m.ax[2] - n * m.ax[2].Dot(n);
					if (u.Mag() < 0.001f) u = LTVector(1.0f, 0.0f, 0.0f);
					u.Norm();
					m.ax[0] = n;
					m.ax[1] = u;
					m.ax[2] = n.Cross(u);
					m.ax[2].Norm();
					m.p = ii.m_Point + n * m.h[0];
					m.v.Init(0.0f, 0.0f, 0.0f);
					m.bRest = true;
				}
				else
					m.p = vTo;
			}
			// shrinks away over its last second
			const float k = (30.0f - fAge < 1.0f) ? (30.0f - fAge) : 1.0f;
			if (VRMagModels::Show(i, m.nWeapon, m.p, m.ax, k)) continue;
			LTVector vW[8];
			for (int c = 0; c < 8; ++c)
			{
				const float sx = (c & 1) ? 1.0f : -1.0f, sy = (c & 2) ? 1.0f : -1.0f, sz = (c & 4) ? 1.0f : -1.0f;
				vW[c] = m.p + m.ax[0] * (sx * m.h[0] * k) + m.ax[1] * (sy * m.h[1] * k) + m.ax[2] * (sz * m.h[2] * k);
			}
			VRPrims_SetSolidBox(vW, kBody, m.bRounds ? kBrass : kBody);
		}
	}

	// --- climbing ladders by hand (VRClimbByHand) --------------------------
	// On a ladder (the body in a ladder volume, or the hand reaching into
	// one), a grip closing holds the ladder: from then the body moves against
	// the hand 1:1 - pull the hand down and you go up, push it up and you go
	// down, hold it still and you hang there. The newest hand to grip leads;
	// letting go with it hands over to the other if that one still holds. The
	// game's own ladder speed is the limit (the move code applies it), and the
	// stick climbs as it always did.
	bool PointInLadder(const LTVector& vWorld)
	{
		HLOCALOBJ objList[6];
		LTVector v = vWorld;
		const uint32 n = g_pLTClient->GetPointContainers(&v, objList, 6);
		for (uint32 i = 0; i < n; ++i)
		{
			uint16 code;
			if (g_pLTClient->GetContainerCode(objList[i], &code) && (ContainerCode)code == CC_LADDER) return true;
		}
		return false;
	}

	bool HandOnLadder(const VRSharedState& s, int h)
	{
		if (s_bOnLadder) return true;
		const float p[3] = { s.Hands[h].fPosX, s.Hands[h].fPosY, s.Hands[h].fPosZ };
		LTVector w;
		return RoomToWorld(p, w) && PointInLadder(w);
	}

	void UpdateClimb(const VRSharedState& s, bool* bDown, bool bOn)
	{
		s_bClimbing = false;
		s_fClimbVy = 0.0f;
		if (!bOn || GetConsoleFloat("VRClimbByHand", 1.0f) <= 0.0f)
		{
			s_bClimbHold[0] = s_bClimbHold[1] = false;
			s_nClimbLead = -1;
			return;
		}
		for (int h = 0; h < 2; ++h)
		{
			const VRHandState& hs = s.Hands[h];
			const bool bGrip = hs.nActive && ((hs.nButtons & VRBTN_GRIP) != 0 || hs.fGrip > 0.5f);
			if (s_bClimbHold[h] && (!bGrip || !HandOnLadder(s, h)))
			{
				s_bClimbHold[h] = false;
				VRLog::Msg("VRClimb: the %s hand let go of the ladder", h ? "gun" : "off");
				if (s_nClimbLead == h) s_nClimbLead = s_bClimbHold[1 - h] ? 1 - h : -1;
			}
			if (bDown[h] && !s_h[h].bTaken && hs.nActive && HandOnLadder(s, h))
			{
				s_bClimbHold[h] = true;
				s_nClimbLead = h;
				s_h[h].bTaken = true;
				bDown[h] = false;		// the grip is the ladder's, not a holster's
				Buzz(h, 0.3f, 20.0f);
				VRLog::Msg("VRClimb: the %s hand took hold of the ladder (body %s the ladder)", h ? "gun" : "off",
					s_bOnLadder ? "on" : "reaching for");
			}
		}
		if (s_nClimbLead >= 0)
		{
			s_bClimbing = true;
			s_fClimbVy = -s_h[s_nClimbLead].v[1] * kWorldPerMetre;
		}
	}

	// --- swimming with the arms (VRSwimByArms) ------------------------------
	// In water, a hand stroking with its grip closed (the off hand; the gun
	// hand too when it is empty, the fists out) pushes the body the other way,
	// harder the faster it moves, from 0.6 m/s. The game's own swimming speed
	// is the limit, and the stick swims as it always did.
	void UpdateSwim(const VRSharedState& s, CWeaponModel* pWM, bool bOn)
	{
		float dt = (float)(s_tNow - s_tSwimLast);
		s_tSwimLast = s_tNow;
		if (dt < 0.0f || dt > 0.1f) dt = 0.0f;
		if (!bOn || !s_bInWater || dt <= 0.0f || GetConsoleFloat("VRSwimByArms", 1.0f) <= 0.0f) return;
		AMMO* pA = pWM ? pWM->GetAmmo() : LTNULL;
		const bool bEmptyHanded = pA && pA->eInstDamageType == DT_MELEE;
		const float fGain = GetConsoleFloat("VRSwimGain", 3.0f);
		static int s_nSaid = 0;
		for (int h = 0; h < 2; ++h)
		{
			if (h == 1 && !bEmptyHanded) continue;
			const VRHandState& hs = s.Hands[h];
			const bool bGrip = hs.nActive && ((hs.nButtons & VRBTN_GRIP) != 0 || hs.fGrip > 0.5f);
			if (!bGrip || s_h[h].fSpeed < 0.6f || s_h[h].nCount < 2) continue;
			float d[3];
			for (int a = 0; a < 3; ++a) d[a] = -s_h[h].v[a] * fGain * dt;
			s_vSwimAdd += RoomDirToWorld(d) * kWorldPerMetre;
			s_bSwimPush = true;
			if ((s_nSaid++ % 60) == 0)
				VRLog::Msg("VRSwim: the %s hand strokes at %.1f m/s", h ? "gun" : "off", s_h[h].fSpeed);
		}
	}

	// --- doors, switches and consoles by hand (VRUseByHand) ----------------
	// A hand that meets something the game lets you use - a door, a switch, a
	// keypad, a console, a body to search: whatever the use button works on -
	// moving into it at 0.3 m/s or more uses it, as the button would; so does a
	// grip closing with the hand on it. The press goes to the server from just
	// in front of the hand, along its motion, and the server casts its own ray
	// as it does for the button, so nothing out of reach is used. One use per
	// thing per 1.5 s, and only the hand's own motion counts (a door swinging
	// open into a still hand does not shut again). Live characters are left
	// to the swing and the button. The off hand always; the gun hand when it is
	// empty (the fists out). The use button stays.
	void UpdateUseByHand(const VRSharedState& s, CGameClientShell* pShell, CWeaponModel* pWM, const bool* bDown, bool bOn)
	{
		if (!bOn || !pShell || GetConsoleFloat("VRUseByHand", 1.0f) <= 0.0f) return;
		if (pShell->GetMoveMgr()->IsZipCordOn()) return;
		LTVector vEye, vR, vU, vF;
		if (!CameraFrame(vEye, vR, vU, vF)) return;
		AMMO* pA = pWM->GetAmmo();
		const bool bEmpty = pA && pA->eInstDamageType == DT_MELEE;
		static HOBJECT s_hLast = LTNULL;
		static double s_tLast = -10.0;
		HOBJECT hFilter[] = { g_pLTClient->GetClientObject(), pShell->GetMoveMgr()->GetObject(), LTNULL };
		for (int h = 0; h < 2; ++h)
		{
			if (h == 1 && !bEmpty) continue;
			HandTrack& t = s_h[h];
			const VRHandState& hs = s.Hands[h];
			if (!t.bWorldValid || !hs.nActive || t.bTaken) continue;
			LTVector vDir;
			const char* pHow;
			if (bDown[h])
			{
				float f[3]; HandForward(hs, f);
				vDir = TrackDirToWorld(f, vR, vU, vF);
				pHow = "a grip";
			}
			else if (t.fSpeed >= 0.3f && t.nCount >= 2)
			{
				vDir = TrackDirToWorld(t.v, vR, vU, vF);
				pHow = "a push";
			}
			else
				continue;
			if (vDir.Mag() < 0.001f) continue;
			vDir.Norm();
			ClientIntersectQuery q;
			ClientIntersectInfo ii;
			q.m_Flags = INTERSECT_OBJECTS | INTERSECT_HPOLY | IGNORE_NONSOLID;
			q.m_From = t.vWorldNow - vDir * (0.10f * kWorldPerMetre);
			q.m_To = t.vWorldNow + vDir * ((bDown[h] ? 0.08f : 0.04f) * kWorldPerMetre);
			q.m_FilterFn = ObjListFilterFn;
			q.m_pUserData = hFilter;
			if (!g_pLTClient->IntersectSegment(&q, &ii) || !ii.m_hObject || IsMainWorld(ii.m_hObject)) continue;
			uint32 dwUser = 0;
			g_pLTClient->GetObjectUserFlags(ii.m_hObject, &dwUser);
			if (!(dwUser & USRFLG_CAN_ACTIVATE)) continue;
			if (g_pGameClientShell->GetSFXMgr()->GetCharacterFX(ii.m_hObject)) continue;	// a live character
			if (ii.m_hObject == s_hLast && s_tNow - s_tLast < 1.5) continue;
			s_hLast = ii.m_hObject;
			s_tLast = s_tNow;
			LTVector vPos = ii.m_Point - vDir * (0.10f * kWorldPerMetre);
			HMESSAGEWRITE hMessage = g_pLTClient->StartMessage(MID_PLAYER_ACTIVATE);
			g_pLTClient->WriteToMessageVector(hMessage, &vPos);
			g_pLTClient->WriteToMessageVector(hMessage, &vDir);
			g_pLTClient->WriteToMessageByte(hMessage, LTFALSE);
			g_pLTClient->EndMessage(hMessage);
			if (bDown[h]) t.bTaken = true;
			Buzz(h, 0.35f, 25.0f);
			LTVector vO; g_pLTClient->GetObjectPos(ii.m_hObject, &vO);
			VRLog::Msg("VRUseByHand: the %s hand used the object at (%.0f %.0f %.0f) with %s (%.1f m/s)",
				h ? "gun" : "off", vO.x, vO.y, vO.z, pHow, t.fSpeed);
			return;
		}
	}

	// The palm of a hand in the WORLD, now.
	bool PalmWorld(const VRSharedState& s, int h, LTVector& vOut)
	{
		const VRHandState& hs = s.Hands[h];
		if (!hs.nActive) return false;
		float d[3]; VRShared::PalmShift(h, d);
		const float p[3] = { hs.fPosX + d[0], hs.fPosY + d[1], hs.fPosZ + d[2] };
		return RoomToWorld(p, vOut);
	}

	// A hand free for grabbing: the off hand with nothing in it, the gun hand
	// when the fists are out.
	bool HandFree(int h, CWeaponModel* pWM)
	{
		if (s_h[h].bTaken) return false;
		if (h == 0) return !s_bClipInHand && !s_bRacking && !s_bTwoHandOn;
		AMMO* pA = pWM ? pWM->GetAmmo() : LTNULL;
		return pA && pA->eInstDamageType == DT_MELEE;
	}

	// --- grab from a distance (VRGrabFar) -----------------------------------
	// Point a free hand at a pickup up to 4 m away, in the clear, and a ring
	// marks it; close the grip and pull the hand back toward you (15 cm, inside
	// a second) and it flies to the palm and is picked up, exactly as walking
	// over it would pick it up. The server checks the reach and the sight.
	void UpdateGrabFar(const VRSharedState& s, CWeaponModel* pWM, bool* bDown, bool bOn)
	{
		CSFXMgr* pSFX = g_pGameClientShell ? g_pGameClientShell->GetSFXMgr() : LTNULL;
		if (!pSFX) return;
		// on its way: to the palm in a quarter second, then the server is asked
		if (s_hFarFlying)
		{
			if (!pSFX->FindSpecialFX(SFX_PICKUPITEM_ID, s_hFarFlying))
			{
				VRLog::Msg("VRGrabFar: picked up (%.2f s after the pull)", s_tNow - s_tFarFly);
				s_hFarFlying = LTNULL;
				return;
			}
			const float t = (float)(s_tNow - s_tFarFly);
			LTVector vPalm;
			if (t < 0.25f && s_nFarHand >= 0 && PalmWorld(s, s_nFarHand, vPalm))
			{
				const float k = t / 0.25f;
				LTVector v = s_vFarFrom + (vPalm - s_vFarFrom) * (k * k);
				g_pLTClient->SetObjectPos(s_hFarFlying, &v);
			}
			else if (!s_bFarSent)
			{
				s_bFarSent = true;
				HMESSAGEWRITE hMsg = g_pLTClient->StartMessage(MID_PLAYER_CLIENTMSG);
				g_pLTClient->WriteToMessageByte(hMsg, CP_VRPULL);
				g_pLTClient->WriteToMessageObject(hMsg, s_hFarFlying);
				g_pLTClient->EndMessage(hMsg);
				if (s_nFarHand >= 0) Buzz(s_nFarHand, 0.6f, 40.0f);
			}
			else if (t > 0.9f)
			{
				// still there: the game said no (a full pocket, out of reach)
				g_pLTClient->SetObjectPos(s_hFarFlying, &s_vFarFrom);
				VRLog::Msg("VRGrabFar: not picked up - the game kept it (nothing more of it can be carried?); it goes back");
				s_hFarFlying = LTNULL;
			}
			return;
		}
		if (!bOn || GetConsoleFloat("VRGrabFar", 1.0f) <= 0.0f)
		{
			s_hFarTarget = LTNULL;
			s_bFarArmed = false;
			return;
		}
		// the grip closed on one: pull back to bring it
		if (s_bFarArmed)
		{
			const VRHandState& hs = s.Hands[s_nFarHand];
			const bool bGrip = hs.nActive && ((hs.nButtons & VRBTN_GRIP) != 0 || hs.fGrip > 0.5f);
			if (!bGrip || s_tNow - s_tFarArm > 1.0 || !pSFX->FindSpecialFX(SFX_PICKUPITEM_ID, s_hFarTarget))
			{
				s_bFarArmed = false;
				s_hFarTarget = LTNULL;
				return;
			}
			const float hp[3] = { hs.fPosX, hs.fPosY, hs.fPosZ };
			const float he[3] = { s.fHeadPosX, s.fHeadPosY, s.fHeadPosZ };
			const float fReach = Dist3(hp, he);
			if (s_fFarArmReach - fReach >= GetConsoleFloat("VRGrabFarPull", 0.15f))
			{
				s_bFarArmed = false;
				s_hFarFlying = s_hFarTarget;
				s_hFarTarget = LTNULL;
				g_pLTClient->GetObjectPos(s_hFarFlying, &s_vFarFrom);
				s_tFarFly = s_tNow;
				s_bFarSent = false;
				VRLog::Msg("VRGrabFar: the %s hand pulled - it comes to the palm", s_nFarHand ? "gun" : "off");
			}
			return;
		}
		// which pickup a free hand points at
		s_hFarTarget = LTNULL;
		CSpecialFXList* pList = pSFX->GetFXList(SFX_PICKUPITEM_ID);
		if (!pList) return;
		LTVector vEye, vR, vU, vF;
		if (!CameraFrame(vEye, vR, vU, vF)) return;
		for (int h = 0; h < 2 && !s_hFarTarget; ++h)
		{
			if (!HandFree(h, pWM)) continue;
			LTVector vPalm;
			if (!PalmWorld(s, h, vPalm)) continue;
			float f[3]; HandForward(s.Hands[h], f);
			LTVector vDir = TrackDirToWorld(f, vR, vU, vF);
			vDir.Norm();
			float fBest = 1e9f;
			HOBJECT hBest = LTNULL;
			for (int i = 0; i < pList->GetSize(); ++i)
			{
				CSpecialFX* pF = (*pList)[i];
				HOBJECT hObj = pF ? pF->GetServerObj() : LTNULL;
				if (!hObj) continue;
				uint32 dwFlags = g_pLTClient->GetObjectFlags(hObj);
				if (!(dwFlags & FLAG_VISIBLE)) continue;
				LTVector vIt; g_pLTClient->GetObjectPos(hObj, &vIt);
				LTVector d = vIt - vPalm;
				const float fDist = d.Mag();
				if (fDist < 0.4f * kWorldPerMetre || fDist > 4.0f * kWorldPerMetre) continue;
				const float fCos = d.Dot(vDir) / fDist;
				// within 8 degrees, or 25 cm of the line for a near one
				const float fOff = fDist * (float)sqrt(fCos < 1.0f ? 1.0f - fCos * fCos : 0.0f);
				if (fCos < 0.0f || (fCos < 0.990f && fOff > 0.25f * kWorldPerMetre)) continue;
				const float fScore = fOff + fDist * 0.05f;
				if (fScore >= fBest) continue;
				ClientIntersectQuery q;
				ClientIntersectInfo ii;
				q.m_Flags = INTERSECT_HPOLY | IGNORE_NONSOLID;
				q.m_From = vPalm;
				q.m_To = vIt;
				if (g_pLTClient->IntersectSegment(&q, &ii) && (ii.m_Point - vIt).Mag() > 20.0f) continue;
				fBest = fScore;
				hBest = hObj;
			}
			if (!hBest) continue;
			s_hFarTarget = hBest;
			s_nFarHand = h;
			LTVector vIt; g_pLTClient->GetObjectPos(hBest, &vIt);
			static const float kWhite[3] = { 0.95f, 0.95f, 0.90f };
			HintRing(vIt, vR, vU, 0.12f, kWhite);
			if (bDown[h])
			{
				s_bFarArmed = true;
				s_tFarArm = s_tNow;
				const float hp[3] = { s.Hands[h].fPosX, s.Hands[h].fPosY, s.Hands[h].fPosZ };
				const float he[3] = { s.fHeadPosX, s.fHeadPosY, s.fHeadPosZ };
				s_fFarArmReach = Dist3(hp, he);
				s_h[h].bTaken = true;
				bDown[h] = false;
				Buzz(h, 0.3f, 20.0f);
			}
		}
	}

	// --- catch a grenade (VRCatchGrenade) -----------------------------------
	// A free hand's grip closing within 30 cm of a grenade - in the air or on
	// the floor, an enemy's or a lipstick bomb - catches it. Its fuse keeps
	// running. Let go and it flies from the hand at the hand's speed (doubled,
	// VRThrowBackBoost, since a controller has no weight to throw) plus your
	// run, and it is your grenade now. The server checks the reach.
	void UpdateCatch(const VRSharedState& s, CWeaponModel* pWM, bool* bDown, bool bOn)
	{
		CSFXMgr* pSFX = g_pGameClientShell ? g_pGameClientShell->GetSFXMgr() : LTNULL;
		if (!pSFX) return;
		if (s_hHeldGrenade)
		{
			if (!pSFX->FindSpecialFX(SFX_PROJECTILE_ID, s_hHeldGrenade))
			{
				VRLog::Msg("VRCatch: the grenade in the hand is gone (it went off)");
				s_hHeldGrenade = LTNULL;
				return;
			}
			const VRHandState& hs = s.Hands[s_nHeldHand];
			const bool bGrip = hs.nActive && ((hs.nButtons & VRBTN_GRIP) != 0 || hs.fGrip > 0.5f);
			LTVector vPalm;
			if (!PalmWorld(s, s_nHeldHand, vPalm)) return;
			if (bGrip && bOn)
			{
				g_pLTClient->SetObjectPos(s_hHeldGrenade, &vPalm);
				return;
			}
			LTVector vEye, vR, vU, vF;
			LTVector vVel(0.0f, 0.0f, 0.0f);
			if (CameraFrame(vEye, vR, vU, vF))
				vVel = TrackDirToWorld(s_h[s_nHeldHand].v, vR, vU, vF) * (kWorldPerMetre * GetConsoleFloat("VRThrowBackBoost", 2.0f));
			if (GetConsoleFloat("VRThrowCarryRun", 1.0f) > 0.0f && g_pGameClientShell->GetMoveMgr())
				vVel += g_pGameClientShell->GetMoveMgr()->GetVelocity();
			HMESSAGEWRITE hMsg = g_pLTClient->StartMessage(MID_PLAYER_CLIENTMSG);
			g_pLTClient->WriteToMessageByte(hMsg, CP_VRTHROWBACK);
			g_pLTClient->WriteToMessageObject(hMsg, s_hHeldGrenade);
			g_pLTClient->WriteToMessageVector(hMsg, &vPalm);
			g_pLTClient->WriteToMessageVector(hMsg, &vVel);
			g_pLTClient->EndMessage(hMsg);
			Buzz(s_nHeldHand, 0.5f, 30.0f);
			VRLog::Msg("VRCatch: thrown back at %.0f units/s (the hand %.1f m/s)", vVel.Mag(), s_h[s_nHeldHand].fSpeed);
			s_hHeldGrenade = LTNULL;
			return;
		}
		if (!bOn || GetConsoleFloat("VRCatchGrenade", 1.0f) <= 0.0f || !(bDown[0] || bDown[1])) return;
		CSpecialFXList* pList = pSFX->GetFXList(SFX_PROJECTILE_ID);
		if (!pList || !g_pWeaponMgr) return;
		for (int h = 0; h < 2; ++h)
		{
			if (!bDown[h] || !HandFree(h, pWM)) continue;
			LTVector vPalm;
			if (!PalmWorld(s, h, vPalm)) continue;
			for (int i = 0; i < pList->GetSize(); ++i)
			{
				CProjectileFX* pF = (CProjectileFX*)(*pList)[i];
				HOBJECT hObj = pF ? pF->GetServerObj() : LTNULL;
				if (!hObj) continue;
				AMMO* pA = g_pWeaponMgr->GetAmmo(pF->VRAmmoId());
				const char* pClass = (pA && pA->pProjectileFX) ? pA->pProjectileFX->szClass : "";
				if (!strstr(pClass, "Grenade") && !strstr(pClass, "Lipstick")) continue;
				LTVector vIt; g_pLTClient->GetObjectPos(hObj, &vIt);
				if ((vIt - vPalm).Mag() > 0.30f * kWorldPerMetre) continue;
				HMESSAGEWRITE hMsg = g_pLTClient->StartMessage(MID_PLAYER_CLIENTMSG);
				g_pLTClient->WriteToMessageByte(hMsg, CP_VRCATCH);
				g_pLTClient->WriteToMessageObject(hMsg, hObj);
				g_pLTClient->EndMessage(hMsg);
				s_hHeldGrenade = hObj;
				s_nHeldHand = h;
				s_h[h].bTaken = true;
				bDown[h] = false;
				Buzz(h, 0.8f, 50.0f);
				VRLog::Msg("VRCatch: the %s hand caught a %s (%s) %.2f m from the palm", h ? "gun" : "off",
					pA ? pA->szName : "?", pClass, (vIt - vPalm).Mag() / kWorldPerMetre);
				return;
			}
		}
	}

	// --- the ammo on the gun -------------------------------------------------
	// A small plate beside the gun on the side toward the face, a little above
	// the hand, turned to the eyes. The wrist display's font and colours.
	void UpdateGunAmmo(const VRSharedState& s, CWeaponModel* pWM, CPlayerStats* pStats, bool bShow)
	{
		static int s_nSaid = -1;
		const VRHandState& g = s.Hands[1];
		WEAPON* pW = pWM ? pWM->GetWeapon() : LTNULL;
		AMMO* pA = pWM ? pWM->GetAmmo() : LTNULL;
		const int nCat = pWM ? CategoryOf(pWM->GetWeaponId()) : CAT_NONE;
		const bool bGun = pW && pA && !pW->bInfiniteAmmo && pW->nShotsPerClip > 0 && pA->eType != GADGET
						  && (nCat == CAT_SIDEARM || nCat == CAT_LONG) && !pWM->IsDisabled();
		const int nState = (!s_bGunAmmo || !bShow || !g.nActive || !pStats) ? 0 : bGun ? 2 : 1;
		if (nState != s_nSaid)
		{
			s_nSaid = nState;
			VRLog::Msg("VRGunAmmo: %s", nState == 2 ? "shown beside the gun" : nState == 1 ? "hidden - no gun with a clip in hand" : "off");
		}
		if (nState != 2) return;
		LTVector vEye, vR, vU, vF;
		if (!CameraFrame(vEye, vR, vU, vF)) return;
		int nW = 0, nH = 0;
		// With her hands drawn the ammo is on the gun hand's cuff, always (UpdateWrist); this
		// plate beside the gun is for when they are not.
		if (VRHands_CuffReady()) return;
		HSURFACE hSurf = pStats->VRGunAmmoSurface(&nW, &nH, false);
		if (!hSurf || nW <= 0 || nH <= 0) return;
		float cr[3], cu[3], cf[3];
		HandAxes(g, cr, cu, cf);
		// Toward the face: the gun hand's inner side (-right for the right hand).
		const float fIn = VRShared::SwapHands() ? 1.0f : -1.0f;
		const float fAbove = GetConsoleFloat("VRGunAmmoUp", 0.06f);
		const float fSide  = GetConsoleFloat("VRGunAmmoSide", 0.045f);
		const float fAhead = GetConsoleFloat("VRGunAmmoAhead", 0.02f);
		const float fWide  = GetConsoleFloat("VRGunAmmoSize", 0.045f);
		const float fTall  = fWide * (float)nH / (float)nW;
		float dPalm[3]; VRShared::GunPalmShift(dPalm);
		float c[3];
		for (int a = 0; a < 3; ++a) c[a] = (&g.fPosX)[a] + dPalm[a] + cu[a] * fAbove + cr[a] * fIn * fSide + cf[a] * fAhead;
		// Facing the eyes, upright: right = up x to-eye, then up = to-eye x right.
		float n[3] = { s.fHeadPosX - c[0], s.fHeadPosY - c[1], s.fHeadPosZ - c[2] };
		const float fL = Len3(n);
		if (fL < 0.05f) return;
		for (int a = 0; a < 3; ++a) n[a] /= fL;
		float tr[3] = { n[2], 0.0f, -n[0] };			// the viewer's right: (-n) x world up
		const float fR = Len3(tr);
		if (fR < 0.05f) return;							// straight above or below the eyes
		for (int a = 0; a < 3; ++a) tr[a] /= fR;
		// The viewer's up: n x right (tracking space is right-handed, -z ahead).
		float up[3] = { n[1] * tr[2] - n[2] * tr[1], n[2] * tr[0] - n[0] * tr[2], n[0] * tr[1] - n[1] * tr[0] };
		if (up[1] < 0.0f) for (int a = 0; a < 3; ++a) up[a] = -up[a];
		const float sx[4] = { -0.5f, 0.5f, 0.5f, -0.5f }, sy[4] = { 0.5f, 0.5f, -0.5f, -0.5f };
		float p[3];
		LTVector vW[4];
		for (int k = 0; k < 4; ++k)
		{
			for (int a = 0; a < 3; ++a) p[a] = c[a] + tr[a] * sx[k] * fWide + up[a] * sy[k] * fTall;
			vW[k] = TrackToWorld(s, p, vEye, vR, vU, vF);
		}
		VRPrims_SetSurfaceQuad(hSurf, vW, 1.0f);
	}

	// --- melee -------------------------------------------------------------
	void UpdateMelee(const VRSharedState& s, CWeaponModel* pWM, bool bRiding)
	{
		LTVector vEye, vR, vU, vF;
		const bool bCam = CameraFrame(vEye, vR, vU, vF);
		for (int h = 0; h < 2; ++h)
		{
			HandTrack& t = s_h[h];
			const VRHandState& hs = s.Hands[h];
			if (!bCam || !hs.nActive) { t.bWorldValid = false; continue; }
			const float p[3] = { hs.fPosX, hs.fPosY, hs.fPosZ };
			t.vWorldPrev = t.bWorldValid ? t.vWorldNow : TrackToWorld(s, p, vEye, vR, vU, vF);
			t.vWorldNow  = TrackToWorld(s, p, vEye, vR, vU, vF);
			t.bWorldValid = true;
		}
		if (s_hHitTarget && g_pGameClientShell)
		{
			// DID IT GO DOWN? The game removes a character the moment it is
			// knocked out or killed and leaves a body in its place.
			CCharacterFX* pC = g_pGameClientShell->GetSFXMgr()->GetCharacterFX(s_hHitTarget);
			if (!pC)
			{
				VRLog::Msg("VRMelee: the character struck %.2f s ago is DOWN (its character is gone)", s_tNow - s_tHitAt);
				s_hHitTarget = LTNULL;
			}
			else if (s_tNow - s_tHitAt > 3.0)
			{
				VRLog::Msg("VRMelee: the character struck 3 s ago is still up (the game's melee rule: only a blow"
					" to the head of someone unaware takes a person down)");
				s_hHitTarget = LTNULL;
			}
		}
		if (!s_bMelee || bRiding || !bCam || !g_pGameClientShell || !g_pModelButeMgr) return;

		const float fThr = GetConsoleFloat("VRSwingSpeed", 2.0f);
		CSpecialFXList* pList = g_pGameClientShell->GetSFXMgr()->GetFXList(SFX_CHARACTER_ID);
		if (!pList) return;
		HOBJECT hMe = g_pLTClient->GetClientObject();
		// WHO IS WITHIN REACH OF A WALK: the nearest characters, a few times a
		// level, so a run can be read against where people stood.
		{
			static double s_tSaidNear = -100.0;
			static int s_nSaidNear = 0;
			if (s_nSaidNear < 3 && s_tNow - s_tSaidNear > 10.0)
			{
				s_tSaidNear = s_tNow; ++s_nSaidNear;
				const int nFX = pList->GetSize();
				int nSaid = 0;
				for (int i = 0; i < nFX && nSaid < 6; ++i)
				{
					CCharacterFX* pC = (CCharacterFX*)(*pList)[i];
					if (!pC || !pC->GetServerObj() || pC->GetServerObj() == hMe || pC->VRIsPlayer()) continue;
					LTVector vC; g_pLTClient->GetObjectPos(pC->GetServerObj(), &vC);
					const float fD = (vC - vEye).Mag();
					if (fD > 2000.0f) continue;
					++nSaid;
					// Its head, in the player's own right/up/forward metres from the eye.
					LTVector vHead = vC;
					const ModelSkeleton eSk = pC->GetModelSkeleton();
					const int nNodes = g_pModelButeMgr->GetSkeletonNumNodes(eSk);
					for (int n = 0; n < nNodes; ++n)
					{
						if (g_pModelButeMgr->GetSkeletonNodeDamageFactor(eSk, (ModelNode)n) < 50.0f) continue;
						HMODELNODE hN; LTransform tf;
						const char* pszN = g_pModelButeMgr->GetSkeletonNodeName(eSk, (ModelNode)n);
						if (pszN && g_pModelLT->GetNode(pC->GetServerObj(), (char*)pszN, hN) == LT_OK
							&& g_pModelLT->GetNodeTransform(pC->GetServerObj(), hN, tf, LTTRUE) == LT_OK)
						{ g_pTransLT->GetPos(tf, vHead); break; }
					}
					const LTVector rel = vHead - vEye;
					VRLog::Msg("VRMelee: a character at (%.0f %.0f %.0f), %.0f units from the eye (%.0f %.0f %.0f);"
						" its head %.2f right %.2f up %.2f ahead (m)", vC.x, vC.y, vC.z, fD, vEye.x, vEye.y, vEye.z,
						rel.Dot(vR) / kWorldPerMetre, rel.Dot(vU) / kWorldPerMetre, rel.Dot(vF) / kWorldPerMetre);
				}
				if (!nSaid) VRLog::Msg("VRMelee: no character within 2000 units of the eye");
			}
		}
		const int nMelee = (int)pWM->MeleeWeapon();
		const bool bGunInHand = (pWM->GetWeaponId() != nMelee) && CategoryOf(pWM->GetWeaponId()) != CAT_NONE;

		for (int h = 0; h < 2; ++h)
		{
			HandTrack& t = s_h[h];
			if (!t.bWorldValid) continue;
			// A gun swung to aim must not club anyone: the gun hand holding a
			// gun needs a quarter more speed to count as a blow (pistol-whip).
			const float fNeed = (h == 1 && bGunInHand) ? fThr * 1.25f : fThr;
			LTVector a = t.vWorldPrev, b = t.vWorldNow;
			LTVector dir = b - a;
			const float fLen = dir.Mag();
			if (fLen > 0.01f) dir = dir * (1.0f / fLen);
			// The fist is not a point: reach 5 units (8 cm) past the tracked hand.
			b = b + dir * 5.0f;

			// The nearest node this frame's path passes within its hit radius.
			CCharacterFX* pBestC = LTNULL; int nBestNode = -1; float fBestGap = 1e9f;
			LTVector vBestNode(0, 0, 0);
			const int nFX = pList->GetSize();
			for (int i = 0; i < nFX; ++i)
			{
				CCharacterFX* pC = (CCharacterFX*)(*pList)[i];
				if (!pC) continue;
				HOBJECT hC = pC->GetServerObj();
				if (!hC || hC == hMe || pC->VRIsPlayer()) continue;
				LTVector vC; g_pLTClient->GetObjectPos(hC, &vC);
				if ((vC - b).Mag() > 160.0f) continue;
				const ModelSkeleton eSk = pC->GetModelSkeleton();
				const int nNodes = g_pModelButeMgr->GetSkeletonNumNodes(eSk);
				for (int n = 0; n < nNodes; ++n)
				{
					const char* pszNode = g_pModelButeMgr->GetSkeletonNodeName(eSk, (ModelNode)n);
					if (!pszNode || !pszNode[0]) continue;
					HMODELNODE hN;
					if (g_pModelLT->GetNode(hC, (char*)pszNode, hN) != LT_OK) continue;
					LTransform tf;
					if (g_pModelLT->GetNodeTransform(hC, hN, tf, LTTRUE) != LT_OK) continue;
					LTVector vN; g_pTransLT->GetPos(tf, vN);
					const float fR = g_pModelButeMgr->GetSkeletonNodeHitRadius(eSk, (ModelNode)n) + 4.0f;
					const float fGap = SegDist(a, b, vN) - fR;
					if (fGap < fBestGap) { fBestGap = fGap; pBestC = pC; nBestNode = n; vBestNode = vN; }
				}
			}
			if (!pBestC || fBestGap > 0.0f) { t.nSaidPass = -1; continue; }

			HOBJECT hC = pBestC->GetServerObj();
			const ModelSkeleton eSk = pBestC->GetModelSkeleton();
			const char* pszNode = g_pModelButeMgr->GetSkeletonNodeName(eSk, (ModelNode)nBestNode);
			if (t.fSpeed < fNeed)
			{
				// Through a character too slowly to be a blow: say so once a pass.
				if (t.nSaidPass != nBestNode)
				{
					t.nSaidPass = nBestNode;
					VRLog::Msg("VRMelee: %s hand passed through %s at %.2f m/s - under %.2f, no blow",
						h ? "gun" : "off", pszNode, t.fSpeed, fNeed);
				}
				continue;
			}
			if (s_tNow - t.tLastHit < GetConsoleFloat("VRSwingCooldown", 0.3f)) continue;

			// NOT THROUGH A WALL: the eye must see the point struck.
			{
				ClientIntersectQuery q; ClientIntersectInfo ii;
				q.m_From = vEye; q.m_To = vBestNode;
				q.m_Flags = INTERSECT_HPOLY | IGNORE_NONSOLID;
				HOBJECT hFilter[] = { hMe, hC, LTNULL };
				q.m_FilterFn = ObjListFilterFn; q.m_pUserData = hFilter;
				if (g_pLTClient->IntersectSegment(&q, &ii) && IsMainWorld(ii.m_hObject)
					&& (ii.m_Point - vEye).Mag() + 2.0f < (vBestNode - vEye).Mag())
				{
					VRLog::Msg("VRMelee: %s hand at %.2f m/s met %s through the world - no blow",
						h ? "gun" : "off", t.fSpeed, pszNode);
					t.tLastHit = s_tNow;
					continue;
				}
			}

			// THE GAME'S OWN MELEE: its damage type and amount (the fists' ammo),
			// times where it lands (the skeleton's factor, 100 on the head) and
			// how fast the hand was going (1x at the threshold, up to 3x).
			AMMO* pMeleeAmmo = g_pWeaponMgr ? g_pWeaponMgr->GetAmmo("Melee") : LTNULL;
			const float fBase = pMeleeAmmo ? (float)pMeleeAmmo->nInstDamage : 2.0f;
			const float fNodeK = g_pModelButeMgr->GetSkeletonNodeDamageFactor(eSk, (ModelNode)nBestNode);
			float fSpeedK = t.fSpeed / fNeed;
			if (fSpeedK > 3.0f) fSpeedK = 3.0f;
			const float fDamage = fBase * fNodeK * fSpeedK;
			LTVector vDirW = TrackDirToWorld(t.v, vR, vU, vF);
			if (vDirW.Mag() > 0.001f) vDirW.Norm(); else vDirW = vF;

			HMESSAGEWRITE hMsg = g_pLTClient->StartMessage(MID_PLAYER_CLIENTMSG);
			g_pLTClient->WriteToMessageByte(hMsg, CP_DAMAGE);
			g_pLTClient->WriteToMessageByte(hMsg, (uint8)DT_MELEE);
			g_pLTClient->WriteToMessageFloat(hMsg, fDamage);
			g_pLTClient->WriteToMessageVector(hMsg, &vDirW);
			g_pLTClient->WriteToMessageByte(hMsg, 0);
			g_pLTClient->WriteToMessageObject(hMsg, hC);
			g_pLTClient->EndMessage(hMsg);

			t.tLastHit = s_tNow;
			s_hHitTarget = hC; s_tHitAt = s_tNow; s_nHitNode = nBestNode;
			// The fists' own impact sound where the blow lands.
			if (pMeleeAmmo && pMeleeAmmo->pImpactFX && pMeleeAmmo->pImpactFX->szSound[0])
				g_pClientSoundMgr->PlaySoundFromPos(vBestNode, pMeleeAmmo->pImpactFX->szSound,
					(LTFLOAT)pMeleeAmmo->pImpactFX->nSoundRadius, SOUNDPRIORITY_PLAYER_HIGH);
			float fK = (t.fSpeed - fNeed) / 4.0f;
			if (fK < 0.0f) fK = 0.0f;
			if (fK > 1.0f) fK = 1.0f;
			Buzz(h, 0.5f + 0.5f * fK, 40.0f + 40.0f * fK);
			LTVector vCpos; g_pLTClient->GetObjectPos(hC, &vCpos);
			VRLog::Msg("VRMelee: %s hand at %.2f m/s (peak %.2f) HIT %s (x%.2f) of the character at"
				" (%.0f %.0f %.0f) - damage %.0f x %.2f x %.2f = %.1f, melee, sent",
				h ? "gun" : "off", t.fSpeed, t.fPeak, pszNode, fNodeK, vCpos.x, vCpos.y, vCpos.z,
				fBase, fNodeK, fSpeedK, fDamage);
		}
	}
	// --- the wrist display ---------------------------------------------------
	// A controller's orientation as the host's angles compose it (yaw about +Y,
	// then pitch about +X, then roll about +Z), and its axes from that.
	void HandAxes(const VRHandState& h, float* r, float* u, float* f)
	{
		const float hy = h.fYawDeg * kD2R * 0.5f, hp = h.fPitchDeg * kD2R * 0.5f, hr = h.fRollDeg * kD2R * 0.5f;
		const float qy[4] = { 0, (float)sin(hy), 0, (float)cos(hy) };
		const float qp[4] = { (float)sin(hp), 0, 0, (float)cos(hp) };
		const float qr[4] = { 0, 0, (float)sin(hr), (float)cos(hr) };
		auto Mul = [](const float* a, const float* b, float* o)
		{
			o[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
			o[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
			o[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
			o[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
		};
		float t[4], q[4];
		Mul(qy, qp, t); Mul(t, qr, q);
		const float x[3] = { 1, 0, 0 }, y[3] = { 0, 1, 0 }, z[3] = { 0, 0, -1 };
		QuatRotate(q, x, r); QuatRotate(q, y, u); QuatRotate(q, z, f);
	}

	// --- the sunglasses, put on by bringing them to the eyes ----------------
	// Cate's sunglasses are the game's camera, mine detector and infrared
	// viewer, and the flat game puts them on the moment they are drawn. Here
	// they stay in the hand until the hand brings them to the eyes (within
	// VRGlassesOnCm of the headset): then they are ON, in whichever mode the
	// ammo row has chosen, and they STAY on when the hand comes down, a hand
	// held at the face would fill the view. While worn the glasses in the hand
	// are not drawn and the trigger takes the photo, as in the flat game.
	// OFF: the hand back at the eyes with the grip squeezed (once it has been
	// away from them, past VRGlassesOffCm, since they went on), or any
	// change of weapon. The game sets its mode itself on its own animation
	// keys, so the answer is enforced every frame, not just on a change.
	bool IsSunglasses(CWeaponModel* pWM)
	{
		AMMO* pA = pWM ? pWM->GetAmmo() : LTNULL;
		if (!pA || pA->eType != GADGET) return false;
		return pA->eInstDamageType == DT_GADGET_CAMERA || pA->eInstDamageType == DT_GADGET_MINE_DETECTOR
			|| pA->eInstDamageType == DT_GADGET_INFRA_RED;
	}

	bool s_bGlassesArmed = false;	// worn, and the hand has left the face since
	bool s_bGlassesAway  = true;	// taken off: the hand must leave the face before they go back on

	void UpdateGlasses(const VRSharedState& s, CWeaponModel* pWM, bool bAlive, bool bGripDown)
	{
		// What the gadget in hand is, once per change: the log that says why a
		// pair of glasses was or was not taken for sunglasses.
		{
			static int s_nSaidAmmo = -2;
			AMMO* pA = pWM ? pWM->GetAmmo() : LTNULL;
			const int nAmmo = pWM ? pWM->GetAmmoId() : -1;
			if (s_bGlasses && nAmmo != s_nSaidAmmo)
			{
				s_nSaidAmmo = nAmmo;
				VRLog::Msg("VRGlasses: weapon %d ammo %d type %d damage type %d - %s", pWM ? pWM->GetWeaponId() : -1,
					nAmmo, pA ? (int)pA->eType : -1, pA ? (int)pA->eInstDamageType : -1,
					IsSunglasses(pWM) ? "sunglasses, put on at the eyes" : "not a sunglasses mode");
			}
		}
		const bool bHeld = s_bGlasses && bAlive && IsSunglasses(pWM) && !pWM->IsDisabled()
						   && s.Hands[1].nActive;
		if (!bHeld)
		{
			if (s_bGlassesOn)
			{
				s_bGlassesOn = false;
				VRLog::Msg("VRGlasses: put away - off");
			}
			s_bGlassesArmed = false;
			s_bGlassesAway = true;
			return;
		}
		const float dx = s.Hands[1].fPosX - s.fHeadPosX;
		const float dy = s.Hands[1].fPosY - s.fHeadPosY;
		const float dz = s.Hands[1].fPosZ - s.fHeadPosZ;
		const float fDist = (float)sqrt(dx * dx + dy * dy + dz * dz);
		const float fOn  = 0.01f * GetConsoleFloat("VRGlassesOnCm", 16.0f);
		const float fOff = 0.01f * GetConsoleFloat("VRGlassesOffCm", 24.0f);
		if (!s_bGlassesOn)
		{
			if (fDist > fOff) s_bGlassesAway = true;
			if (fDist < fOn && s_bGlassesAway)
			{
				s_bGlassesOn = true;
				s_bGlassesArmed = false;
				Buzz(1, 0.3f, 25.0f);
				VRLog::Msg("VRGlasses: ON - brought to the eyes (hand %.2f m from them)", fDist);
			}
		}
		else
		{
			if (fDist > fOff && !s_bGlassesArmed) s_bGlassesArmed = true;
			if (s_bGlassesArmed && bGripDown && fDist < fOn)
			{
				s_bGlassesOn = false;
				s_bGlassesArmed = false;
				s_bGlassesAway = false;
				s_h[1].bTaken = true;		// this grip is ours until it opens
				Buzz(1, 0.15f, 12.0f);
				VRLog::Msg("VRGlasses: OFF - taken off at the eyes (hand %.2f m from them)", fDist);
			}
		}
		if (s_bGlassesOn)
		{
			if (g_pInterfaceMgr->GetSunglassMode() == SUN_NONE) pWM->GadgetDisable(LTFALSE);
		}
		else if (g_pInterfaceMgr->GetSunglassMode() != SUN_NONE)
		{
			g_pInterfaceMgr->SetSunglassMode(SUN_NONE);
		}
	}

	void UpdateWrist(const VRSharedState& s, CPlayerStats* pStats, bool bShow)
	{
		static int s_nSaidState = -1;
		const VRHandState& h = s.Hands[0];			// the off hand, whichever side the Leftorium put it
		if (!s_bWrist || !bShow || !h.nActive || !pStats) { s_nSaidState = -1; return; }
		LTVector vEye, vR, vU, vF;
		if (!CameraFrame(vEye, vR, vU, vF)) return;
		int nW = 0, nH = 0;
		// ON HER GLOVES' CUFFS, when her hands are drawn (VRHands.h), the house wrist HUD: the off
		// hand's cuff health (the ring and the big number) and armor (the small one); the gun
		// hand's cuff the clip (ring and big) and what is left (small). The Leftorium swaps
		// the hands, and these go with them. With no hands drawn, one panel on the back of the
		// off wrist with all three.
		if (VRHands_CuffReady())
		{
			static const float kBlack[3] = { 0.0f, 0.0f, 0.0f }, kRed[3] = { 150.0f / 255.0f, 20.0f / 255.0f, 15.0f / 255.0f };
			// THE GAME'S OWN HUD COLOURS (house rule: every wrist takes its colours from the
			// game's HUD art, as Quake's and Tron's do). Read from StatBar\Art in the game's
			// data: Bar_Health.pcx is red (214,41,24) on a brown empty (74,49,41); ammo_full.pcx
			// is brass (229,192,81) and ammo_empty.pcx its dark brass (100,79,16).
			// Under a quarter: health pulses in the bar's brightest red (255,0,0), twice a
			// second, since it is red already; ammo turns that red.
			static const float kHealth[3] = { 214.0f / 255.0f, 41.0f / 255.0f, 24.0f / 255.0f };
			static const float kHealthDim[3] = { 74.0f / 255.0f, 49.0f / 255.0f, 41.0f / 255.0f };
			static const float kAmmo[3] = { 229.0f / 255.0f, 192.0f / 255.0f, 81.0f / 255.0f };
			static const float kAmmoDim[3] = { 100.0f / 255.0f, 79.0f / 255.0f, 16.0f / 255.0f };
			static const float kLow[3] = { 1.0f, 0.0f, 0.0f };
			const bool bPulseOn = ((GetTickCount() / 250) & 1) == 0;
			for (int nRole = 0; nRole < 2; ++nRole)
			{
				int nBar = -1; bool bEmpty = false;
				HSURFACE hFace = pStats->VRCuffSurface(nRole, &nW, &nH, &nBar, &bEmpty);
				if (!hFace || nW <= 0 || nH <= 0) continue;		// fists and the like: the plain cuff
				const bool bLow = nBar >= 0 && nBar < 250;
				const float* pRing = nRole ? (bLow ? kLow : kAmmo) : (bLow && bPulseOn ? kLow : kHealth);
				VRHands_CuffScreen(nRole, hFace, nW, nH, bEmpty ? kRed : kBlack, nBar, pRing, nRole ? kAmmoDim : kHealthDim);
			}
			return;
		}
		HSURFACE hSurf = pStats->VRWristSurface(&nW, &nH, true, false);
		if (!hSurf || nW <= 0 || nH <= 0) return;

		float cr[3], cu[3], cf[3];
		HandAxes(h, cr, cu, cf);
		// THE BACK OF THE HAND. A hand around a controller has its palm on the
		// controller's inner side, so the back of the hand faces the outer
		// side: -right for the left hand, +right for the right. The top of
		// the controller (its up) is NOT it: a hand resting on a desk points
		// the top up toward the eyes by 0.55 to 0.65 (measured in the headset)
		// and kept the panel faintly on. Turned like a watch, the forearm
		// rolls and the back of the hand faces the eyes. VRWristFace 1 goes
		// back to the controller's top.
		const float fOut = VRShared::SwapHands() ? 1.0f : -1.0f;
		float cn[3];
		const bool bTop = GetConsoleInt("VRWristFace", 0) > 0;
		for (int a = 0; a < 3; ++a) cn[a] = bTop ? cu[a] : cr[a] * fOut;
		// On the back of the wrist: behind the controller (toward the elbow)
		// and out on the back of the hand, facing the way it does. Clear of
		// Cate's glove: at 0.13 back and 0.035 out the panel's front edge was
		// inside the back of her hand, so it now sits over the forearm, past
		// the cuff, and further out.
		const float fBack = GetConsoleFloat("VRWristBack", 0.16f);
		const float fUp   = GetConsoleFloat("VRWristUp", 0.055f);
		const float fWide = GetConsoleFloat("VRWristSize", 0.085f);
		const float fTall = fWide * (float)nH / (float)nW;
		float c[3];
		for (int a = 0; a < 3; ++a) c[a] = (&h.fPosX)[a] - cf[a] * fBack + cn[a] * fUp;
		// Read along the forearm: text runs toward the fingers on the left
		// wrist and toward the elbow on the right (the Leftorium), so it reads
		// left to right with the arm held across the chest either way; its up
		// is then the textbook normal x right.
		const float fSide = VRShared::SwapHands() ? -1.0f : 1.0f;
		const float tr[3] = { cf[0] * fSide, cf[1] * fSide, cf[2] * fSide };
		const float tu[3] = { cn[1] * tr[2] - cn[2] * tr[1], cn[2] * tr[0] - cn[0] * tr[2], cn[0] * tr[1] - cn[1] * tr[0] };
		// Shown as the back of the wrist turns to the eyes, gone as it turns away.
		float toEye[3] = { s.fHeadPosX - c[0], s.fHeadPosY - c[1], s.fHeadPosZ - c[2] };
		const float fL = Len3(toEye);
		if (fL > 0.001f) for (int a = 0; a < 3; ++a) toEye[a] /= fL;
		const float fFace = cn[0] * toEye[0] + cn[1] * toEye[1] + cn[2] * toEye[2];
		// ONLY WHEN TURNED LIKE A WATCH: it starts at VRWristFrom (0.70) and is
		// solid by VRWristFull (0.88); straight at the eyes is 1.
		float fFrom = GetConsoleFloat("VRWristFrom", 0.70f);
		float fFull = GetConsoleFloat("VRWristFull", 0.88f);
		if (fFull < fFrom + 0.05f) fFull = fFrom + 0.05f;
		float fAlpha = (fFace - fFrom) / (fFull - fFrom);
		if (fAlpha < 0.0f) fAlpha = 0.0f;
		if (fAlpha > 1.0f) fAlpha = 1.0f;
		const int nState = (fAlpha > 0.0f) ? 1 : 0;
		if (nState != s_nSaidState)
		{
			s_nSaidState = nState;
			VRLog::Msg("VRWrist: %s - the back of the %s wrist faces the eyes by %.2f (alpha %.2f), %.2f m from them;"
				" panel %.3f x %.3f m at (%+.2f %+.2f %+.2f)", nState ? "SHOWN" : "hidden (turned away)",
				VRShared::SwapHands() ? "right" : "left", fFace, fAlpha, fL, fWide, fTall, c[0], c[1], c[2]);
		}
		if (fAlpha <= 0.0f) return;
		float p[4][3];
		const float sx[4] = { -0.5f, 0.5f, 0.5f, -0.5f }, sy[4] = { 0.5f, 0.5f, -0.5f, -0.5f };
		LTVector vW[4];
		for (int k = 0; k < 4; ++k)
		{
			for (int a = 0; a < 3; ++a) p[k][a] = c[a] + tr[a] * sx[k] * fWide + tu[a] * sy[k] * fTall;
			vW[k] = TrackToWorld(s, p[k], vEye, vR, vU, vF);
		}
		VRPrims_SetSurfaceQuad(hSurf, vW, fAlpha);
	}

	// ---- DAMAGE FROM THE SIDE ------------------------------------------
	// Up to three recent hits, each a WORLD direction toward the attacker. Drawn
	// on a ring 30 cm in front of the eyes, square to the HEAD, so a hit from
	// the left sits on the ring's left wherever the player looks. Comes in at
	// once, fades out over 1.2 s.
	struct Hit { LTVector vFrom; double tAt; float fK; bool bArmour; };
	Hit s_Hits[3];
	int s_nHits = 0;
	const double kHitLife = 1.2;

	void UpdateHitArcs(const VRSharedState& s)
	{
		if (!s_nHits) return;
		LTVector vEye, vR, vU, vF;
		if (!CameraFrame(vEye, vR, vU, vF)) return;
		const float x = s.fHeadQuatX, y = s.fHeadQuatY, z = s.fHeadQuatZ, w = s.fHeadQuatW;
		// the head's own axes in tracking space (OpenXR: -Z ahead, +Y up, +X right)
		const float tf[3] = { -2.0f * (x * z + w * y), 2.0f * (w * x - y * z), -(1.0f - 2.0f * (x * x + y * y)) };
		const float tu[3] = { 2.0f * (x * y - w * z), 1.0f - 2.0f * (x * x + z * z), 2.0f * (y * z + w * x) };
		const float tr[3] = { 1.0f - 2.0f * (y * y + z * z), 2.0f * (x * y + w * z), 2.0f * (x * z - w * y) };
		LTVector hF = TrackDirToWorld(tf, vR, vU, vF);
		LTVector hU = TrackDirToWorld(tu, vR, vU, vF);
		LTVector hR = TrackDirToWorld(tr, vR, vU, vF);
		if (hF.Mag() < 0.5f || hU.Mag() < 0.5f || hR.Mag() < 0.5f) return;
		hF.Norm(); hU.Norm(); hR.Norm();
		// the ring's sides go by the HORIZONTAL compass: the head's flat right and ahead
		LTVector fR = hR - vU * hR.Dot(vU), fF = hF - vU * hF.Dot(vU);
		if (fF.Mag() < 0.2f) fF = vU.Cross(fR);		// looking straight down or up
		if (fR.Mag() < 0.01f || fF.Mag() < 0.01f) return;
		fR.Norm(); fF.Norm();
		const LTVector vC = vEye + hF * (0.30f * kWorldPerMetre);
		const float rOut = 0.105f * kWorldPerMetre, rIn = 0.085f * kWorldPerMetre;
		static const float kRed[3] = { 0.86f, 0.08f, 0.05f };
		static const float kBlue[3] = { 0.30f, 0.38f, 0.95f };
		int nKeep = 0;
		for (int i = 0; i < s_nHits; ++i)
		{
			const Hit& h = s_Hits[i];
			const double fAge = s_tNow - h.tAt;
			if (fAge < 0.0 || fAge >= kHitLife) continue;
			s_Hits[nKeep++] = h;
			const float fT = (float)(fAge / kHitLife);
			const float fA = (0.45f + 0.40f * h.fK) * (1.0f - fT) * (1.0f - fT);
			const float fDeg = (float)(atan2(h.vFrom.Dot(fF), h.vFrom.Dot(fR)) * 57.29578);
			const float fSpan = 50.0f + 30.0f * h.fK;
			VRPrims_SetSector(vC, hR, hU, rIn, rOut, fDeg - fSpan * 0.5f, fSpan, h.bArmour ? kBlue : kRed, fA);
		}
		s_nHits = nKeep;
	}
}	// namespace

const char* SlotName(int nSlot)
{
	return (nSlot >= 0 && nSlot < SLOT_COUNT) ? Slot(nSlot).pName : "none";
}

bool GripTaken(int nHand)
{
	return (nHand == 0 || nHand == 1) && s_h[nHand].bTaken;
}

void Idle()
{
	for (int h = 0; h < 2; ++h)
	{
		s_h[h].bTaken = false;
		s_h[h].bGripWas = false;
		s_h[h].nInSlot = -1;
		s_h[h].bWorldValid = false;
	}
	s_bClipInHand = false;
	s_bRacking = false;
	s_fSlideBack = 0.0f;
}

void OnWorldEntered()
{
	for (int i = 0; i < 256; ++i) { s_nClipMem[i] = -1; s_nClipMemAmmo[i] = -1; }
	s_bClipMemInit = true;
	s_hHitTarget = LTNULL;
	s_bRanDry = s_bNeedRack = false;
	s_bPassed = s_bPassArmed = false;
	for (int i = 0; i < kMags; ++i) { s_Mag[i].bLive = false; VRMagModels::Hide(i); }
	s_hFarTarget = s_hFarFlying = s_hHeldGrenade = LTNULL;
	s_bFarArmed = false;
	Idle();
}

bool ManualReloadFor(CWeaponModel* pWM)
{
	if (!s_bManual || !pWM || !VRShared::IsLive()) return false;
	WEAPON* pW = pWM->GetWeapon();
	AMMO* pA = pWM->GetAmmo();
	if (!pW || !pA) return false;
	if (pW->bInfiniteAmmo || pW->nShotsPerClip < 1 || pA->eType == GADGET) return false;
	const int nCat = CategoryOf(pWM->GetWeaponId());
	if (nCat != CAT_SIDEARM && nCat != CAT_LONG) return false;
	return pWM->VRHasReloadAni() ? true : false;
}

bool OnReloadCommand(CWeaponModel* pWM)
{
	if (!ManualReloadFor(pWM)) return false;
	const int n = pWM->GetAmmoInClip();
	if (n > 0)
	{
		pWM->VRSetAmmoInClip(0);
		s_bRanDry = false;		// one still in the chamber
		DropFromGun(pWM, true);
		VRLog::Msg("VRReload: reload button - clip EJECTED from the %s with %d rounds (they go back to the"
			" pouches); now dry until a clip goes in", pWM->GetWeapon()->szName, n);
		Buzz(1, 0.3f, 20.0f);
	}
	else
		VRLog::Msg("VRReload: reload button - the clip is already out; bring one from the ammo pouch");
	return true;
}

void OnClipRanOut(CWeaponModel* pWM)
{
	s_bRanDry = true;
	// A bolt, a cartridge or a spear is the round itself: fired, it is gone.
	char szSlug[64] = "";
	if (pWM) VRWeaponSlugForId(pWM->GetWeaponId(), szSlug, sizeof(szSlug));
	if (ManualReloadFor(pWM) && !VRGunParts::MagIsTheRound(szSlug)) DropFromGun(pWM, false);
	VRLog::Msg("VRReload: the %s fired its clip empty - it drops; the next clip comes from the ammo pouch",
		(pWM && pWM->GetWeapon()) ? pWM->GetWeapon()->szName : "?");
	Buzz(1, 0.25f, 20.0f);
}

void OnSelect(CWeaponModel* pWM)
{
	if (!ManualReloadFor(pWM) || !s_bClipMemInit) return;
	const int nW = pWM->GetWeaponId();
	if (nW < 0 || nW >= 256 || s_nClipMem[nW] < 0 || s_nClipMemAmmo[nW] != pWM->GetAmmoId()) return;
	const int nFull = pWM->GetAmmoInClip();
	const int nKeep = (s_nClipMem[nW] < nFull) ? s_nClipMem[nW] : nFull;
	if (nKeep != nFull)
	{
		pWM->VRSetAmmoInClip(nKeep);
		VRLog::Msg("VRReload: the %s comes out with the clip it was put away with: %d (a fresh one would be %d)",
			pWM->GetWeapon()->szName, nKeep, nFull);
	}
}

void Update(CGameClientShell* pShell, bool bRiding)
{
	// A CUTSCENE IS NOT PLAY: the level's camera has the view, so nothing of
	// physical play (the wrist display, a slot's tick, a throw) belongs in it.
	if (pShell && (pShell->IsUsingExternalCamera() || !pShell->IsFirstPerson())) { Idle(); return; }
	ReadSwitches();
	s_tNow = NowSec();
	if (!s_bClipMemInit) OnWorldEntered();

	const VRSharedState& s = VRShared::State();
	TrackHands(s);
	TrackBody(s);
	UpdateHitArcs(s);

	CWeaponModel* pWM = pShell ? pShell->GetWeaponModel() : LTNULL;
	CPlayerStats* pStats = pShell ? pShell->GetPlayerStats() : LTNULL;
	if (!pWM || !pStats || !g_pWeaponMgr) return;

	const bool bAlive = pShell->IsPlayerInWorld() && !pShell->IsPlayerDead();
	const int nCurW = pWM->GetWeaponId();
	if (s_bPassed && (!bAlive || !s_bPassGun))
	{
		s_bPassed = false;
		VRLog::Msg("VRPassGun: the gun goes back to the hand the Leftorium names (%s)", !bAlive ? "died" : "switched off");
	}
	{
		const int c = CategoryOf(nCurW);
		if (c >= 0) s_nLastUsed[c] = nCurW;
	}
	if (s_nWantWeapon >= 0 && (nCurW == s_nWantWeapon || s_tNow - s_tWantAt > 1.0))
	{
		VRLog::Msg("VRHolster: %s from the %s: weapon %d -> %d (%s), %.2f s after the grip",
			nCurW == s_nWantWeapon ? "IN HAND" : "NOT drawn", SlotName(s_nWantSlot), s_nWantFrom, nCurW,
			WeaponName(nCurW), s_tNow - s_tWantAt);
		s_nWantWeapon = -1;
	}

	// SLAP THE MAGAZINE OUT (house standard 23.20, with manual reload): the
	// open off hand swung through the magazine under the gun, fast, knocks the
	// clip out - the reload button's eject, by hand. Not within a second of a
	// clip going in (the hand leaving the well is fast too), and not while the
	// off hand holds anything. VRSlapMag 0 turns it off; VRSlapSpeed m/s.
	// OFF BY DEFAULT: it only ever fired on a clip with rounds in it (an empty
	// gun already shows no magazine), so an off hand brought up to steady the
	// gun emptied it without a press, and the next trigger pull clicked dry.
	// The house rule knocks out only an empty magazine. VRSlapMag 1 brings it back.
	{
		static int s_nClipWas = -1;
		static double s_tClipIn = 0.0, s_tSlapped = 0.0;
		const int nClip = pWM->GetAmmoInClip();
		if (s_nClipWas == 0 && nClip > 0) s_tClipIn = s_tNow;
		s_nClipWas = nClip;
		const VRHandState& o = s.Hands[0];
		const VRHandState& g = s.Hands[1];
		const bool bOffOpen = o.nActive && !(o.nButtons & VRBTN_GRIP) && o.fGrip < 0.5f && !s_bClipInHand && !s_h[0].bTaken;
		if (bAlive && nClip > 0 && bOffOpen && g.nActive && ManualReloadFor(pWM)
			&& GetConsoleFloat("VRSlapMag", 0.0f) > 0.0f
			&& s_tNow - s_tClipIn > 1.0 && s_tNow - s_tSlapped > 0.8
			&& s_h[0].fSpeed >= GetConsoleFloat("VRSlapSpeed", 1.2f) && s_h[0].nCount >= 2)
		{
			float f[3]; HandForward(g, f);
			float dPalm[3]; VRShared::GunPalmShift(dPalm);
			const bool bLong = CategoryOf(nCurW) == CAT_LONG;
			float m[3];
			for (int a = 0; a < 3; ++a) m[a] = g.fPosX * (a == 0) + g.fPosY * (a == 1) + g.fPosZ * (a == 2) + dPalm[a] + f[a] * (bLong ? 0.12f : 0.03f);
			m[1] -= 0.08f;		// the magazine itself, below the well
			const float d[3] = { o.fPosX - m[0], o.fPosY - m[1], o.fPosZ - m[2] };
			const float fDist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
			if (fDist < GetConsoleFloat("VRSlapReach", 0.10f))
			{
				s_tSlapped = s_tNow;
				VRLog::Msg("VRReload: the off hand SLAPPED the magazine out (%.1f m/s, %.0f cm from it)", s_h[0].fSpeed, fDist * 100.0f);
				Buzz(0, 0.5f, 25.0f);
				OnReloadCommand(pWM);
			}
		}
	}

	// Grip edges per hand, by the analog value or the button.
	bool bDown[2], bUp[2];
	for (int h = 0; h < 2; ++h)
	{
		const VRHandState& hs = s.Hands[h];
		const bool bGrip = hs.nActive && ((hs.nButtons & VRBTN_GRIP) != 0 || hs.fGrip > 0.5f);
		bDown[h] = bGrip && !s_h[h].bGripWas;
		bUp[h] = !bGrip && s_h[h].bGripWas;
		s_h[h].bGripWas = bGrip;
		if (s_nSwapSettle > 0)
		{
			bDown[h] = bUp[h] = false;
			if (bGrip) s_h[h].bTaken = true;
		}
		if (bUp[h]) s_h[h].bTaken = false;
		// WHERE A GRIP CLOSED, in the body's frame (metres from the neck point:
		// toward the gun hand, up, forward), so a headset run shows where the
		// player's hands really go when they reach for a holster.
		if (bDown[h] && hs.nActive && (s_bHolsters || s_bManual))
		{
			static int s_nSaidGrip = 0;
			if (s_nSaidGrip++ < 300)
			{
				const float b = s_fBodyYawDeg * kD2R;
				const float dx = hs.fPosX - s_vNeck[0], dy = hs.fPosY - s_vNeck[1], dz = hs.fPosZ - s_vNeck[2];
				const float fRight = dx * (float)cos(b) - dz * (float)sin(b);
				const float fFwd = -dx * (float)sin(b) - dz * (float)cos(b);
				VRLog::Msg("VRHolster: %s hand gripped at %+.2f across, %+.2f up, %+.2f forward of the neck",
					h ? "gun" : "off", fRight * GunSide(), dy, fFwd);
			}
		}
	}

	if (s_nSwapSettle > 0) --s_nSwapSettle;

	// Which slot each hand is in. A tick in the hand when it arrives, so a
	// slot can be found without looking.
	int nSlotOf[2] = { -1, -1 }; float fSlotDist[2] = { 0, 0 };
	for (int h = 0; h < 2; ++h)
	{
		const VRHandState& hs = s.Hands[h];
		if (!hs.nActive || !bAlive || bRiding) { s_h[h].nInSlot = -1; continue; }
		const float p[3] = { hs.fPosX, hs.fPosY, hs.fPosZ };
		nSlotOf[h] = SlotAt(h, p, &fSlotDist[h]);
		// The ammo pouch only means something with the clip out.
		if (nSlotOf[h] == SLOT_POUCH && !(ManualReloadFor(pWM) && pWM->GetAmmoInClip() <= 0))
			nSlotOf[h] = -1;
		if (nSlotOf[h] != s_h[h].nInSlot)
		{
			if (nSlotOf[h] >= 0)
			{
				Buzz(h, 0.15f, 12.0f);
				static int s_nSaidReach = 0;
				if (s_nSaidReach++ < 400)
				{
					const int nPick = (nSlotOf[h] != SLOT_POUCH) ? PickForSlot(pWM, pStats, nSlotOf[h]) : -1;
					VRLog::Msg("VRHolster: %s hand reached the %s (%.2f m from its centre)%s%s",
						h ? "gun" : "off", SlotName(nSlotOf[h]), fSlotDist[h],
						nSlotOf[h] != SLOT_POUCH ? " - holds " : "",
						nSlotOf[h] != SLOT_POUCH ? WeaponName(nPick) : "");
				}
			}
			s_h[h].nInSlot = nSlotOf[h];
		}
	}

	// A GRENADE CAUGHT, a pickup pulled from afar, a ladder held: each takes
	// the grip before the holsters see it.
	UpdateCatch(s, pWM, bDown, bAlive && !bRiding);
	UpdateGrabFar(s, pWM, bDown, bAlive && !bRiding);
	UpdateClimb(s, bDown, bAlive && !bRiding);
	UpdateSwim(s, pWM, bAlive && !bRiding);

	// HOLSTERS: the gun hand's grip closing inside one of its slots.
	if (s_bHolsters && bAlive && !bRiding && bDown[1] && nSlotOf[1] >= 0 && nSlotOf[1] != SLOT_POUCH
		&& !pWM->IsDisabled())
	{
		s_h[1].bTaken = true;
		HolsterGrab(pWM, pStats, nSlotOf[1], fSlotDist[1]);
	}

	// MANUAL RELOAD: the off hand and the pouch.
	if (bAlive && !bRiding)
	{
		UpdateReload(s, pWM, pStats, bDown[0], bUp[0], nSlotOf[0], fSlotDist[0]);
		UpdateRack(s, pWM, bDown[0], bUp[0]);
		UpdateSlideState(s, pWM);
		UpdateClipInHand(s, pWM);
		UpdateHints(s, pWM, pStats, true);
	}
	else
	{
		s_bClipInHand = s_bRacking = false;
		VRMagModels::SetHeld(false, LTVector(0.0f, 0.0f, 0.0f), LTNULL);
	}
	UpdateMags();

	// SWING MELEE.
	UpdateMelee(s, pWM, bRiding || !bAlive);

	// DOORS, SWITCHES AND CONSOLES BY HAND (the world positions just tracked).
	UpdateUseByHand(s, pShell, pWM, bDown, bAlive && !bRiding);

	// THE WRIST DISPLAY.
	UpdateWrist(s, pStats, bAlive);
	UpdateGunAmmo(s, pWM, pStats, bAlive && !bRiding);

	// THE SUNGLASSES, at the eyes.
	UpdateGlasses(s, pWM, bAlive && !bRiding, bDown[1]);

	// TWO HANDS ON A LONG GUN. The off hand's grip closing in front of the gun
	// hand, near the line the gun points along, takes the front of the gun:
	// from then until that grip opens the gun aims from the gun hand to the off
	// hand, as a rifle held in two hands does, steadier, and turned by both
	// arms. The gun hand keeps its roll. Rifles, SMGs, the shotgun and the
	// launchers (the long-gun holster's list); a pistol's support hand is the
	// look it always was. The grip is taken, so it does not also run.
	{
		const bool bLong = s_bTwoHand && bAlive && !bRiding && CategoryOf(nCurW) == CAT_LONG
						   && !pWM->IsDisabled() && s.Hands[0].nActive && s.Hands[1].nActive;
		const float r[3] = { s.Hands[0].fPosX - s.Hands[1].fPosX, s.Hands[0].fPosY - s.Hands[1].fPosY,
							 s.Hands[0].fPosZ - s.Hands[1].fPosZ };
		const float fDist = Len3(r);
		const bool bOffGrip = s.Hands[0].nActive && ((s.Hands[0].nButtons & VRBTN_GRIP) != 0 || s.Hands[0].fGrip > 0.5f);
		if (!s_bTwoHandOn)
		{
			if (bLong && bDown[0] && nSlotOf[0] < 0 && !s_h[0].bTaken)
			{
				float f[3]; HandForward(s.Hands[1], f);
				const float fAlong = r[0] * f[0] + r[1] * f[1] + r[2] * f[2];
				const float px = r[0] - f[0] * fAlong, py = r[1] - f[1] * fAlong, pz = r[2] - f[2] * fAlong;
				const float fOff = (float)sqrt(px * px + py * py + pz * pz);
				if (fAlong > GetConsoleFloat("VRTwoHandMinAhead", 0.10f) && fDist < GetConsoleFloat("VRTwoHandReach", 0.65f)
					&& fOff < GetConsoleFloat("VRTwoHandOffLine", 0.20f))
				{
					s_bTwoHandOn = true;
					s_h[0].bTaken = true;
					Buzz(0, 0.25f, 18.0f);
					VRLog::Msg("VRTwoHand: the off hand took the %s's front, %.2f m ahead and %.2f m off its line",
						WeaponName(nCurW), fAlong, fOff);
				}
			}
		}
		else if (!bLong || !bOffGrip || fDist > 0.85f)
		{
			s_bTwoHandOn = false;
			VRLog::Msg("VRTwoHand: let go (%s)", !bLong ? "no long gun" : !bOffGrip ? "the grip opened" : "the hands too far apart");
		}
		if (s_bTwoHandOn && fDist > 0.05f)
		{
			// The host's own angles for a direction (HandForward, inverted):
			// forward (-sin y cos p, sin p, -cos y cos p).
			const float d[3] = { r[0] / fDist, r[1] / fDist, r[2] / fDist };
			const float fYaw = (float)atan2(-d[0], -d[2]) * 57.29578f;
			const float fPitch = (float)asin(d[1] < -1.0f ? -1.0f : d[1] > 1.0f ? 1.0f : d[1]) * 57.29578f;
			static int s_nSaid = 0;
			if ((s_nSaid++ % 90) == 0)
				VRLog::Msg("VRTwoHand: aiming yaw %.1f pitch %.1f (the gun hand alone: yaw %.1f pitch %.1f)",
					fYaw, fPitch, s.Hands[1].fYawDeg, s.Hands[1].fPitchDeg);
			VRShared::OverrideGunAim(fYaw, fPitch);
		}
	}

	// PASS THE GUN, then its WEIGHT (after the two hands, so it trails the aim
	// they make).
	UpdatePass(s, nCurW, bAlive && !bRiding && !pWM->IsDisabled(), bDown[0], nSlotOf[0]);
	UpdateWeight(s, nCurW, bAlive && !bRiding && !pWM->IsDisabled());
}

void SetBodyState(bool bOnLadder, bool bInWater)
{
	s_bOnLadder = bOnLadder;
	s_bInWater = bInWater;
}

int TakeBodyPush(float* pfClimbVy, LTVector* pvSwimAdd)
{
	int n = 0;
	if (s_bClimbing && VRShared::IsLive()) { *pfClimbVy = s_fClimbVy; n |= 1; }
	if (s_bSwimPush && VRShared::IsLive()) { *pvSwimAdd = s_vSwimAdd; n |= 2; }
	s_vSwimAdd.Init(0.0f, 0.0f, 0.0f);
	s_bSwimPush = false;
	return n;
}

bool GunPassed()
{
	return s_bPassGun && s_bPassed;
}

bool NoteHit(const LTVector& vFrom, float fStrength, bool bArmour)
{
	LTVector v = vFrom;
	const float fMag = v.Mag();
	if (fMag < 0.0001f) return false;
	v = v * (1.0f / fMag);
	// straight down or up (a fall, a floor burning): there is no side to point at
	LTVector vEye, vR, vU, vF;
	if (!CameraFrame(vEye, vR, vU, vF)) return false;
	LTVector vFlat = v - vU * v.Dot(vU);
	if (vFlat.Mag() < 0.35f) return false;
	vFlat.Norm();
	if (s_nHits == 3) { s_Hits[0] = s_Hits[1]; s_Hits[1] = s_Hits[2]; s_nHits = 2; }
	Hit& h = s_Hits[s_nHits++];
	h.vFrom = vFlat;
	h.tAt = NowSec();
	h.fK = fStrength < 0.0f ? 0.0f : (fStrength > 1.0f ? 1.0f : fStrength);
	h.bArmour = bArmour;
	return true;
}

void Kick(int nWeaponId, float fDeg)
{
	if (s_nWeight <= 0 || fDeg <= 0.0f || WeightOf(nWeaponId) <= 0.0f) return;
	s_fKick += fDeg * ((s_nWeight >= 2) ? 1.0f : 0.6f);
	if (s_fKick > 12.0f) s_fKick = 12.0f;
	static int s_nSaid = 0;
	if (s_nSaid++ < 12)
		VRLog::Msg("VRGunWeight: the %s kicks %.1f deg (the game's %.1f, %s)", WeaponName(nWeaponId), s_fKick, fDeg,
			s_nWeight >= 2 ? "heavy" : "light");
}

bool TwoHanded()
{
	return s_bTwoHand && s_bTwoHandOn;
}

float SlideBack() { return s_fSlideBack; }
bool  MagOut()    { return s_bMagOut; }

bool RackBlocksFire(CWeaponModel* pWM)
{
	return s_bNeedRack && s_bRack && pWM && pWM->GetWeaponId() == s_nRackWeapon && ManualReloadFor(pWM);
}

bool GlassesBlockFire(CWeaponModel* pWM)
{
	return s_bGlasses && IsSunglasses(pWM) && !s_bGlassesOn;
}

bool GlassesWorn()
{
	return s_bGlasses && s_bGlassesOn;
}

// --- THROWN BY HAND ----------------------------------------------------------
// The coin and the lipsticks are the player's throwables. With VRThrowByHand the
// trigger READIES a throw instead of firing, and letting it go throws along the
// way the hand is moving at that moment, as fast as the hand was moving: a hand
// at VRThrowFullSpeed (4 m/s, a firm overarm throw) throws at the game's own
// speed for that item, a harder one up to 1.5 times it, a lob down to 0.3. A
// hand let go slower than VRThrowMinSpeed (1 m/s) has not thrown, nothing
// leaves it. The speed travels to the server with the fire message, which uses
// the game's own velocity override (the one its AI grenade throws use).
static bool IsThrowable(CWeaponModel* pWM)
{
	AMMO* pA = pWM ? pWM->GetAmmo() : LTNULL;
	if (!pA || pA->eType != PROJECTILE) return false;
	char sz[64];
	strncpy(sz, pA->szName, sizeof(sz) - 1); sz[sizeof(sz) - 1] = 0;
	for (char* c = sz; *c; ++c) *c = (char)tolower((unsigned char)*c);
	return strstr(sz, "coin") != LTNULL || strstr(sz, "lipstick") != LTNULL;
}

bool ThrowTrigger(CWeaponModel* pWM, bool bTrigger, bool* pbFire)
{
	*pbFire = false;
	if (!s_bThrow || !IsThrowable(pWM) || pWM->IsDisabled())
	{
		s_nThrowState = 0;
		return false;
	}
	if (s_nThrowState == 3 && (s_bThrowSent || s_tNow - s_tThrowAt > 1.5)) s_nThrowState = 0;
	if (s_nThrowState == 2)
	{
		// Held until the weapon has sent it, the throw animation lets go of
		// the coin about 0.67 s after the fire starts (desk), and never longer
		// than VRThrowHoldSec. What was thrown stays waiting for the fire
		// message a little longer still (TakeThrow).
		if (s_bThrowSent || s_tNow - s_tThrowAt > GetConsoleFloat("VRThrowHoldSec", 1.0f))
		{
			if (!s_bThrowSent) VRLog::Msg("VRThrow: the weapon did not fire it within %.1f s", GetConsoleFloat("VRThrowHoldSec", 1.0f));
			s_nThrowState = s_bThrowSent ? 0 : 3;	// 3: no longer held, still waiting to be sent
		}
		else *pbFire = true;
		return true;
	}
	// THE FASTEST MOMENT OF THE LAST 100 MS, speed AND direction: a hand is
	// already slowing, or stopped, when the fingers open, so neither can be
	// read at the release itself (desk: a 5.7 m/s swing let go 20 ms after it
	// ended read 0 m/s there).
	static double s_tSwing[12]; static float s_vSwing[12][3]; static float s_fSwing[12];
	static int s_nSwing = 0;
	if (s_nThrowState == 1 || bTrigger)
	{
		for (int i = 11; i > 0; --i)
		{
			s_tSwing[i] = s_tSwing[i - 1]; s_fSwing[i] = s_fSwing[i - 1];
			for (int a = 0; a < 3; ++a) s_vSwing[i][a] = s_vSwing[i - 1][a];
		}
		s_tSwing[0] = s_tNow; s_fSwing[0] = s_h[1].fSpeed;
		for (int a = 0; a < 3; ++a) s_vSwing[0][a] = s_h[1].v[a];
		if (s_nSwing < 12) ++s_nSwing;
	}
	if (bTrigger)
	{
		if (s_nThrowState == 0)
		{
			s_nThrowState = 1;
			VRLog::Msg("VRThrow: readied");
		}
		return true;
	}
	if (s_nThrowState == 1)
	{
		int nBest = -1;
		for (int i = 0; i < s_nSwing; ++i)
			if (s_tNow - s_tSwing[i] <= 0.10 && (nBest < 0 || s_fSwing[i] > s_fSwing[nBest])) nBest = i;
		const float fSpeed = (nBest >= 0) ? s_fSwing[nBest] : 0.0f;
		const int nSwingKept = s_nSwing;
		s_nSwing = 0;
		const float fMin = GetConsoleFloat("VRThrowMinSpeed", 1.0f);
		LTVector vEye, vR, vU, vF;
		if (fSpeed >= fMin && nBest >= 0 && CameraFrame(vEye, vR, vU, vF))
		{
			// THE LAST STRETCH OF THE SWING, NOT ITS ONE FASTEST SAMPLE. A hand
			// moves in an arc, so a single frame's direction can sit well off the
			// line the player meant. The samples of the last VRThrowWindowSec are
			// summed (a fast sample counts for more because it is a longer vector).
			float fSum[3] = { 0.0f, 0.0f, 0.0f };
			const double fWindow = GetConsoleFloat("VRThrowWindowSec", 0.08f);
			for (int i = 0; i < nSwingKept; ++i)
				if (s_tNow - s_tSwing[i] <= fWindow)
					for (int a = 0; a < 3; ++a) fSum[a] += s_vSwing[i][a];
			LTVector d = TrackDirToWorld(fSum, vR, vU, vF);
			if (d.Mag() < 0.0001f) d = TrackDirToWorld(s_vSwing[nBest], vR, vU, vF);
			if (d.Mag() > 0.0001f)
			{
				d.Norm();

				// PEOPLE LOOK AT WHAT THEY THROW AT. A throw within
				// VRThrowAssistDeg of the view is pulled that share of the way to
				// it, across only: how high it goes stays the hand's. A throw well
				// away from the view is left exactly as it was thrown.
				const float fAssist = GetConsoleFloat("VRThrowAssist", 0.6f);
				// The camera object here is the body's yaw, not the head: the view
				// the player is shown is kept by the shell.
				LTVector vLook = vF;
				{
					LTVector vVP, vLU, vLR, vLF; LTRotation rV;
					if (g_pGameClientShell->VRGetViewRay(vVP, rV))
					{
						g_pLTClient->GetRotationVectors(&rV, &vLU, &vLR, &vLF);
						vLook = vLF;
					}
				}
				LTVector fl(d.x, 0.0f, d.z), vw(vLook.x, 0.0f, vLook.z);
				const float fFlat = fl.Mag();
				if (fAssist > 0.0f && fFlat > 0.05f && vw.Mag() > 0.05f)
				{
					LTVector fn = fl; fn.Norm(); vw.Norm();
					float fDot = fn.Dot(vw);
					if (fDot > 1.0f) fDot = 1.0f;
					if (fDot < -1.0f) fDot = -1.0f;
					if ((float)acos(fDot) * 57.29578f <= GetConsoleFloat("VRThrowAssistDeg", 30.0f))
					{
						LTVector mix = fn * (1.0f - fAssist) + vw * fAssist;
						mix.Norm();
						d.x = mix.x * fFlat;
						d.z = mix.z * fFlat;
						d.Norm();
					}
				}
				s_vThrowDir = d;
				s_fThrowSpeed = fSpeed;
				s_nThrowState = 2;
				s_tThrowAt = s_tNow;
				s_bThrowSent = false;
				*pbFire = true;
				VRLog::Msg("VRThrow: let go at %.1f m/s - thrown; hand moving (%.2f %.2f %.2f) in tracking space,"
					" camera forward (%.2f %.2f %.2f) right (%.2f %.2f %.2f)", fSpeed,
					s_vSwing[nBest][0], s_vSwing[nBest][1], s_vSwing[nBest][2], vF.x, vF.y, vF.z, vR.x, vR.y, vR.z);
				return true;
			}
		}
		VRLog::Msg("VRThrow: let go at %.1f m/s - too slow, nothing thrown (VRThrowMinSpeed %.1f)", fSpeed, fMin);
		s_nThrowState = 0;
	}
	return true;
}

bool TakeThrow(CWeaponModel* pWM, LTVector* pDir, float* pfVelocity)
{
	if ((s_nThrowState != 2 && s_nThrowState != 3) || s_bThrowSent || !IsThrowable(pWM)) return false;
	if (s_tNow - s_tThrowAt > 1.5) { s_nThrowState = 0; return false; }
	AMMO* pA = pWM->GetAmmo();
	const float fBase = (pA && pA->pProjectileFX) ? (float)pA->pProjectileFX->nVelocity : 0.0f;
	float k = s_fThrowSpeed / GetConsoleFloat("VRThrowFullSpeed", 4.0f);
	if (k < 0.3f) k = 0.3f;
	if (k > 1.5f) k = 1.5f;
	*pDir = s_vThrowDir;
	*pfVelocity = fBase * k;
	// THROWN THINGS CARRY YOUR RUN (house rule 23.4). The game's projectile flies at
	// its own speed along the aim and never adds the thrower's motion, so a coin
	// thrown forward while running left the hand slower than the player. The
	// player's own velocity goes on AFTER the strength above, not scaled by it:
	// running forward adds, running backward takes away.
	LTVector vCarry(0.0f, 0.0f, 0.0f);
	if (GetConsoleFloat("VRThrowCarryRun", 1.0f) > 0.0f && g_pGameClientShell && g_pGameClientShell->GetMoveMgr())
		vCarry = g_pGameClientShell->GetMoveMgr()->GetVelocity();
	LTVector vSum = s_vThrowDir * (*pfVelocity) + vCarry;
	const float fSum = vSum.Mag();
	if (fSum > 1.0f && *pfVelocity > 0.0f)
	{
		*pDir = vSum / fSum;
		*pfVelocity = fSum;
	}
	s_bThrowSent = true;
	if (s_nThrowState == 3) s_nThrowState = 0;
	VRLog::Msg("VRThrow: %s sent at %.0f units/s (%.2f of its own %.0f, plus the run %.0f), toward (%.2f %.2f %.2f)",
		pA ? pA->szName : "?", *pfVelocity, k, fBase, vCarry.Mag(), pDir->x, pDir->y, pDir->z);
	return true;
}

// THE SHOULDER RIG'S LEATHER (his tan, 30 Dec 2026): the holster and the pouch
// from the Features layer's mesh (holgear.gdm, its piece 1 the holster and 2 the
// pouch, variant 1 the Leftorium's), placed in the body's frame (the neck at the
// origin, x to the body's right, y up, -z ahead) as the slots are, and handed to
// the renderer with Cate's hands as one more world-space run each. The straps
// (piece 0) are left out: with no body drawn they float and cover the gun. Its
// texture has the light baked in; the renderer still dims it with the room.
namespace
{
	struct RigPiece { int nPiece, nVariant; std::vector<float> v; std::vector<unsigned> idx; };
	std::vector<RigPiece> s_Rig;
	bool s_bRigTried = false, s_bRigOk = false;
	const char* const kRigMesh = "gdh\\holgear_rig.gdm";
	const char* const kRigTex  = "gdh\\holgear_rig.tga";

	bool LoadRig()
	{
		FILE* f = fopen(kRigMesh, "rb");
		if (!f) { VRLog::Msg("VRHolster: no %s - the shoulder rig's leather is not drawn", kRigMesh); return false; }
		std::vector<unsigned char> b;
		fseek(f, 0, SEEK_END); const long n = ftell(f); fseek(f, 0, SEEK_SET);
		if (n > 0 && n < 64 * 1024 * 1024) { b.resize((size_t)n); if (fread(&b[0], 1, b.size(), f) != b.size()) b.clear(); }
		fclose(f);
		const size_t kHead = 144;
		uint32_t u = 0;
		if (b.size() < kHead || memcmp(&b[0], "GODGEAR1", 8) || (memcpy(&u, &b[8], 4), u) != 2)
		{ VRLog::Msg("VRHolster: %s is not a gear mesh (version 2)", kRigMesh); return false; }
		uint32_t np = 0; memcpy(&np, &b[12], 4);
		size_t at = kHead;
		for (uint32_t i = 0; i < np && i < 16; ++i)
		{
			uint32_t h[4];
			if (b.size() - at < 16) return false;
			memcpy(h, &b[at], 16); at += 16;
			const size_t nvB = (size_t)h[2] * 32, niB = (size_t)h[3] * 4;
			if (h[2] == 0 || h[3] % 3 || b.size() - at < nvB + niB) return false;
			RigPiece pc; pc.nPiece = (int)h[0]; pc.nVariant = (int)h[1];
			pc.v.resize((size_t)h[2] * 8); memcpy(&pc.v[0], &b[at], nvB); at += nvB;
			pc.idx.resize(h[3]); memcpy(&pc.idx[0], &b[at], niB); at += niB;
			for (size_t k = 0; k < pc.idx.size(); ++k) if (pc.idx[k] >= h[2]) return false;
			if (pc.nPiece == 1 || pc.nPiece == 2) s_Rig.push_back(pc);	// the holster, the pouch
		}
		VRLog::Msg("VRHolster: the shoulder rig's leather loaded (%u pieces kept of %u)", (unsigned)s_Rig.size(), np);
		return !s_Rig.empty();
	}
}

void AddRigToHands(VRHandsFrame& f)
{
	if (!s_bRig || !s_bBodyInit || !VRShared::IsLive()) return;
	if (GetConsoleFloat("VRRigShow", 1.0f) <= 0.0f) return;
	if (!s_bRigTried) { s_bRigTried = true; s_bRigOk = LoadRig(); }
	if (!s_bRigOk) return;
	LTVector vEye, vR, vU, vF;
	if (!CameraFrame(vEye, vR, vU, vF)) return;
	const VRSharedState& s = VRShared::State();
	const int nVariant = VRShared::SwapHands() ? 1 : 0;
	const float b = s_fBodyYawDeg * kD2R;
	const float fx = -(float)sin(b), fz = -(float)cos(b);	// the body's ahead, in tracking
	const float rx =  (float)cos(b), rz = -(float)sin(b);	// its right
	for (size_t i = 0; i < s_Rig.size(); ++i)
	{
		const RigPiece& pc = s_Rig[i];
		if (pc.nVariant != nVariant) continue;
		// both pieces, as the rig is worn (VRRigPouchAlways 0: the pouch only with manual reload)
		if (pc.nPiece == 2 && !s_bManual && GetConsoleFloat("VRRigPouchAlways", 1.0f) <= 0.0f) continue;
		if (f.nRuns >= VRHANDS_MAX_RUNS) return;
		const uint32_t nNeed = (uint32_t)pc.idx.size();
		if (f.nVerts + nNeed > VRHANDS_MAX_VERTS)
		{
			static int s_nNoRoom = 0;
			if (s_nNoRoom++ < 3)
				VRLog::Msg("VRHolster: the rig's piece %d (%u vertices) does not fit the %u left", pc.nPiece, nNeed,
					(unsigned)(VRHANDS_MAX_VERTS - f.nVerts));
			continue;
		}
		VRHandRun& run = f.runs[f.nRuns];
		VRHandVert* o = f.verts + f.nVerts;
		LTVector vSum(0.0f, 0.0f, 0.0f);
		for (uint32_t k = 0; k < nNeed; ++k)
		{
			const float* v = &pc.v[(size_t)pc.idx[k] * 8];
			// body (x right, y up, -z ahead) to tracking, from the neck
			const float t[3] = { s_vNeck[0] + rx * v[0] + fx * (-v[2]),
								 s_vNeck[1] + v[1],
								 s_vNeck[2] + rz * v[0] + fz * (-v[2]) };
			const float nT[3] = { rx * v[3] + fx * (-v[5]), v[4], rz * v[3] + fz * (-v[5]) };
			const LTVector w = TrackToWorld(s, t, vEye, vR, vU, vF);
			const LTVector nw = TrackDirToWorld(nT, vR, vU, vF);
			o[k].fPos[0] = w.x; o[k].fPos[1] = w.y; o[k].fPos[2] = w.z;
			o[k].fNrm[0] = nw.x; o[k].fNrm[1] = nw.y; o[k].fNrm[2] = nw.z;
			o[k].fUV[0] = v[6]; o[k].fUV[1] = 1.0f - v[7];	// the file's v counts from the image's bottom row
			vSum += w;
		}
		const LTVector c = vSum / (float)nNeed;
		run.fLightAt[0] = c.x; run.fLightAt[1] = c.y; run.fLightAt[2] = c.z;
		strncpy(run.szTex, kRigTex, sizeof(run.szTex) - 1); run.szTex[sizeof(run.szTex) - 1] = 0;
		run.nStart = f.nVerts; run.nCount = nNeed;
		f.nVerts += nNeed; ++f.nRuns;
		static int s_nSaid = 0;
		if (s_nSaid < 4)
		{
			++s_nSaid;
			VRLog::Msg("VRHolster: the rig's %s drawn (%s), %u vertices, at (%.0f %.0f %.0f), eye (%.0f %.0f %.0f)",
				pc.nPiece == 1 ? "holster" : "pouch", nVariant ? "Leftorium" : "right-handed", nNeed, c.x, c.y, c.z, vEye.x, vEye.y, vEye.z);
		}
	}
}

// A ROOM point (tracking space, metres) in the WORLD, from the real eye, as the hands are drawn.
bool RoomToWorld(const float* p, LTVector& vOut)
{
	LTVector vEye, vR, vU, vF;
	if (!p || !VRShared::IsLive() || !CameraFrame(vEye, vR, vU, vF)) return false;
	vOut = TrackToWorld(VRShared::State(), p, vEye, vR, vU, vF);
	return true;
}

// A ROOM direction in the WORLD (not normalised beyond what it was).
LTVector RoomDirToWorld(const float* d)
{
	LTVector vEye, vR, vU, vF;
	if (!d || !CameraFrame(vEye, vR, vU, vF)) return LTVector(0.0f, 0.0f, 0.0f);
	return TrackDirToWorld(d, vR, vU, vF);
}

}	// namespace VRPhysical
