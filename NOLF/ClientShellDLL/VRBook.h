// VRBook.h: the Game Tome row. The game's manual as a book in the player's
// hand, drawn by the Game Tome OpenXR layer the VR host loads.
//
// THE WHOLE INTERFACE is a block of shared memory the layer makes when the
// session starts, named for the host's process id. The game writes where the
// book is and which hand turns its pages, then asks for it; the layer opens it,
// shows it over the paused game and hands the controllers back when it closes.

#ifndef _VRBOOK_H_
#define _VRBOOK_H_

namespace VRBook
{
	// The book ships beside the game folder (..\GameTome\tome.txt).
	bool	Installed();

	// The layer is running and can draw it.
	bool	Ready();

	// Ask the layer to open the book. False if it cannot.
	bool	Open();

	// Every frame. THE OPEN-BOOK GESTURE (both palms up together, one second) is
	// the layer's: it opens whatever book the block names, so the folder and the
	// page hand are written as soon as the block is there, not only on the row.
	// While the book shows in play, the game is paused, and let go when it closes.
	void	Tick();
}

#endif
