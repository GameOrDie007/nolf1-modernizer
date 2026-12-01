// ----------------------------------------------------------------------- //
//
// MODULE  : VRKeyboard.h
//
// PURPOSE : A keyboard in the headset (house standard 34). It comes up when
//           one of the game's menu text boxes is CHOSEN - the folder hands
//           its capture to the edit control, which only a click or Enter
//           does - and goes when the capture goes. It sits below the box (or
//           above when there is no room), takes the trigger from either
//           hand's pointer, repeats a held key, and types Space, Backspace
//           and Enter from the controller buttons.
//
// ----------------------------------------------------------------------- //
#ifndef __VRKEYBOARD_H__
#define __VRKEYBOARD_H__

#include "VRShared.h"

namespace VRKeyboard
{
	enum
	{
		KB_HAND0 = 1 << 0,		// hand 0's pointer is on the keyboard
		KB_HAND1 = 1 << 1,		// hand 1's pointer is on the keyboard
		KB_OPEN  = 1 << 8,		// the keyboard is up: its buttons are the keyboard's
	};

	// Once a frame from the menu input, before the menu pointer. nWent[h] are
	// the hands' new presses this frame. Returns the KB_ bits.
	uint32_t Update(const VRSharedState& s, uint32_t nWentL, uint32_t nWentR);

	// Drawn over the menu, before the pointer's dot.
	void Draw();
}

#endif
