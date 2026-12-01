// ----------------------------------------------------------------------- //
//
// MODULE  : VRServices.h
//
// PURPOSE : The house services a port carries beside the game itself:
//
//   AUTOSAVES (house standard 33). Every few minutes of play, rotating three
//     slots (Save\Auto1-3.sav), and soon after an objective is added or done -
//     only at a quiet moment: alive, on the ground, out of water, no cutscene,
//     no damage taken and no shot fired for 15 s. Any save or load restarts
//     the clock. VRAutosave: minutes, 0 off (default 5).
//
//   THE UPDATE NOTICE (house standard 39). One request at start to the port's
//     latest GitHub release, on a thread, 5 s at most; a newer tag than
//     version.txt shows a line in VR Options. Offline: nothing. VRUpdateCheck
//     turns it off. Nothing is downloaded.
//
//   DISCORD STATUS (house standard 39, Rich Presence). Through Discord's own
//     local pipe, on a thread, every 15 s at most: the port's name, what the
//     player is doing, VR or flat, and two buttons. No Discord: one log line,
//     nothing else. VRDiscord turns it off; VRDiscordApp is the application.
//
// ----------------------------------------------------------------------- //
#ifndef __VRSERVICES_H__
#define __VRSERVICES_H__

namespace VRServices
{
	// Once a frame, from CGameClientShell::Update.
	void Tick();

	// From the game: damage taken or a shot fired (autosaves wait), an
	// objective added or completed (an autosave soon), any save or load (the
	// clock restarts).
	void NoteDanger();
	void NoteObjective();
	void NoteSaved();

	// THE UPDATE NOTICE: "" or the newer version ("1.5").
	const char* UpdateAvailable();
}

#endif
