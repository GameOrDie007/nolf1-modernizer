// VRDeck.cpp
//
// The Game Or Die Deck link: live game state for the Stream Deck plugin, read
// from the same members the HUD draws from (CPlayerStats), so what the keys
// show is what the HUD shows. The plugin draws its keys from the game's own
// pictures, which it asks for by name ("pic icon.health") and which go to it
// as PNGs made from the player's own game data at run time: the HUD's icons,
// the weapon chooser's icons and the HUD's own font, one glyph at a time. It
// may also ask for an action from a short fixed list ("do weapnext"); nothing
// from the link ever reaches the console as text.
//
// On by default; VR Options > Display > Stream Deck keys (VRStreamDeck) turns
// it off, and off means no socket at all. VRDeckPort moves it off 8510 (desk
// runs only). The socket half is in VRDeckNet.cpp. The protocol: the Game Or
// Die Deck project, docs/PROTOCOL.md.
//
// Written for NOLF VR (Game Or Die).

#include "stdafx.h"
#include "VRDeck.h"
#include "VRShared.h"
#include "VRLog.h"
#include "ClientUtilities.h"
#include "GameClientShell.h"
#include "InterfaceMgr.h"
#include "PlayerStats.h"
#include "WeaponMgr.h"
#include "MissionMgr.h"
#include "CommandIDs.h"
#include "InterfaceResMgr.h"

#include <string>
#include <map>
#include <vector>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern CGameClientShell* g_pGameClientShell;
extern CInterfaceMgr*    g_pInterfaceMgr;

bool VRDeckNet_Listen(bool on, int port);
int  VRDeckNet_Poll();
bool VRDeckNet_ReadLine(std::string& line);
void VRDeckNet_Send(const std::string& text);
bool VRDeckNet_Connected();

// CPlayerStats keeps the HUD's numbers to itself; this reads them (friend).
struct VRDeckAccess
{
	static uint32 Health(CPlayerStats* p)    { return p->m_nHealth; }
	static uint32 MaxHealth(CPlayerStats* p) { return p->m_nMaxHealth; }
	static uint32 Armor(CPlayerStats* p)     { return p->m_nArmor; }
	static uint32 MaxArmor(CPlayerStats* p)  { return p->m_nMaxArmor; }
	static uint8  Weapon(CPlayerStats* p)    { return p->m_nCurrentWeapon; }
	static uint8  Ammo(CPlayerStats* p)      { return p->m_nCurrentAmmo; }
	static uint32 AmmoCount(CPlayerStats* p, int n) { return p->m_pnAmmo ? p->m_pnAmmo[n] : 0; }
	static bool   HaveWeapon(CPlayerStats* p, int n) { return p->m_pbHaveWeapon && p->m_pbHaveWeapon[n]; }
	static int    Objectives(CPlayerStats* p)    { return (int)p->m_Objectives.nNumObjectives; }
	static int    ObjectivesDone(CPlayerStats* p) { return (int)p->m_CompletedObjectives.nNumObjectives; }
	static float  Air(CPlayerStats* p)       { return p->m_fAirPercent; }
};

