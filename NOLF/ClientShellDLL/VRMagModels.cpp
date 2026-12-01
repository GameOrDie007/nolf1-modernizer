// VRMagModels.cpp: see VRMagModels.h.

#include "stdafx.h"
#include "VRMagModels.h"
#include "VRGunParts.h"
#include "VRWeaponVar.h"
#include "VRLog.h"
#include "WeaponMgr.h"

namespace VRMagModels
{
namespace
{
	const int kParts = 6;
	const int kWeapons = 256;
	const int kSlots = 8;		// VRPhysical's kMags

	// The frame (right, up, forward) as a matrix's columns.
	void FrameMatrix(const LTVector* ax, LTMatrix& m)
	{
		m.Identity();
		for (int r = 0; r < 3; ++r)
		{
			m.m[r][0] = (&ax[0].x)[r];
			m.m[r][1] = (&ax[1].x)[r];
			m.m[r][2] = (&ax[2].x)[r];
		}
	}
	LTVector Mul(const LTMatrix& m, const LTVector& v)
	{
		return LTVector(m.m[0][0] * v.x + m.m[0][1] * v.y + m.m[0][2] * v.z,
						m.m[1][0] * v.x + m.m[1][1] * v.y + m.m[1][2] * v.z,
						m.m[2][0] * v.x + m.m[2][1] * v.y + m.m[2][2] * v.z);
	}
	// a * b, rotation parts only
	LTMatrix Mul3(const LTMatrix& a, const LTMatrix& b)
	{
		LTMatrix o; o.Identity();
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c)
				o.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c];
		return o;
	}
	LTMatrix Transpose3(const LTMatrix& a)
	{
		LTMatrix o; o.Identity();
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c)
				o.m[r][c] = a.m[c][r];
		return o;
	}

	// THIS FRAME'S NOTES of the drawn gun's magazine, as the engine placed it.
	struct Notes
	{
		int			nWeapon;
		int			n;
		unsigned	ord[kParts];
		int			part[kParts];
		LTVector	P[kParts];
		LTMatrix	W[kParts];
		float		fScale;
		LTMatrix	G;			// the gun hand's frame when noted
		bool		bG;
	};
	Notes s_notes;

	// THE SHAPE of a gun's magazine against the gun hand: each part turned and
	// placed about the magazine's middle, in world units at the gun's scale.
	struct Shape
	{
		bool		bValid;
		int			n;
		unsigned	ord[kParts];
		LTMatrix	R[kParts];
		LTVector	L[kParts];
		float		fScale;
		float		fThin;		// world
		LTVector	vMid;		// world, the frame it was last seen
		long		nSeen;		// frame number
	};
	Shape s_shape[kWeapons];
	long  s_nFrame = 0;

	LTMatrix s_mGunHand;
	bool     s_bGunHand = false;
	bool     s_bHeld = false;
	LTVector s_vHeldMid;
	LTMatrix s_mHeld;

	struct Dropped
	{
		HOBJECT		h;
		int			nWeapon;
		LTVector	vMid;
		LTMatrix	mAx;
		float		fShrink;
	};
	Dropped s_drop[kSlots];

	const Shape* ShapeFor(int nWeapon)
	{
		if (nWeapon < 0 || nWeapon >= kWeapons || !s_shape[nWeapon].bValid) return 0;
		return &s_shape[nWeapon];
	}

	bool Place(const Shape& sh, unsigned nOrdinal, const LTVector& vMid, const LTMatrix& mAx, float k,
			   LTVector& vPos, LTMatrix& mRot)
	{
		for (int j = 0; j < sh.n; ++j)
			if (sh.ord[j] == nOrdinal)
			{
				vPos = vMid + Mul(mAx, sh.L[j]) * k;
				mRot = Mul3(mAx, sh.R[j]);
				return true;
			}
		return false;
	}
}

void SetGunHand(const LTVector ax[3])
{
	FrameMatrix(ax, s_mGunHand);
	s_bGunHand = true;
}

