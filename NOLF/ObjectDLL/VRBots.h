// ----------------------------------------------------------------------- //
//
// MODULE  : VRBots.h
//
// PURPOSE : Multiplayer bots made from the game's own enemy AI
//
// ----------------------------------------------------------------------- //

#ifndef __VR_BOTS_H__
#define __VR_BOTS_H__

// Server console var VRBots = how many bots to keep on a multiplayer map
// (0 = none, the default). Half are H.A.R.M. (BAD), half UNITY (GOOD), so
// they fight each other; the H.A.R.M. half also hunts the players.
//
// The AI walks on the map's AIVolumes. A map without them still gets bots,
// but they cannot move and only shoot at what they can see.

void VRBots_PreStartWorld();
void VRBots_PostStartWorld();
void VRBots_Update();

#endif // __VR_BOTS_H__
