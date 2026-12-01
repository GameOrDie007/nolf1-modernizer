// FolderMulti.cpp: implementation of the CFolderMulti class.
//
//////////////////////////////////////////////////////////////////////
#include "stdafx.h"
#include "FolderMulti.h"
#include "FolderMgr.h"
#include "FolderCommands.h"
#include "ClientRes.h"

#include "GameClientShell.h"
#include "InterfaceMgr.h"
#include "ClientUtilities.h"
#include <winsock.h>
#pragma comment(lib, "wsock32.lib")
extern CGameClientShell* g_pGameClientShell;

namespace
{
	const uint32 FOLDER_CMD_JOIN_LAN = FOLDER_CMD_CUSTOM+1;
	const uint32 FOLDER_CMD_GAMEORDIE = FOLDER_CMD_CUSTOM+2;

	// THE GAME OR DIE SERVER: always on, with bots. It is the first item on this
	// menu and the first row of the internet list (FolderJoin.cpp), and neither can
	// be removed: both are built in code every time. VRServerAddress changes it.
	const char* kGameOrDieServer = "play.gameordie.net:27888";

	// "host:port" with the host as a name or numbers -> "a.b.c.d:port", which
	// is what the engine's TCP/IP join takes.
	bool ResolveServer(const char* szIn, char* szOut, int nOut)
	{
		char szHost[128];
		strncpy(szHost, szIn, sizeof(szHost) - 1);
		szHost[sizeof(szHost) - 1] = 0;
		int nPort = 27888;
		char* pColon = strrchr(szHost, ':');
		if (pColon) { nPort = atoi(pColon + 1); *pColon = 0; }

		unsigned long nAddr = inet_addr(szHost);
		if (nAddr == INADDR_NONE)
		{
			WSADATA wsa;
			WSAStartup(MAKEWORD(1, 1), &wsa);
			hostent* pHost = gethostbyname(szHost);
			if (!pHost || !pHost->h_addr_list[0]) return false;
			memcpy(&nAddr, pHost->h_addr_list[0], sizeof(nAddr));
		}
		in_addr ia;
		ia.s_addr = nAddr;
		_snprintf(szOut, nOut - 1, "%s:%d", inet_ntoa(ia), nPort);
		szOut[nOut - 1] = 0;
		return true;
	}
}

// The server's address as the engine joins it ("a.b.c.d:port"), looked up once and
// kept; a failed lookup is tried again next time.
bool VRGameOrDieServerAddress(char* szOut, int nOut)
{
	static char s_szWant[128] = "", s_szIp[64] = "";
	std::string sWant = GetConsoleString("VRServerAddress", (char*)kGameOrDieServer);
	if (stricmp(sWant.c_str(), s_szWant) != 0 || !s_szIp[0])
	{
		s_szIp[0] = 0;
		SAFE_STRCPY(s_szWant, sWant.c_str());
		if (!ResolveServer(s_szWant, s_szIp, sizeof(s_szIp)))
		{
			s_szIp[0] = 0;
			g_pLTClient->CPrint("Game Or Die server: could not look up %s", s_szWant);
			return false;
		}
		g_pLTClient->CPrint("Game Or Die server: %s -> %s", s_szWant, s_szIp);
	}
	strncpy(szOut, s_szIp, nOut - 1);
	szOut[nOut - 1] = 0;
	return true;
}

// Join it straight away (the menu item, and the internet list's pinned row when the
// server has not answered the list's query yet).
void VRJoinGameOrDieServer()
{
	char szIp[MAX_SGR_STRINGLEN] = "";
	if (!VRGameOrDieServerAddress(szIp, sizeof(szIp)))
	{
		HSTRING hString = g_pLTClient->FormatString(IDS_CANT_CONNECT_TO_SERVER);
		g_pInterfaceMgr->ShowMessageBox(hString, LTMB_OK, LTNULL, LTNULL);
		g_pLTClient->FreeString(hString);
		return;
	}
	if (g_pGameClientShell->IsInWorld() && g_pGameClientShell->GetGameType() != SINGLE)
		g_pInterfaceMgr->StartingNewGame();
	g_pGameClientShell->SetGameType(DEATHMATCH);
	if (!g_pGameClientShell->DoJoinGame(szIp))
	{
		g_pInterfaceMgr->LoadFailed();
		g_pInterfaceMgr->SwitchToFolder(FOLDER_ID_MULTIPLAYER);
		HSTRING hString = g_pLTClient->FormatString(IDS_CANT_CONNECT_TO_SERVER);
		g_pInterfaceMgr->ShowMessageBox(hString, LTMB_OK, LTNULL, LTNULL);
		g_pLTClient->FreeString(hString);
	}
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CFolderMulti::CFolderMulti()
{
	int x = 0;
}

CFolderMulti::~CFolderMulti()
{

}

// Build the folder
LTBOOL CFolderMulti::Build()
{

	CreateTitle(IDS_TITLE_MULTI);

	// THE PLAYER AND THE GAME OR DIE SERVER, NOTHING ELSE (the player's call, 22 Nov;
	// Player Customization first, his order):
	// one server where everyone who plays meets, with its bots always in the
	// match. The browser, LAN and hosting folders are still built and still
	// work; they are only not listed.
	AddTextItem("Player Customization",	FOLDER_CMD_PLAYER,		IDS_HELP_PLAYER);
	AddTextItem("Game Or Die Server",	FOLDER_CMD_GAMEORDIE,	0);

 	// Make sure to call the base class
	return CBaseFolder::Build();
}

uint32 CFolderMulti::OnCommand(uint32 dwCommand, uint32 dwParam1, uint32 dwParam2)
{
	switch(dwCommand)
	{
	case FOLDER_CMD_PLAYER:
		{
			m_pFolderMgr->SetCurrentFolder(FOLDER_ID_PLAYER);
			break;
		}
	case FOLDER_CMD_JOIN:
		{
			m_pFolderMgr->SetCurrentFolder(FOLDER_ID_JOIN);
			break;
		}
	case FOLDER_CMD_JOIN_LAN:
		{
			m_pFolderMgr->SetCurrentFolder(FOLDER_ID_JOIN_LAN);
			break;
		}
	case FOLDER_CMD_HOST:
		{
			m_pFolderMgr->SetCurrentFolder(FOLDER_ID_HOST);
			break;
		}
	case FOLDER_CMD_GAMEORDIE:
		{
			VRJoinGameOrDieServer();
			break;
		}
	default:
		return CBaseFolder::OnCommand(dwCommand,dwParam1,dwParam2);
	}
	return 1;
};


// Change in focus
void    CFolderMulti::OnFocus(LTBOOL bFocus)
{
	if (bFocus)
	{
        UpdateData(LTFALSE);
	}
	else
	{
		UpdateData();
	}
	CBaseFolder::OnFocus(bFocus);
}

