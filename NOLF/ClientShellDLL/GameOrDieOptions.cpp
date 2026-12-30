// GameOrDieOptions.cpp: Game Or Die Options in this port. See the header.
//
// Seven pages, at most eight rows each: VR, Hands and Weapons, Graphics,
// Controls, Sound, Game Tome, Game (and Testing, in a build with the testing
// tools). The small settings are one row away, in VR Fine-Tuning (FolderVR),
// on the game's own Options page. Every setting is in one place only.

#include "stdafx.h"
#include <math.h>
#include "GameOrDieOptions.h"
#include "FolderMgr.h"
#include "InterfaceMgr.h"
#include "GameClientShell.h"
#include "GameSettings.h"
#include "ClientUtilities.h"
#include "VRShared.h"
#include "VRBook.h"
#include "VRFeatures.h"
#include "VRLog.h"

extern "C"
{
#include "gdo\gdo.h"
#include "gdo\gdo_internal.h"
}

bool VRDebugToolsBuilt();		// GameClientShell.cpp

namespace
{
	bool gQuiet   = true;	// the menu is taking the values in, not changing them
	bool gChanged = false;	// the last press changed a setting
	int  gGoFolder = -1;	// a row asked for one of the game's own pages

	// --- the console variables ------------------------------------------------

	float GetF(const char* p, float fDefault) { return GetConsoleFloat((char*)p, fDefault); }
	int   Round(float f) { return (int)(f + (f < 0.0f ? -0.5f : 0.5f)); }
	int   Clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
	int   On(const char* p, float fDefault) { return GetF(p, fDefault) > 0.0f ? 1 : 0; }

	void SetI(const char* p, int v)
	{
		if (gQuiet) return;
		WriteConsoleInt((char*)p, v);
		gChanged = true;
	}

	void SetF(const char* p, float v)
	{
		if (gQuiet) return;
		WriteConsoleFloat((char*)p, v);
		gChanged = true;
	}

	void Go(int nFolder)
	{
		if (!gQuiet) gGoFolder = nFolder;
	}

	const char* OpenWord() { return "Open"; }

	// --- what some rows need -------------------------------------------------

	const int kSnapDeg[] = { 0, 15, 30, 45, 90 };
	const int kHaptics[] = { 0, 50, 100, 200 };		// VRHapticsStrength, percent
	const int kAutosave[] = { 0, 5, 10, 15 };		// minutes
	const int kAntiAlias[] = { 1, 2, 4, 8 };		// VRAntiAlias, samples

	// THE REFRESH RATES the headset offers, lowest first (the host's block). The
	// row's choices are made from them each time the page opens.
	float gRates[8];
	int   gRateCount = 0;
	char  gRateText[160] = "90 Hz";

	void ReadRates()
	{
		gRateCount = VRShared::RefreshRates(gRates, 8);
		gRateText[0] = 0;
		for (int r = 0; r < gRateCount; ++r)
		{
			char sz[16];
			sprintf(sz, "%s%.0f Hz", r ? "|" : "", gRates[r]);
			strcat(gRateText, sz);
		}
		if (!gRateCount) strcpy(gRateText, "90 Hz");
	}

	int RateNow()
	{
		float fSaved = GetF("VRRefreshHz", 0.0f);
		if (fSaved <= 0.0f) fSaved = On("VRMatchRefresh", 0.0f) ? 1000.0f : 90.0f;
		int at = 0;
		for (int r = 1; r < gRateCount; ++r)
			if (fabsf(gRates[r] - fSaved) < fabsf(gRates[at] - fSaved)) at = r;
		return at;
	}

	// PHYSICAL OR BUTTONS: the nine parts the Physical Play preset sets at once
	// (CFolderVR::ApplyPhysicalPreset, the same parts). Physical, Buttons, or
	// Mixed when they were set one by one.
	const char* const kPhysParts[] = { "VRHolsters", "VRManualReload", "VRSwingMelee", "VRWristHud",
		"VRGlassesToFace", "VRThrowByHand", "VRTwoHanded", "VRRackSlide", "VRAmmoOnGun" };
	const float kPhysDefault[] = { 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };

	int PresetNow()
	{
		int nOn = 0;
		for (int i = 0; i < 9; ++i) nOn += On(kPhysParts[i], kPhysDefault[i]);
		return nOn == 0 ? 0 : nOn == 9 ? 1 : 2;
	}