void SetHeld(bool bHeld, const LTVector& vMid, const LTVector* ax)
{
	s_bHeld = bHeld && ax;
	if (!s_bHeld) return;
	s_vHeldMid = vMid;
	FrameMatrix(ax, s_mHeld);
}

void BeginFrame()
{
	++s_nFrame;
	Notes& nt = s_notes;
	if (nt.n > 0 && nt.bG && nt.nWeapon >= 0 && nt.nWeapon < kWeapons)
	{
		char szSlug[64] = "";
		VRWeaponSlugForId(nt.nWeapon, szSlug, sizeof(szSlug));
		float afMid[3] = { 0, 0, 0 }, fThin = 0.0f;
		bool bAverage = false;
		VRGunParts::MagShape(szSlug, afMid, &fThin, &bAverage);
		// The middle: from part 0 and the measured offset, or the mean of loose rounds.
		LTVector vMid(0.0f, 0.0f, 0.0f);
		bool bMid = false;
		if (bAverage)
		{
			for (int j = 0; j < nt.n; ++j) vMid += nt.P[j];
			vMid = vMid / (float)nt.n;
			bMid = true;
		}
		else
			for (int j = 0; j < nt.n; ++j)
				if (nt.part[j] == 0)
				{
					vMid = nt.P[j] + Mul(nt.W[j], LTVector(afMid[0], afMid[1], afMid[2]) * nt.fScale);
					bMid = true;
				}
		if (bMid)
		{
			Shape& sh = s_shape[nt.nWeapon];
			const bool bWas = sh.bValid;
			const LTMatrix GT = Transpose3(nt.G);
			sh.n = nt.n;
			for (int j = 0; j < nt.n; ++j)
			{
				sh.ord[j] = nt.ord[j];
				sh.R[j] = Mul3(GT, nt.W[j]);
				sh.L[j] = Mul(GT, nt.P[j] - vMid);
			}
			sh.fScale = nt.fScale;
			sh.fThin = fThin * nt.fScale;
			sh.vMid = vMid;
			sh.nSeen = s_nFrame - 1;
			sh.bValid = true;
			if (!bWas)
				VRLog::Msg("VRMagModels: the %s's own magazine, %d part%s, %.1f world units thick - drawn in the"
						   " hand and when dropped", szSlug, nt.n, nt.n == 1 ? "" : "s", sh.fThin * 2.0f);
		}
	}
	nt.n = 0;
	nt.bG = false;
	nt.nWeapon = -1;
}

void NoteGunPart(int nWeapon, int nPart, unsigned nOrdinal, const LTVector& vPos, const LTMatrix& mRot, float fScale)
{
	Notes& nt = s_notes;
	if (nt.nWeapon != nWeapon) { nt.n = 0; nt.nWeapon = nWeapon; }
	if (nt.n >= kParts) return;
	for (int j = 0; j < nt.n; ++j)
		if (nt.ord[j] == nOrdinal) return;
	nt.ord[nt.n] = nOrdinal;
	nt.part[nt.n] = nPart;
	nt.P[nt.n] = vPos;
	nt.W[nt.n] = mRot;
	++nt.n;
	nt.fScale = fScale;
	nt.G = s_mGunHand;
	nt.bG = s_bGunHand;
}

bool HeldPlace(int nWeapon, unsigned nOrdinal, LTVector& vPos, LTMatrix& mRot)
{
	const Shape* sh = ShapeFor(nWeapon);
	if (!s_bHeld || !sh) return false;
	return Place(*sh, nOrdinal, s_vHeldMid, s_mHeld, 1.0f, vPos, mRot);
}

bool HaveShape(int nWeapon)
{
	return ShapeFor(nWeapon) != 0;
}

bool GunMid(int nWeapon, LTVector& vMid)
{
	const Shape* sh = ShapeFor(nWeapon);
	if (!sh || s_nFrame - sh->nSeen > 3) return false;
	vMid = sh->vMid;
	return true;
}

