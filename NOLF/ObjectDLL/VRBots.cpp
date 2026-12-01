// ----------------------------------------------------------------------- //
//
// MODULE  : VRBots.cpp
//
// PURPOSE : Multiplayer bots made from the game's own enemy AI
//
// NOLF never had multiplayer bots. Its single-player AI is complete, though:
// it walks the map's AIVolumes, takes cover and shoots, and every human AI
// class exists in a BAD and a GOOD flavour (AIUtils.h, IMPLEMENT_ALIGNMENTS).
// So a bot here is that AI, spawned at a multiplayer start point, given a
// rifle, pointed at the nearest enemy when it has nothing to do, and spawned
// again a few seconds after it dies.
//
// BAD hates GOOD and the reverse (CharacterAlignment.h); players are GOOD.
// So the H.A.R.M. half fights the players and the UNITY half, and the UNITY
// half fights H.A.R.M. Every death is written to the server console with the
// last character that hurt it.
//
// ----------------------------------------------------------------------- //

#include "stdafx.h"
#include "VRBots.h"
#include "GameServerShell.h"
#include "GameStartPoint.h"
#include "AIHuman.h"
#include "CharacterMgr.h"
#include "PlayerObj.h"
#include "ServerUtilities.h"
#include "CommonUtilities.h"
#include "CVarTrack.h"
#include "Spawner.h"
#include "AIVolumeMgr.h"
#include "AITarget.h"
#include "VRNav.h"
#include "ModelButeMgr.h"

#define VRBOTS_MAX				16
#define VRBOTS_RESPAWN_SECONDS	5.0f
#define VRBOTS_THINK_SECONDS	1.5f

struct VRBot
{
	LTBOOL		bAlive;
	int			nLife;				// bumped per spawn so each body has its own name
	char		szName[32];			// object name of the current life
	char		szLastDamager[40];	// who last hurt it, read while it was alive
	LTFLOAT		fRespawnAt;
	LTFLOAT		fNextThink;
	int			nKills;
	int			nDeaths;
	int			nLastState;			// logged when it changes
	int			nStuck;				// thinks spent waiting with no enemy in view
	LTFLOAT		fNextReport;
	LTFLOAT		fLastHP;			// to see a hit land
	HOBJECT		hHurtBy;			// who hit it last, and when
	LTFLOAT		fHurtAt;
	LTFLOAT		fOffFloorSince;		// off every walkable box since (0: on one)
	LTVector	vLastOn;			// where it last stood on a walkable box
	LTBOOL		bHaveLastOn;
	int			nClimbs;			// stepped back off a slope this life
	LTFLOAT		fNextLook;			// the next look round for someone to fight
	int			nSwitches;			// turned on someone in view (verbose report)
};

static VRBot		s_aBots[VRBOTS_MAX];
static LTBOOL		s_bWorldReady = LTFALSE;
static LTFLOAT		s_fNextCount = 0.0f;
static int			s_nWanted = 0;
static CVarTrack	s_vtBots;
int					g_nVRFreeForAll = 0;	// CharacterAlignment.h
int					g_nVRBotModel = -1;		// AI.cpp: the look for the AI being spawned now

// THE LOOKS. Each life a bot wears one of the game's own fighters, so a match
// is not two faces over and over. Every one has its Action model in NOLF.REZ
// (chars\models\<name>_Action.abc) and the human skeleton the AI animates.
// Free-for-all mixes them all; a team game keeps H.A.R.M. and UNITY looks on
// their own sides.
static const char* s_apBadLooks[] = {
	"EliteWhite", "EliteBlack", "EliteAsian", "HARMGuard", "DockGuard", "WorkGuard",
	"WinterGuard", "SubGuard", "MoroccanAgent", "EuroAgent", "OvercoatAgent", "STASIGuard" };
static const char* s_apGoodLooks[] = { "UNITYAgent", "Partner", "Russian" };
const int kBadLooks = sizeof(s_apBadLooks) / sizeof(s_apBadLooks[0]);
const int kGoodLooks = sizeof(s_apGoodLooks) / sizeof(s_apGoodLooks[0]);

static const char* PickLook(int i, int nLife)
{
	// stepped through rather than random, so the bots on at once differ
	const int n = (i * 5 + nLife * 7);
	if (g_nVRFreeForAll)
	{
		const int k = n % (kBadLooks + kGoodLooks);
		return (k < kBadLooks) ? s_apBadLooks[k] : s_apGoodLooks[k - kBadLooks];
	}
	return ((i % 2) == 0) ? s_apBadLooks[n % kBadLooks] : s_apGoodLooks[n % kGoodLooks];
}
static CVarTrack	s_vtVerbose;

// The dedicated server runs for weeks: every bot's states, hunts and
// five-second reports are for desk work only (VRBotsVerbose 1, nolfds
// -verbose). Spawns, kills and deaths to the map are always logged.
static bool Verbose() { return s_vtVerbose.IsInitted() && s_vtVerbose.GetFloat() > 0.0f; }

