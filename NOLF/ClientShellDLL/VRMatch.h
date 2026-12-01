// VRMatch.h: online play's house features (multiplayer section 46).
//
// Callouts (46.3): First Blood, Double Kill, Multi Kill and the sprees at
// every 5 kills, at the top of the view in the game's own font. Silent: the
// game has no sound for them. The kill feed itself is the game's own
// ("You killed X", "X killed you"), drawn by the message lines.
//
// The record and rank (46.5): kills, deaths, matches, wins, best spree, time
// played and the favorite gun, online only, saved at every kill and death in
// Save\online-record.txt (Setup keeps the Save folder). The rank uses the
// game's own mission ranking words, from Amateur to Super Spy. At the end of
// a match the next level shows that match's line and any promotion.

#ifndef VRMATCH_H
#define VRMATCH_H

#include "ltbasedefs.h"

namespace VRMatch
{
	// MID_PLAYER_FRAGGED, multiplayer only, after the game's own handling.
	void	OnFrag(uint32 nVictim, uint32 nKiller, uint32 nLocal);

	// MID_CHANGING_LEVELS in multiplayer: the match is over.
	void	OnMatchEnd();

	// Each frame: starts a match on entering a multiplayer world, adds the
	// time played.
	void	Tick();

	// In the HUD pass, after the message lines.
	void	Draw();

	// Who killed the player last (a client id), 0xFFFFFFFF before anyone has.
	uint32	LastKiller();

	// Two lines for VR Options ("" when nothing has been played online).
	void	RecordLines(char* pLine1, int n1, char* pLine2, int n2);
}

#endif