float Thin(int nWeapon)
{
	const Shape* sh = ShapeFor(nWeapon);
	return sh ? sh->fThin : 0.0f;
}

bool Show(int nSlot, int nWeapon, const LTVector& vMid, const LTVector* ax, float fShrink)
{
	if (nSlot < 0 || nSlot >= kSlots || !ax) return false;
	const Shape* sh = ShapeFor(nWeapon);
	WEAPON* pW = (sh && g_pWeaponMgr) ? g_pWeaponMgr->GetWeapon((uint8)nWeapon) : LTNULL;
	if (!pW || !pW->szPVModel[0] || strcmp(pW->szPVSkin, "Hands") == 0) { Hide(nSlot); return false; }
	Dropped& d = s_drop[nSlot];
	if (d.h && d.nWeapon != nWeapon) Hide(nSlot);
	if (!d.h)
	{
		ObjectCreateStruct cs;
		INIT_OBJECTCREATESTRUCT(cs);
		cs.m_ObjectType = OT_MODEL;
		SAFE_STRCPY(cs.m_Filename, pW->szPVModel);
		SAFE_STRCPY(cs.m_SkinNames[0], pW->szPVSkin);
		cs.m_Flags = FLAG_VISIBLE;
		cs.m_Pos = vMid;
		d.h = g_pLTClient->CreateObject(&cs);
		d.nWeapon = nWeapon;
		static int s_nSaid = 0;
		if (s_nSaid++ < 6 || !d.h)
			VRLog::Msg("VRMagModels: dropped magazine %d %s (%s)", nSlot, d.h ? "drawn from" : "COULD NOT CREATE",
					   pW->szPVModel);
		if (!d.h) return false;
		// Still: the gun's own animations carry sound keys, and only the
		// magazine's nodes are drawn, placed here, so nothing needs to move.
		LTAnimTracker* pTr = LTNULL;
		if (g_pLTClient->GetModelLT()->GetMainTracker(d.h, pTr) == LT_OK && pTr)
			g_pLTClient->GetModelLT()->SetPlaying(pTr, LTFALSE);
	}
	d.vMid = vMid;
	FrameMatrix(ax, d.mAx);
	d.fShrink = fShrink;
	g_pLTClient->SetObjectPos(d.h, const_cast<LTVector*>(&vMid));
	return true;
}

void Hide(int nSlot)
{
	if (nSlot < 0 || nSlot >= kSlots) return;
	Dropped& d = s_drop[nSlot];
	if (d.h) g_pLTClient->DeleteObject(d.h);
	d.h = LTNULL;
	d.nWeapon = -1;
}

void Forget()
{
	for (int i = 0; i < kSlots; ++i) { s_drop[i].h = LTNULL; s_drop[i].nWeapon = -1; }
	s_bHeld = false;
}

bool IsOurs(HOBJECT h, float* pfScale)
{
	if (!h) return false;
	for (int i = 0; i < kSlots; ++i)
		if (s_drop[i].h == h)
		{
			const Shape* sh = ShapeFor(s_drop[i].nWeapon);
			if (pfScale) *pfScale = sh ? sh->fScale * s_drop[i].fShrink : 0.0f;
			return true;
		}
	return false;
}

bool DroppedMid(HOBJECT h, LTVector& vMid)
{
	for (int i = 0; i < kSlots; ++i)
		if (s_drop[i].h == h) { vMid = s_drop[i].vMid; return true; }
	return false;
}

bool DroppedPlace(HOBJECT h, unsigned nOrdinal, LTVector& vPos, LTMatrix& mRot)
{
	for (int i = 0; i < kSlots; ++i)
		if (s_drop[i].h == h)
		{
			const Shape* sh = ShapeFor(s_drop[i].nWeapon);
			if (!sh) return false;
			return Place(*sh, nOrdinal, s_drop[i].vMid, s_drop[i].mAx, s_drop[i].fShrink, vPos, mRot);
		}
	return false;
}

}	// namespace VRMagModels
