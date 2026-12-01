// VRGunParts.h: the moving parts of each gun's own model - the slide or bolt
// that racks, and the magazine - so the hands can work them.
//
// Found by watching the game's own fire and reload animations (VRDebugGunParts):
// most models name their parts nothing better than "cube7", so they are listed
// here per gun by the names the animations moved. Travel is how far the slide
// or bolt goes back, in the gun model's own units.

#ifndef _VRGUNPARTS_H_
#define _VRGUNPARTS_H_

namespace VRGunParts
{
	enum Role { NONE = 0, SLIDE = 1, MAGAZINE = 2 };

	// What this node of this gun is, by the gun's slug and the node's name.
	// For a SLIDE, *pfTravel is how far it goes back; for a MAGAZINE, *pnPart
	// is which of its parts (0 is the one it is placed from).
	Role	RoleOf(const char* pszGun, const char* pszNode, float* pfTravel, int* pnPart = 0);

	// The gun's own model has a magazine (or a round, a bolt, a spear) to take out.
	bool	HasMagazine(const char* pszGun);
	// Its middle in part 0's own frame and half its thinnest size, model units;
	// *pbAverage: loose rounds, whose middle is the mean of the parts.
	bool	MagShape(const char* pszGun, float* pMid, float* pfThin, bool* pbAverage);
	// The magazine is the round itself (the crossbow's bolt, the Contender's
	// cartridge, the spear): fired, it is gone, so nothing drops.
	bool	MagIsTheRound(const char* pszGun);
}

#endif
