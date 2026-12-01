// VRTable.h: the match on a table (house feature 48, the death view).
//
// Online, a second after the player dies, the level eases out of the eyes
// onto a table in front of them (2 s): the whole map in miniature, about
// 0.8 m across its wider side, 0.55 m ahead and 0.60 m below the eyes, in the
// level's own sky, with a pin over every player in their team's color and
// the killer's pin flashing red. The match goes on down there. At the
// respawn (the trigger, the game's own) it eases back into the new body
// (1.2 s).
//
// While it shows: the walking stick flies round it, the turning stick turns
// it, the turning stick up and down lifts it; hold a grip and the walking
// stick sizes it (life size at most, a quarter of the table at least).
// Kills draw a yellow line with a small buzz in both hands, and a white
// cross stays where each player fell. Look at a pin and press A to ride
// along in that player's eyes; A or B (or his death) brings the table back.
//
// BEHIND THE MENU: online the match keeps running while the menu is open, so
// opening it puts the live match on the same table (0.8 s), with the player's
// own pin taller and turquoise; closing it puts him back (0.8 s). The sticks
// stay the menu's there. VRMatchTablePause 0 turns that half off.
//
// The renderer does the drawing (R3D_PublishTable in d3dstub.ren); this file
// says where the table is. VRMatchTable 0 turns the death view off.

#ifndef VRTABLE_H
#define VRTABLE_H

#include "ltbasedefs.h"

namespace VRTable
{
	// Each frame, after the match's own tick.
	void	Tick();

	// MID_PLAYER_FRAGGED, multiplayer: a yellow line from killer to victim
	// (5 s) and a white cross where the victim fell (a minute).
	void	OnKill(uint32 nVictim, uint32 nKiller);

	// Riding along in another player's eyes (look at his pin, press A; A or
	// B comes back): his own model is not drawn round the eyes.
	bool	Hidden(HOBJECT hObj, const LTVector& vPos);

	// In the HUD pass: the name of the pin being looked at (or the player
	// ridden with) and what the buttons do.
	void	Draw();

	// The table is up or on its way (the sticks are its, the models are
	// gathered from the whole level).
	bool	Showing();

	// World units on the table per world unit, this frame: 1 at life size and
	// while riding along, about 0.01 on a big map.
	float	Scale();

	// THE EARS GO WITH THE EYES: while the table shows, where the listener
	// stands in the level and which way it faces. On the table, at head height
	// over the spot the eyes are on (the table's middle when they are off it),
	// facing the way the head faces on the table, so the fight you look at is
	// the one you hear and it comes from its side. Riding along, the eyes.
	// False when the table does not own the ears.
	bool	Listener(LTVector& vPos, LTRotation& rRot);
}

#endif