// Half H.A.R.M., half UNITY: even slots are BAD.
static LTBOOL BotIsBad(int i) { return (i % 2) == 0; }

// The world and solid props, not characters or doors (as VRNav's rays).
static LTBOOL VRBotRayFilter(HOBJECT hObj, void*)
{
	if (!hObj) return LTFALSE;
	if (IsCharacter(hObj)) return LTFALSE;
	if (IsKindOf(hObj, "Door")) return LTFALSE;
	return LTTRUE;
}

// Sight stops on the world, props AND doors; only characters are see-through.
static LTBOOL VRBotSightFilter(HOBJECT hObj, void*)
{
	if (!hObj) return LTFALSE;
	if (IsCharacter(hObj)) return LTFALSE;
	return LTTRUE;
}

static LTBOOL VRBotClear(const LTVector& vFrom, const LTVector& vTo, LTBOOL bSight)
{
	IntersectQuery q;
	IntersectInfo ii;
	q.m_From = vFrom;
	q.m_To = vTo;
	q.m_Flags = INTERSECT_OBJECTS | IGNORE_NONSOLID;
	q.m_FilterFn = bSight ? VRBotSightFilter : VRBotRayFilter;
	return !g_pLTServer->IntersectSegment(&q, &ii);
}

// CAN IT SEE HIM: within 40 m, in front of it (75 degrees each side) unless
// he is within 7 m, and a clear line from its eyes to his middle or his head.
static LTBOOL BotSees(CAIHuman* pAI, HOBJECT hThem, LTFLOAT* pfDist)
{
	LTVector vEye = pAI->GetPosition();
	vEye.y += pAI->GetDims().y * 0.75f;
	LTVector vThem, vDims(0.0f, 50.0f, 0.0f);
	g_pLTServer->GetObjectPos(hThem, &vThem);
	g_pLTServer->GetObjectDims(hThem, &vDims);
	LTVector vD = vThem - vEye;
	const LTFLOAT fDist = vD.Mag();
	if (pfDist) *pfDist = fDist;
	if (fDist > 2350.0f) return LTFALSE;
	if (fDist > 400.0f)
	{
		LTVector vF = pAI->GetForwardVector();
		vF.y = 0.0f; vD.y = 0.0f;
		const LTFLOAT fF = vF.Mag(), fH = vD.Mag();
		if (fF > 0.01f && fH > 0.01f && (vF.Dot(vD) / (fF * fH)) < 0.26f) return LTFALSE;
	}
	if (VRBotClear(vEye, vThem, LTTRUE)) return LTTRUE;
	return VRBotClear(vEye, vThem + LTVector(0.0f, vDims.y * 0.7f, 0.0f), LTTRUE);
}

// The enemy in view it should fight: the nearest, a player counted as nearer
// (bots are there for the people), or LTNULL.
static HOBJECT EnemyInView(CAIHuman* pAI)
{
	CCharacter* apChars[64];
	const int nChars = g_pCharacterMgr->VRListCharacters(apChars, 64);
	HOBJECT hBest = LTNULL;
	LTFLOAT fBest = 1e30f;
	for (int i = 0; i < nChars; i++)
	{
		CCharacter* pChar = apChars[i];
		if (!pChar || pChar == pAI || !pChar->m_hObject || pChar->IsDead()) continue;
		if (GetAlignement(pAI->GetCharacterClass(), pChar->GetCharacterClass()) != HATE) continue;
		LTFLOAT fDist = 0.0f;
		if (!BotSees(pAI, pChar->m_hObject, &fDist)) continue;
		if (IsPlayer(pChar->m_hObject)) fDist *= 0.5f;
		if (fDist < fBest) { fBest = fDist; hBest = pChar->m_hObject; }
	}
	return hBest;
}

static void CharacterName(HOBJECT hObj, char* szOut, int nLen)
{
	szOut[0] = 0;
	if (!hObj) return;
	if (IsPlayer(hObj))
	{
		CPlayerObj* pPlayer = (CPlayerObj*)g_pLTServer->HandleToObject(hObj);
		if (pPlayer) _snprintf(szOut, nLen - 1, "%s", pPlayer->GetNetName());
	}
	else
	{
		g_pLTServer->GetObjectName(hObj, szOut, nLen);
	}
	szOut[nLen - 1] = 0;
}

static VRBot* BotFromName(const char* szName)
{
	for (int i = 0; i < VRBOTS_MAX; i++)
	{
		if (s_aBots[i].bAlive && !_stricmp(s_aBots[i].szName, szName)) return &s_aBots[i];
	}
	return LTNULL;
}

