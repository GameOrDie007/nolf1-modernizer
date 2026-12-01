// FolderLoad.cpp: implementation of the CFolderLoad class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "FolderMgr.h"
#include "FolderCommands.h"
#include "ClientRes.h"
#include "MissionMgr.h"
#include "FolderLoad.h"

#include "InterfaceMgr.h"
#include "GameClientShell.h"
extern CGameClientShell* g_pGameClientShell;

#include "WinUtil.h"
#include <stdio.h>
#include <time.h>

extern VarTrack g_vtVRMenuBigSubs;

namespace
{
	// 30 slots, up from the game's 10 (house standard 33); the page scrolls.
	const int kMaxSave = 30;
	// The three autosaves (VRServices.h) answer to FOLDER_CMD_CUSTOM + 101..103.
	const int kAutoCmd = 100;
	int kColumnWidth = 350;
	// Under VRMenuBigSubs the list is set in the large HD font, which is
	// about four times the small sheet, so the layout-unit columns are widened
	// with the screen ratio (and the name column trimmed) or the date lands
	// on top of the name. Fourth headset test: the Load page overlapped.
	static int VRColumn(int nLayout)
	{
		if (g_vtVRMenuBigSubs.GetFloat(0.0f) <= 0.0f || !g_pInterfaceResMgr) return nLayout;
		return (int)(nLayout * 0.55f * g_pInterfaceResMgr->GetYRatio());
	}
	// MEASURED, NOT GUESSED. The 0.55 above was a fit, and the large font
	// outgrew it: "The Assignment, Scene 2" ran under its date, and the level
	// names read as cut off in the headset. The name column is now the widest name on the
	// page as the font actually measures it, plus a gap - so every date
	// starts in the same column and none lands on a name. The layout value
	// stays as the floor.
	static int s_nNameColumn = 0;
	static void VRMeasureName(CLTGUIFont* pFont, const char* pszName)
	{
		if (!pFont || !pszName || g_vtVRMenuBigSubs.GetFloat(0.0f) <= 0.0f) return;
		char szStr[256];
		sprintf(szStr, "    %s", pszName);
		HSTRING h = g_pLTClient->CreateString(szStr);
		const int w = pFont->GetTextExtents(h).x + pFont->GetHeight();
		g_pLTClient->FreeString(h);
		if (w > s_nNameColumn) s_nNameColumn = w;
	}
	static int VRNameColumn(int nLayout)
	{
		const int nFloor = VRColumn(nLayout);
		return (s_nNameColumn > nFloor) ? s_nNameColumn : nFloor;
	}
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CFolderLoad::CFolderLoad()
{

}

CFolderLoad::~CFolderLoad()
{

}

LTBOOL CFolderLoad::Build()
{
	CreateTitle(IDS_TITLE_LOADGAME);
	return CBaseFolder::Build();
}


void CFolderLoad::OnFocus(LTBOOL bFocus)
{
	if (bFocus)
	{
		BuildSavedLevelList();
	}
	else
	{
		SetSelection(kNoSelection);
		ClearSavedLevelList();
	}
	CBaseFolder::OnFocus(bFocus);
}

uint32 CFolderLoad::OnCommand(uint32 dwCommand, uint32 dwParam1, uint32 dwParam2)
{
	if ((dwCommand >= FOLDER_CMD_CUSTOM && dwCommand <= FOLDER_CMD_CUSTOM+1+kMaxSave)
		|| (dwCommand >= FOLDER_CMD_CUSTOM + kAutoCmd + 1 && dwCommand <= FOLDER_CMD_CUSTOM + kAutoCmd + 3))
	{
		char strSaveGameSetting[256];
		memset (strSaveGameSetting, 0, 256);
		char strKey[32];
		char strFilename[128];

		if (dwCommand == FOLDER_CMD_CUSTOM)
		{
			sprintf (strKey, "SaveGame00");
			strncpy (strFilename, QUICKSAVE_FILENAME, 127);
		}
		else if (dwCommand == FOLDER_CMD_CUSTOM+1)
		{
			sprintf (strKey, "Reload");
			strncpy (strFilename, RELOADLEVEL_FILENAME, 127);
		}
		else
		{
            uint32 slot = (dwCommand - FOLDER_CMD_CUSTOM) - 1;
			sprintf (strKey, "SaveGame%02d", slot);
			sprintf (strFilename, "Save\\Slot%02d.sav", slot);
		}
		if (dwCommand >= FOLDER_CMD_CUSTOM + kAutoCmd + 1 && dwCommand <= FOLDER_CMD_CUSTOM + kAutoCmd + 3)
		{
			const int k = (int)(dwCommand - FOLDER_CMD_CUSTOM - kAutoCmd);
			sprintf (strKey, "Auto%d", k);
			sprintf (strFilename, "Save\\Auto%d.sav", k);
		}

		CWinUtil::WinGetPrivateProfileString (GAME_NAME, strKey, "", strSaveGameSetting, 256, SAVEGAMEINI_FILENAME);
		if (!*strSaveGameSetting) return 0;

		char* pWorldName = strtok(strSaveGameSetting,"|");

		if (g_pGameClientShell->LoadGame(pWorldName, strFilename))
		{
			g_pInterfaceMgr->ChangeState(GS_PLAYING);
			return 1;
		}
		else
		{
            HSTRING hString = g_pLTClient->FormatString(IDS_LOADGAMEFAILED);
	        g_pInterfaceMgr->ShowMessageBox(hString,LTMB_OK,LTNULL,LTNULL);
			g_pLTClient->FreeString(hString);
			return 0;
		}



	}
	else
		return CBaseFolder::OnCommand(dwCommand,dwParam1,dwParam2);

};

void CFolderLoad::BuildSavedLevelList()
{
	char strSaveGameSetting[256];
	memset (strSaveGameSetting, 0, 256);

	// First pass: how wide is the widest name in THIS font? See VRMeasureName.
	s_nNameColumn = 0;
	{
		CLTGUIFont* pMeasure = GetSmallFont();
		SaveGameData sMeasure;
		if (CWinUtil::FileExist(QUICKSAVE_FILENAME))
		{
			CWinUtil::WinGetPrivateProfileString (GAME_NAME, "SaveGame00", "", strSaveGameSetting, 256, SAVEGAMEINI_FILENAME);
			ParseSaveString(strSaveGameSetting,&sMeasure,LTFALSE);
			VRMeasureName(pMeasure, sMeasure.szUserName);
		}
		if (CWinUtil::FileExist(RELOADLEVEL_FILENAME))
		{
			CWinUtil::WinGetPrivateProfileString (GAME_NAME, "Reload", "", strSaveGameSetting, 256, SAVEGAMEINI_FILENAME);
			ParseSaveString(strSaveGameSetting,&sMeasure,LTFALSE);
			VRMeasureName(pMeasure, sMeasure.szUserName);
		}
		for (int i = 0; i < kMaxSave; i++)
		{
			char strFilename[128];
			sprintf (strFilename, "Save\\Slot%02d.sav", i+1);
			if (!CWinUtil::FileExist(strFilename)) continue;
			char szKey[32] = "";
			sprintf (szKey, "SaveGame%02d", i+1);
			CWinUtil::WinGetPrivateProfileString (GAME_NAME, szKey, "", strSaveGameSetting, 256, SAVEGAMEINI_FILENAME);
			ParseSaveString(strSaveGameSetting,&sMeasure);
			VRMeasureName(pMeasure, sMeasure.szUserName);
		}
		memset (strSaveGameSetting, 0, 256);
	}

	if (CWinUtil::FileExist(QUICKSAVE_FILENAME))
	{
		SaveGameData sQuickSave;
		CWinUtil::WinGetPrivateProfileString (GAME_NAME, "SaveGame00", "", strSaveGameSetting, 256, SAVEGAMEINI_FILENAME);
		ParseSaveString(strSaveGameSetting,&sQuickSave,LTFALSE);
		if (strlen(sQuickSave.szUserName) > 0)
		{
			CLTGUITextItemCtrl *pCtrl = AddTextItem(IDS_QUICKLOAD,LTNULL,LTNULL,LTTRUE,GetMediumFont());
			pCtrl->Enable(LTFALSE);

			char szStr[256];
			sprintf(szStr,"    %s",sQuickSave.szUserName);
			HSTRING hLoad=g_pLTClient->CreateString(szStr);
			CLTGUIColumnTextCtrl* pColCtrl = AddColumnText(FOLDER_CMD_CUSTOM, IDS_HELP_QUICKLOAD, LTFALSE, GetSmallFont());

			// The world name column
			pColCtrl->AddColumn(hLoad, VRNameColumn(kColumnWidth), LTF_JUSTIFY_LEFT);

			if (strlen(sQuickSave.szTime) > 0)
			{
				// The column that contains the date/time
				HSTRING hTime=g_pLTClient->CreateString(sQuickSave.szTime);
				pColCtrl->AddColumn(hTime, VRColumn(230), LTF_JUSTIFY_LEFT);
				g_pLTClient->FreeString(hTime);
			}
			g_pLTClient->FreeString(hLoad);
			
		}
	}

	if (CWinUtil::FileExist(RELOADLEVEL_FILENAME))
	{
		CWinUtil::WinGetPrivateProfileString (GAME_NAME, "Reload", "", strSaveGameSetting, 256, SAVEGAMEINI_FILENAME);
		SaveGameData sAutoSave;
		ParseSaveString(strSaveGameSetting,&sAutoSave,LTFALSE);
		if (strlen(sAutoSave.szUserName) > 0)
		{
			CLTGUITextItemCtrl *pCtrl = AddTextItem(IDS_LOADCURRENT,LTNULL,LTNULL,LTTRUE,GetMediumFont());
			pCtrl->Enable(LTFALSE);

			char szStr[256];
			sprintf(szStr,"    %s",sAutoSave.szUserName);
			HSTRING hLoad=g_pLTClient->CreateString(szStr);
			CLTGUIColumnTextCtrl* pColCtrl = AddColumnText(FOLDER_CMD_CUSTOM+1, IDS_HELP_RELOAD, LTFALSE, GetSmallFont());

			// The world name column
			pColCtrl->AddColumn(hLoad, VRNameColumn(kColumnWidth), LTF_JUSTIFY_LEFT);

			if (strlen(sAutoSave.szTime) > 0)
			{
				// The column that contains the date/time
				HSTRING hTime=g_pLTClient->CreateString(sAutoSave.szTime);
				pColCtrl->AddColumn(hTime, VRColumn(230), LTF_JUSTIFY_LEFT);
				g_pLTClient->FreeString(hTime);
			}
			g_pLTClient->FreeString(hLoad);
		}
	}
	
	// AUTOSAVES (house standard 33), newest first.
	{
		struct AutoRow { int k; long t; SaveGameData d; };
		AutoRow rows[3];
		int nRows = 0;
		for (int k = 1; k <= 3; ++k)
		{
			char szKey[16], szFile[64];
			sprintf(szKey, "Auto%d", k);
			sprintf(szFile, "Save\\Auto%d.sav", k);
			if (!CWinUtil::FileExist(szFile)) continue;
			CWinUtil::WinGetPrivateProfileString (GAME_NAME, szKey, "", strSaveGameSetting, 256, SAVEGAMEINI_FILENAME);
			if (!*strSaveGameSetting) continue;
			const char* pT = strrchr(strSaveGameSetting, '|');
			rows[nRows].k = k;
			rows[nRows].t = pT ? atol(pT + 1) : 0;
			ParseSaveString(strSaveGameSetting, &rows[nRows].d, LTFALSE);
			if (strlen(rows[nRows].d.szUserName) > 0) ++nRows;
		}
		for (int a = 0; a < nRows; ++a)
			for (int b = a + 1; b < nRows; ++b)
				if (rows[b].t > rows[a].t) { AutoRow r = rows[a]; rows[a] = rows[b]; rows[b] = r; }
		if (nRows > 0)
		{
			CLTGUITextItemCtrl *pHead = AddTextItem("Autosaves",LTNULL,LTNULL,LTTRUE,GetMediumFont());
			if (pHead) pHead->Enable(LTFALSE);
		}
		for (int a = 0; a < nRows; ++a)
		{
			char szStr[256];
			sprintf(szStr,"    %s",rows[a].d.szUserName);
			HSTRING hLoad=g_pLTClient->CreateString(szStr);
			CLTGUIColumnTextCtrl* pColCtrl = AddColumnText(FOLDER_CMD_CUSTOM + kAutoCmd + rows[a].k, IDS_HELP_RELOAD, LTFALSE, GetSmallFont());
			pColCtrl->AddColumn(hLoad, VRNameColumn(kColumnWidth), LTF_JUSTIFY_LEFT);
			if (strlen(rows[a].d.szTime) > 0)
			{
				HSTRING hTime=g_pLTClient->CreateString(rows[a].d.szTime);
				pColCtrl->AddColumn(hTime, VRColumn(230), LTF_JUSTIFY_LEFT);
				g_pLTClient->FreeString(hTime);
			}
			g_pLTClient->FreeString(hLoad);
		}
		memset (strSaveGameSetting, 0, 256);
	}

	CLTGUITextItemCtrl *pCtrl = AddTextItem(IDS_LOAD_USERGAME,LTNULL,LTNULL,LTTRUE,GetMediumFont());
	pCtrl->Enable(LTFALSE);
	for (int i = 0; i < kMaxSave; i++)
	{

		char strFilename[128];
		sprintf (strFilename, "Save\\Slot%02d.sav", i+1);
		if (CWinUtil::FileExist(strFilename))
		{

			SaveGameData sSave;
			char szKey[32] = "";
			sprintf (szKey, "SaveGame%02d", i+1);
			CWinUtil::WinGetPrivateProfileString (GAME_NAME, szKey, "", strSaveGameSetting, 256, SAVEGAMEINI_FILENAME);
			ParseSaveString(strSaveGameSetting,&sSave);
			if (strlen(sSave.szUserName) > 0)
			{
				char szStr[256];
				sprintf(szStr,"    %s",sSave.szUserName);
				HSTRING hLoad=g_pLTClient->CreateString(szStr);

				CLTGUIColumnTextCtrl* pCtrl = AddColumnText(FOLDER_CMD_CUSTOM+2+i, IDS_HELP_LOADGAME, LTFALSE, GetSmallFont());

				// The world name column
				pCtrl->AddColumn(hLoad, VRNameColumn(kColumnWidth), LTF_JUSTIFY_LEFT);

				if (strlen(sSave.szTime) > 0)
				{
					// The column that contains the date/time
					HSTRING hTime=g_pLTClient->CreateString(sSave.szTime);
					pCtrl->AddColumn(hTime, VRColumn(230), LTF_JUSTIFY_LEFT);
					g_pLTClient->FreeString(hTime);
				}
				g_pLTClient->FreeString(hLoad);
			}
		}

	}


}

void CFolderLoad::ClearSavedLevelList()
{
	unsigned int i;
	for (i=0; i < m_controlArray.GetSize(); i++)
	{
		m_controlArray[i]->Destroy();
		debug_delete(m_controlArray[i]);
	}
	m_controlArray.SetSize(0);
}



void CFolderLoad::ParseSaveString(char* pszSaveStr, SaveGameData *pSG, LTBOOL bUserName)
{
	int mission = -1;
	int level = -1;

	if (!pszSaveStr || strlen (pszSaveStr) == 0) return;

	char* pWorldName = strtok(pszSaveStr,"|");
    char* pName = strtok(LTNULL,"|");
	char* pTimeStr = strtok(LTNULL,"|");

	char* pMissionNum = LTNULL;
	char* pLevelNum = LTNULL;
	if (bUserName)
	{
		strncpy(pSG->szUserName,pName,128);
	}
	else
	{
		pSG->szUserName[0] = LTNULL;
		pMissionNum = strtok(pName,",");
		pLevelNum = strtok(LTNULL,",");
	}

	strncpy(pSG->szWorldName,pWorldName,128);

	if (pMissionNum)
		mission = atoi(pMissionNum);
	if (pLevelNum)
		level = atoi(pLevelNum);

	struct tm* pTimeDate = LTNULL;
	if (pTimeStr)
	{
		time_t nSeconds = (time_t) atol (pTimeStr);
		pTimeDate = localtime (&nSeconds);
		if (pTimeDate)
		{
			if (g_pInterfaceResMgr->IsEnglish())
			{
				sprintf (pSG->szTime, "%02d/%02d/%02d %02d:%02d:%02d", pTimeDate->tm_mon + 1, pTimeDate->tm_mday, (pTimeDate->tm_year + 1900) % 100, pTimeDate->tm_hour, pTimeDate->tm_min, pTimeDate->tm_sec);
			}
			else
			{
				sprintf (pSG->szTime, "%02d/%02d/%02d %02d:%02d:%02d", pTimeDate->tm_mday, pTimeDate->tm_mon + 1, (pTimeDate->tm_year + 1900) % 100, pTimeDate->tm_hour, pTimeDate->tm_min, pTimeDate->tm_sec);
			}
		}
	}

	if (strlen(pSG->szUserName) == 0)
	{
		if (mission >= 0)
		{
			MISSION* pMission = g_pMissionMgr->GetMission(mission);
			if (pMission)
			{
				int missionId = pMission->nNameId;
				HSTRING hTxt=g_pLTClient->FormatString(missionId);
				if (level <= 0)
				{
					sprintf(pSG->szUserName,"%s",g_pLTClient->GetStringData(hTxt));
				}
				else
				{
					HSTRING hTxt2=g_pLTClient->FormatString(IDS_SCENENUMBER,level + 1);
					sprintf(pSG->szUserName,"%s, %s",g_pLTClient->GetStringData(hTxt),g_pLTClient->GetStringData(hTxt2));
					g_pLTClient->FreeString(hTxt2);
				}
				g_pLTClient->FreeString(hTxt);

			}

		}
		else
		{
			strncpy(pSG->szUserName,pWorldName,128);
		}
	}


};


LTBOOL CFolderLoad::HandleKeyDown(int key, int rep)
{

	if (key == VK_F9)
	{
		SendCommand(FOLDER_CMD_CUSTOM,0,0);
        return LTTRUE;
	}
    return CBaseFolder::HandleKeyDown(key,rep);

}