namespace
{
const int kDeckPort = 8510;

// ---- PNG and base64, just enough for the plugin (8-bit RGBA, stored deflate) ----

uint32_t Crc(const uint8_t* p, size_t n, uint32_t c = 0xffffffffu)
{
	static uint32_t t[256];
	static bool made = false;
	if (!made)
	{
		for (uint32_t i = 0; i < 256; i++)
		{
			uint32_t k = i;
			for (int j = 0; j < 8; j++) k = (k & 1) ? 0xedb88320u ^ (k >> 1) : k >> 1;
			t[i] = k;
		}
		made = true;
	}
	for (size_t i = 0; i < n; i++) c = t[(c ^ p[i]) & 255] ^ (c >> 8);
	return c;
}

void Be32(std::string& s, uint32_t v)
{
	s += char(v >> 24); s += char(v >> 16); s += char(v >> 8); s += char(v);
}

void Chunk(std::string& png, const char* kind, const std::string& data)
{
	Be32(png, (uint32_t)data.size());
	std::string body = std::string(kind, 4) + data;
	png += body;
	Be32(png, Crc((const uint8_t*)body.data(), body.size()) ^ 0xffffffffu);
}

std::string MakePng(const uint8_t* rgba, int w, int h)
{
	std::string raw;
	raw.reserve((size_t)h * (w * 4 + 1));
	for (int y = 0; y < h; y++)
	{
		raw += '\0';
		raw.append((const char*)rgba + (size_t)y * w * 4, (size_t)w * 4);
	}
	std::string z = "\x78\x01";
	uint32_t a = 1, b = 0;
	for (size_t i = 0; i < raw.size(); i++) { a = (a + (uint8_t)raw[i]) % 65521; b = (b + a) % 65521; }
	for (size_t at = 0; at < raw.size() || at == 0; at += 65535)
	{
		size_t n = raw.size() - at < 65535 ? raw.size() - at : 65535;
		bool last = at + n >= raw.size();
		z += char(last ? 1 : 0);
		z += char(n & 255); z += char(n >> 8); z += char(~n & 255); z += char((~n >> 8) & 255);
		z.append(raw, at, n);
		if (last) break;
	}
	Be32(z, (b << 16) | a);
	std::string ihdr;
	Be32(ihdr, w); Be32(ihdr, h);
	ihdr += char(8); ihdr += char(6); ihdr += char(0); ihdr += char(0); ihdr += char(0);
	std::string png = "\x89PNG\r\n\x1a\n";
	Chunk(png, "IHDR", ihdr);
	Chunk(png, "IDAT", z);
	Chunk(png, "IEND", "");
	return png;
}

std::string Base64(const std::string& in)
{
	static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	out.reserve((in.size() + 2) / 3 * 4);
	for (size_t i = 0; i < in.size(); i += 3)
	{
		uint32_t v = (uint8_t)in[i] << 16;
		if (i + 1 < in.size()) v |= (uint8_t)in[i + 1] << 8;
		if (i + 2 < in.size()) v |= (uint8_t)in[i + 2];
		out += k[(v >> 18) & 63]; out += k[(v >> 12) & 63];
		out += i + 1 < in.size() ? k[(v >> 6) & 63] : '=';
		out += i + 2 < in.size() ? k[v & 63] : '=';
	}
	return out;
}

std::string Clean(const char* s)
{
	std::string out;
	for (; s && *s; ++s) out += (*s == '\t' || *s == '\r' || *s == '\n') ? ' ' : *s;
	return out;
}

// A string resource as text ("" when there is none).
std::string ResText(int nId)
{
	if (!g_pLTClient || nId <= 0) return "";
	HSTRING h = g_pLTClient->FormatString(nId);
	if (!h) return "";
	std::string s = Clean(g_pLTClient->GetStringData(h));
	g_pLTClient->FreeString(h);
	return s;
}

// ---- pictures: a surface read back a pixel at a time ----
// The HUD's art uses black as its see-through color, so black reads as clear.
// bLuma: a glyph drawn white, its brightness becomes its alpha.

bool SurfaceRgba(HSURFACE hSurf, std::vector<uint8_t>& rgba, int& w, int& h, bool bLuma)
{
	uint32 nW = 0, nH = 0;
	if (!hSurf) return false;
	g_pLTClient->GetSurfaceDims(hSurf, &nW, &nH);
	if (!nW || !nH || nW > 512 || nH > 512) return false;
	w = (int)nW; h = (int)nH;
	rgba.assign((size_t)w * h * 4, 0);
	for (int y = 0; y < h; ++y)
		for (int x = 0; x < w; ++x)
		{
			HLTCOLOR c = 0;
			g_pLTClient->GetPixel(hSurf, (uint32)x, (uint32)y, &c);
			uint8_t r = (uint8_t)GETR(c), g = (uint8_t)GETG(c), b = (uint8_t)GETB(c);
			uint8_t* p = &rgba[((size_t)y * w + x) * 4];
			if (bLuma)
			{
				uint8_t l = r > g ? (r > b ? r : b) : (g > b ? g : b);
				p[0] = p[1] = p[2] = 255; p[3] = l;
			}
			else
			{
				p[0] = r; p[1] = g; p[2] = b; p[3] = (r | g | b) ? 255 : 0;
			}
		}
	return true;
}

std::string PicLine(const std::string& name, const std::vector<uint8_t>& rgba, int w, int h, int ox, int oy)
{
	char tail[48];
	sprintf(tail, "\t%d\t%d\n", ox, oy);
	return "pic\t" + name + "\t" + Base64(MakePng(rgba.data(), w, h)) + tail;
}

std::string EmptyPic(const std::string& name) { return "pic\t" + name + "\t\t0\t0\n"; }

std::string BitmapPic(const std::string& name, const char* szPath)
{
	if (!szPath || !szPath[0]) return EmptyPic(name);
	HSURFACE hSurf = g_pLTClient->CreateSurfaceFromBitmap((char*)szPath);
	if (!hSurf) return EmptyPic(name);
	std::vector<uint8_t> rgba; int w = 0, h = 0;
	std::string line = SurfaceRgba(hSurf, rgba, w, h, false) ? PicLine(name, rgba, w, h, 0, 0) : EmptyPic(name);
	g_pLTClient->DeleteSurface(hSurf);
	return line;
}

// One glyph of the HUD's own font: drawn white on black, cropped to its ink
// across, kept full height. ox = the advance, oy = the font's height.
std::string GlyphPic(const std::string& name, int code)
{
	CLTGUIFont* g_pForeFont = g_pInterfaceResMgr ? g_pInterfaceResMgr->GetHUDForeFont() : LTNULL;
	if (!g_pForeFont || code < 32 || code > 126) return EmptyPic(name);
	const int nFH = (int)g_pForeFont->GetHeight();
	if (nFH <= 0 || nFH > 128) return EmptyPic(name);
	const int nW = nFH * 2, nH = nFH + 4;
	HSURFACE hSurf = g_pLTClient->CreateSurface(nW, nH);
	if (!hSurf) return EmptyPic(name);
	LTRect rc(0, 0, nW, nH);
	g_pLTClient->FillRect(hSurf, &rc, SETRGB(0, 0, 0));
	char sz[2] = { (char)code, 0 };
	g_pForeFont->Draw(sz, hSurf, 0, 0, LTF_JUSTIFY_LEFT, SETRGB(255, 255, 255));
	std::vector<uint8_t> rgba; int w = 0, h = 0;
	std::string line;
	if (SurfaceRgba(hSurf, rgba, w, h, true))
	{
		int x1 = -1;
		for (int x = 0; x < w; ++x)
			for (int y = 0; y < h; ++y)
				if (rgba[((size_t)y * w + x) * 4 + 3] > 24) x1 = x;
		int cw = x1 + 1;
		if (code == ' ' || cw <= 0) cw = nFH / 3;
		std::vector<uint8_t> out((size_t)cw * nFH * 4, 0);
		for (int y = 0; y < nFH; ++y)
			memcpy(&out[(size_t)y * cw * 4], &rgba[(size_t)y * w * 4], (size_t)cw * 4);
		line = PicLine(name, out, cw, nFH, cw + 1, nFH);
	}
	else line = EmptyPic(name);
	g_pLTClient->DeleteSurface(hSurf);
	return line;
}

std::string MakePic(const std::string& name)
{
	if (!g_pLTClient) return EmptyPic(name);
	if (name == "icon.health") return BitmapPic(name, "StatBar\\Art\\Icon_Health.pcx");
	if (name == "icon.armor")  return BitmapPic(name, "StatBar\\Art\\Icon_Armor.pcx");
	if (!name.compare(0, 5, "ammo."))
	{
		AMMO* pA = g_pWeaponMgr ? g_pWeaponMgr->GetAmmo(atoi(name.c_str() + 5)) : LTNULL;
		return BitmapPic(name, pA ? pA->szSmallIcon : LTNULL);
	}
	if (!name.compare(0, 9, "ammoicon."))
	{
		AMMO* pA = g_pWeaponMgr ? g_pWeaponMgr->GetAmmo(atoi(name.c_str() + 9)) : LTNULL;
		return BitmapPic(name, pA ? pA->szIcon : LTNULL);
	}
	if (!name.compare(0, 7, "weapon."))
	{
		WEAPON* pW = g_pWeaponMgr ? g_pWeaponMgr->GetWeapon(atoi(name.c_str() + 7)) : LTNULL;
		return BitmapPic(name, pW ? pW->szIcon : LTNULL);
	}
	if (!name.compare(0, 6, "glyph.")) return GlyphPic(name, atoi(name.c_str() + 6));
	return EmptyPic(name);
}

// ---- state ----

bool s_bListening = false;
int  s_nPort = 0;
bool s_bWasConnected = false;
std::map<std::string, std::string> s_Sent;
std::vector<std::string> s_PicQueue;
struct Held { int cmd; DWORD until; };
std::vector<Held> s_Held;

void Value(std::string& out, const char* name, const std::string& v)
{
	std::map<std::string, std::string>::iterator it = s_Sent.find(name);
	if (it != s_Sent.end() && it->second == v) return;
	s_Sent[name] = v;
	out += "v\t"; out += name; out += "\t"; out += v; out += "\n";
}

void ValueI(std::string& out, const char* name, int v)
{
	char sz[24]; sprintf(sz, "%d", v);
	Value(out, name, sz);
}

const char* Mode()
{
	if (!g_pGameClientShell || !g_pInterfaceMgr) return "menu";
	const GameState eState = g_pInterfaceMgr->GetGameState();
	const bool bInWorld = g_pGameClientShell->IsPlayerInWorld() ? true : false;
	if (!bInWorld) return "menu";
	if (eState == GS_PLAYING)
	{
		if (g_pGameClientShell->IsPlayerDead()) return "dead";
		if (g_pGameClientShell->IsGamePaused()) return "paused";
		return "playing";
	}
	if (eState == GS_FOLDER || eState == GS_PAUSED) return "paused";
	return "menu";
}

void SendValues()
{
	std::string out;
	const char* mode = Mode();
	// the mode goes on its own line (docs/PROTOCOL.md), sent when it changes
	if (s_Sent["\x01mode"] != mode) { s_Sent["\x01mode"] = mode; out += "mode\t"; out += mode; out += "\n"; }
	ValueI(out, "vr", VRShared::IsLive() ? 1 : 0);
	if (g_pGameClientShell)
		ValueI(out, "skill", (int)g_pGameClientShell->GetDifficulty());
	if (g_pInterfaceMgr && g_pMissionMgr)
	{
		MISSION* pM = g_pMissionMgr->GetMission(g_pInterfaceMgr->GetMissionData()->GetMissionNum());
		Value(out, "map", pM ? ResText(pM->nNameId) : "");
	}
	CPlayerStats* pS = g_pGameClientShell ? g_pGameClientShell->GetPlayerStats() : LTNULL;
	if (pS && strcmp(mode, "menu"))
	{
		ValueI(out, "health",    (int)VRDeckAccess::Health(pS));
		ValueI(out, "maxhealth", (int)VRDeckAccess::MaxHealth(pS));
		ValueI(out, "armor",     (int)VRDeckAccess::Armor(pS));
		ValueI(out, "maxarmor",  (int)VRDeckAccess::MaxArmor(pS));
		const int nW = VRDeckAccess::Weapon(pS);
		const int nA = VRDeckAccess::Ammo(pS);
		WEAPON* pW = g_pWeaponMgr ? g_pWeaponMgr->GetWeapon(nW) : LTNULL;
		AMMO*   pA = (g_pWeaponMgr && nA < g_pWeaponMgr->GetNumAmmoTypes()) ? g_pWeaponMgr->GetAmmo(nA) : LTNULL;
		ValueI(out, "weapon", pW ? nW : -1);
		Value(out, "weaponname", pW ? ResText(pW->nNameId) : "");
		char sz[24];
		sprintf(sz, "ammo.%d", nA);
		Value(out, "ammotype", pA ? sz : "");
		Value(out, "ammoname", pA ? ResText(pA->nNameId) : "");
		CWeaponModel* pWM = g_pGameClientShell->GetWeaponModel();
		if (pW && pA && !pW->bInfiniteAmmo && pWM)
		{
			const int nClip = pWM->GetAmmoInClip();
			const int nAll = (int)VRDeckAccess::AmmoCount(pS, nA);
			ValueI(out, "ammo", nClip);
			ValueI(out, "ammototal", nAll - nClip < 0 ? 0 : nAll - nClip);
		}
		else
		{
			Value(out, "ammo", "");
			Value(out, "ammototal", "");
		}
		// The weapons carried, by id ("1,4,7"), for the chooser keys.
		std::string owned;
		const int nWeapons = g_pWeaponMgr ? g_pWeaponMgr->GetNumWeapons() : 0;
		for (int i = 0; i < nWeapons; ++i)
			if (VRDeckAccess::HaveWeapon(pS, i))
			{
				sprintf(sz, "%d", i);
				if (!owned.empty()) owned += ",";
				owned += sz;
			}
		Value(out, "weapons", owned);
		ValueI(out, "objectives", VRDeckAccess::Objectives(pS));
		ValueI(out, "objdone", VRDeckAccess::ObjectivesDone(pS));
		const float fAir = VRDeckAccess::Air(pS);
		ValueI(out, "air", (int)(fAir * 100.0f + 0.5f));
	}
	if (!out.empty()) VRDeckNet_Send(out);
}

// The actions the plugin may ask for. Each is the game's own command, pressed
// the way a key would press it, and let go a frame (or a hold) later.
struct Action { const char* name; int cmd; int holdMs; };
const Action kActions[] = {
	{ "weapnext",   COMMAND_ID_NEXT_WEAPON, 0 },
	{ "weapprev",   COMMAND_ID_PREV_WEAPON, 0 },
	{ "nextammo",   COMMAND_ID_NEXT_AMMO,   0 },
	{ "reload",     COMMAND_ID_RELOAD,      0 },
	{ "use",        COMMAND_ID_ACTIVATE,    0 },
	{ "holster",    COMMAND_ID_HOLSTER,     0 },
	{ "zoomin",     COMMAND_ID_ZOOM_IN,     0 },
	{ "zoomout",    COMMAND_ID_ZOOM_OUT,    0 },
	{ "crosshair",  COMMAND_ID_CROSSHAIRTOGGLE, 0 },
	{ "quicksave",  COMMAND_ID_QUICKSAVE,   0 },
	{ "quickload",  COMMAND_ID_QUICKLOAD,   0 },
	{ "objectives", COMMAND_ID_MISSION,     4000 },	// the list shows while it is held
};

void DoAction(const std::string& act)
{
	if (!g_pGameClientShell || !g_pInterfaceMgr) return;
	if (act == "pause")
	{
		// The Escape key: in play it opens the menu, in the menu it goes back.
		g_pInterfaceMgr->OnKeyDown(VK_ESCAPE, 0);
		VRLog::Msg("VRDeck: pause");
		return;
	}
	if (strcmp(Mode(), "playing"))
	{
		VRLog::Msg("VRDeck: %s refused (mode %s, state %d)", act.c_str(), Mode(), (int)g_pInterfaceMgr->GetGameState());
		return;
	}
	for (size_t i = 0; i < sizeof(kActions) / sizeof(kActions[0]); ++i)
		if (act == kActions[i].name)
		{
			g_pGameClientShell->VRDeckCommand(kActions[i].cmd, true);
			Held h = { kActions[i].cmd, GetTickCount() + (DWORD)kActions[i].holdMs };
			s_Held.push_back(h);
			VRLog::Msg("VRDeck: %s -> command %d", kActions[i].name, kActions[i].cmd);
			return;
		}
}

void ReleaseHeld()
{
	const DWORD now = GetTickCount();
	for (size_t i = 0; i < s_Held.size();)
	{
		if ((int)(now - s_Held[i].until) >= 0)
		{
			if (g_pGameClientShell) g_pGameClientShell->VRDeckCommand(s_Held[i].cmd, false);
			s_Held.erase(s_Held.begin() + i);
		}
		else ++i;
	}
}

void ReadLines()
{
	std::string line;
	while (VRDeckNet_ReadLine(line))
	{
		std::vector<std::string> f;
		size_t at = 0;
		for (;;)
		{
			size_t tab = line.find('\t', at);
			f.push_back(line.substr(at, tab == std::string::npos ? std::string::npos : tab - at));
			if (tab == std::string::npos) break;
			at = tab + 1;
		}
		if (f[0] == "pic" && f.size() >= 2 && f[1].size() < 64)
		{
			if (s_PicQueue.size() < 512) s_PicQueue.push_back(f[1]);
		}
		else if (f[0] == "do" && f.size() >= 2) DoAction(f[1]);
		else VRLog::Msg("VRDeck: ignored a line (%d chars)", (int)line.size());
	}
}
} // namespace