// A start point of this game type with nobody standing within 256 units of
// it, chosen at random; the shell's own pick (FindStartPoint) only keeps clear
// of players, so two bots spawned a moment apart could share one.
static GameStartPoint* PickStartPoint()
{
	ObjArray <HOBJECT, MAX_OBJECT_ARRAY_SIZE> objArray;
	g_pLTServer->FindNamedObjects("GameStartPoint", objArray);

	CCharacter* apChars[64];
	int nChars = g_pCharacterMgr->VRListCharacters(apChars, 64);

	GameStartPoint* apFree[64];
	int nFree = 0;
	for (int i = 0; i < (int)objArray.NumObjects() && nFree < 64; i++)
	{
		GameStartPoint* pPt = (GameStartPoint*)g_pLTServer->HandleToObject(objArray.GetObject(i));
		if (!pPt || pPt->GetGameType() != g_pGameServerShell->GetGameType()) continue;

		LTVector vPt;
		g_pLTServer->GetObjectPos(pPt->m_hObject, &vPt);
		LTBOOL bClear = LTTRUE;
		for (int c = 0; c < nChars && bClear; c++)
		{
			if (!apChars[c] || !apChars[c]->m_hObject || apChars[c]->IsDead()) continue;
			LTVector vChar;
			g_pLTServer->GetObjectPos(apChars[c]->m_hObject, &vChar);
			if (VEC_DISTSQR(vPt, vChar) < 256.0f * 256.0f) bClear = LTFALSE;
		}
		if (bClear) apFree[nFree++] = pPt;
	}

	if (nFree) return apFree[GetRandom(0, nFree - 1)];
	return g_pGameServerShell->FindStartPoint(LTNULL);
}

// THE AI ONLY WALKS INSIDE AIVOLUMES (CHASE needs its own and the target's last
// volume, or it stands and fires on sight). The multiplayer maps' volumes are
// almost all ledge and stairs strips for the player's movement, not floor: of
// 37 maps only Club Dead has plain ones (12 of 68). So a bot is spawned on the
// floor of a plain volume with nobody within 256 units, where there is one,
// and at a start point otherwise.
static LTBOOL PickVolumeSpot(LTVector& vPos)
{
	if (!g_pAIVolumeMgr || !g_pAIVolumeMgr->IsInitialized()) return LTFALSE;
	int nVolumes = g_pAIVolumeMgr->GetNumVolumes();
	if (nVolumes <= 0) return LTFALSE;

	CCharacter* apChars[64];
	int nChars = g_pCharacterMgr->VRListCharacters(apChars, 64);

	for (int nTry = 0; nTry < 64; nTry++)
	{
		CAIVolume* pVolume = g_pAIVolumeMgr->GetVolumeByIndex(GetRandom(0, nVolumes - 1));
		if (!pVolume || pVolume->HasStairs() || pVolume->HasLedge()) continue;

		// Generated navigation: only the main area, never a pocket.
		int nArea = VRNav_AreaOfVolume(pVolume->GetIndex());
		if (VRNav_MainArea() >= 0 && nArea != VRNav_MainArea()) continue;

		LTVector vLo = pVolume->GetFrontBottomLeft(), vHi = pVolume->GetBackTopRight();
		LTVector vSpot((vLo.x + vHi.x) * 0.5f, Min(vLo.y, vHi.y) + 60.0f, (vLo.z + vHi.z) * 0.5f);

		// A REAL FLOOR WITH ROOM FOR A BODY. A box's middle can hold a prop or
		// a low lid; a bot made inside one is pushed out on top of it, off
		// every box, where it can not walk and stands shooting down (desk,
		// 25 Nov: one came out 64 units over its box). The floor under the
		// middle must be the box's own, with 110 units clear over it and
		// 20 clear each side at the waist.
		{
			const LTFLOAT fFloor = Min(vLo.y, vHi.y);
			IntersectQuery q;
			IntersectInfo ii;
			q.m_Flags = INTERSECT_OBJECTS | IGNORE_NONSOLID;
			q.m_FilterFn = VRBotRayFilter;
			q.m_From = LTVector(vSpot.x, fFloor + 100.0f, vSpot.z);
			q.m_To = LTVector(vSpot.x, fFloor - 40.0f, vSpot.z);
			if (!g_pLTServer->IntersectSegment(&q, &ii) || fabs(ii.m_Point.y - fFloor) > 24.0f) continue;
			const LTVector vFoot(vSpot.x, ii.m_Point.y + 2.0f, vSpot.z);
			if (!VRBotClear(vFoot, vFoot + LTVector(0.0f, 110.0f, 0.0f), LTFALSE)) continue;
			const LTVector vWaist = vFoot + LTVector(0.0f, 50.0f, 0.0f);
			if (!VRBotClear(vWaist, vWaist + LTVector(20.0f, 0.0f, 0.0f), LTFALSE)
				|| !VRBotClear(vWaist, vWaist - LTVector(20.0f, 0.0f, 0.0f), LTFALSE)
				|| !VRBotClear(vWaist, vWaist + LTVector(0.0f, 0.0f, 20.0f), LTFALSE)
				|| !VRBotClear(vWaist, vWaist - LTVector(0.0f, 0.0f, 20.0f), LTFALSE)) continue;
			vSpot.y = ii.m_Point.y + 60.0f;
		}

		LTBOOL bClear = LTTRUE;
		for (int c = 0; c < nChars && bClear; c++)
		{
			if (!apChars[c] || !apChars[c]->m_hObject || apChars[c]->IsDead()) continue;
			LTVector vChar;
			g_pLTServer->GetObjectPos(apChars[c]->m_hObject, &vChar);
			if (VEC_DISTSQR(vSpot, vChar) < 256.0f * 256.0f) bClear = LTFALSE;
		}
		if (!bClear && nTry < 63) continue;

		vPos = vSpot;
		if (Verbose()) g_pLTServer->CPrint("VRBots: spawn spot in volume %s", pVolume->GetName());
		return LTTRUE;
	}
	return LTFALSE;
}

