// VRNetSmooth.h: OTHER PLAYERS DRAWN SMOOTHLY ONLINE.
//
// Online, where everyone else is comes from the server some 30 to 60 times a
// second, and the engine draws them where the last update put them: in a
// headset at 90 frames a second they move in small steps (two or three frames
// on each spot, then a jump). Here each remote character is drawn one update
// interval behind the newest, moved smoothly between the last two updates
// (position and facing), and whatever hangs on it (the gun in its hands, a
// hat) is carried with it. A jump of more than 3 m (a respawn) is not smoothed.
// Only the picture moves: the game's own idea of where everyone is, hits
// included, is the engine's.
//
// VRNetSmooth 0 turns it off. Never in single player (the server is in the
// same program and moves everyone every frame).

#ifndef _VRNETSMOOTH_H_
#define _VRNETSMOOTH_H_

#include "ltbasedefs.h"

namespace VRNetSmooth
{
	// Top of each publish: forget last frame's placements.
	void	BeginFrame(bool bOnline);
	// A remote character about to be published: smooth it and what hangs on it.
	void	Note(HOBJECT hChar);
	// Where to draw this object instead of where the engine has it: every node
	// at vDraw + D (p - vRaw), turned by D. False: as the engine has it.
	bool	Get(HOBJECT h, LTVector& vRaw, LTVector& vDraw, LTMatrix& mD);
}

#endif
