// FolderVR.cpp: the VR options page.
//
// Modelled on CFolderGame, which is the closest thing in the game to what this
// is: a column of sliders and toggles that read and write console variables.
//
// WHY IT EXISTS. This port had accumulated a lot of VR settings and no way to
// reach any of them without a command line. The tester had been playing with head
// bob on for weeks because turning it off meant knowing the cvar was there.
//
// helpID is 0 throughout. The help line at the bottom of a folder is looked up
// in CRes.dll by id and there is no id for any of this text; 0 leaves the line
// blank rather than printing something misleading.

#include "stdafx.h"
#include "FolderVR.h"
#include "FolderMgr.h"
#include "FolderCommands.h"
#include "ClientRes.h"

#include "GameClientShell.h"
#include "GameSettings.h"
#include "VRShared.h"
#include "VRBinds.h"
#include "VRLog.h"
#include "VRServices.h"
#include "VRFeatures.h"
#include "VRMatch.h"

bool VRDebugToolsBuilt();		// GameClientShell.cpp: is VR_DEBUG_TOOLS compiled in?

namespace
{
	int kGap = 0;
	int kWidth = 0;

	// Read a console float with a default, the way CFolderGame does.
	inline LTFLOAT CVarF(char* p, LTFLOAT f) { return GetConsoleFloat(p, f); }

	const uint32 CMD_VR_RECENTER   = FOLDER_CMD_CUSTOM + 1;
	const uint32 CMD_VR_BIND_RESET = FOLDER_CMD_CUSTOM + 2;
	const uint32 CMD_VR_STYLE_PHYS = FOLDER_CMD_CUSTOM + 3;
	const uint32 CMD_VR_STYLE_BTNS = FOLDER_CMD_CUSTOM + 4;
	const uint32 CMD_VR_HOLO_GRIP  = FOLDER_CMD_CUSTOM + 5;		// the Holodeck (VRFeatures)
	const uint32 CMD_VR_HOLO_RANGE = FOLDER_CMD_CUSTOM + 6;
	const uint32 CMD_VR_HOLO_RESET = FOLDER_CMD_CUSTOM + 7;
	const uint32 CMD_VR_PAGE       = FOLDER_CMD_CUSTOM + 10;	// + page index
}

CFolderVR::CFolderVR()
{
	m_nHeadBob     = 0;
	m_nWeaponSway  = 0;
	m_bSnapTurn    = LTFALSE;
	m_nTurnRate    = 120;
	m_bSteerHands  = LTTRUE;
	m_bLeftorium   = LTFALSE;
	m_bSwapSticks  = LTFALSE;
	m_nTriggerPull = 50;
	m_nStickDead   = 25;
	m_nStickFull   = 100;
	m_nWalkDir     = 0;
	m_bAnalogWalk  = LTFALSE;
	m_bGunAtHand   = LTTRUE;
	m_bRumble      = LTTRUE;
	m_nRumbleStrength = 100;
	m_bHudHide = LTFALSE;
	m_bMatchRefresh = LTFALSE;
	m_nRefreshIdx = 0; m_nRefreshCount = 0; m_pRefreshCtrl = LTNULL;
	for (int r = 0; r < 8; ++r) m_fRefreshList[r] = 0.0f;
	m_nAntiAlias = 2; m_bShowStats = LTFALSE; m_bScopeObserver = LTTRUE;
	m_nVignette = 0; m_nDamageDir = 0;
	m_nGunPos[0] = m_nGunPos[1] = m_nGunPos[2] = 10;
	m_bCateHands   = LTFALSE;
	m_nHandsOutfit = 6;
	m_nHudFollow   = 0;	// row index: Follows you
	m_nPaintball   = 0;
	m_nGunScale    = 4;
	m_nHandTravel  = 35;		// tenths: 3.5 units per metre
	m_bAimDot      = LTTRUE;
	m_bDebugSkip   = LTFALSE;		// VR_DEBUG_TOOLS
	m_bDebugGod    = LTFALSE;
	m_bDebugClip   = LTFALSE;
	m_bDebugNoAI   = LTFALSE;
	m_bDebugMissions = LTFALSE;
	m_bDebugArsenal  = LTFALSE;
	m_bDebugPos      = LTFALSE;
	m_bVRCaptions  = LTTRUE;
	m_bNameTag     = LTTRUE;
	m_bCallouts    = LTTRUE;
	m_bMatchTable  = LTTRUE;
	m_bMatchPause  = LTTRUE;
	m_nAimDotSize  = 20;
	m_bBigMenuText = LTTRUE;
	m_bShowBody    = LTTRUE;
	m_bRealCrouch  = LTFALSE;
	m_bMirrorBody  = LTTRUE;
	m_nResolution  = 100;
	m_nResIdx      = 8;
	m_nMenuSize    = 100;
	m_nMenuDist    = 170;
	m_bSpectator   = LTTRUE;
	m_pBindHeader  = LTNULL;
	m_pHolo[0] = m_pHolo[1] = m_pHolo[2] = LTNULL;
	m_bBindFrame   = false;
	for (int a = 0; a < VRBinds::ACT_COUNT; ++a) { m_pBindRows[a] = LTNULL; m_nBind[a] = 0; }
	m_bHolsters      = LTFALSE;
	m_nHolsterHeight = 15;
	m_bManualReload  = LTFALSE;
	m_bSwingMelee    = LTFALSE;
	m_bWristHud      = LTFALSE;
	m_bGlassesToFace = LTFALSE;
	m_bThrowByHand   = LTFALSE;
	m_bTwoHanded     = LTFALSE;
	m_bRackSlide     = LTFALSE;
	m_bRoomScale     = LTTRUE;
	m_bWallFade      = LTTRUE;
	m_bAmmoOnGun     = LTFALSE;
	m_bPassGun       = LTTRUE;
	m_nGunWeight     = 0;
	m_nReloadHints   = 0;	// row index: Until learned
	m_bMagazines     = LTTRUE;
	m_bGrabFar       = LTTRUE;
	m_bCatchGrenade  = LTTRUE;
	m_bUseByHand     = LTTRUE;
	m_bClimbByHand   = LTTRUE;
	m_bSwimByArms    = LTTRUE;
	m_nPhysPreset    = 0;
	m_nAutosave      = 1;
	m_bUpdateCheck   = LTTRUE;
	m_bDiscord       = LTTRUE;
}

// PHYSICAL PLAY'S PRESET ROW. Left or right flips between the two presets and
// sets every part's row at once; "Custom" is only ever shown, when the parts
// were set one by one.
LTBOOL CVRPhysPresetCtrl::OnRight()
{
	const int n = (GetSelIndex() == 1) ? 0 : 1;
	SetSelIndex(n);
	if (m_pFolder) m_pFolder->ApplyPhysicalPreset(n);
	return LTTRUE;
}

LTBOOL CVRPhysPresetCtrl::OnLeft()
{
	return OnRight();
}

int CFolderVR::PhysicalPresetNow() const
{
	const int nOn = (m_bHolsters ? 1 : 0) + (m_bManualReload ? 1 : 0) + (m_bSwingMelee ? 1 : 0)
				  + (m_bWristHud ? 1 : 0) + (m_bGlassesToFace ? 1 : 0) + (m_bThrowByHand ? 1 : 0)
				  + (m_bTwoHanded ? 1 : 0) + (m_bRackSlide ? 1 : 0) + (m_bAmmoOnGun ? 1 : 0);
	return (nOn == 0) ? 0 : (nOn == 9) ? 1 : 2;
}

void CFolderVR::ApplyPhysicalPreset(int nPreset)
{
	UpdateData(LTTRUE);
	const LTBOOL b = (nPreset == 1) ? LTTRUE : LTFALSE;
	m_bHolsters = m_bManualReload = m_bSwingMelee = m_bWristHud = m_bGlassesToFace = m_bThrowByHand = m_bTwoHanded = b;
	m_bRackSlide = b;
	// Physical also crouches for real and shows the ammo on the gun; Buttons
	// leaves both off.
	m_bAmmoOnGun = b;
	m_bRealCrouch = b;
	m_nPhysPreset = (nPreset == 1) ? 1 : 0;
	UpdateData(LTFALSE);
	g_pInterfaceMgr->RequestInterfaceSound(IS_SELECT);
}

CFolderVR::~CFolderVR()
{
}