	const char* PresetWord()
	{
		const int n = PresetNow();
		return n == 1 ? "Physical" : n == 0 ? "Buttons" : "Mixed";
	}

	void ChoosePreset(int)
	{
		const int b = (PresetNow() == 1) ? 0 : 1;	// Physical goes to Buttons; Buttons or Mixed to Physical
		for (int i = 0; i < 9; ++i) SetI(kPhysParts[i], b);	// holsters on keep their layout (VRHolsterLayout)
		SetI("VRRealCrouch", b);	// Physical also crouches for real
		gdo_note(b ? "Physical: every part of physical play is on." : "Buttons: everything is on the controller buttons.");
		VRLog::Msg("GameOrDieOptions: play style set to %s", b ? "Physical" : "Buttons");
	}

	// SOUND: the game's own two settings (CFolderAudio). Music is stored from
	// -5000 to 5000, and its lowest turns the music off.
	CGameSettings* Settings() { return g_pInterfaceMgr ? g_pInterfaceMgr->GetSettings() : LTNULL; }

	int EffectsNow()
	{
		CGameSettings* p = Settings();
		return p ? Clamp(Round(p->GetFloatVar("soundvolume")), 0, 100) : 100;
	}

	void SetEffects(int v)
	{
		CGameSettings* p = Settings();
		if (gQuiet || !p) return;
		p->SetFloatVar("soundvolume", (float)Clamp(v, 0, 100));
		p->ImplementSoundVolume();
		gChanged = true;
	}

	int MusicNow()
	{
		CGameSettings* p = Settings();
		return p ? Clamp(Round((p->GetFloatVar("musicvolume") + 5000.0f) / 100.0f), 0, 100) : 100;
	}

	void SetMusic(int v)
	{
		CGameSettings* p = Settings();
		if (gQuiet || !p) return;
		const float f = (float)(Clamp(v, 0, 100) * 100 - 5000);
		const LTBOOL bWasOn = p->GetBoolVar("MusicEnable");
		const LTBOOL bOn = (v > 0) ? LTTRUE : LTFALSE;
		p->SetBoolVar("MusicEnable", bOn);
		if (bWasOn != bOn) p->ImplementMusicSource();
		p->SetFloatVar("musicvolume", f);
		p->ImplementMusicVolume();
		gChanged = true;
	}

	void OpenHolodeck(int nWhich)
	{
		if (gQuiet) return;
		if (!VRFeatures::Ready()) { gdo_note("The Holodeck opens from a game: start or load one first."); return; }
		VRFeatures::Open(nWhich);	// the room opens over the paused game and leaves the menus
	}

	// --- the rows ----------------------------------------------------------

	struct Row
	{
		gdo_entry e;
		int (*get)();			// the value as the row counts it; null: an action
		const char* cvar;		// for the log
		bool (*shown)();		// null: always
	};

