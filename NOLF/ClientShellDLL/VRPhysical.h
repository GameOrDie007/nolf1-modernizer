// VRPhysical.h: PHYSICAL PLAY, the game in your hands (VR Options > Physical
// Play). Every part is its own switch, every switch is OFF by default, and
// the button way always stays.
//
//   VRHolsters      Holsters on the body. The gun hand draws by gripping where
//                   a weapon is worn: gun-side hip = sidearm, over the gun-side
//                   shoulder = long gun, off-side chest = gadget, belt front =
//                   coin and lipsticks. Gripping at the slot of the weapon in
//                   the hand puts it away (the fists come out); gripping at a
//                   slot with nothing of its kind stows the weapon in the hand
//                   there, and that slot keeps it.
//   VRManualReload  The reload button ejects the clip (and a clip fired empty
//                   drops by itself). The gun then only dry-fires until the
//                   off hand grips at the ammo pouch (off-side hip) and brings
//                   the clip to the gun.
//   VRSwingMelee    A hand swung fast enough hits the character it passes
//                   through, with the game's own melee damage type and amount,
//                   scaled by where it lands (the skeleton's damage factors)
//                   and by the hand's speed. NOLF's rule stands: people only
//                   go down to a blow to the head they did not see coming.
//   VRWristHud      Health, armor and the clip on the off-hand wrist, in the
//                   game's own HUD font. Turn the wrist to read it.
//   VRRackSlide     With manual reload: a gun fired empty takes its new clip
//                   with the slide (or the action) back, and fires again only
//                   once the off hand grips the gun and pulls it back.
//   VRAmmoOnGun     The clip and the rounds left, on a small plate beside the
//                   gun, facing the eyes.
//   VRGlassesToFace The sunglasses (camera, mine detector, infrared) go on
//                   when the hand brings them to the eyes and stay on; the hand
//                   back at the eyes with the grip takes them off. In the hand
//                   and not on, the trigger takes no photo.
//
// THE BODY. Slots hang from a neck point under the head (a neck model, so
// looking down at a holster does not move it), turned by a body yaw that
// follows the head outside +/-45 degrees, the way the drawn body stands.
// Heights are offsets from that neck point; VRHolsterHeight (cm) moves them
// all. The Leftorium mirrors every slot: "gun side" is the hand holding the gun.
//
// HAND SPEED is measured here from the tracked positions (about 33 ms apart,
// never less than 20), so it needs nothing from the host that it does not
// already send. Every event is logged with its numbers so a headset run can be
// read back.

#ifndef _VRPHYSICAL_H_
#define _VRPHYSICAL_H_

#include "ltbasedefs.h"

class CGameClientShell;
class CWeaponModel;
struct WEAPON;
struct AMMO;

struct VRHandsFrame;

namespace VRPhysical
{
	// THE SHOULDER RIG: its holster and pouch added to the hands' frame as more
	// runs, when VRHolsters is on with VRHolsterLayout 1 (VRHands_Publish, before it is sent).
	void	AddRigToHands(VRHandsFrame& f);

	// Once a frame while the controllers drive the game in play (from
	// VRUpdateControllerInput, after VRBinds::Update and before any grip is
	// read). bRiding: on a vehicle, where the grips are the handlebars.
	void	Update(CGameClientShell* pShell, bool bRiding);

	// Not in play (a menu, a load, no controllers): let go of anything held.
	void	Idle();
	// A world was entered (a level or a save): the clips remembered per weapon
	// belong to the last one.
	void	OnWorldEntered();

	// This hand's grip belongs to physical play right now, it closed on a
	// slot or it is carrying a clip, so running, the scope zoom and the
	// support hand leave it alone until it opens. 0 off hand, 1 gun hand.
	bool	GripTaken(int nHand);

	// A room point (tracking space, metres) / direction in the world, from the real eye
	// as the hands are drawn. False with no headset or no camera.
	bool	RoomToWorld(const float* p, LTVector& vOut);
	LTVector RoomDirToWorld(const float* d);

	// MANUAL RELOAD, asked by the weapon.
	// Does it apply to the weapon in hand right now (switch on, VR live, a
	// firearm with a clip, a reload of its own)?
	bool	ManualReloadFor(CWeaponModel* pWM);
	// The reload command: with manual reload in force it ejects the clip and
	// returns true (the game's reload is then not run).
	bool	OnReloadCommand(CWeaponModel* pWM);
	// A clip fired empty drops: called by the weapon when it would reload.
	void	OnClipRanOut(CWeaponModel* pWM);
	// The weapon was just selected: the clip it had when it was put away.
	void	OnSelect(CWeaponModel* pWM);

	// RACK THE SLIDE: a new clip in a gun fired empty, and the slide not yet
	// pulled. The trigger does nothing.
	bool	RackBlocksFire(CWeaponModel* pWM);

	// FOR THE DRAWN GUN: how far back its slide or bolt is, 0 home to 1 fully
	// back (pulled by the off hand, or locked back after firing empty), and
	// whether its own magazine is out (the clip dropped and none in yet).
	float	SlideBack();
	bool	MagOut();

	// The sunglasses are in hand but not at the eyes: the trigger does nothing.
	bool	GlassesBlockFire(CWeaponModel* pWM);
	// They are on: the glasses in the hand are not drawn.
	bool	GlassesWorn();

	// THROWN BY HAND (VRThrowByHand): with the coin or a lipstick in hand the
	// trigger readies and letting go throws. True when it has the trigger;
	// *pbFire is what the fire command should be this frame.
	bool	ThrowTrigger(CWeaponModel* pWM, bool bTrigger, bool* pbFire);
	// The weapon is sending its fire message: the thrown direction and the
	// speed for the server's velocity override (world units per second).
	bool	TakeThrow(CWeaponModel* pWM, LTVector* pDir, float* pfVelocity);

	// TWO HANDS ON A LONG GUN (VRTwoHanded): the off hand holds its front and
	// the gun aims from hand to hand.
	bool	TwoHanded();

	// For the wrist display and the log.
	const char* SlotName(int nSlot);

	// PASS THE GUN (VRPassGun): the off hand took the gun, so the gun hand is
	// the other one from the Leftorium's for now. Read where the Leftorium is
	// applied (GameClientShell), which flips the hands for everything.
	bool	GunPassed();

	// CLIMBING AND SWIMMING BY HAND (VRClimbByHand, VRSwimByArms), from the
	// move code once a frame: the body's state in, the push out. Bit 1: a hand
	// holds a ladder and the body's vertical speed is *pfClimbVy (world units a
	// second); bit 2: the arms stroked and *pvSwimAdd is added to the velocity.
	void	SetBodyState(bool bOnLadder, bool bInWater);
	int		TakeBodyPush(float* pfClimbVy, LTVector* pvSwimAdd);

	// GUN WEIGHT (VRGunWeight): the game's own kick for a shot, in degrees, as
	// the flat game would pitch the view (FireRecoilPitch x FireRecoilMult). The
	// gun hand takes it instead and brings it back down. Nothing while off.
	void	Kick(int nWeaponId, float fDeg);

	// DAMAGE FROM THE SIDE (VRDamageDir 1, the default): a red slice on a ring
	// in front of the eyes, on the side the hit came from - the top for ahead,
	// the bottom for behind. vFrom is a WORLD direction toward the attacker;
	// fStrength 0..1; bArmour draws it in the game's armour blue. False when the
	// hit has no side to show (straight up or down): keep the full flash then.
	bool	NoteHit(const LTVector& vFrom, float fStrength, bool bArmour);
}

#endif