// ONE CLASS, SIX PAGES. Options > VR was a single page of twenty settings,
// and a long list of settings is hard to find anything in. So now there is a
// short first page with Recenter and a row per topic, then one
// page per topic. Each page is its own folder id, so the game's Back and its
// folder history work as on every other page; Build picks the rows by id.
// Every page reads and writes ALL the VR settings on focus (OnFocus below),
// so it does not matter which page a value was changed on.
namespace
{
	struct VRPageLink { const char* pLabel; eFolderID eId; };
	const VRPageLink kVRPages[] = {
		{ "Turning and Moving", FOLDER_ID_VR_MOVE     },
		{ "Your Body",          FOLDER_ID_VR_BODY     },
		{ "Hands and Weapons",  FOLDER_ID_VR_HANDS    },
		{ "Physical Play",      FOLDER_ID_VR_PHYSICAL },
		{ "Hands in the World", FOLDER_ID_VR_WORLD    },
		{ "Graphics",           FOLDER_ID_VR_GRAPHICS },
		{ "Screen and Aim",     FOLDER_ID_VR_SCREEN   },
		{ "Controls",           FOLDER_ID_VR_CONTROLS },
		{ "Saves and Updates",  FOLDER_ID_VR_SAVES    },
	};
	const int kVRPageCount = sizeof(kVRPages) / sizeof(kVRPages[0]);
}

// A CONTROLS ROW: cycles through the buttons, skipping any another row
// already uses. One button, one job, so there is never a button that does two
// things without the player having asked for it. To swap two actions, set one
// to (none) first. (none) is never taken.
LTBOOL CVRBindCtrl::OnRight()
{
	return Step(+1);
}

LTBOOL CVRBindCtrl::OnLeft()
{
	return Step(-1);
}

LTBOOL CVRBindCtrl::Step(int nDir)
{
	const int nCount = GetNumStrings();
	if (nCount <= 1 || !m_ppRows) return LTFALSE;
	int n = GetSelIndex();
	for (int guard = 0; guard < nCount; ++guard)
	{
		n = (n + nDir + nCount) % nCount;
		bool bTaken = false;
		if (n != VRBinds::PAD_NONE)
			for (int r = 0; r < VRBinds::ACT_COUNT; ++r)
				if (r != m_nRow && m_ppRows[r] && m_ppRows[r]->GetSelIndex() == n) { bTaken = true; break; }
		if (!bTaken)
		{
			SetSelIndex(n);
			return LTTRUE;
		}
	}
	return LTFALSE;
}

void CFolderVR::AddOnOff(char* pLabel, LTBOOL* pb)
{
	CToggleCtrl* pToggle = AddToggle(pLabel, 0, kGap, pb);
	pToggle->SetOnString(IDS_ON);
	pToggle->SetOffString(IDS_OFF);
}

// Every slider shows its value in the player's units beside it, and select on
// it puts it back to its default (house rule, section 9 item 9).
void CFolderVR::AddRange(char* pLabel, int* pn, int nMin, int nMax, int nStep,
						 int nDefault, int nOffset, float fScale, int nDecimals, const char* pSuffix)
{
	CSliderCtrl* pSlider = AddSlider(pLabel, 0, kGap, kWidth, pn);
	pSlider->SetSliderRange(nMin, nMax);
	pSlider->SetSliderIncrement(nStep);
	pSlider->SetVRValue(nOffset, fScale, nDecimals, pSuffix, nDefault);
}