static void SpawnBot(int i)
{
	VRBot& bot = s_aBots[i];

	// AI DOES NOTHING UNTIL THIS IS SET (CAI::Update, CCharacter::Update). In
	// single player it means the level-start save is done; in multiplayer the
	// game sets it when a player spawns (PlayerObj.cpp). A server with no one
	// on it never gets one, so the bots set it, the same way.
	extern LTBOOL g_bAutoSaved;
	g_bAutoSaved = LTTRUE;

	GameStartPoint* pStart = PickStartPoint();
	if (!pStart || !pStart->m_hObject)
	{
		bot.fRespawnAt = g_pLTServer->GetTime() + VRBOTS_RESPAWN_SECONDS;
		g_pLTServer->CPrint("VRBots: no start point for bot %d", i + 1);
		return;
	}

	LTVector vPos;
	LTRotation rRot;
	g_pLTServer->GetObjectPos(pStart->m_hObject, &vPos);
	g_pLTServer->GetObjectRotation(pStart->m_hObject, &rRot);
	if (!PickVolumeSpot(vPos))
		g_pLTServer->CPrint("VRBots: no checked floor found, %s goes to a start point", bot.szName[0] ? bot.szName : "a bot");

	bot.nLife++;
	_snprintf(bot.szName, sizeof(bot.szName) - 1, "Bot%d_%d", i + 1, bot.nLife);
	bot.szName[sizeof(bot.szName) - 1] = 0;
	bot.szLastDamager[0] = 0;

	// Reactions are left at CAIHuman's defaults (see AIHuman.cpp): seeing or
	// hearing an enemy means attack. RightHand takes the weapon's default ammo.
	// THE SAME BODY FOR BOTH SIDES. The templates (AIBUTES.TXT) make the
	// H.A.R.M. elite a 1000 hit point boss that runs at 340 and the UNITY agent
	// a 25 hit point bystander: H.A.R.M. won every fight and no player could
	// have killed one. So every bot gets 100 hit points, about a player's, no
	// armour, and one run speed.
	char szSpawn[256];
	sprintf(szSpawn, "%s Name %s; RightHand AK47; HitPoints 100; Armor 0; RunSpeed 280; Brain Default",
		BotIsBad(i) ? "AI_BAD_EliteWhite" : "AI_GOOD_UNITYAgent", bot.szName);

	// The body it wears this life (AI.cpp takes it while the AI is made).
	const char* pszLook = PickLook(i, bot.nLife);
	const ModelId eLook = g_pModelButeMgr->GetModelId(pszLook);
	g_nVRBotModel = (eLook != eModelIdInvalid && (int)eLook < g_pModelButeMgr->GetNumModels()) ? (int)eLook : -1;
	BaseClass* pObj = SpawnObject(szSpawn, vPos, rRot);
	g_nVRBotModel = -1;
	if (!pObj || !pObj->m_hObject)
	{
		bot.fRespawnAt = g_pLTServer->GetTime() + VRBOTS_RESPAWN_SECONDS;
		g_pLTServer->CPrint("VRBots: could not spawn %s", bot.szName);
		return;
	}

	bot.bAlive = LTTRUE;
	bot.nLastState = -2;
	bot.nStuck = 0;
	bot.fLastHP = -1.0f;
	bot.hHurtBy = LTNULL;
	bot.fHurtAt = -100.0f;
	bot.fOffFloorSince = 0.0f;
	bot.bHaveLastOn = LTFALSE;
	bot.nClimbs = 0;
	bot.fNextLook = 0.0f;
	bot.fNextThink = g_pLTServer->GetTime() + 1.0f;
	g_pLTServer->CPrint("VRBots: %s (%s) spawned at (%.0f, %.0f, %.0f)", bot.szName,
		BotIsBad(i) ? "H.A.R.M." : "UNITY", vPos.x, vPos.y, vPos.z);
	g_pLTServer->CPrint("VRBots: %s wears %s", bot.szName, pszLook);
}

static void BotDied(int i, const char* szHow)
{
	VRBot& bot = s_aBots[i];
	bot.bAlive = LTFALSE;
	bot.nDeaths++;
	bot.fRespawnAt = g_pLTServer->GetTime() + VRBOTS_RESPAWN_SECONDS;

	VRBot* pKiller = bot.szLastDamager[0] ? BotFromName(bot.szLastDamager) : LTNULL;
	if (pKiller && pKiller != &bot) pKiller->nKills++;

	g_pLTServer->CPrint("VRBots: %s %s by %s (bot %d: %d kills, %d deaths)", bot.szName, szHow,
		bot.szLastDamager[0] ? bot.szLastDamager : "nobody", i + 1, bot.nKills, bot.nDeaths);
}

