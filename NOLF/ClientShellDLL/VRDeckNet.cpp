/*
** VRDeckNet.cpp
**
** The socket half of the Game Or Die Deck link (VRDeck.cpp has the game
** half): one TCP listener on 127.0.0.1 only, never another address, and one
** client (the Stream Deck plugin) at a time. Everything is non-blocking and is
** polled from the game thread once a frame, so no game state is ever touched
** from another thread. Kept apart from the engine headers so Winsock's own
** headers meet nothing of the engine's.
**
** The protocol is in the Game Or Die Deck project, docs/PROTOCOL.md.
**
** Written for NOLF VR (Game Or Die).
*/

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <string>
#pragma comment(lib, "ws2_32.lib")

static SOCKET listener = INVALID_SOCKET, client = INVALID_SOCKET;
static bool wsaUp = false;
static std::string inbox, outbox;

static void CloseClient()
{
	if (client != INVALID_SOCKET) closesocket(client);
	client = INVALID_SOCKET;
	inbox.clear();
	outbox.clear();
}

// Listen (or stop) as the setting says. Returns false if the port could not be had.
bool VRDeckNet_Listen(bool on, int port)
{
	if (!on)
	{
		CloseClient();
		if (listener != INVALID_SOCKET) closesocket(listener);
		listener = INVALID_SOCKET;
		return true;
	}
	if (listener != INVALID_SOCKET) return true;
	if (!wsaUp)
	{
		WSADATA wsa;
		if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;
		wsaUp = true;
	}
	SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (s == INVALID_SOCKET) return false;
	BOOL excl = TRUE; // no other program may share the port with us
	setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof(excl));
	sockaddr_in a = {};
	a.sin_family = AF_INET;
	a.sin_port = htons((u_short)port);
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	u_long nb = 1;
	if (bind(s, (sockaddr*)&a, sizeof(a)) != 0 || listen(s, 2) != 0 || ioctlsocket(s, FIONBIO, &nb) != 0)
	{
		closesocket(s);
		return false;
	}
	listener = s;
	return true;
}

// Once a frame: take a new client (replacing the old), read what came in.
// Returns 1 when a new client arrived this call, 0 otherwise, -1 if none is connected.
int VRDeckNet_Poll()
{
	int fresh = 0;
	if (listener != INVALID_SOCKET)
	{
		SOCKET c = accept(listener, nullptr, nullptr);
		if (c != INVALID_SOCKET)
		{
			CloseClient();
			u_long nb = 1;
			ioctlsocket(c, FIONBIO, &nb);
			BOOL nd = TRUE;
			setsockopt(c, IPPROTO_TCP, TCP_NODELAY, (const char*)&nd, sizeof(nd));
			client = c;
			fresh = 1;
		}
	}
	if (client == INVALID_SOCKET) return -1;
	char buf[4096];
	for (;;)
	{
		int n = recv(client, buf, sizeof(buf), 0);
		if (n > 0)
		{
			inbox.append(buf, n);
			if (inbox.size() > 65536) { CloseClient(); return -1; } // nobody sends us that much
			continue;
		}
		if (n == 0 || WSAGetLastError() != WSAEWOULDBLOCK) { CloseClient(); return -1; }
		break;
	}
	// Send what is waiting; whatever the socket will not take now goes next frame.
	while (!outbox.empty())
	{
		int n = send(client, outbox.data(), (int)(outbox.size() > 65536 ? 65536 : outbox.size()), 0);
		if (n > 0) { outbox.erase(0, n); continue; }
		if (WSAGetLastError() != WSAEWOULDBLOCK) { CloseClient(); return -1; }
		break;
	}
	return fresh;
}

// The next whole line from the client, without its newline; false if none yet.
bool VRDeckNet_ReadLine(std::string& line)
{
	size_t end = inbox.find('\n');
	if (end == std::string::npos) return false;
	line = inbox.substr(0, end);
	if (!line.empty() && line.back() == '\r') line.pop_back();
	inbox.erase(0, end + 1);
	return true;
}

void VRDeckNet_Send(const std::string& text)
{
	if (client == INVALID_SOCKET) return;
	if (outbox.size() > (16u << 20)) { CloseClient(); return; } // the plugin stopped reading
	outbox += text;
}

bool VRDeckNet_Connected() { return client != INVALID_SOCKET; }

#else

#include <string>
bool VRDeckNet_Listen(bool, int) { return false; }
int VRDeckNet_Poll() { return -1; }
bool VRDeckNet_ReadLine(std::string&) { return false; }
void VRDeckNet_Send(const std::string&) {}
bool VRDeckNet_Connected() { return false; }

#endif