LTBOOL CFolderVR::Build()
{
	const int nId = GetFolderID();
	const char* pTitle = "VR Options";
	for (int p = 0; p < kVRPageCount; ++p)
		if (kVRPages[p].eId == nId) pTitle = kVRPages[p].pLabel;
	if (nId == FOLDER_ID_VR_STYLE) pTitle = "How do you want to play?";
	CreateTitle((char*)pTitle);

	kGap = 0;
	kWidth = 0;
	if (g_pLayoutMgr->HasCustomValue(FOLDER_ID_VR, "ColumnWidth"))
		kGap = g_pLayoutMgr->GetFolderCustomInt(FOLDER_ID_VR, "ColumnWidth");
	if (g_pLayoutMgr->HasCustomValue(FOLDER_ID_VR, "SliderWidth"))
		kWidth = g_pLayoutMgr->GetFolderCustomInt(FOLDER_ID_VR, "SliderWidth");

	// A folder with no layout section would put every control at zero. These
	// are CFolderGame's numbers, which is the page this one is shaped like.
	if (kGap <= 0)   kGap = 300;
	if (kWidth <= 0) kWidth = 150;

	LTFLOAT yr = g_pInterfaceResMgr->GetYRatio();
	kGap *= yr;
	kWidth *= yr;

	// The value column clears the widest label actually drawn (as on every
	// other options page): "Steady observer view (restart)" ran into its ON.
	// Measured over every page's labels, so the column is the same on all of
	// them and a page does not jump sideways from the one before it.
	{
		static const char* const kLabels[] = {
			"Head bob", "Weapon sway", "Snap turning", "Turn speed (deg/s)", "Steer with both grips",
			"Leftorium (left-handed)", "Swap sticks", "Gun follows hand", "Gun size",
			"Hand movement", "Controller rumble", "Rumble strength %", "Gun forward / back", "Gun up / down", "Gun right / left", "Aim dot", "HUD", "VR captions", "[VR] in my name online", "Aim dot size",
			"Show body (restart)", "See yourself in mirrors (restart)", "Crouch for real",
			"Resolution (restart)", "Menu size % (restart)", "Menu distance cm (restart)", "Steady observer view (restart)", "Refresh rate", "Anti-aliasing (restart)", "Show stats", "Observer view through scopes", "Comfort vignette", "Damage from the side", "Hide status readout", "Large menu text",
			"Use / activate", "Previous weapon", "Next ammo type", "Paintball",
			"Walk direction", "Analog walking", "Trigger pull", "Stick dead zone", "Stick full speed at",
			"Physical play", "Holsters on the body", "Holster height", "Manual reload",
			"Swing to hit", "Wrist display", "Glasses to your eyes", "Two hands on long guns", "Rack the slide", "Ammo on the gun", "Room-scale", "Wall fade",
			"Pass the gun between hands", "Gun weight", "Reload hints", "Dropped magazines", "Grab from a distance",
			"Catch grenades", "Doors and switches by hand", "Climb ladders by hand", "Swim with your arms",
			"Autosave", "Check for updates", "Show on Discord",
			"Debug: god mode", "Debug: walk through walls", "Debug: all weapons+gear",
			"Debug: kill all enemies", "Debug: all missions", "Debug: show position",
			"Debug: skip level (R grip + B)" };
		kGap = LabelColumnText(kGap, kLabels, sizeof(kLabels) / sizeof(kLabels[0]));
	}

	switch (nId)
	{
	case FOLDER_ID_VR:
	{
		// RECENTER, AT THE TOP. It was both thumbsticks clicked together, which is
		// also Virtual Desktop's own overlay, and the VR host treated the same
		// chord as a debug trigger that saved three screenshots a time. Now: this
		// row, or hold the headset's Meta button (the runtime's own recenter).
		AddTextItem("Recenter", CMD_VR_RECENTER, 0);
		// THE HOLODECK (house standard 26): fit the hands and each gun to the
		// player's own controllers, and a firing range to try them. Only where
		// its layer ships; greyed until a level is loaded (OnFocus).
		m_pHolo[0] = m_pHolo[1] = m_pHolo[2] = LTNULL;
		if (VRFeatures::Installed())
		{
			m_pHolo[0] = AddTextItem("Holodeck: fit hands and guns", CMD_VR_HOLO_GRIP, 0);
			m_pHolo[1] = AddTextItem("Holodeck: Firing Range", CMD_VR_HOLO_RANGE, 0);
			m_pHolo[2] = AddTextItem("Reset the Holodeck's fit", CMD_VR_HOLO_RESET, 0);
		}
		// THE UPDATE NOTICE (house standard 39): a line, only when the port's
		// latest release is newer than this one. The game never downloads it.
		if (*VRServices::UpdateAvailable())
		{
			char sz[128];
			sprintf(sz, "Update available: v%s. Get it with the Game Or Die Installer.", VRServices::UpdateAvailable());
			CLTGUITextItemCtrl* pUp = AddTextItem(sz, 0, 0, LTFALSE, GetSmallFont());
			if (pUp) pUp->Enable(LTFALSE);
		}
		// THE ONLINE RECORD AND RANK (house standard 46.5), once something has
		// been played online: two lines, the rank in the game's own words.
		{
			char sz1[160], sz2[160];
			VRMatch::RecordLines(sz1, sizeof(sz1), sz2, sizeof(sz2));
			if (sz1[0])
			{
				CLTGUITextItemCtrl* pR1 = AddTextItem(sz1, 0, 0, LTFALSE, GetSmallFont());
				if (pR1) pR1->Enable(LTFALSE);
				CLTGUITextItemCtrl* pR2 = AddTextItem(sz2, 0, 0, LTFALSE, GetSmallFont());
				if (pR2) pR2->Enable(LTFALSE);
			}
		}
		for (int p = 0; p < kVRPageCount; ++p)
			AddTextItem((char*)kVRPages[p].pLabel, CMD_VR_PAGE + p, 0);

		// VR_DEBUG_TOOLS, testing aids, not features. All off by default, all
		// removable together: delete this block, the members in FolderVR.h, the
		// two lines each in the read and write below, and the marked blocks in
		// GameClientShell.cpp and MessageMgr.h.
		// ONLY IN A BUILD THAT CAN ACT ON THEM. The code that applies these is
		// compiled out of a release (VR_DEBUG_TOOLS 0), and a menu row that does
		// nothing is a bug report waiting to be written, so a release does not
		// show them.
		if (VRDebugToolsBuilt())
		{
			AddOnOff("Debug: god mode",           &m_bDebugGod);
			AddOnOff("Debug: walk through walls", &m_bDebugClip);
			AddOnOff("Debug: all weapons+gear",   &m_bDebugArsenal);
			// KILLS, and cannot be undone within a level: the server's remove-AI
			// handler ignores its flag and detonates every AI it finds. Named for
			// what it does.
			AddOnOff("Debug: kill all enemies",   &m_bDebugNoAI);
			AddOnOff("Debug: all missions",       &m_bDebugMissions);
			// Where am I? So a bug report can carry coordinates and the desk harness
			// can stand in the same spot: look-shot.ps1 -At "x,y,z".
			AddOnOff("Debug: show position",      &m_bDebugPos);
			AddOnOff("Debug: skip level (R grip + B)", &m_bDebugSkip);
		}
		break;
	}

	case FOLDER_ID_VR_MOVE:
		// Smooth turning is the default in every port; snap is the
		// option for anyone it does not suit.
		AddOnOff("Snap turning", &m_bSnapTurn);
		// Degrees a second; 120 is the house default.
		AddRange("Turn speed (deg/s)", &m_nTurnRate, 30, 240, 15, 120);
		// COMFORT VIGNETTE (house section): the edges of the view darken while
		// you move or turn with the sticks, quickly in and slowly out. Off by
		// default, always.
		{
			CCycleCtrl* pCycle = AddCycleItem("Comfort vignette", 0, kGap, 0, &m_nVignette);
			if (pCycle)
			{
				static const char* const kItems[] = { "Off", "Light", "Strong" };
				for (int d = 0; d < 3; ++d)
				{
					HSTRING h = g_pLTClient->CreateString((char*)kItems[d]);
					pCycle->AddString(h);
					g_pLTClient->FreeString(h);
				}
			}
		}
		// A left-handed player still moves with the left stick; this is for
		// anyone who wants move and turn the other way round.
		AddOnOff("Swap sticks", &m_bSwapSticks);
		// WORN CONTROLLERS (house rule 9 item 3): how far a trigger pull fires, how
		// far the stick moves before anything happens, and how far it goes for full
		// speed. The defaults are the feel the game always had.
		AddRange("Trigger pull", &m_nTriggerPull, 10, 90, 5, 50, 0, 1.0f, 0, "%");
		AddRange("Stick dead zone", &m_nStickDead, 5, 50, 5, 25, 0, 1.0f, 0, "%");
		AddRange("Stick full speed at", &m_nStickFull, 50, 100, 5, 100, 0, 1.0f, 0, "%");
		// WHICH WAY IS FORWARD (VRWalk.h). Head is what an omnidirectional
		// treadmill needs, the player turns with their whole body and the
		// treadmill only ever says "forward", and what many standing players
		// prefer. Body is the game as it always was.
		{
			CCycleCtrl* pCycle = AddCycleItem("Walk direction", 0, kGap, 0, &m_nWalkDir);
			if (pCycle)
			{
				static const char* const kDir[] = { "Body", "Head", "Off hand" };
				for (int d = 0; d < 3; ++d)
				{
					HSTRING h = g_pLTClient->CreateString((char*)kDir[d]);
					pCycle->AddString(h);
					g_pLTClient->FreeString(h);
				}
			}
		}
		// How far the stick is pushed is the speed, and its angle the exact
		// direction, how a treadmill reports the player's pace.
		AddOnOff("Analog walking", &m_bAnalogWalk);
		// Snowmobile and motorcycle: hold both grips and the line between the
		// controllers is the handlebar. Off, the right stick steers as before.
		AddOnOff("Steer with both grips", &m_bSteerHands);
		break;

	case FOLDER_ID_VR_BODY:
		// The body is a renderer switch (StubBody) and takes effect on the next
		// launch; the label says so. The mirror too (StubMirrorBody).
		AddOnOff("Show body (restart)", &m_bShowBody);
		// Crouch down for real (about 30 cm below where your head was at the
		// recenter) and Cate crouches, so she fits where a crouch fits.
		AddOnOff("Crouch for real", &m_bRealCrouch);
		// Walk around the room and Cate walks with you; walls stop her.
		AddOnOff("Room-scale", &m_bRoomScale);
		// Your head inside a wall she could not walk through goes dark.
		AddOnOff("Wall fade", &m_bWallFade);
		AddOnOff("See yourself in mirrors (restart)", &m_bMirrorBody);
		// In VR the camera is the head: bobbing it moves the world under
		// someone who is not moving, which is the textbook way to make a
		// person ill. Asked for by name.
		AddRange("Head bob", &m_nHeadBob, 0, 10, 1, 10, 0, 10.0f, 0, "%");
		break;

	case FOLDER_ID_VR_HANDS:
		// THE LEFTORIUM (left-handed play), named for Ned Flanders' shop. The
		// hands swap: the gun and its trigger in the left hand, the torch in the
		// right. The sticks are their own row (Turning and Moving).
		AddOnOff("Leftorium (left-handed)", &m_bLeftorium);
		AddOnOff("Gun follows hand", &m_bGunAtHand);
		AddRange("Gun size", &m_nGunScale, 1, 20, 1, 10, 0, 0.1f, 1, "x");
		// TENTHS, like the aim dot. This slider stored WHOLE units and wrote them
		// back, so opening the page turned the 3.46 default into 3, and the
		// hand's travel came up short by 13% every time the page was opened.
		AddRange("Hand movement", &m_nHandTravel, 10, 120, 2, 35, 0, 0.1f, 1, "x");
		AddRange("Weapon sway", &m_nWeaponSway, 0, 10, 1, 10, 0, 10.0f, 0, "%");
		// One switch for both kinds of buzz, firing and being hit: VRHaptics
		// already gates both. VRHapticsDamage stays a console-only refinement.
		AddOnOff("Controller rumble", &m_bRumble);
		AddRange("Rumble strength %", &m_nRumbleStrength, 25, 300, 25, 100, 0, 1.0f, 0, "%");
		// Every gun moved in the hand, on top of its own tuned grip:
		// centimetres, -10 to +10 (the middle is 0).
		AddRange("Gun forward / back", &m_nGunPos[0], 0, 20, 1, 10, 10, 1.0f, 0, " cm");
		AddRange("Gun up / down", &m_nGunPos[1], 0, 20, 1, 10, 10, 1.0f, 0, " cm");
		AddRange("Gun right / left", &m_nGunPos[2], 0, 20, 1, 10, 10, 1.0f, 0, " cm");
		// CATE'S OWN HANDS: fingers that follow the trigger, grip and touch, at
		// both controllers (VRHands.cpp). The gloves: ours, painted, or her
		// outfit's own when setup has made them from the game's files.
		AddOnOff("Cate's hands", &m_bCateHands);
		{
			CCycleCtrl* pCycle = AddCycleItem("Gloves", 0, kGap, 0, &m_nHandsOutfit);
			if (pCycle)
			{
				static const char* const kGlove[] = { "Painted", "Action", "Casual", "Scuba", "Undercover", "Winter", "Her outfit" };
				for (int d = 0; d < 7; ++d)
				{
					HSTRING h = g_pLTClient->CreateString((char*)kGlove[d]);
					pCycle->AddString(h);
					g_pLTClient->FreeString(h);
				}
			}
		}
		// PAINTBALL: every mark a shot leaves becomes a splat of paint. Modern is
		// ours; Classic is the four-colour splat GoldenEye made famous. It
		// changes the next mark; the ones already there stay.
		{
			CCycleCtrl* pCycle = AddCycleItem("Paintball", 0, kGap, 0, &m_nPaintball);
			if (pCycle)
			{
				static const char* const kPaint[] = { "Off", "Modern", "Classic" };
				for (int d = 0; d < 3; ++d)
				{
					HSTRING h = g_pLTClient->CreateString((char*)kPaint[d]);
					pCycle->AddString(h);
					g_pLTClient->FreeString(h);
				}
			}
		}
		break;

	case FOLDER_ID_VR_SCREEN:
		AddOnOff("Aim dot", &m_bAimDot);
		// Tenths of a world unit: 10 is a real laser dot, about 17 mm across.
		AddRange("Aim dot size", &m_nAimDotSize, 3, 30, 1, 20, 0, 0.1f, 1, "");
		// THE HUD (house standard 32): where the game's 2D HUD sits. Follows you
		// holds still and glides back into view once you turn well away; Fixed in
		// the room stays where it was put (a recenter brings it back); Locked to
		// your view rides the head as before. VRHudFollow 1, 2, 0.
		{
			CCycleCtrl* pCycle = AddCycleItem("HUD", 0, kGap, 0, &m_nHudFollow);
			if (pCycle)
			{
				static const char* const kHud[] = { "Follows you", "Fixed in the room", "Locked to your view" };
				for (int d = 0; d < 3; ++d)
				{
					HSTRING h = g_pLTClient->CreateString((char*)kHud[d]);
					pCycle->AddString(h);
					g_pLTClient->FreeString(h);
				}
			}
		}
		AddOnOff("VR captions", &m_bVRCaptions);
		// Multiplayer: "[VR] " in front of the name other players see
		// (VRNetPlayerName, GameClientShell.cpp). Takes effect at the next join.
		AddOnOff("[VR] in my name online", &m_bNameTag);
		// Callouts online: First Blood, Double Kill, Multi Kill, the sprees
		// (VRMatch.h). Silent, in the game's own font.
		AddOnOff("Kill callouts online", &m_bCallouts);
		// The death view online: the match on a table until the respawn.
		AddOnOff("Match on a table when I die", &m_bMatchTable);
		AddOnOff("Match on a table behind the menu", &m_bMatchPause);
		AddOnOff("Large menu text", &m_bBigMenuText);
		// DAMAGE FROM THE SIDE: Directional draws a slice of a ring in front of
		// the eyes toward the attacker (and the flash at half); Classic is the
		// game's own whole-screen flash.
		{
			CCycleCtrl* pCycle = AddCycleItem("Damage from the side", 0, kGap, 0, &m_nDamageDir);
			if (pCycle)
			{
				static const char* const kItems[] = { "Directional", "Classic" };
				for (int d = 0; d < 2; ++d)
				{
					HSTRING h = g_pLTClient->CreateString((char*)kItems[d]);
					pCycle->AddString(h);
					g_pLTClient->FreeString(h);
				}
			}
		}
		// THE MENU SCREEN'S SIZE AND DISTANCE are the player's. The host places
		// the panel at launch, so play-vr.ps1 reads these from autoexec.cfg.
		AddRange("Menu size % (restart)", &m_nMenuSize, 50, 150, 10, 100, 0, 1.0f, 0, "%");
		AddRange("Menu distance cm (restart)", &m_nMenuDist, 100, 300, 10, 170, 0, 1.0f, 0, " cm");
		AddOnOff("Hide status readout", &m_bHudHide);
		break;

	case FOLDER_ID_VR_SAVES:
		// AUTOSAVES (house standard 33): every few minutes of play and soon
		// after an objective, at a quiet moment, three rotating slots that the
		// Load page lists as Autosaves. Off stops both.
		{
			CCycleCtrl* pCycle = AddCycleItem("Autosave", 0, kGap, 0, &m_nAutosave);
			if (pCycle)
			{
				static const char* const kItems[] = { "Off", "Every 5 minutes", "Every 10 minutes", "Every 15 minutes" };
				for (int d = 0; d < 4; ++d)
				{
					HSTRING h = g_pLTClient->CreateString((char*)kItems[d]);
					pCycle->AddString(h);
					g_pLTClient->FreeString(h);
				}
			}
		}
		// One question to the port's GitHub releases at start; a line on the
		// first VR Options page when there is a newer one. Nothing downloads.
		AddOnOff("Check for updates", &m_bUpdateCheck);
		// What you are playing on your Discord profile, with a link to get it.
		AddOnOff("Show on Discord", &m_bDiscord);
		break;

	case FOLDER_ID_VR_GRAPHICS:
		// PERCENT OF THE HEADSET'S OWN RESOLUTION. The game's screen size is fixed
		// when it starts, so the launcher applies this on the next launch
		// (play-vr.ps1 reads it from autoexec.cfg with the headset's recommended
		// size); the label says so. 100 is the headset's size; lower is lighter on
		// a weaker GPU. A row that names its value: as a slider it showed no
		// number, and players asked what they had set.
		{
			CCycleCtrl* pRes = AddCycleItem("Resolution (restart)", 0, kGap, 0, &m_nResIdx);
			if (pRes)
			{
				for (int r = 60; r <= 125; r += 5)
				{
					char sz[8];
					sprintf(sz, "%d%%", r);
					HSTRING h = g_pLTClient->CreateString(sz);
					pRes->AddString(h);
					g_pLTClient->FreeString(h);
				}
			}
		}
		// THE HEADSET'S REFRESH RATE: only the rates the headset offers, lowest
		// first, filled in OnFocus from the host (block v23). Changed at once on
		// leaving the page, no restart. Above 95 the game runs at the rate halved
		// until it is under 110 (120 Hz: 60 game frames, each shown twice).
		m_pRefreshCtrl = AddCycleItem("Refresh rate", 0, kGap, 0, &m_nRefreshIdx);
		// MULTISAMPLING in the renderer (StubMSAA). Measured free at 4x; the
		// shards it once drew through alpha-tested lattices were the world pass
		// not clearing, fixed in the renderer. Set at launch, so: restart.
		{
			CCycleCtrl* pCycle = AddCycleItem("Anti-aliasing (restart)", 0, kGap, 0, &m_nAntiAlias);
			if (pCycle)
			{
				static const char* const kItems[] = { "Off", "2x", "4x", "8x" };
				for (int d = 0; d < 4; ++d)
				{
					HSTRING h = g_pLTClient->CreateString((char*)kItems[d]);
					pCycle->AddString(h);
					g_pLTClient->FreeString(h);
				}
			}
		}
		// The frame rate, the frames that missed the headset, and the eye size.
		AddOnOff("Show stats", &m_bShowStats);
		// THE DESKTOP VIEW for a stream or a recording: on, the monitor shows a
		// steadied, level cut-out of the right eye that follows the head's turns
		// but not its wobble; off, the eye as it is. The host sets it up at
		// launch, so the label says restart.
		AddOnOff("Steady observer view (restart)", &m_bSpectator);
		// A scope at the eye fills the desktop view with its picture (0.2 s fade).
		AddOnOff("Observer view through scopes", &m_bScopeObserver);
		break;

	case FOLDER_ID_VR_PHYSICAL:
	{
		// THE GAME IN YOUR HANDS (VRPhysical.h). Every part is its own row and
		// every button still does what it did: the wheel and the D-pad still
		// change weapons, the reload button still reloads (with manual reload
		// it ejects), the trigger with the fists still chops.
		CVRPhysPresetCtrl* pP = debug_new(CVRPhysPresetCtrl);
		HSTRING hStr = g_pLTClient->CreateString("Physical play");
		const LTBOOL bOk = pP->Create(g_pLTClient, hStr, GetDefaultFont(), kGap, 0, &m_nPhysPreset, m_nAlignment);
		g_pLTClient->FreeString(hStr);
		if (!bOk) debug_delete(pP);
		else
		{
			static const char* const kPreset[] = { "Buttons (simple)", "Physical", "Custom" };
			for (int s = 0; s < 3; ++s)
			{
				HSTRING h = g_pLTClient->CreateString((char*)kPreset[s]);
				pP->AddString(h);
				g_pLTClient->FreeString(h);
			}
			pP->SetColor(m_hSelectedColor, m_hNonSelectedColor, m_hDisabledColor);
			pP->SetHelpID(0);
			pP->SetTransparentColor(m_hTransparentColor);
			pP->m_pFolder = this;
			AddFreeControl(pP);
		}
		// Draw by gripping where it is worn: gun-side hip, over the gun-side
		// shoulder, the chest, the belt. Grip at the slot of the gun in the
		// hand to put it away.
		AddOnOff("Holsters on the body", &m_bHolsters);
		// Centimetres, -15 to +15 (the middle is 0): all the holsters up or down.
		AddRange("Holster height", &m_nHolsterHeight, 0, 30, 1, 15, 15, 1.0f, 0, " cm");
		// The reload button ejects; the off hand brings a clip from the pouch
		// on the off-side hip to the gun.
		AddOnOff("Manual reload", &m_bManualReload);
		// With manual reload: a gun fired empty needs its slide pulled by
		// the off hand after the new clip goes in.
		AddOnOff("Rack the slide", &m_bRackSlide);
		// A hand swung fast enough hits who it passes through.
		AddOnOff("Swing to hit", &m_bSwingMelee);
		// Health, armor and the clip on the off-hand wrist.
		AddOnOff("Wrist display", &m_bWristHud);
		// The clip and the rounds left, beside the gun. Not part of the
		// Physical/Buttons choice: it suits either.
		AddOnOff("Ammo on the gun", &m_bAmmoOnGun);
		// The sunglasses go on only while they are held to the eyes.
		AddOnOff("Glasses to your eyes", &m_bGlassesToFace);
		// The coin and the lipsticks: hold the trigger, swing, let go.
		AddOnOff("Throw by hand", &m_bThrowByHand);
		// The off hand on a long gun's front: the gun aims from hand to hand.
		AddOnOff("Two hands on long guns", &m_bTwoHanded);
		break;
	}

	case FOLDER_ID_VR_WORLD:
	{
		// HANDS IN THE WORLD (VRPhysical.h, the last big update's second round):
		// what the hands do beyond the holsters and the reload. Each is its own
		// row, and the buttons still do everything they did.
		// The off hand grips the gun hand and pulls away: the gun changes hands.
		AddOnOff("Pass the gun between hands", &m_bPassGun);
		// A fast swing trails a little and a shot kicks the gun up (the game's
		// own kick per weapon). Off by default: it changes how aiming feels.
		{
			CCycleCtrl* pCycle = AddCycleItem("Gun weight", 0, kGap, 0, &m_nGunWeight);
			if (pCycle)
			{
				static const char* const kW[] = { "Off", "Light", "Heavy" };
				for (int d = 0; d < 3; ++d)
				{
					HSTRING h = g_pLTClient->CreateString((char*)kW[d]);
					pCycle->AddString(h);
					g_pLTClient->FreeString(h);
				}
			}
		}
		// With manual reload: a ring at the next step (the pouch, the gun, the
		// slide) until five clean reloads of that gun in a row.
		{
			CCycleCtrl* pCycle = AddCycleItem("Reload hints", 0, kGap, 0, &m_nReloadHints);
			if (pCycle)
			{
				static const char* const kH[] = { "Until learned", "Always", "Off" };
				for (int d = 0; d < 3; ++d)
				{
					HSTRING h = g_pLTClient->CreateString((char*)kH[d]);
					pCycle->AddString(h);
					g_pLTClient->FreeString(h);
				}
			}
		}
		// With manual reload: an ejected or empty clip falls to the floor.
		AddOnOff("Dropped magazines", &m_bMagazines);
		// Point at a pickup, grip, pull back: it flies to the hand.
		AddOnOff("Grab from a distance", &m_bGrabFar);
		// Grip next to a grenade to hold it; let go to throw it back.
		AddOnOff("Catch grenades", &m_bCatchGrenade);
		// Push or grip a door, switch or console to use it.
		AddOnOff("Doors and switches by hand", &m_bUseByHand);
		// Grip on a ladder and pull to climb.
		AddOnOff("Climb ladders by hand", &m_bClimbByHand);
		// In water, grip and stroke to swim.
		AddOnOff("Swim with your arms", &m_bSwimByArms);
		break;
	}

	case FOLDER_ID_VR_STYLE:
	{
		// PLAY STYLE, asked once before the first new game in VR (FolderSingle):
		// the Physical Play preset, chosen before it matters. Physical also
		// puts Cate's hands on, which the holsters and the hand reload are
		// built around. Short lines in the small font: the menu panel is narrow.
		AddTextItem("Physical", CMD_VR_STYLE_PHYS, 0);
		static const char* const kPhys[] = { "Draw from holsters on your body,",
			"reload by hand, swing to punch,", "a wrist display, glasses to your eyes." };
		for (int i = 0; i < 3; ++i)
		{
			CLTGUITextItemCtrl* pT = AddTextItem((char*)kPhys[i], 0, 0, LTFALSE, GetSmallFont());
			if (pT) pT->Enable(LTFALSE);
		}
		CLTGUITextItemCtrl* pGap = AddTextItem(" ", 0, 0, LTFALSE, GetSmallFont());
		if (pGap) pGap->Enable(LTFALSE);
		AddTextItem("Buttons", CMD_VR_STYLE_BTNS, 0);
		static const char* const kBtns[] = { "Everything on the controller buttons,", "the way the game was made." };
		for (int i = 0; i < 2; ++i)
		{
			CLTGUITextItemCtrl* pT = AddTextItem((char*)kBtns[i], 0, 0, LTFALSE, GetSmallFont());
			if (pT) pT->Enable(LTFALSE);
		}
		pGap = AddTextItem(" ", 0, 0, LTFALSE, GetSmallFont());
		if (pGap) pGap->Enable(LTFALSE);
		CLTGUITextItemCtrl* pNote = AddTextItem("Change it any time: VR Options > Physical Play.", 0, 0, LTFALSE, GetSmallFont());
		if (pNote) pNote->Enable(LTFALSE);
		break;
	}

	case FOLDER_ID_VR_CONTROLS:
	{
		// Which controllers this map is for. Not selectable; its text is set
		// in OnFocus, because the controller in the player's hands can change
		// between two visits to the page.
		m_pBindHeader = AddTextItem("Quest controllers", 0, 0);
		if (m_pBindHeader) m_pBindHeader->Enable(LTFALSE);
		for (int a = 0; a < VRBinds::ACT_COUNT; ++a)
		{
			CVRBindCtrl* pCtrl = debug_new(CVRBindCtrl);
			HSTRING hStr = g_pLTClient->CreateString((char*)VRBinds::ActLabel(a));
			const LTBOOL bOk = pCtrl->Create(g_pLTClient, hStr, GetDefaultFont(), kGap, 0, &m_nBind[a], m_nAlignment);
			g_pLTClient->FreeString(hStr);
			if (!bOk) { debug_delete(pCtrl); m_pBindRows[a] = LTNULL; continue; }
			pCtrl->SetColor(m_hSelectedColor, m_hNonSelectedColor, m_hDisabledColor);
			pCtrl->SetHelpID(0);
			pCtrl->SetTransparentColor(m_hTransparentColor);
			pCtrl->m_ppRows = m_pBindRows;
			pCtrl->m_nRow = a;
			m_pBindRows[a] = pCtrl;
			AddFreeControl(pCtrl);
		}
		AddTextItem("Reset to defaults", CMD_VR_BIND_RESET, 0);
		// THE BRANDS WITH FEWER BUTTONS (house standard 27): what stands in
		// for the buttons they lack, read off this page.
		{
			const char* kNotes[] = {
				"Valve Index: left A is X, left B is Y; hold left B for the menu.",
				"Vive and Windows Mixed Reality: press the top of the trackpad for B/Y,",
				"the bottom for A/X. The menu button is the menu." };
			for (int i = 0; i < 3; ++i)
			{
				CLTGUITextItemCtrl* pN = AddTextItem((char*)kNotes[i], 0, 0, LTFALSE, GetSmallFont());
				if (pN) pN->Enable(LTFALSE);
			}
		}
		break;
	}
	}

	if (!CBaseFolder::Build()) return LTFALSE;

	UseBack(LTTRUE, LTTRUE);
	return LTTRUE;
}