// The nth nearest living character this bot hates (wrapping), or LTNULL.
static HOBJECT FindEnemy(CAIHuman* pAI, int nSkip)
{
	CCharacter* apChars[64];
	int nChars = g_pCharacterMgr->VRListCharacters(apChars, 64);

	LTVector vMe;
	g_pLTServer->GetObjectPos(pAI->m_hObject, &vMe);

	HOBJECT ahEnemy[64];
	LTFLOAT afDist[64];
	int nEnemies = 0;
	for (int i = 0; i < nChars; i++)
	{
		CCharacter* pChar = apChars[i];
		if (!pChar || pChar == pAI || !pChar->m_hObject || pChar->IsDead()) continue;
		if (GetAlignement(pAI->GetCharacterClass(), pChar->GetCharacterClass()) != HATE) continue;

		// Someone in another area cannot be walked to.
		int nMine = pAI->GetLastVolume() ? VRNav_AreaOfVolume(pAI->GetLastVolume()->GetIndex()) : -1;
		int nTheirs = pChar->GetLastVolume() ? VRNav_AreaOfVolume(pChar->GetLastVolume()->GetIndex()) : -1;
		if (nMine >= 0 && nTheirs >= 0 && nMine != nTheirs) continue;

		LTVector vThem;
		g_pLTServer->GetObjectPos(pChar->m_hObject, &vThem);
		LTFLOAT fDist = VEC_DISTSQR(vMe, vThem);
		// A player is hunted as if at half the distance (a quarter, squared).
		if (IsPlayer(pChar->m_hObject)) fDist *= 0.25f;

		// Insert sorted by distance.
		int k = nEnemies++;
		while (k > 0 && afDist[k - 1] > fDist) { ahEnemy[k] = ahEnemy[k - 1]; afDist[k] = afDist[k - 1]; k--; }
		ahEnemy[k] = pChar->m_hObject;
		afDist[k] = fDist;
	}
	return nEnemies ? ahEnemy[nSkip % nEnemies] : LTNULL;
}

