// VRMagModels.h: THE GUN'S OWN MAGAZINE, in the off hand and on the floor.
//
// Every NOLF gun model with a magazine carries it as a few nodes of its own
// skeleton (VRGunParts.h names them). The magazine's shape is read from the
// drawn gun each frame: where each of its parts sits and how it is turned,
// against the gun hand. Then:
//   - the clip in the off hand is the drawn gun's own magazine parts moved into
//     that hand, turned against it the way they sit against the gun hand;
//   - a dropped magazine is a plain client model of the same gun with every
//     node hidden but the magazine's, placed where the hands' physics has it.
// A gun with no magazine of its own (VRGunParts) keeps the drawn box.

#ifndef _VRMAGMODELS_H_
#define _VRMAGMODELS_H_

#include "ltbasedefs.h"

namespace VRMagModels
{
	// --- from the hands (VRPhysical), each frame -------------------------
	// The gun hand's axes in the world (right, up, forward).
	void	SetGunHand(const LTVector ax[3]);
	// The clip in the off hand: its middle and the off hand's axes, or none.
	void	SetHeld(bool bHeld, const LTVector& vMid, const LTVector* ax);

	// --- the publish ------------------------------------------------------
	// Top of each frame: last frame's notes of the drawn gun become its shape.
	void	BeginFrame();
	// A magazine part of the drawn gun as placed in the world, before anything
	// moves it. fScale is the gun's drawn scale (world per model unit).
	void	NoteGunPart(int nWeapon, int nPart, unsigned nOrdinal, const LTVector& vPos,
						const LTMatrix& mRot, float fScale);
	// While the clip is in the off hand: where this magazine part of the drawn
	// gun goes. False: hide it.
	bool	HeldPlace(int nWeapon, unsigned nOrdinal, LTVector& vPos, LTMatrix& mRot);
	// The drawn gun's magazine has been seen, so it can be drawn instead of a box.
	bool	HaveShape(int nWeapon);
	// Its middle in the world, last frame (to drop it from where it was drawn).
	bool	GunMid(int nWeapon, LTVector& vMid);
	// Half its thinnest size in the world (how high it lies at rest).
	float	Thin(int nWeapon);

	// --- dropped magazines (VRPhysical's slots) -----------------------------
	// Draw slot nSlot as the gun's own magazine. False: no shape, draw a box.
	bool	Show(int nSlot, int nWeapon, const LTVector& vMid, const LTVector* ax, float fShrink);
	void	Hide(int nSlot);
	// The world went: the engine deleted the client objects with it.
	void	Forget();
	// The publish: this object is a dropped magazine (and its drawn scale).
	bool	IsOurs(HOBJECT h, float* pfScale);
	// Its node nOrdinal: where it goes. False: hide it.
	bool	DroppedPlace(HOBJECT h, unsigned nOrdinal, LTVector& vPos, LTMatrix& mRot);
	// The dropped magazine's middle, where the rest of its gun is folded away.
	bool	DroppedMid(HOBJECT h, LTVector& vMid);
}

#endif