	const Row kRows[] =
	{
		// VR
		{ { "VR", GDO_ACTION, "Recenter", nullptr, 0, nullptr, "Face the way you want to play, then choose this. Holding the headset's own button does it too.",
			[](int) { if (gQuiet) return; VRShared::RequestRecenter(); gdo_note("Recentered."); }, nullptr }, nullptr, nullptr, nullptr },
		{ { "VR", GDO_CHOICE, "Turning", "vr.turning", 0, "Smooth|Snap 15|Snap 30|Snap 45|Snap 90", "How the stick turns you. Snap turns in steps, which is easier on the stomach.",
			[](int v) { v = Clamp(v, 0, 4); SetI("VRSnapTurn", v > 0 ? 1 : 0); if (v > 0) SetF("VRSnapTurnDeg", (float)kSnapDeg[v]); }, nullptr },
			[] { if (!On("VRSnapTurn", 0.0f)) return 0; const int d = Round(GetF("VRSnapTurnDeg", 30.0f)); int at = 1; for (int i = 2; i < 5; ++i) if (d >= kSnapDeg[i]) at = i; return at; },
			"VRSnapTurn", nullptr },
		{ { "VR", GDO_SLIDER, "Turn speed", "vr.turnspeed", 120, "30 240 15", "How fast smooth turning turns, in degrees a second.",
			[](int v) { SetF("VRTurnSpeed", (float)v); }, nullptr }, [] { return Clamp(Round(GetF("VRTurnSpeed", 120.0f)), 30, 240); },
			"VRTurnSpeed", [] { return !On("VRSnapTurn", 0.0f); } },
		{ { "VR", GDO_CHOICE, "Walk toward", "vr.walk", 0, "Where your body faces|Where you look|Where your other hand points", "Where pushing the walking stick forward takes you.",
			[](int v) { SetI("VRWalkDir", Clamp(v, 0, 2)); }, nullptr }, [] { return Clamp(Round(GetF("VRWalkDir", 0.0f)), 0, 2); }, "VRWalkDir", nullptr },
		{ { "VR", GDO_CHOICE, "Comfort vignette", "vr.vignette", 0, "Off|Light|Strong", "Darkens the edges while you move, if moving makes you feel sick.",
			[](int v) { SetI("VRVignette", Clamp(v, 0, 2)); }, nullptr }, [] { return Clamp(Round(GetF("VRVignette", 0.0f)), 0, 2); }, "VRVignette", nullptr },
		{ { "VR", GDO_TOGGLE, "Room-scale", "vr.roomscale", 1, nullptr, "Walk around your room and Cate walks with you. Walls stop her.",
			[](int v) { SetI("VRRoomScale", v); }, nullptr }, [] { return On("VRRoomScale", 1.0f); }, "VRRoomScale", nullptr },
		{ { "VR", GDO_TOGGLE, "Crouch for real", "vr.crouch", 0, nullptr, "Crouch down in your room and Cate crouches too.",
			[](int v) { SetI("VRRealCrouch", v); }, nullptr }, [] { return On("VRRealCrouch", 0.0f); }, "VRRealCrouch", nullptr },
		{ { "VR", GDO_ACTION, "Fine-tuning", nullptr, 0, nullptr, "The small settings: your body, the gun in your hand, the sticks, the HUD, online and more.",
			[](int) { Go(FOLDER_ID_VR); }, OpenWord }, nullptr, nullptr, nullptr },

		// Hands and Weapons
		{ { "Hands and Weapons", GDO_CHOICE, "Holsters", "hands.holsters", 0, "Off|Hip|Shoulder rig", "Reach for your pistol and squeeze the grip. Hip: on your hip. Shoulder rig: under your other arm.",
			[](int v) { v = Clamp(v, 0, 2); SetI("VRHolsters", v > 0 ? 1 : 0); if (v > 0) SetI("VRHolsterLayout", v - 1); }, nullptr },
			[] { return On("VRHolsters", 0.0f) ? 1 + (GetF("VRHolsterLayout", 0.0f) > 0.5f ? 1 : 0) : 0; }, "VRHolsters", nullptr },
		{ { "Hands and Weapons", GDO_TOGGLE, "Manual reload", "hands.reload", 0, nullptr, "The reload button drops the clip; bring a new one from your pouch to the gun.",
			[](int v) { SetI("VRManualReload", v); }, nullptr }, [] { return On("VRManualReload", 0.0f); }, "VRManualReload", nullptr },
		{ { "Hands and Weapons", GDO_TOGGLE, "Left-handed (the Leftorium)", "hands.left", 0, nullptr, "The gun goes in your left hand and the left trigger fires. The sticks stay as they are.",
			[](int v) { SetI("VRLeftorium", v); }, nullptr }, [] { return On("VRLeftorium", 0.0f); }, "VRLeftorium", nullptr },
		{ { "Hands and Weapons", GDO_TOGGLE, "Cate's hands", "hands.cate", 1, nullptr, "Her own hands, with fingers that follow your trigger and grip.",
			[](int v) { SetI("VRCateHands", v); }, nullptr }, [] { return On("VRCateHands", 1.0f); }, "VRCateHands", nullptr },
		{ { "Hands and Weapons", GDO_TOGGLE, "Two hands on long guns", "hands.two", 1, nullptr, "Grip a long gun's front with your other hand to aim with both.",
			[](int v) { SetI("VRTwoHanded", v); }, nullptr }, [] { return On("VRTwoHanded", 1.0f); }, "VRTwoHanded", nullptr },
		{ { "Hands and Weapons", GDO_TOGGLE, "Swing to hit", "hands.swing", 0, nullptr, "Swing your hand fast to hit whoever it passes through. The trigger works too.",
			[](int v) { SetI("VRSwingMelee", v); }, nullptr }, [] { return On("VRSwingMelee", 0.0f); }, "VRSwingMelee", nullptr },
		{ { "Hands and Weapons", GDO_TOGGLE, "Wrist display", "hands.wrist", 1, nullptr, "Health, armor and your clip on your other wrist.",
			[](int v) { SetI("VRWristHud", v); }, nullptr }, [] { return On("VRWristHud", 1.0f); }, "VRWristHud", nullptr },

		// The Holodeck: its own page, a row on Hands and Weapons
		{ { "Holodeck", GDO_ACTION, "Fit hands and guns", nullptr, 0, nullptr, "Fit Cate's hands and each gun to your own controllers.",
			[](int) { OpenHolodeck(1); }, OpenWord }, nullptr, nullptr, [] { return VRFeatures::Installed(); } },
		{ { "Holodeck", GDO_ACTION, "Firing Range", nullptr, 0, nullptr, "Try every gun on the range.",
			[](int) { OpenHolodeck(2); }, OpenWord }, nullptr, nullptr, [] { return VRFeatures::Installed(); } },
		{ { "Holodeck", GDO_ACTION, "Reset the fit", nullptr, 0, "Every hand and gun goes back to how it shipped. A again: reset. B: keep it.",
			"Puts every hand and gun back the way it shipped.",
			[](int) { if (!gQuiet && VRFeatures::Reset()) gdo_note("The Holodeck's fit is back the way it shipped."); }, nullptr }, nullptr, nullptr, [] { return VRFeatures::Installed(); } },

		// Graphics
		{ { "Graphics", GDO_CHOICE, "Resolution (restart)", "graphics.resolution", 8, "60%|65%|70%|75%|80%|85%|90%|95%|100%|105%|110%|115%|120%|125%",
			"Of your headset's own. Lower is easier on a slower graphics card. It changes the next time the game starts.",
			[](int v) { SetI("VRResolution", 60 + 5 * Clamp(v, 0, 13)); }, nullptr },
			[] { return (Clamp(((Round(GetF("VRResolution", 100.0f)) + 2) / 5) * 5, 60, 125) - 60) / 5; }, "VRResolution", nullptr },
		{ { "Graphics", GDO_CHOICE, "Refresh rate", "graphics.refresh", 0, gRateText, "Only the rates your headset offers. Above 95 Hz the game runs at half and shows each frame twice.",
			[](int v) { if (gRateCount <= 0) return; SetF("VRRefreshHz", gRates[Clamp(v, 0, gRateCount - 1)]); SetI("VRMatchRefresh", 0); }, nullptr },
			[] { return RateNow(); }, "VRRefreshHz", [] { return gRateCount > 0; } },
		{ { "Graphics", GDO_CHOICE, "Anti-aliasing (restart)", "graphics.aa", 2, "Off|2x|4x|8x", "Smooths the edges. It changes the next time the game starts.",
			[](int v) { SetI("VRAntiAlias", kAntiAlias[Clamp(v, 0, 3)]); }, nullptr },
			[] { const int n = Round(GetF("VRAntiAlias", 4.0f)); return n >= 8 ? 3 : n >= 4 ? 2 : n >= 2 ? 1 : 0; }, "VRAntiAlias", nullptr },
		{ { "Graphics", GDO_CHOICE, "HUD", "graphics.hud", 0, "Follows you|Fixed in the room|Locked to your view",
			"Follows you: it stays put and comes back into view when you turn away. Fixed: where it was put. Locked: always in front.",
			[](int v) { static const int k[3] = { 1, 2, 0 }; SetI("VRHudFollow", k[Clamp(v, 0, 2)]); }, nullptr },
			[] { const int n = Round(GetF("VRHudFollow", 1.0f)); return n == 2 ? 1 : n == 0 ? 2 : 0; }, "VRHudFollow", nullptr },
		{ { "Graphics", GDO_SLIDER, "Menu size (restart)", "graphics.menusize", 100, "50 150 10 %", "How big this menu screen is. It changes the next time the game starts.",
			[](int v) { SetI("VRMenuSize", v); }, nullptr }, [] { return Clamp(((Round(GetF("VRMenuSize", 100.0f)) + 5) / 10) * 10, 50, 150); }, "VRMenuSize", nullptr },
		{ { "Graphics", GDO_TOGGLE, "Steady desktop view (restart)", "graphics.steady", 1, nullptr, "For streams and recordings: the monitor follows your turns, not every wobble of your head.",
			[](int v) { SetI("VRSpectator", v); }, nullptr }, [] { return On("VRSpectator", 1.0f); }, "VRSpectator", nullptr },
		{ { "Graphics", GDO_TOGGLE, "Desktop view through scopes", "graphics.scope", 1, nullptr, "A scope at your eye fills the monitor with its picture.",
			[](int v) { SetI("VRScopeObserver", v); }, nullptr }, [] { return On("VRScopeObserver", 1.0f); }, "VRScopeObserver", nullptr },

		// Controls
		{ { "Controls", GDO_ACTION, "Buttons", nullptr, 0, nullptr, "What every button does, and how to change it.",
			[](int) { Go(FOLDER_ID_VR_CONTROLS); }, OpenWord }, nullptr, nullptr, nullptr },
		{ { "Controls", GDO_CHOICE, "Vibration", "controls.vibration", 2, "Off|Light|Normal|Strong", "The controllers shake when you fire and when you are hit.",
			[](int v) { v = Clamp(v, 0, 3); SetI("VRHaptics", v > 0 ? 1 : 0); if (v > 0) SetI("VRHapticsStrength", kHaptics[v]); }, nullptr },
			[] { if (!On("VRHaptics", 1.0f)) return 0; const int s = Round(GetF("VRHapticsStrength", 100.0f)); return s < 75 ? 1 : s < 150 ? 2 : 3; }, "VRHaptics", nullptr },
		{ { "Controls", GDO_TOGGLE, "Swap sticks", "controls.swap", 0, nullptr, "Walk with the right stick and turn with the left.",
			[](int v) { SetI("VRSwapSticks", v); }, nullptr }, [] { return On("VRSwapSticks", 0.0f); }, "VRSwapSticks", nullptr },
		{ { "Controls", GDO_TOGGLE, "Steer with both grips", "controls.steer", 1, nullptr, "On the snowmobile and the motorcycle: hold both grips and steer like handlebars.",
			[](int v) { SetI("VRVehicleSteer", v); }, nullptr }, [] { return On("VRVehicleSteer", 1.0f); }, "VRVehicleSteer", nullptr },

		// Sound
		{ { "Sound", GDO_SLIDER, "Effects", "sound.effects", 100, "0 100 5 %", "Guns, voices, footsteps and doors.",
			[](int v) { SetEffects(v); }, nullptr }, [] { return EffectsNow(); }, "soundvolume", nullptr },
		{ { "Sound", GDO_SLIDER, "Music", "sound.music", 100, "0 100 5 %", "The music alone. All the way down turns it off.",
			[](int v) { SetMusic(v); }, nullptr }, [] { return MusicNow(); }, "musicvolume", nullptr },

		// Game
		{ { "Game", GDO_CHOICE, "Autosave", "game.autosave", 1, "Off|Every 5 minutes|Every 10 minutes|Every 15 minutes",
			"Saves every few minutes and soon after an objective, in three slots of their own. The Load page lists them.",
			[](int v) { SetI("VRAutosave", kAutosave[Clamp(v, 0, 3)]); }, nullptr },
			[] { const int n = Round(GetF("VRAutosave", 5.0f)); return n <= 0 ? 0 : n <= 7 ? 1 : n <= 12 ? 2 : 3; }, "VRAutosave", nullptr },
		{ { "Game", GDO_ACTION, "Physical or Buttons", nullptr, 0, nullptr,
			"Physical: holsters, reloading by hand, swinging to hit and more. Buttons: the game as it was made. Choose to switch.",
			ChoosePreset, PresetWord }, nullptr, nullptr, nullptr },
		{ { "Game", GDO_CHOICE, "Paintball", "game.paintball", 0, "Off|Modern|Classic", "Every mark a shot leaves becomes a splat of paint. It starts with the next shot.",
			[](int v) { SetI("VRPaintball", Clamp(v, 0, 2)); }, nullptr }, [] { return Clamp(Round(GetF("VRPaintball", 0.0f)), 0, 2); }, "VRPaintball", nullptr },
		{ { "Game", GDO_TOGGLE, "Check for updates", "game.updates", 1, nullptr, "Asks once at start whether there is a newer version. Nothing downloads.",
			[](int v) { SetI("VRUpdateCheck", v); }, nullptr }, [] { return On("VRUpdateCheck", 1.0f); }, "VRUpdateCheck", nullptr },
		{ { "Game", GDO_TOGGLE, "Show on Discord", "game.discord", 1, nullptr, "What you are playing, on your Discord profile.",
			[](int v) { SetI("VRDiscord", v); }, nullptr }, [] { return On("VRDiscord", 1.0f); }, "VRDiscord", nullptr },
		{ { "Game", GDO_TOGGLE, "Stream Deck", "game.deck", 1, nullptr, "Live health, ammo and gadgets on a Stream Deck, with the Game Or Die Deck plugin.",
			[](int v) { SetI("VRStreamDeck", v); }, nullptr }, [] { return On("VRStreamDeck", 1.0f); }, "VRStreamDeck", nullptr },

		// Testing: only in a build with the testing tools (VR_DEBUG_TOOLS), as before
		{ { "Testing", GDO_TOGGLE, "God mode", "testing.god", 0, nullptr, "Nothing hurts you.",
			[](int v) { SetI("VRDebugGod", v); }, nullptr }, [] { return On("VRDebugGod", 0.0f); }, "VRDebugGod", VRDebugToolsBuilt },
		{ { "Testing", GDO_TOGGLE, "Walk through walls", "testing.clip", 0, nullptr, "Fly anywhere, through anything.",
			[](int v) { SetI("VRDebugClip", v); }, nullptr }, [] { return On("VRDebugClip", 0.0f); }, "VRDebugClip", VRDebugToolsBuilt },
		{ { "Testing", GDO_TOGGLE, "All weapons and gear", "testing.arsenal", 0, nullptr, "Every weapon, every gadget, full ammo.",
			[](int v) { SetI("VRDebugArsenal", v); }, nullptr }, [] { return On("VRDebugArsenal", 0.0f); }, "VRDebugArsenal", VRDebugToolsBuilt },
		{ { "Testing", GDO_TOGGLE, "Kill all enemies", "testing.noai", 0, nullptr, "Every enemy in the level dies. It cannot be undone in this level.",
			[](int v) { SetI("VRDebugNoAI", v); }, nullptr }, [] { return On("VRDebugNoAI", 0.0f); }, "VRDebugNoAI", VRDebugToolsBuilt },
		{ { "Testing", GDO_TOGGLE, "All missions", "testing.missions", 0, nullptr, "Every mission open on the mission list.",
			[](int v) { SetI("VRDebugMissions", v); }, nullptr }, [] { return On("VRDebugMissions", 0.0f); }, "VRDebugMissions", VRDebugToolsBuilt },
		{ { "Testing", GDO_TOGGLE, "Show position", "testing.pos", 0, nullptr, "Where you stand, on the screen, for a bug report.",
			[](int v) { SetI("VRDebugPos", v); }, nullptr }, [] { return On("VRDebugPos", 0.0f); }, "VRDebugPos", VRDebugToolsBuilt },
		{ { "Testing", GDO_TOGGLE, "Skip level (R grip + B)", "testing.skip", 0, nullptr, "Hold the right grip and press B to end the level as won.",
			[](int v) { SetI("VRDebugSkip", v); }, nullptr }, [] { return On("VRDebugSkip", 0.0f); }, "VRDebugSkip", VRDebugToolsBuilt },
	};
	const int kRowCount = (int)(sizeof(kRows) / sizeof(kRows[0]));

