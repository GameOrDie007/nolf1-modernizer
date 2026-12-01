// ----------------------------------------------------------------------- //
//
// MODULE  : VRNav.h
//
// PURPOSE : AI navigation built from a multiplayer map's own geometry
//
// ----------------------------------------------------------------------- //

#ifndef __VR_NAV_H__
#define __VR_NAV_H__

#include "ltbasedefs.h"

// Called by CAIVolumeMgr::Init before it allocates its volumes, while the
// map's own AIVolume objects still exist. In a multiplayer game (and with the
// server console var VRNav not 0) it scans the world and keeps a list of
// boxes; elsewhere it does nothing. Returns how many boxes were made. They go
// into the volume manager from iFirstVolume on.
int VRNav_Generate(int iFirstVolume);

// The boxes from the last VRNav_Generate, in order.
void VRNav_GetBox(int i, LTVector& vMin, LTVector& vMax);

// Whether two generated boxes join: they touch AND someone can walk from one
// to the other. Touching alone is not enough - two floors either side of a thin
// wall touch too.
LTBOOL VRNav_Linked(int iA, int iB);

// AREAS: boxes that can all be walked between. A map can have pockets joined
// to the rest only by a jump or a drop; a bot there can reach nobody. Returns
// the area of a volume (by the AI volume manager's index), or -1 for a map's
// own volume or no navigation. The main area is the largest.
int VRNav_AreaOfVolume(int iVolume);
int VRNav_MainArea();

// Whether a character standing at vPos (its centre) is in a deadly volume, by
// the same test the generator uses, and by the volume's bounding box.
void VRNav_HazardAt(const LTVector& vPos, LTBOOL& bByShape, LTBOOL& bByBox);

#endif // __VR_NAV_H__
