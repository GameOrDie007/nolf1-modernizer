// GameOrDieOptions.h: Game Or Die Options in this port - the big settings on
// short pages, in the house's menu (gdo\, the same files in every port).
//
// The settings stay where they always were, in the game's console variables:
// every row reads its variable each time it is shown, so the console, VR
// Fine-Tuning (Options) and this menu never disagree, and nothing is written
// to a settings file of the menu's own.
//
// FolderGameOrDie is the page of the game's menus it shows on. This file is the
// rows and the menu's buttons; the folder is the picture and the keys.

#ifndef _GAMEORDIEOPTIONS_H_
#define _GAMEORDIEOPTIONS_H_

#include "ltbasetypes.h"

namespace GameOrDieOptions
{
	// What one press did, for the menu's sound.
	enum { NOTHING, MOVED, CHANGED, CHOSEN, WENT_BACK, CLOSED };

	// The page opened: on that page (NULL: where it was left).
	void		Opened(const char* pPage);
	void		Closed();

	// One press of the menu's buttons (GDO_UP ... GDO_BACK).
	int			Press(unsigned nBit);
	// The pointer, in the picture's pixels (x < 0: not on it). nButtons: bit 0
	// left, bit 1 right, held now.
	int			Pointer(int x, int y, unsigned nButtons);

	// Every frame while the page shows: the picture into 32-bit pixels
	// (B G R A in memory), only when something on it changed. True when it was
	// painted again.
	bool		Paint(uint32* pPixels, int nW, int nH, int nPitchPixels);

	// A row that opens one of the game's own pages asks for it here; the
	// folder goes there after the press. -1 when none.
	int			TakeFolder();

	// The page showing ("Controls"), "" when closed.
	const char*	PageNow();

	// THE DESK (VRDebugOpenVRPage 3, VR_DEBUG_TOOLS): how many pages the list
	// has, opening one by its place in it (false past the last), and the check
	// that moves every row of every page one step and back through the menu's
	// own buttons, each row's console variable following both times, in the log.
	int			DeskPageCount();
	bool		DeskPage(int n);
	void		DeskCheck();
}

#endif