	const Row* RowOf(const gdo_entry* e)
	{
		for (int i = 0; i < kRowCount; ++i) if (&kRows[i].e == e) return &kRows[i];
		return LTNULL;
	}

	int Shown(const gdo_entry* e)
	{
		const Row* r = RowOf(e);
		return (!r || !r->shown || r->shown()) ? 1 : 0;
	}

	void Log(const char* pLine)
	{
		if (strncmp(pLine, "settings:", 9) != 0)	// it keeps no file here
			VRLog::Msg("GameOrDieOptions: %s", pLine);
	}

	void OpenBook(int)
	{
		if (!gQuiet && !VRBook::Open()) gdo_note("The Game Tome could not open.");
	}

	// Every row's value from its console variable, whoever changed it last.
	void Sync()
	{
		gQuiet = true;
		for (int i = 0; i < kRowCount; ++i)
			if (kRows[i].get) gdo_set_int(kRows[i].e.key, kRows[i].get());
		gQuiet = false;
	}

	void Start()
	{
		static bool s_bStarted = false;
		const bool bVR = VRShared::IsLive();
		if (!s_bStarted)
		{
			s_bStarted = true;
			gQuiet = true;
			ReadRates();
			gdo_host h;
			memset(&h, 0, sizeof(h));
			h.game = "No One Lives Forever VR";
			h.platform = bVR ? GDO_PLAT_VR : GDO_PLAT_PC;
			h.log = Log;
			h.shown = Shown;
			gdo_init(&h);
			gdo_set_int("options.hint", 0);	// it is a row of the main menu: nothing to point out
			gdo_page_after("Hands and Weapons", "VR");
			gdo_page_after("Game Tome", "Sound");
			gdo_page_under("Holodeck", "Hands and Weapons", "Fit your hands and guns, and try them on the range.");
			for (int i = 0; i < kRowCount; ++i) gdo_add(&kRows[i].e);
			if (VRBook::Installed()) gdo_house_tome(OpenBook, 0);
			Sync();
			gQuiet = true;
			gdo_start();
			gQuiet = false;
			VRLog::Msg("GameOrDieOptions: started, %d rows, %d pages, %d refresh rates", kRowCount, gdo_page_count(), gRateCount);
		}
		gdo_set_platform(bVR ? GDO_PLAT_VR : GDO_PLAT_PC, bVR ? "Menu" : "Esc");
	}

