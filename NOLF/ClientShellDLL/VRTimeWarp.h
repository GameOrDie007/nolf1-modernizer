// ----------------------------------------------------------------------- //
//
// MODULE  : VRTimeWarp.h
//
// PURPOSE : Slows the game's clock (the weapon wheel's slow motion)
//
// LithTech 2 has no game speed setting: the engine and its local server take
// every step from the Windows clocks. So lithtech.exe's and server.dll's own
// imports of timeGetTime, QueryPerformanceCounter and GetTickCount are
// patched to clocks that run at a chosen share of real time. 1 is real time
// and changes nothing; the clocks never step back when the share changes.
//
// Only the engine is slowed. This client shell calls the Windows clocks
// itself, so the headset view, the hands and every VR timer stay real.
//
// ----------------------------------------------------------------------- //

#ifndef __VRTIMEWARP_H__
#define __VRTIMEWARP_H__

// From the client shell's constructor, with VRInputGuard_Install.
void VRTimeWarp_Install();

// The game's speed, 0.05..1. Patches server.dll too the first time it is loaded.
void VRTimeWarp_SetScale(float fScale);
float VRTimeWarp_GetScale();

#endif