// The strings a Controls row cycles through depend on the controller (the
// Frame has a D-pad and shoulders), so they are filled in on every visit.
void CFolderVR::FillBindRows()
{
	m_bBindFrame = VRBinds::Frame();
	if (m_pBindHeader)
	{
		HSTRING h = g_pLTClient->CreateString(m_bBindFrame
			? "Steam Frame controllers"
			: (m_bLeftorium ? "Quest controllers - left-handed, so X/Y and A/B swap sides"
							: "Quest controllers"));
		m_pBindHeader->RemoveAll();
		m_pBindHeader->AddString(h);
		g_pLTClient->FreeString(h);
	}
	const int nPads = VRBinds::PadCount(m_bBindFrame);
	for (int a = 0; a < VRBinds::ACT_COUNT; ++a)
	{
		CVRBindCtrl* pCtrl = m_pBindRows[a];
		if (!pCtrl) continue;
		pCtrl->RemoveAll();
		for (int p = 0; p < nPads; ++p)
		{
			HSTRING h = g_pLTClient->CreateString((char*)VRBinds::PadLabel(p, m_bBindFrame));
			pCtrl->AddString(h);
			g_pLTClient->FreeString(h);
		}
		m_nBind[a] = VRBinds::Get(a, m_bBindFrame);
		pCtrl->SetSelIndex(m_nBind[a]);
	}
}