	// THE PICTURE is painted again only when what it shows changed: a hash of
	// the draw list says so.
	unsigned long long Hash(const void* p, size_t n, unsigned long long h)
	{
		const unsigned char* b = (const unsigned char*)p;
		for (size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
		return h;
	}

	unsigned long long gPainted = 0;
}

namespace GameOrDieOptions
{
	void Opened(const char* pPage)
	{
		Start();
		ReadRates();
		if (gdo_is_open()) gdo_close();
		Sync();
		if (pPage && *pPage) gdo_open_on(pPage);
		else gdo_open();
		gdo_frame(0);
		gPainted = 0;
	}

	void Closed()
	{
		if (gdo_is_open()) gdo_close();
		gdo_frame(0);
	}

	int Press(unsigned nBit)
	{
		gChanged = false;
		Sync();
		gdo_frame(0);
		const gdo_view* v = gdo_view_now();
		const int at = (v->focus == 1) ? gdo_nth_selectable(v->page, v->sel) : -1;
		const bool bOnSlider = at >= 0 && gdo_entry_at(at)->kind == GDO_SLIDER;
		gdo_frame(nBit);
		if (gdo_is_open()) gdo_frame(0);
		if (!gdo_is_open()) return CLOSED;
		if (gChanged) return CHANGED;
		if (nBit == GDO_OK) return bOnSlider ? NOTHING : CHOSEN;	// (a slider goes left and right)
		return nBit == GDO_BACK ? WENT_BACK : MOVED;
	}