static void Think(VRBot& bot, CAIHuman* pAI)
{
	// Busy (attacking, taking cover, chasing): leave it to the AI. Waiting to
	// see someone (ATTACKONSIGHT, ATTACKFROMVIEW) is where a CHASE with no path
	// ends up; with nobody in view that is a bot standing still, so it gets a
	// new order, each time for the next enemy along in case this one cannot
	// be reached.
	int nState = pAI->VRGetStateType();

	// IT FIGHTS WHO IT CAN SEE. The AI keeps after the one it was sent for:
	// on a CHASE it ran past everyone else, a player shooting at it included
	// (headset, test60: "running around ignoring me"). Unless its own target
	// is in view, it turns on whoever just shot it if it can see him, else on
	// the enemy in view it should fight.
	{
		const LTBOOL bTargetSeen = pAI->HasTarget() && pAI->GetTarget()->GetObject()
			&& pAI->GetTarget()->IsVisiblePartially();
		if (!bTargetSeen)
		{
			HOBJECT hNew = LTNULL;
			const LTFLOAT fNow = g_pLTServer->GetTime();
			if (bot.hHurtBy && fNow - bot.fHurtAt < 3.0f)
			{
				// Only a handle still among the living characters (a removed
				// body's handle is never touched).
				CCharacter* pBy = LTNULL;
				CCharacter* apAll[64];
				const int nAll = g_pCharacterMgr->VRListCharacters(apAll, 64);
				for (int c = 0; c < nAll && !pBy; c++)
					if (apAll[c] && apAll[c]->m_hObject == bot.hHurtBy) pBy = apAll[c];
				if (pBy && !pBy->IsDead() && pBy != pAI
					&& GetAlignement(pAI->GetCharacterClass(), pBy->GetCharacterClass()) == HATE
					&& BotSees(pAI, bot.hHurtBy, LTNULL))
					hNew = bot.hHurtBy;
			}
			if (!hNew) hNew = EnemyInView(pAI);
			if (hNew && !(pAI->HasTarget() && pAI->GetTarget()->GetObject() == hNew && nState == CAIHumanState::eStateAttack))
			{
				char szWho[40];
				CharacterName(hNew, szWho, sizeof(szWho));
				pAI->Target(hNew);
				pAI->ChangeState("ATTACK");
				bot.nStuck = 0;
				bot.nSwitches++;
				if (Verbose()) g_pLTServer->CPrint("VRBots: %s turns on %s (in view%s)", bot.szName, szWho,
					hNew == bot.hHurtBy ? ", it shot me" : "");
				return;
			}
		}
	}

	LTBOOL bWaiting = (nState == CAIHumanState::eStateAttackOnSight || nState == CAIHumanState::eStateAttackFromView) &&
		!(pAI->HasTarget() && pAI->GetTarget()->IsVisiblePartially());
	if (nState != CAIHumanState::eStateIdle && nState != CAIHumanState::eStateAware && !bWaiting) { bot.nStuck = 0; return; }
	if (bWaiting)
	{
		bot.nStuck++;
		static int s_nPathReports = 0;
		if (Verbose() && s_nPathReports < 12 && pAI->HasTarget())
		{
			s_nPathReports++;
			LTVector vMe = pAI->GetPosition(), vThem;
			g_pLTServer->GetObjectPos(pAI->GetTarget()->GetObject(), &vThem);
			LTFLOAT fThresh = pAI->GetDims().y * 2.0f;
			CAIVolume* pSrc = g_pAIVolumeMgr->FindContainingVolume(vMe, fThresh);
			CAIVolume* pDst = g_pAIVolumeMgr->FindContainingVolume(vThem, fThresh);
			CCharacter* pTarget = (CCharacter*)g_pLTServer->HandleToObject(pAI->GetTarget()->GetObject());
			CAIVolume* pLast = pTarget ? pTarget->GetLastVolume() : LTNULL;

			// Breadth first over the neighbours: are the two boxes joined at all?
			int nSteps = -1;
			if (pSrc && pLast)
			{
				static int s_aiDist[16384];
				static int s_aiQueue[16384];
				int nVol = g_pAIVolumeMgr->GetNumVolumes(), qh = 0, qt = 0;
				for (int v = 0; v < nVol && v < 16384; v++) s_aiDist[v] = -1;
				s_aiDist[pSrc->GetIndex()] = 0;
				s_aiQueue[qt++] = pSrc->GetIndex();
				while (qh < qt)
				{
					CAIVolume* pV = g_pAIVolumeMgr->GetVolumeByIndex(s_aiQueue[qh++]);
					for (int n = 0; n < pV->GetNumNeighbors(); n++)
					{
						int iN = pV->GetNeighborByIndex(n)->GetIndex();
						if (iN >= 0 && iN < 16384 && s_aiDist[iN] < 0) { s_aiDist[iN] = s_aiDist[pV->GetIndex()] + 1; s_aiQueue[qt++] = iN; }
					}
				}
				nSteps = s_aiDist[pLast->GetIndex()];
			}
			g_pLTServer->CPrint("VRBots: %s no path: in %s (%d neighbours), target in %s, target last %s, boxes apart %d",
				bot.szName, pSrc ? pSrc->GetName() : "NONE", pSrc ? pSrc->GetNumNeighbors() : 0,
				pDst ? pDst->GetName() : "NONE", pLast ? pLast->GetName() : "NONE", nSteps);
		}
	}

	HOBJECT hEnemy = FindEnemy(pAI, bot.nStuck);
	if (!hEnemy) return;

	char szEnemy[40];
	CharacterName(hEnemy, szEnemy, sizeof(szEnemy));
	if (Verbose()) g_pLTServer->CPrint("VRBots: %s hunts %s", bot.szName, szEnemy);

	pAI->Target(hEnemy);
	pAI->ChangeState("CHASE");
	if (Verbose()) g_pLTServer->CPrint("VRBots: %s ordered to CHASE", bot.szName);
}

void VRBots_PreStartWorld()
{
	s_bWorldReady = LTFALSE;
	g_nVRFreeForAll = 0;
	for (int i = 0; i < VRBOTS_MAX; i++)
	{
		// The world and every object in it are going away; keep the scores.
		s_aBots[i].bAlive = LTFALSE;
		s_aBots[i].fRespawnAt = 0.0f;
	}
}

void VRBots_PostStartWorld()
{
	if (!s_vtBots.IsInitted()) s_vtBots.Init(g_pLTServer, "VRBots", LTNULL, 0.0f);
	if (!s_vtVerbose.IsInitted()) s_vtVerbose.Init(g_pLTServer, "VRBotsVerbose", LTNULL, 0.0f);
	s_bWorldReady = LTTRUE;
	s_fNextCount = 0.0f;

	// EVERYONE AGAINST EVERYONE on a deathmatch map: the bots' two sides only
	// matter for H.A.R.M. vs UNITY. Before this the UNITY bots were the
	// players' allies (players are GOOD) and only H.A.R.M. hunted them.
	g_nVRFreeForAll = (g_pGameServerShell && g_pGameServerShell->GetGameType() == DEATHMATCH) ? 1 : 0;
	for (int i = 0; i < VRBOTS_MAX; i++)
	{
		s_aBots[i].nKills = s_aBots[i].nDeaths = 0;
		s_aBots[i].fRespawnAt = g_pLTServer->GetTime() + 2.0f + i * 0.25f;
	}
}