void CFolderVR::OnFocus(LTBOOL bFocus)
{
	if (bFocus && GetFolderID() == FOLDER_ID_VR)
	{
		const LTBOOL bHolo = VRFeatures::Ready() ? LTTRUE : LTFALSE;
		for (int i = 0; i < 3; ++i)
			if (m_pHolo[i]) m_pHolo[i]->Enable(bHolo);
	}
	if (bFocus)
	{
		m_nHeadBob     = (int)(10.0f * CVarF("HeadBob", 1.0f));
		m_nWeaponSway  = (int)(10.0f * CVarF("WeaponSway", 1.0f));
		m_bSnapTurn    = (CVarF("VRSnapTurn", 0.0f) > 0.0f);
		m_nTurnRate    = (int)(CVarF("VRTurnSpeed", 120.0f) + 0.5f);
		m_bSteerHands  = (CVarF("VRVehicleSteer", 1.0f) > 0.0f);
		m_bLeftorium   = (CVarF("VRLeftorium", 0.0f) > 0.0f);
		m_bSwapSticks  = (CVarF("VRSwapSticks", 0.0f) > 0.0f);
		m_nTriggerPull = (int)(100.0f * CVarF("VRTriggerPull", 0.5f) + 0.5f);
		m_nStickDead   = (int)(100.0f * CVarF("VRStickDeadzone", 0.25f) + 0.5f);
		m_nStickFull   = (int)(100.0f * CVarF("VRStickFull", 1.0f) + 0.5f);
		m_nWalkDir     = (int)(CVarF("VRWalkDir", 0.0f) + 0.5f);
		if (m_nWalkDir < 0 || m_nWalkDir > 2) m_nWalkDir = 0;
		m_bAnalogWalk  = (CVarF("VRAnalogWalk", 0.0f) > 0.0f);
		m_bGunAtHand   = (CVarF("VRGunAtHand", 1.0f) > 0.0f);
		m_bRumble      = (CVarF("VRHaptics", 1.0f) > 0.0f);
		m_bHudHide      = (CVarF("VRHudHide", 0.0f) > 0.0f);
		m_bMatchRefresh = (CVarF("VRMatchRefresh", 0.0f) > 0.0f);
		{
			const int nMs = (int)(CVarF("VRAntiAlias", 4.0f) + 0.5f);
			m_nAntiAlias = (nMs >= 8) ? 3 : (nMs >= 4) ? 2 : (nMs >= 2) ? 1 : 0;
		}
		m_bShowStats     = (CVarF("VRShowStats", 0.0f) > 0.0f);
		m_bScopeObserver = (CVarF("VRScopeObserver", 1.0f) > 0.0f);
		m_nVignette      = (int)(CVarF("VRVignette", 0.0f) + 0.5f);
		if (m_nVignette < 0 || m_nVignette > 2) m_nVignette = 0;
		m_nDamageDir     = (CVarF("VRDamageDir", 1.0f) > 0.0f) ? 0 : 1;
		// The refresh rates on offer, and the saved one snapped to the nearest.
		// An old "match headset refresh rate" setting means the highest.
		{
			m_nRefreshCount = VRShared::RefreshRates(m_fRefreshList, 8);
			float fSaved = CVarF("VRRefreshHz", 0.0f);
			if (fSaved <= 0.0f) fSaved = m_bMatchRefresh ? 1000.0f : 90.0f;
			m_nRefreshIdx = 0;
			for (int r = 1; r < m_nRefreshCount; ++r)
				if (fabsf(m_fRefreshList[r] - fSaved) < fabsf(m_fRefreshList[m_nRefreshIdx] - fSaved)) m_nRefreshIdx = r;
			if (m_pRefreshCtrl)
			{
				m_pRefreshCtrl->RemoveAll();
				for (int r = 0; r < m_nRefreshCount || (r == 0 && m_nRefreshCount == 0); ++r)
				{
					char sz[40];
					if (m_nRefreshCount == 0) strcpy(sz, "As the headset has it");
					else sprintf(sz, "%.0f Hz", m_fRefreshList[r]);
					HSTRING h = g_pLTClient->CreateString(sz);
					m_pRefreshCtrl->AddString(h);
					g_pLTClient->FreeString(h);
				}
			}
		}
		m_nRumbleStrength = (int)(CVarF("VRHapticsStrength", 100.0f) + 0.5f);
		if (m_nRumbleStrength < 25)  m_nRumbleStrength = 25;
		if (m_nRumbleStrength > 300) m_nRumbleStrength = 300;
		{
			static const char* const kPos[3] = { "VRGunPosForward", "VRGunPosUp", "VRGunPosRight" };
			for (int a = 0; a < 3; ++a)
			{
				const float f = CVarF((char*)kPos[a], 0.0f);
				m_nGunPos[a] = (int)(f + (f < 0.0f ? -0.5f : 0.5f)) + 10;
				if (m_nGunPos[a] < 0)  m_nGunPos[a] = 0;
				if (m_nGunPos[a] > 20) m_nGunPos[a] = 20;
			}
		}
		m_bCateHands   = (CVarF("VRCateHands", 1.0f) > 0.0f);
		m_nHandsOutfit = (int)(CVarF("VRHandsOutfit", 6.0f) + 0.5f);
		if (m_nHandsOutfit < 0 || m_nHandsOutfit > 6) m_nHandsOutfit = 6;
		m_nPaintball = (int)(CVarF("VRPaintball", 0.0f) + 0.5f);
		if (m_nPaintball < 0 || m_nPaintball > 2) m_nPaintball = 0;
		m_nGunScale    = (int)(10.0f * CVarF("VRViewModelSize", 1.0f));
		m_nHandTravel  = (int)(10.0f * CVarF("VRHandPosScale", 3.46f) + 0.5f);
		m_bAimDot      = (CVarF("VRAimMarker", 1.0f) > 0.0f);
		m_bDebugSkip   = (CVarF("VRDebugSkip", 0.0f) > 0.0f);	// VR_DEBUG_TOOLS
		m_bDebugGod    = (CVarF("VRDebugGod", 0.0f) > 0.0f);
		m_bDebugClip   = (CVarF("VRDebugClip", 0.0f) > 0.0f);
		m_bDebugNoAI   = (CVarF("VRDebugNoAI", 0.0f) > 0.0f);
		m_bDebugMissions = (CVarF("VRDebugMissions", 0.0f) > 0.0f);
		m_bDebugArsenal  = (CVarF("VRDebugArsenal", 0.0f) > 0.0f);
		m_bDebugPos      = (CVarF("VRDebugPos", 0.0f) > 0.0f);
		m_bVRCaptions  = (CVarF("VRCaptions", 1.0f) > 0.0f);
		{
			const int nHud = (int)(CVarF("VRHudFollow", 1.0f) + 0.5f);
			m_nHudFollow = (nHud == 2) ? 1 : (nHud == 0) ? 2 : 0;
		}
		m_bNameTag     = (CVarF("VRNameTag", 1.0f) > 0.0f);
		m_bCallouts    = (CVarF("VRCallouts", 1.0f) > 0.0f);
		m_bMatchTable  = (CVarF("VRMatchTable", 1.0f) > 0.0f);
		m_bMatchPause  = (CVarF("VRMatchTablePause", 1.0f) > 0.0f);
		m_nAimDotSize  = (int)(10.0f * CVarF("VRAimMarkerWorldSize", 2.0f));
		m_bBigMenuText = (CVarF("VRMenuBigSubs", 1.0f) > 0.0f);
		m_bShowBody    = (CVarF("VRShowBody", 1.0f) > 0.0f);
		m_bRealCrouch  = (CVarF("VRRealCrouch", 0.0f) > 0.0f);
		m_bMirrorBody  = (CVarF("StubMirrorBody", 1.0f) > 0.0f);
		m_nResolution  = (int)(CVarF("VRResolution", 100.0f) + 0.5f);
		m_nResolution  = ((m_nResolution + 2) / 5) * 5;
		if (m_nResolution < 60)  m_nResolution = 60;
		if (m_nResolution > 125) m_nResolution = 125;
		m_nResIdx      = (m_nResolution - 60) / 5;
		m_nMenuSize    = (int)(CVarF("VRMenuSize", 100.0f) + 0.5f);
		m_nMenuSize    = ((m_nMenuSize + 5) / 10) * 10;
		if (m_nMenuSize < 50)  m_nMenuSize = 50;
		if (m_nMenuSize > 150) m_nMenuSize = 150;
		m_nMenuDist    = (int)(CVarF("VRMenuDist", 170.0f) + 0.5f);
		m_nMenuDist    = ((m_nMenuDist + 5) / 10) * 10;
		if (m_nMenuDist < 100) m_nMenuDist = 100;
		if (m_nMenuDist > 300) m_nMenuDist = 300;
		m_bSpectator   = (CVarF("VRSpectator", 1.0f) > 0.0f);
		// PHYSICAL PLAY: every part is off by default.
		m_bHolsters      = (CVarF("VRHolsters", 0.0f) > 0.0f);
		m_nHolsterHeight = (int)(CVarF("VRHolsterHeight", 0.0f) + (CVarF("VRHolsterHeight", 0.0f) < 0.0f ? -0.5f : 0.5f)) + 15;
		if (m_nHolsterHeight < 0)  m_nHolsterHeight = 0;
		if (m_nHolsterHeight > 30) m_nHolsterHeight = 30;
		m_bManualReload  = (CVarF("VRManualReload", 0.0f) > 0.0f);
		m_bSwingMelee    = (CVarF("VRSwingMelee", 0.0f) > 0.0f);
		m_bWristHud      = (CVarF("VRWristHud", 1.0f) > 0.0f);
		m_bGlassesToFace = (CVarF("VRGlassesToFace", 0.0f) > 0.0f);
		m_bThrowByHand   = (CVarF("VRThrowByHand", 0.0f) > 0.0f);
		m_bTwoHanded     = (CVarF("VRTwoHanded", 1.0f) > 0.0f);
		m_bRackSlide     = (CVarF("VRRackSlide", 0.0f) > 0.0f);
		m_bRoomScale     = (CVarF("VRRoomScale", 1.0f) > 0.0f);
		m_bWallFade      = (CVarF("VRWallFade", 1.0f) > 0.0f);
		m_bAmmoOnGun     = (CVarF("VRAmmoOnGun", 0.0f) > 0.0f);
		m_bPassGun       = (CVarF("VRPassGun", 1.0f) > 0.0f);
		m_nGunWeight     = (int)(CVarF("VRGunWeight", 0.0f) + 0.5f);
		if (m_nGunWeight < 0 || m_nGunWeight > 2) m_nGunWeight = 0;
		{
			const int nH = (int)(CVarF("VRReloadHints", 1.0f) + 0.5f);
			m_nReloadHints = (nH == 2) ? 1 : (nH == 0) ? 2 : 0;
		}
		m_bMagazines     = (CVarF("VRMagazines", 1.0f) > 0.0f);
		m_bGrabFar       = (CVarF("VRGrabFar", 1.0f) > 0.0f);
		m_bCatchGrenade  = (CVarF("VRCatchGrenade", 1.0f) > 0.0f);
		m_bUseByHand     = (CVarF("VRUseByHand", 1.0f) > 0.0f);
		m_bClimbByHand   = (CVarF("VRClimbByHand", 1.0f) > 0.0f);
		m_bSwimByArms    = (CVarF("VRSwimByArms", 1.0f) > 0.0f);
		m_nPhysPreset    = PhysicalPresetNow();
		{
			const int nMin = (int)(CVarF("VRAutosave", 5.0f) + 0.5f);
			m_nAutosave = (nMin <= 0) ? 0 : (nMin <= 7) ? 1 : (nMin <= 12) ? 2 : 3;
		}
		m_bUpdateCheck   = (CVarF("VRUpdateCheck", 1.0f) > 0.0f);
		m_bDiscord       = (CVarF("VRDiscord", 1.0f) > 0.0f);

		// Clamp what came out of the config into the ranges the controls
		// offer. A slider handed a value outside its range draws its thumb
		// off the end of the track, which reads as a broken menu.
		if (m_nGunScale < 1)   m_nGunScale = 1;
		if (m_nGunScale > 20)  m_nGunScale = 20;
		if (m_nHandTravel < 10) m_nHandTravel = 10;
		if (m_nHandTravel > 120) m_nHandTravel = 120;
		if (m_nAimDotSize < 3) m_nAimDotSize = 3;
		if (m_nAimDotSize > 30) m_nAimDotSize = 30;
		if (m_nTurnRate < 30)  m_nTurnRate = 30;
		if (m_nTurnRate > 240) m_nTurnRate = 240;

		if (GetFolderID() == FOLDER_ID_VR_CONTROLS) FillBindRows();

		UpdateData(LTFALSE);
	}
	else
	{
		UpdateData();

		WriteConsoleFloat("HeadBob",         (LTFLOAT)m_nHeadBob / 10.0f);
		WriteConsoleFloat("WeaponSway",      (LTFLOAT)m_nWeaponSway / 10.0f);
		WriteConsoleInt  ("VRSnapTurn",      (int)m_bSnapTurn);
		// The keyboard's NormalTurnRate/FastTurnRate are left alone (flat play).
		WriteConsoleFloat("VRTurnSpeed",     (LTFLOAT)m_nTurnRate);
		WriteConsoleInt  ("VRVehicleSteer",  (int)m_bSteerHands);
		WriteConsoleInt  ("VRLeftorium",     (int)m_bLeftorium);
		WriteConsoleInt  ("VRSwapSticks",    (int)m_bSwapSticks);
		WriteConsoleFloat("VRTriggerPull",   0.01f * (LTFLOAT)m_nTriggerPull);
		WriteConsoleFloat("VRStickDeadzone", 0.01f * (LTFLOAT)m_nStickDead);
		WriteConsoleFloat("VRStickFull",     0.01f * (LTFLOAT)m_nStickFull);
		WriteConsoleInt  ("VRWalkDir",       m_nWalkDir);
		WriteConsoleInt  ("VRAnalogWalk",    (int)m_bAnalogWalk);
		WriteConsoleInt  ("VRGunAtHand",     (int)m_bGunAtHand);
		WriteConsoleInt  ("VRHaptics",       (int)m_bRumble);
		WriteConsoleInt  ("VRHapticsStrength", m_nRumbleStrength);
		WriteConsoleInt  ("VRHudHide",       (int)m_bHudHide);
		if (m_nRefreshCount > 0 && m_nRefreshIdx >= 0 && m_nRefreshIdx < m_nRefreshCount)
		{
			// The row replaces "match headset refresh rate".
			WriteConsoleFloat("VRRefreshHz", m_fRefreshList[m_nRefreshIdx]);
			m_bMatchRefresh = LTFALSE;
		}
		WriteConsoleInt  ("VRMatchRefresh",  (int)m_bMatchRefresh);
		{
			static const int kMs[4] = { 1, 2, 4, 8 };
			WriteConsoleInt("VRAntiAlias", kMs[(m_nAntiAlias < 0 || m_nAntiAlias > 3) ? 2 : m_nAntiAlias]);
		}
		WriteConsoleInt  ("VRShowStats",     (int)m_bShowStats);
		WriteConsoleInt  ("VRScopeObserver", (int)m_bScopeObserver);
		WriteConsoleInt  ("VRVignette",      m_nVignette);
		WriteConsoleInt  ("VRDamageDir",     m_nDamageDir == 1 ? 0 : 1);
		WriteConsoleFloat("VRGunPosForward", (LTFLOAT)(m_nGunPos[0] - 10));
		WriteConsoleFloat("VRGunPosUp",      (LTFLOAT)(m_nGunPos[1] - 10));
		WriteConsoleFloat("VRGunPosRight",   (LTFLOAT)(m_nGunPos[2] - 10));
		WriteConsoleInt  ("VRCateHands",     (int)m_bCateHands);
		WriteConsoleInt  ("VRHandsOutfit",   m_nHandsOutfit);
		WriteConsoleInt  ("VRPaintball",     m_nPaintball);
		WriteConsoleFloat("VRViewModelSize", (LTFLOAT)m_nGunScale / 10.0f);
		WriteConsoleFloat("VRHandPosScale",  (LTFLOAT)m_nHandTravel / 10.0f);
		WriteConsoleInt  ("VRAimMarker",     (int)m_bAimDot);
		WriteConsoleInt  ("VRDebugSkip",     (int)m_bDebugSkip);	// VR_DEBUG_TOOLS
		WriteConsoleInt  ("VRDebugGod",      (int)m_bDebugGod);
		WriteConsoleInt  ("VRDebugClip",     (int)m_bDebugClip);
		WriteConsoleInt  ("VRDebugNoAI",     (int)m_bDebugNoAI);
		WriteConsoleInt  ("VRDebugMissions", (int)m_bDebugMissions);
		WriteConsoleInt  ("VRDebugArsenal",  (int)m_bDebugArsenal);
		WriteConsoleInt  ("VRDebugPos",      (int)m_bDebugPos);
		WriteConsoleInt  ("VRCaptions",      (int)m_bVRCaptions);
		WriteConsoleInt  ("VRHudFollow",     m_nHudFollow == 1 ? 2 : m_nHudFollow == 2 ? 0 : 1);
		WriteConsoleInt  ("VRNameTag",       (int)m_bNameTag);
		WriteConsoleInt  ("VRCallouts",      (int)m_bCallouts);
		WriteConsoleInt  ("VRMatchTable",    (int)m_bMatchTable);
		WriteConsoleInt  ("VRMatchTablePause", (int)m_bMatchPause);
		WriteConsoleFloat("VRAimMarkerWorldSize", (LTFLOAT)m_nAimDotSize / 10.0f);
		WriteConsoleInt  ("VRMenuBigSubs",   (int)m_bBigMenuText);
		WriteConsoleInt  ("VRShowBody",      (int)m_bShowBody);
		WriteConsoleInt  ("VRRealCrouch",    (int)m_bRealCrouch);
		WriteConsoleInt  ("StubMirrorBody",  (int)m_bMirrorBody);
		if (m_nResIdx < 0)  m_nResIdx = 0;
		if (m_nResIdx > 13) m_nResIdx = 13;
		m_nResolution = 60 + 5 * m_nResIdx;
		WriteConsoleInt  ("VRResolution",    m_nResolution);
		WriteConsoleInt  ("VRMenuSize",      m_nMenuSize);
		WriteConsoleInt  ("VRMenuDist",      m_nMenuDist);
		WriteConsoleInt  ("VRSpectator",     (int)m_bSpectator);
		WriteConsoleInt  ("VRHolsters",      (int)m_bHolsters);
		WriteConsoleFloat("VRHolsterHeight", (LTFLOAT)(m_nHolsterHeight - 15));
		WriteConsoleInt  ("VRManualReload",  (int)m_bManualReload);
		WriteConsoleInt  ("VRSwingMelee",    (int)m_bSwingMelee);
		WriteConsoleInt  ("VRWristHud",      (int)m_bWristHud);
		WriteConsoleInt  ("VRGlassesToFace", (int)m_bGlassesToFace);
		WriteConsoleInt  ("VRThrowByHand",   (int)m_bThrowByHand);
		WriteConsoleInt  ("VRTwoHanded",     (int)m_bTwoHanded);
		WriteConsoleInt  ("VRRackSlide",     (int)m_bRackSlide);
		WriteConsoleInt  ("VRRoomScale",     (int)m_bRoomScale);
		WriteConsoleInt  ("VRWallFade",      (int)m_bWallFade);
		WriteConsoleInt  ("VRAmmoOnGun",     (int)m_bAmmoOnGun);
		WriteConsoleInt  ("VRPassGun",       (int)m_bPassGun);
		WriteConsoleInt  ("VRGunWeight",     m_nGunWeight);
		WriteConsoleInt  ("VRReloadHints",   m_nReloadHints == 1 ? 2 : m_nReloadHints == 2 ? 0 : 1);
		WriteConsoleInt  ("VRMagazines",     (int)m_bMagazines);
		WriteConsoleInt  ("VRGrabFar",       (int)m_bGrabFar);
		WriteConsoleInt  ("VRCatchGrenade",  (int)m_bCatchGrenade);
		WriteConsoleInt  ("VRUseByHand",     (int)m_bUseByHand);
		WriteConsoleInt  ("VRClimbByHand",   (int)m_bClimbByHand);
		WriteConsoleInt  ("VRSwimByArms",    (int)m_bSwimByArms);
		{
			static const int kMin[4] = { 0, 5, 10, 15 };
			WriteConsoleInt("VRAutosave", kMin[(m_nAutosave < 0 || m_nAutosave > 3) ? 1 : m_nAutosave]);
		}
		WriteConsoleInt  ("VRUpdateCheck",   (int)m_bUpdateCheck);
		WriteConsoleInt  ("VRDiscord",       (int)m_bDiscord);
		// The Controls page writes the map of the controller it showed.
		if (GetFolderID() == FOLDER_ID_VR_CONTROLS)
			for (int a = 0; a < VRBinds::ACT_COUNT; ++a)
				if (m_pBindRows[a]) VRBinds::Set(a, m_bBindFrame, m_nBind[a]);

		// The engine rewrites this file on exit anyway, but not until then -
		// and a player who sets head bob to zero and is killed by a crash
		// should not have to set it again.
		g_pLTClient->WriteConfigFile("autoexec.cfg");
	}
	CBaseFolder::OnFocus(bFocus);
}