	int Pointer(int x, int y, unsigned nButtons)
	{
		static unsigned s_nWas = 0;
		const unsigned nFresh = nButtons & ~s_nWas;	// a click, not a button still held
		s_nWas = nButtons;
		gChanged = false;
		Sync();
		gdo_mouse(x, y, nButtons, 0);
		return !gdo_is_open() ? CLOSED : gChanged ? CHANGED : nFresh ? CHOSEN : NOTHING;
	}

	bool Paint(uint32* pPixels, int nW, int nH, int nPitchPixels)
	{
		static gdo_ops s_ops;
		if (!pPixels || nW <= 0 || nH <= 0 || !gdo_is_open()) return false;
		Sync();
		gdo_frame(0);
		if (gdo_draw(nW, nH, &s_ops) == 0) return false;
		// The first rectangle darkens the whole screen. Left out: what is
		// around the frame stays clear, and the world behind a paused game
		// shows there.
		if (s_ops.count > 0 && s_ops.op[0].text < 0 && s_ops.op[0].w == nW && s_ops.op[0].h == nH)
			s_ops.op[0].w = s_ops.op[0].h = 0;
		unsigned long long now = Hash(s_ops.op, sizeof(gdo_op) * s_ops.count, 14695981039346656037ull);
		now = Hash(s_ops.text, (size_t)s_ops.used, now) ^ ((unsigned long long)nW << 32) ^ (unsigned long long)nH;
		if (now == gPainted) return false;
		const DWORD t0 = GetTickCount();
		for (int y = 0; y < nH; ++y) memset(pPixels + (size_t)y * nPitchPixels, 0, (size_t)nW * 4);
		gdo_paint(&s_ops, (uint32_t*)pPixels, nW, nH, nPitchPixels, GDO_XRGB);	// (the engine's uint32 is an unsigned long)
		static int s_nSaid = 0;
		if (s_nSaid++ < 3) VRLog::Msg("GameOrDieOptions: picture %dx%d painted in %lu ms", nW, nH, (unsigned long)(GetTickCount() - t0));
		gPainted = now;
		return true;
	}

