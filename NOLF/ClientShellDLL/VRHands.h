// VRHands.h: Game Or Die Hands in NOLF VR: Cate's own articulated hands, drawn at the controllers.
//
// Our hand model (the Game Or Die Hands project's hand, reshaped into a woman's hand, CC0-based,
// ours, shipped in game\gdh\) is posed every frame from the trigger, grip and touch sensors, and
// placed:
//   - on the gun hand, where the view weapon's OWN right hand holds the gun (a fit of our wrist,
//     thumb base and knuckles onto the model's wristR/thumbR1/pointerR1/... nodes), so the gun stays
//     exactly where the port already puts it and our hand wraps it;
//   - otherwise at the controller's palm (the grip pose), with the fit the hands viewer settled.
// It is skinned here and handed to the renderer as world-space triangles (R3D_PublishHands).
// Behind VRCateHands (default 0); with it off nothing here runs and nothing is published
// but an empty frame.
#pragma once

#include "ltbasedefs.h"

struct VRModelFrame;

// VRCateHands on, and Cate's hand files loaded. Read by the publish path to stop drawing the
// view weapon's own mirrored support hand while ours are drawn.
bool VRHands_On();

// THE CUFFS' SCREENS. Each glove ends in an open cuff; its flat end is a screen. A display
// handed in here (0 the off hand, 1 the gun hand) is drawn on it this frame, upright to the
// eyes and fading in as the cuff turns toward them, placed with the hand itself so it cannot
// trail it. True when the hands are drawn and their cuffs were found (else place it yourself).
bool VRHands_CuffReady();
// pDiscRGB: the cuff's disc colour behind it (0..1), the surface's own background.
// nBar: the ring round the cuff's edge, per mille, in pRingRGB (-1 or no colour: no ring).
// pDimRGB: the ring's empty part (none: a neutral grey). The game's own bar art has one.
void VRHands_CuffScreen(int nHand, HSURFACE hSurf, int nW, int nH, const float* pDiscRGB,
						int nBar = -1, const float* pRingRGB = 0, const float* pDimRGB = 0);

// Once a frame, from the model publish, after the frame is complete and before it is handed over.
//   nViewInst       the view weapon's index in f.inst, or -1
//   hViewWeapon     the view weapon object (for its node names), or LTNULL
//   vEye, vCamR/U/F the camera position and the BODY's basis the gun is placed in
//   fGunUnits       world units per metre of the gun's placement (VRViewModelScale x VRHandPosScale)
//   bShow           false in menus, cards, on a vehicle: publish nothing
// HOLDS FROM THE HOLD EDITOR: gdh\nolf_grips.txt names, per weapon (its slug, VRWeaponVar.h) and for the
// torch ("flashlight"), the pose the hand takes round it and where the hand sits, in the controller's aim
// frame measured from the palm. A weapon with no line keeps the hand at the palm as before. VRHandsHolds 0
// turns them all off.
// THE CAPTURE that feeds the editor (debug builds, VRHoldCapture): the item as drawn this frame - its nodes
// and the hand round it - written to holdcap\<slug>.txt. Role 1 the gun hand, 0 the off hand (the torch).
void VRHands_RequestCapture(const char* pszSlug, int nRole, const char* pszModel, const char* pszSkin);
int  VRHands_CaptureState();	// 0 nothing asked, 1 waiting for the item to be in the hand, 2 written, -1 failed

void VRHands_Publish(const VRModelFrame& f, int nViewInst, HLOCALOBJ hViewWeapon,
					 const LTVector& vEye, const LTVector& vCamR, const LTVector& vCamU,
					 const LTVector& vCamF, float fGunUnits, bool bShow);
