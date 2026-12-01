// VRFeatures.h: the Holodeck. The Game Or Die Features OpenXR layer the VR
// host loads draws a calibration room where the player fits the hands and
// each gun to their own controllers, and a firing range to try them.
//
// THE WHOLE INTERFACE is the block of shared memory in gof_signal.h, which
// the layer makes when the host's OpenXR instance starts, named for the
// host's process id. The game names its guns and says which is in the hand;
// the layer says when its room shows and which gun the range wants. The host
// applies the player's fits to the hands it hands the game, so the hands, the
// gun and the shot all follow them without this file doing anything more.
//
// While the room shows the game is paused, its HUD and menus are hidden, and
// the renderer draws only the hands and the gun (R3D_PublishHolodeck).

#ifndef _VRFEATURES_H_
#define _VRFEATURES_H_

namespace VRFeatures
{
	// The layer ships beside the host (..\host\features from the game folder).
	bool	Installed();

	// The layer is running and its room can open now (in a level, alive).
	bool	Ready();

	// Open the room: 1 the Grip station, 2 the Firing Range. False if it
	// cannot (no layer, not ready, not in a level).
	bool	Open(int nWhich);

	// Reset the Holodeck's fit (every hand and gun back to the defaults).
	bool	Reset();

	// The room is showing.
	bool	RoomShowing();

	// Every frame, from the client's update.
	void	Tick();
}

#endif