uint32 CFolderVR::OnCommand(uint32 dwCommand, uint32 dwParam1, uint32 dwParam2)
{
	if (dwCommand == CMD_VR_STYLE_PHYS || dwCommand == CMD_VR_STYLE_BTNS)
	{
		// Set on the members: leaving this page (OnFocus) writes every VR
		// setting from them, so a cvar written here directly would be undone.
		const bool bPhys = (dwCommand == CMD_VR_STYLE_PHYS);
		ApplyPhysicalPreset(bPhys ? 1 : 0);
		if (bPhys) m_bCateHands = LTTRUE;
		WriteConsoleInt("VRPlayStyleAsked", 1);
		VRLog::Msg("VRPlayStyle: %s chosen before the first new game", bPhys ? "Physical" : "Buttons");
		g_pInterfaceMgr->SwitchToFolder(FOLDER_ID_DIFFICULTY);
		return 1;
	}
	if (dwCommand == CMD_VR_HOLO_GRIP || dwCommand == CMD_VR_HOLO_RANGE)
	{
		// The room opens over the paused game; VRFeatures leaves the menus.
		if (VRFeatures::Open(dwCommand == CMD_VR_HOLO_RANGE ? 2 : 1))
			g_pInterfaceMgr->RequestInterfaceSound(IS_SELECT);
		return 1;
	}
	if (dwCommand == CMD_VR_HOLO_RESET)
	{
		if (VRFeatures::Reset())
			g_pInterfaceMgr->RequestInterfaceSound(IS_SELECT);
		return 1;
	}
	if (dwCommand == CMD_VR_RECENTER)
	{
		// The same request the chord made; the host folds the head's yaw and
		// position into its reference space.
		VRShared::RequestRecenter();
		g_pInterfaceMgr->RequestInterfaceSound(IS_SELECT);
		return 1;
	}
	if (dwCommand >= CMD_VR_PAGE && dwCommand < CMD_VR_PAGE + (uint32)kVRPageCount)
	{
		m_pFolderMgr->SetCurrentFolder(kVRPages[dwCommand - CMD_VR_PAGE].eId);
		return 1;
	}
	if (dwCommand == CMD_VR_BIND_RESET)
	{
		VRBinds::ResetDefaults(m_bBindFrame);
		for (int a = 0; a < VRBinds::ACT_COUNT; ++a)
		{
			m_nBind[a] = VRBinds::Get(a, m_bBindFrame);
			if (m_pBindRows[a]) m_pBindRows[a]->SetSelIndex(m_nBind[a]);
		}
		g_pInterfaceMgr->RequestInterfaceSound(IS_SELECT);
		return 1;
	}
	return CBaseFolder::OnCommand(dwCommand, dwParam1, dwParam2);
}