	int TakeFolder()
	{
		const int n = gGoFolder;
		gGoFolder = -1;
		return n;
	}

	const char* PageNow()
	{
		return gdo_open_page();
	}

	int DeskPageCount()
	{
		Start();
		return gdo_page_count();
	}

	bool DeskPage(int n)
	{
		Start();
		if (n < 0 || n >= gdo_page_count()) return false;
		Opened(gdo_page_name(n));
		return true;
	}

	void DeskCheck()
	{
		Start();
		if (gdo_is_open()) gdo_close();
		int nRows = 0, nBad = 0, nActions = 0;
		const int nPages = gdo_page_count();
		for (int p = 0; p < nPages; ++p)
		{
			char szPage[64];
			strncpy(szPage, gdo_page_name(p), sizeof(szPage) - 1);
			szPage[sizeof(szPage) - 1] = 0;
			if (gdo_page_opens(p))
			{
				// (the Game Tome: choosing the page opens the book at once)
				++nActions;
				VRLog::Msg("GameOrDieOptions check: page %d \"%s\" opens at once, not chosen", p + 1, szPage);
				continue;
			}
			Sync();
			gdo_open_on(szPage);
			gdo_frame(0);
			// Into its rows: A works in both layouts (Right turns the pages in
			// the narrow one).
			Press(GDO_OK);
			const int n = gdo_selectable_count(p);
			VRLog::Msg("GameOrDieOptions check: page %d \"%s\", %d row(s)", p + 1, szPage, n);
			for (int i = 0; i < n; ++i)
			{
				const int at = gdo_nth_selectable(p, gdo_view_now()->sel);
				const gdo_entry* e = at >= 0 ? gdo_entry_at(at) : LTNULL;
				const Row* r = e ? RowOf(e) : LTNULL;
				char a[96], b[96], c[96];
				if (!e || gdo_view_now()->sel != i) { ++nBad; VRLog::Msg("  FAIL: row %d is not where it should be", i + 1); }
				else if (!r || !r->get) { ++nActions; VRLog::Msg("  %s: chosen, not changed", e->label); }
				else
				{
					++nRows;
					const int v0 = r->get();
					_snprintf(a, sizeof(a), "%s", gdo_value_text(e, c, sizeof(c))); a[sizeof(a) - 1] = 0;
					Press(GDO_RIGHT);
					unsigned nBack = GDO_LEFT;
					if (r->get() == v0) { Press(GDO_LEFT); nBack = GDO_RIGHT; }	// (a slider at its top)
					const int v1 = r->get();
					_snprintf(b, sizeof(b), "%s", gdo_value_text(e, c, sizeof(c))); b[sizeof(b) - 1] = 0;
					Press(nBack);
					const bool bGood = v1 != v0 && r->get() == v0 && gdo_value(e) == v0;
					if (!bGood) ++nBad;
					VRLog::Msg("  %s: %s: %s -> %s and back, %s %d -> %d -> %d", bGood ? "ok" : "FAIL", e->label, a, b, r->cvar ? r->cvar : "-", v0, v1, r->get());
				}
				Press(GDO_DOWN);
			}
			gdo_close();
			gdo_frame(0);
		}
		VRLog::Msg("GameOrDieOptions check: %d page(s), %d setting(s), %d action(s), %d wrong", nPages, nRows, nActions, nBad);
	}
}