void VRDeck::Tick()
{
	if (!g_pLTClient) return;
	const bool bOn = GetConsoleFloat("VRStreamDeck", 1.0f) > 0.0f;
	if (!bOn)
	{
		if (s_bListening) { VRDeckNet_Listen(false, s_nPort); VRLog::Msg("VRDeck: off"); }
		s_bListening = false;
		s_bWasConnected = false;
		return;
	}
	if (!s_bListening)
	{
		int nPort = (int)GetConsoleFloat("VRDeckPort", (float)kDeckPort);
		if (nPort <= 0 || nPort > 65535) nPort = kDeckPort;
		s_nPort = nPort;
		s_bListening = VRDeckNet_Listen(true, nPort);
		VRLog::Msg("VRDeck: %s on 127.0.0.1:%d", s_bListening ? "listening" : "could not listen", nPort);
		if (!s_bListening) return;
	}
	VRDeckNet_Poll();
	const bool bConnected = VRDeckNet_Connected();
	if (bConnected && !s_bWasConnected)
	{
		s_Sent.clear();
		s_PicQueue.clear();
		VRDeckNet_Send(std::string("hello\t1\tnolfvr\tnolf\t") + "1" + "\n");
		VRLog::Msg("VRDeck: Stream Deck plugin connected");
	}
	s_bWasConnected = bConnected;
	if (!bConnected) { ReleaseHeld(); return; }
	ReadLines();
	ReleaseHeld();
	// Pictures read slowly (a pixel at a time): a few a frame.
	for (int n = 0; n < 4 && !s_PicQueue.empty(); ++n)
	{
		VRDeckNet_Send(MakePic(s_PicQueue.front()));
		s_PicQueue.erase(s_PicQueue.begin());
	}
	SendValues();
	VRDeckNet_Poll();
}