void VRBots_Update()
{
	if (!s_bWorldReady || !g_pGameServerShell || g_pGameServerShell->GetGameType() == SINGLE) return;

	LTFLOAT fNow = g_pLTServer->GetTime();

	if (fNow >= s_fNextCount)
	{
		s_fNextCount = fNow + 1.0f;
		int n = (int)s_vtBots.GetFloat();
		if (n < 0) n = 0;
		if (n > VRBOTS_MAX) n = VRBOTS_MAX;
		if (n != s_nWanted) g_pLTServer->CPrint("VRBots: %d bot(s) wanted", n);
		s_nWanted = n;
	}

	int nSpawnedThisFrame = 0;
	for (int i = 0; i < VRBOTS_MAX; i++)
	{
		VRBot& bot = s_aBots[i];

		if (!bot.bAlive)
		{
			// One spawn per frame keeps a full server from hitching on load.
			if (i < s_nWanted && fNow >= bot.fRespawnAt && !nSpawnedThisFrame)
			{
				SpawnBot(i);
				nSpawnedThisFrame++;
			}
			continue;
		}

		HOBJECT hObj = LTNULL;
		if (FindNamedObject(bot.szName, hObj) != LT_OK || !hObj)
		{
			BotDied(i, "was removed");
			continue;
		}

		CAIHuman* pAI = IsAI(hObj) ? (CAIHuman*)g_pLTServer->HandleToObject(hObj) : LTNULL;
		if (!pAI) { BotDied(i, "lost its AI"); continue; }

		// KEEP IT AWAKE. The engine stops updating an object nothing has pinged
		// for its deactivation time, and only clients and other awake objects
		// ping. On a server with nobody on it that is every bot, from the start:
		// it never got its first update, so it had no animation yet, and the
		// first order to aim crashed on it. Setting the time again wakes it
		// (iltserver.h), and pinging wakes whatever it can see.
		g_pLTServer->SetDeactivationTime(hObj, 10.0f);
		g_pLTServer->PingObjects(hObj);

		HOBJECT hDamager = pAI->GetLastDamager();
		if (hDamager) CharacterName(hDamager, bot.szLastDamager, sizeof(bot.szLastDamager));
		{
			const LTFLOAT fHP = pAI->GetHitPoints();
			if (bot.fLastHP >= 0.0f && fHP < bot.fLastHP && hDamager && hDamager != hObj)
			{
				bot.hHurtBy = hDamager;
				bot.fHurtAt = fNow;
				bot.fNextThink = fNow;		// answer it now, not at the next think
			}
			bot.fLastHP = fHP;
		}

		if (pAI->IsDead())
		{
			HOBJECT hKiller = pAI->GetLastDamager();
			if (bot.szLastDamager[0] && !BotFromName(bot.szLastDamager) && !(hKiller && IsPlayer(hKiller)))
			{
				LTVector vPos;
				g_pLTServer->GetObjectPos(hObj, &vPos);
				LTBOOL bShape, bBox;
				VRNav_HazardAt(vPos, bShape, bBox);
				g_pLTServer->CPrint("VRBots: %s died to %s at (%.0f, %.0f, %.0f): hazard by shape %d, by box %d",
					bot.szName, bot.szLastDamager, vPos.x, vPos.y, vPos.z, bShape, bBox);
			}
			BotDied(i, "was killed");
			continue;
		}

		// Fewer wanted than are on the map: retire the extra ones.
		if (i >= s_nWanted)
		{
			g_pLTServer->RemoveObject(hObj);
			bot.bAlive = LTFALSE;
			g_pLTServer->CPrint("VRBots: %s retired", bot.szName);
			continue;
		}

		// Every state change, while the bots are new (CAIHumanState::AIHumanStateType).
		int nState = pAI->VRGetStateType();
		if (nState != bot.nLastState)
		{
			if (Verbose()) g_pLTServer->CPrint("VRBots: %s state %d", bot.szName, nState);
			bot.nLastState = nState;
		}

		if (Verbose() && fNow >= bot.fNextReport)
		{
			bot.fNextReport = fNow + 5.0f;
			LTVector vPos;
			g_pLTServer->GetObjectPos(hObj, &vPos);
			g_pLTServer->CPrint("VRBots: %s at (%.0f, %.0f, %.0f), state %d, in volume %s, health %.0f/%.0f",
				bot.szName, vPos.x, vPos.y, vPos.z, pAI->VRGetStateType(), pAI->HasLastVolume() ? "yes" : "NO",
				pAI->GetHitPoints(), pAI->GetMaxHitPoints());
			// WHERE IT STANDS (diagnostic, verbose only): the world straight
			// under and over its middle, and whom it is after. A bot "in the
			// ceiling" shows as a ceiling closer than its half height.
			{
				IntersectQuery q;
				IntersectInfo ii;
				q.m_Flags = INTERSECT_OBJECTS | IGNORE_NONSOLID;
				q.m_FilterFn = VRBotRayFilter;
				LTFLOAT fDown = -1.0f, fUp = -1.0f;
				q.m_From = vPos; q.m_To = vPos - LTVector(0.0f, 2000.0f, 0.0f);
				if (g_pLTServer->IntersectSegment(&q, &ii)) fDown = vPos.y - ii.m_Point.y;
				q.m_From = vPos; q.m_To = vPos + LTVector(0.0f, 2000.0f, 0.0f);
				if (g_pLTServer->IntersectSegment(&q, &ii)) fUp = ii.m_Point.y - vPos.y;
				LTVector vDims(0.0f, 0.0f, 0.0f);
				g_pLTServer->GetObjectDims(hObj, &vDims);
				char szTarget[40] = "none";
				int bSees = 0;
				if (pAI->HasTarget() && pAI->GetTarget()->GetObject())
				{
					CharacterName(pAI->GetTarget()->GetObject(), szTarget, sizeof(szTarget));
					bSees = pAI->GetTarget()->IsVisiblePartially() ? 1 : 0;
				}
				g_pLTServer->CPrint("VRBots: %s place: floor %.0f under its middle, ceiling %.0f over it (half height %.0f)%s, target %s%s",
					bot.szName, fDown, fUp, vDims.y,
					(fUp >= 0.0f && fUp < vDims.y) ? " IN THE CEILING" : (fDown < 0.0f ? " NO FLOOR" : ""),
					szTarget, bSees ? " (seen)" : "");
			}
		}

		// No orders before its first update has made its animation (AIHuman.cpp).
		if (!pAI->GetAnimationContext()) continue;

		// OFF THE WALKABLE FLOOR FOR 6 S: PUT BACK. A bot pushed onto a prop, a
		// ledge or a lid can not walk from there and stands shooting down. It is
		// moved to a checked floor (not removed: the other bots' senses still
		// hold its handle, and removing a live one crashed the server, desk
		// 25 Nov).
		if (g_pAIVolumeMgr && g_pAIVolumeMgr->IsInitialized())
		{
			LTVector vPos;
			g_pLTServer->GetObjectPos(hObj, &vPos);
			CAIVolume* pOnVol = g_pAIVolumeMgr->FindContainingVolume(vPos, pAI->GetDims().y * 2.0f);
			LTBOOL bOn = pOnVol != LTNULL;
			// A box is found up to two heights under a bot, so a bot partway up
			// a slope still counts as "in" it. Its feet more than a step over the
			// box's highest floor (box top = floor + 8) means it is not on it.
			if (pOnVol)
			{
				const LTFLOAT fTop = Max<LTFLOAT>(pOnVol->GetFrontTopLeft().y, pOnVol->GetFrontBottomLeft().y);
				if (vPos.y - pAI->GetDims().y > fTop + 24.0f) bOn = LTFALSE;
			}
			// CLIMBING OFF THE WALK MAP: the engine lets a character walk up a
			// slope far steeper than the walk map allows (SerpentClaw: a rock
			// face from the ground to 1,800 units up, bots on top shooting down,
			// desk 26 Nov). A bot that leaves the walkable boxes and rises more
			// than a stair step above where it left is stepped back there at
			// once, before it is anywhere a player would see it.
			if (!bOn && bot.bHaveLastOn && vPos.y > bot.vLastOn.y + 40.0f)
			{
				bot.nClimbs++;
				if (bot.nClimbs <= 3)
					g_pLTServer->CPrint("VRBots: %s climbing off the walk map at (%.0f, %.0f, %.0f), stepped back to (%.0f, %.0f, %.0f)%s",
						bot.szName, vPos.x, vPos.y, vPos.z, bot.vLastOn.x, bot.vLastOn.y, bot.vLastOn.z,
						bot.nClimbs == 3 ? " (no more of these for this life)" : "");
				LTVector vTo = bot.vLastOn;
				g_pLTServer->TeleportObject(hObj, &vTo);
				pAI->ChangeState("IDLE");
				bot.fOffFloorSince = 0.0f;
				continue;
			}
			if (bOn) { bot.fOffFloorSince = 0.0f; bot.vLastOn = vPos; bot.bHaveLastOn = LTTRUE; }
			else if (bot.fOffFloorSince <= 0.0f) bot.fOffFloorSince = fNow;
			else if (fNow - bot.fOffFloorSince > 6.0f)
			{
				LTVector vTo = vPos;
				if (PickVolumeSpot(vTo))
				{
					g_pLTServer->CPrint("VRBots: %s off the walkable floor for 6 s at (%.0f, %.0f, %.0f), put back at (%.0f, %.0f, %.0f)",
						bot.szName, vPos.x, vPos.y, vPos.z, vTo.x, vTo.y, vTo.z);
					g_pLTServer->TeleportObject(hObj, &vTo);	// as CAI::HandleTeleport (protected)
					pAI->ChangeState("IDLE");
					bot.nStuck = 0;
				}
				bot.fOffFloorSince = 0.0f;
				continue;
			}
		}

		// A look round twice a second for someone in view (Think's first half).
		if (fNow >= bot.fNextLook && fNow < bot.fNextThink)
		{
			bot.fNextLook = fNow + 0.5f;
			const LTBOOL bTargetSeen = pAI->HasTarget() && pAI->GetTarget()->GetObject()
				&& pAI->GetTarget()->IsVisiblePartially();
			if (!bTargetSeen && EnemyInView(pAI)) bot.fNextThink = fNow;
		}

		if (fNow >= bot.fNextThink)
		{
			bot.fNextThink = fNow + VRBOTS_THINK_SECONDS;
			Think(bot, pAI);
		}
	}
}
