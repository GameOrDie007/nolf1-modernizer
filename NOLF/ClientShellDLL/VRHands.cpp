// VRHands.cpp: Game Or Die Hands in NOLF VR. See VRHands.h.
#include "stdafx.h"
#include "VRHands.h"
#include "VRShared.h"
#include "VRLog.h"
#include "VRPrims.h"
#include "VarTrack.h"
#include "ClientUtilities.h"
#include "GameClientShell.h"
#include "CMoveMgr.h"
#include "CharacterFX.h"
#include "ModelButeMgr.h"
#include "VRWeaponVar.h"
#include "VRPhysical.h"

extern CGameClientShell* g_pGameClientShell;
#include "gdh_hand.h"
#include "gdh_fit.h"

#include <cmath>
#include <cstring>
#include <vector>
#include <algorithm>
#include <utility>

extern ILTClient* g_pLTClient;
bool VRTorchHeld();		// FlashLight.cpp: the drawn torch is in the off hand
extern HOBJECT g_hVRTorchModel;	// FlashLight.cpp: the drawn torch's object while it is shown

namespace
{
	VarTrack g_vtOn;			// VRCateHands		0 off (the default), 1 on
	VarTrack g_vtAtX, g_vtAtY, g_vtAtZ, g_vtAtPitch, g_vtAtYaw, g_vtAtRoll;	// VRHandsAttach*: the hand on the palm
	VarTrack g_vtSize;			// VRHandsSize		the hand at the controller, x our size
	VarTrack g_vtGunCurl;		// VRHandsGunCurl	how far the gun hand's three fingers close round the grip
	VarTrack g_vtOnGun;			// VRHandsOnGun		1: the gun hand sits where the gun's own hand is
	VarTrack g_vtGunScale;		// VRHandsGunScale	1: on the gun, the fitted size instead of ours
	VarTrack g_vtHideGun;		// VRHandsHideGun	0: leave the gun's own hands to StubHideViewArms (desk overlays)
	VarTrack g_vtOutfit;		// VRHandsOutfit	0 our painted glove, 1 Action .. 5 Winter (her outfits' own), 6 (default) whatever she wears
	VarTrack g_vtTex;			// (string) VRHandsGlove, any texture, relative to the game folder; overrides the outfit
	bool g_bVars = false;

	gdh::Hand g_Hand[2];		// by physical side: 0 left, 1 right
	gdh::FingerDriver g_Drv[2];
	int g_nMesh[2] = { -1, -1 };
	int g_nPalm[2][6];			// our Wrist, Thumb_Metacarpal, Index..Little_Proximal
	bool g_bTried = false, g_bLoaded = false;
	// THE CUFFS: by physical side, the vertices on the cuff's flat end (within 3 mm of the
	// model's furthest point up the forearm) and a ring 12-25 mm in from it, whose centre
	// against the end's gives the way the cuff faces. Found once from the model.
	std::vector<uint32_t> g_Cap[2], g_Ring[2];
	struct Cuff { LTVector c, n; float r, rMax; bool ok; std::vector<LTVector> rim; };
	Cuff g_Cuff[2];									// by physical side, this frame
	// What each cuff shows: its face, the disc's colour, the ring's share (per mille, -1 no
	// ring) and the ring's colour.
	struct CuffReq { HSURFACE h; int w, ht; float rgb[3]; int bar; float ring[3]; float dim[3]; };
	CuffReq g_Req[2] = { { LTNULL, 0, 0, { 0, 0, 0 }, -1, { 0, 0, 0 }, { 0.16f, 0.16f, 0.18f } }, { LTNULL, 0, 0, { 0, 0, 0 }, -1, { 0, 0, 0 }, { 0.16f, 0.16f, 0.18f } } };	// by hand: 0 off, 1 gun
	bool g_bCuffsFound = false;
	double g_fLastTime = -1.0;

	// THE CUFF'S OWN OUTLINE, not a circle: the end's points laid on the screen's plane
	// (rt across, up), their convex hull, and its radius from the centre every
	// 360/VRPRIM_SHAPE_N degrees (from rt toward up), in world units. False if the
	// points do not make an outline round the centre.
	bool CuffShape(const Cuff& cf, const LTVector& c, const LTVector& rt, const LTVector& up, float* pShape)
	{
		const size_t n = cf.rim.size();
		if (n < 6) return false;
		std::vector<std::pair<float, float> > p(n);
		for (size_t i = 0; i < n; ++i)
		{
			const LTVector d = cf.rim[i] - c;
			p[i] = std::make_pair(d.Dot(rt), d.Dot(up));
		}
		std::sort(p.begin(), p.end());
		// Andrew's monotone chain
		std::vector<std::pair<float, float> > hull(2 * n);
		size_t k = 0;
		auto Cross = [](const std::pair<float, float>& o, const std::pair<float, float>& a, const std::pair<float, float>& b)
		{ return (a.first - o.first) * (b.second - o.second) - (a.second - o.second) * (b.first - o.first); };
		for (size_t i = 0; i < n; ++i)
		{
			while (k >= 2 && Cross(hull[k - 2], hull[k - 1], p[i]) <= 0.0f) --k;
			hull[k++] = p[i];
		}
		for (size_t i = n - 1, t = k + 1; i > 0; --i)
		{
			while (k >= t && Cross(hull[k - 2], hull[k - 1], p[i - 1]) <= 0.0f) --k;
			hull[k++] = p[i - 1];
		}
		if (k < 4) return false;
		hull.resize(k - 1);
		const size_t m = hull.size();
		// the hull's radius along each direction: where a ray from the centre leaves it
		for (int s = 0; s < VRPRIM_SHAPE_N; ++s)
		{
			const float a = 6.2831853f * (float)s / (float)VRPRIM_SHAPE_N;
			const float dx = cosf(a), dy = sinf(a);
			float best = -1.0f;
			for (size_t e = 0; e < m; ++e)
			{
				const std::pair<float, float>& A = hull[e];
				const std::pair<float, float>& B = hull[(e + 1) % m];
				const float ex = B.first - A.first, ey = B.second - A.second;
				const float den = dx * ey - dy * ex;
				if (fabsf(den) < 1.0e-9f) continue;
				const float t = (A.first * ey - A.second * ex) / den;			// along the ray
				const float u = (A.first * dy - A.second * dx) / den;			// along the edge
				if (t > 0.0f && u >= -1.0e-4f && u <= 1.0001f && t > best) best = t;
			}
			if (best <= 0.0f) return false;		// the centre is not inside
			pShape[s] = best;
		}
		return true;
	}

	// ---- HOLDS FROM THE HOLD EDITOR ------------------------------------------------------------
	// gdh\nolf_grips.txt, one line an item:
	//   hold <slug> <hold pose> <pulled: + for "<hold pose> Pull", - none> m0 .. m15
	// m: our RIGHT hand's model space -> the controller's aim frame with its origin on the palm
	// (OpenXR axes, metres, column-major). The left hand takes its mirror image.
	//   support <slug> <off hand pose> m0 .. m15
	// m: our LEFT hand's model space -> the GUN hand's aim frame from its palm, where the off hand
	// goes while two hands hold that gun (VRPhysical::TwoHanded). Mirrored for a left-handed player.
	struct Grip { char slug[48]; char hold[64]; char pull[64]; float m[16]; int nHold[2], nPull[2]; };
	std::vector<Grip> g_Grips;
	std::vector<Grip> g_Supports;		// .hold is the off hand's pose, .nPull -1
	VarTrack g_vtHolds;			// VRHandsHolds		1 (default) the editor's holds, 0 the palm placement for everything

	void LoadGrips()
	{
		g_Grips.clear();
		g_Supports.clear();
		FILE* f = fopen("gdh\\nolf_grips.txt", "rt");
		if (!f) { VRLog::Msg("VRHands: no gdh\\nolf_grips.txt - every hand at the palm"); return; }
		char ln[1024];
		int nBad = 0;
		while (fgets(ln, sizeof(ln), f))
		{
			Grip g;
			memset(&g, 0, sizeof(g));
			char kw[16] = "";
			float* m = g.m;
			if (!_strnicmp(ln, "support ", 8))
			{
				const int ns = sscanf(ln, "%15s %47s %63s %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f", kw, g.slug, g.hold,
									  &m[0], &m[1], &m[2], &m[3], &m[4], &m[5], &m[6], &m[7], &m[8], &m[9], &m[10], &m[11],
									  &m[12], &m[13], &m[14], &m[15]);
				if (ns != 19) { ++nBad; continue; }
				for (int s = 0; s < 2; ++s) { g.nHold[s] = g_Hand[s].FindPose(g.hold); g.nPull[s] = -1; }
				if (g.nHold[0] < 0 || g.nHold[1] < 0)
				{
					VRLog::Msg("VRHands: off hand on %s - its pose %s is not in the hands, left out", g.slug, g.hold);
					continue;
				}
				g_Supports.push_back(g);
				continue;
			}
			const int n = sscanf(ln, "%15s %47s %63s %63s %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f", kw, g.slug, g.hold, g.pull,
								 &m[0], &m[1], &m[2], &m[3], &m[4], &m[5], &m[6], &m[7], &m[8], &m[9], &m[10], &m[11],
								 &m[12], &m[13], &m[14], &m[15]);
			if (n < 1 || kw[0] == '#' || _stricmp(kw, "hold") != 0) continue;
			if (n != 20) { ++nBad; continue; }
			for (int s = 0; s < 2; ++s)
			{
				g.nHold[s] = g_Hand[s].FindPose(g.hold);
				// "+" is the house name for the pulled pose, "<hold> Pull"; "-" none (the torch)
				char szPull[80];
				_snprintf(szPull, sizeof(szPull), "%s Pull", g.hold);
				szPull[sizeof(szPull) - 1] = 0;
				g.nPull[s] = !strcmp(g.pull, "+") ? g_Hand[s].FindPose(szPull)
						   : strcmp(g.pull, "-") ? g_Hand[s].FindPose(g.pull) : -1;
			}
			if (g.nHold[0] < 0 || g.nHold[1] < 0)
			{
				VRLog::Msg("VRHands: hold %s - its pose %s is not in the hands, left out", g.slug, g.hold);
				continue;
			}
			g_Grips.push_back(g);
		}
		fclose(f);
		VRLog::Msg("VRHands: %u holds and %u off hands from the Hold Editor (gdh\\nolf_grips.txt)%s", (unsigned)g_Grips.size(),
				   (unsigned)g_Supports.size(), nBad ? " - some lines could not be read" : "");
	}

	// The off hand's hold on the gun out now, while two hands hold it; else none.
	const Grip* SupportNow()
	{
		if (!g_vtHolds.IsInitted() || g_vtHolds.GetFloat() <= 0.0f || g_Supports.empty()) return LTNULL;
		if (GetConsoleFloat((char*)"VRHoldCapture", 0.0f) > 0.0f) return LTNULL;
		if (!VRPhysical::TwoHanded() || !g_pGameClientShell || !g_pGameClientShell->GetWeaponModel()) return LTNULL;
		char sz[64] = "";
		VRWeaponSlugForId(g_pGameClientShell->GetWeaponModel()->GetWeaponId(), sz, sizeof(sz));
		if (!sz[0]) return LTNULL;
		for (size_t i = 0; i < g_Supports.size(); ++i)
			if (!_stricmp(g_Supports[i].slug, sz)) return &g_Supports[i];
		return LTNULL;
	}

	const Grip* FindGrip(const char* pszSlug)
	{
		if (!pszSlug || !pszSlug[0]) return LTNULL;
		for (size_t i = 0; i < g_Grips.size(); ++i)
			if (!_stricmp(g_Grips[i].slug, pszSlug)) return &g_Grips[i];
		return LTNULL;
	}

	// The hold this hand takes now (by role: 1 the gun hand round the gun out, 0 the off hand round the
	// torch), or none. Never during a capture, which records the placement without one.
	const Grip* HoldNow(int h, bool bGunOut)
	{
		if (!g_vtHolds.IsInitted() || g_vtHolds.GetFloat() <= 0.0f || g_Grips.empty()) return LTNULL;
		if (GetConsoleFloat((char*)"VRHoldCapture", 0.0f) > 0.0f) return LTNULL;
		if (h == 1)
		{
			if (!bGunOut || !g_pGameClientShell || !g_pGameClientShell->GetWeaponModel()) return LTNULL;
			char sz[64] = "";
			VRWeaponSlugForId(g_pGameClientShell->GetWeaponModel()->GetWeaponId(), sz, sizeof(sz));
			return FindGrip(sz);
		}
		return VRTorchHeld() ? FindGrip("flashlight") : LTNULL;
	}

	// This frame's aim frame and hand placement by role, kept for the capture.
	struct AimNow { LTVector P, vR, vU, vF; float fUnits; float palm[3]; gdh::Mat4 M; bool ok; };
	AimNow g_Aim[2];

	// ---- THE CAPTURE (debug builds) ------------------------------------------------------------
	char g_szCapSlug[64] = "", g_szCapModel[128] = "", g_szCapSkin[128] = "";
	int g_nCapRole = -1, g_nCapState = 0;

	// A world point / direction in the role's aim frame (OpenXR axes, metres; points from the palm).
	void ToAim(const AimNow& a, const LTVector& w, bool bPoint, float out[3])
	{
		const LTVector d = bPoint ? (w - a.P) : w;
		out[0] =  d.Dot(a.vR) / a.fUnits;
		out[1] =  d.Dot(a.vU) / a.fUnits;
		out[2] = -d.Dot(a.vF) / a.fUnits;
		if (bPoint) for (int k = 0; k < 3; ++k) out[k] -= a.palm[k];
	}

	bool WriteCapture(const VRModelFrame& f, int nInst, HOBJECT hObj, int h, int side)
	{
		const AimNow& a = g_Aim[h];
		if (!a.ok || nInst < 0 || (uint32)nInst >= f.nCount || !hObj) return false;
		const VRModelInst& mi = f.inst[nInst];
		if (!mi.nNodeCount) return false;
		CreateDirectoryA("holdcap", LTNULL);
		char szPath[128];
		_snprintf(szPath, sizeof(szPath), "holdcap\\%s.txt", g_szCapSlug);
		szPath[sizeof(szPath) - 1] = 0;
		FILE* o = fopen(szPath, "wt");
		if (!o) return false;
		fprintf(o, "nolf_holdcap 1\nitem %s\nrole %d side %d\nmodel %s\nskin %s\n", g_szCapSlug, h, side, g_szCapModel, g_szCapSkin);
		fprintf(o, "palm %.6f %.6f %.6f\nunits %.4f\n", a.palm[0], a.palm[1], a.palm[2], a.fUnits);
		fprintf(o, "scale %.6f %.6f %.6f\nhide %u\n", mi.fScale[0], mi.fScale[1], mi.fScale[2], (unsigned)mi.nHideMask);
		// our hand as drawn now: model -> aim (column-major), its translation from the palm
		gdh::Mat4 M = a.M;
		for (int k = 0; k < 3; ++k) M.m[12 + k] -= a.palm[k];
		fprintf(o, "hand_m");
		for (int k = 0; k < 16; ++k) fprintf(o, " %.7f", M.m[k]);
		fprintf(o, "\npose %u\n", (unsigned)g_Hand[side].local.size());
		for (size_t b = 0; b < g_Hand[side].local.size(); ++b)
		{
			const gdh::BoneTR& t = g_Hand[side].local[b];
			fprintf(o, "%.7f %.7f %.7f %.7f %.7f %.7f %.7f\n", t.pos.x, t.pos.y, t.pos.z, t.rot.x, t.rot.y, t.rot.z, t.rot.w);
		}
		// every node as drawn: rotation (with its scale) and position in the aim frame, row-major 3x4
		fprintf(o, "nodes %u\n", (unsigned)mi.nNodeCount);
		HMODELNODE hN = INVALID_MODEL_NODE, hNx = INVALID_MODEL_NODE;
		for (uint32 n = 0; n < mi.nNodeCount; ++n)
		{
			char sz[64] = "?";
			if (g_pLTClient->GetNextModelNode(hObj, hN, &hNx) == LT_OK)
			{
				hN = hNx;
				g_pLTClient->GetModelNodeName(hObj, hN, sz, sizeof(sz));
			}
			const float* m = f.nodes[mi.nNodeFirst + n].m;
			float col[3][3], t[3];
			for (int c3 = 0; c3 < 3; ++c3) ToAim(a, LTVector(m[c3], m[4 + c3], m[8 + c3]), false, col[c3]);
			ToAim(a, LTVector(m[3], m[7], m[11]), true, t);
			fprintf(o, "%s", sz);
			for (int r = 0; r < 3; ++r)
				fprintf(o, " %.7f %.7f %.7f %.7f", col[0][r], col[1][r], col[2][r], t[r]);
			fprintf(o, "\n");
		}
		fclose(o);
		VRLog::Msg("VRHoldCapture: %s written (%u nodes, role %d, palm %.3f %.3f %.3f)", szPath, (unsigned)mi.nNodeCount, h,
				   a.palm[0], a.palm[1], a.palm[2]);
		return true;
	}

	// NOLF's names for the same six joints on a view weapon's right hand.
	const char* const kGunPalm[6] = { "wristr", "thumbr1", "pointerr1", "middler1", "ringr1", "pinkyr1" };
	const char* const kOurPalm[6] = { "Wrist", "Thumb_Metacarpal", "Index_Proximal", "Middle_Proximal",
									  "Ring_Proximal", "Little_Proximal" };

	void InitVars()
	{
		if (g_bVars || !g_pLTClient) return;
		g_bVars = true;
		const gdh::HandAttach a;		// the fit the hands viewer settled (palm centroid on the grip, -45)
		g_vtOn.Init(g_pLTClient, (char*)"VRCateHands", LTNULL, 1.0f);
		g_vtAtX.Init(g_pLTClient, (char*)"VRHandsAttachX", LTNULL, a.x);
		g_vtAtY.Init(g_pLTClient, (char*)"VRHandsAttachY", LTNULL, a.y);
		g_vtAtZ.Init(g_pLTClient, (char*)"VRHandsAttachZ", LTNULL, a.z);
		g_vtAtPitch.Init(g_pLTClient, (char*)"VRHandsAttachPitch", LTNULL, a.pitch);
		g_vtAtYaw.Init(g_pLTClient, (char*)"VRHandsAttachYaw", LTNULL, a.yaw);
		g_vtAtRoll.Init(g_pLTClient, (char*)"VRHandsAttachRoll", LTNULL, a.roll);
		g_vtSize.Init(g_pLTClient, (char*)"VRHandsSize", LTNULL, 1.0f);
		g_vtGunCurl.Init(g_pLTClient, (char*)"VRHandsGunCurl", LTNULL, 0.85f);
		g_vtOnGun.Init(g_pLTClient, (char*)"VRHandsOnGun", LTNULL, 0.0f);
		g_vtGunScale.Init(g_pLTClient, (char*)"VRHandsGunScale", LTNULL, 0.0f);
		g_vtHideGun.Init(g_pLTClient, (char*)"VRHandsHideGun", LTNULL, 1.0f);
		g_vtOutfit.Init(g_pLTClient, (char*)"VRHandsOutfit", LTNULL, 6.0f);
		g_vtTex.Init(g_pLTClient, (char*)"VRHandsGlove", (char*)"", 0.0f);
		g_vtHolds.Init(g_pLTClient, (char*)"VRHandsHolds", LTNULL, 1.0f);
	}

	int BoneIndex(const gdh::Hand& h, const char* stem, char side)
	{
		char want[40];
		_snprintf(want, sizeof(want), "%s_%c", stem, side);
		want[sizeof(want) - 1] = 0;
		for (size_t i = 0; i < h.bones.size(); ++i)
			if (!_stricmp(h.bones[i].name, want)) return (int)i;
		return -1;
	}

	bool Load()
	{
		const char* const kFile[2] = { "gdh\\cate_hand_l.gdh", "gdh\\cate_hand_r.gdh" };
		const char* const kMesh[2] = { "mesh_Glove_L", "mesh_Glove_R" };
		for (int s = 0; s < 2; ++s)
		{
			if (!g_Hand[s].Load(kFile[s]))
			{
				VRLog::Msg("VRHands: %s not loaded (%s) - Cate's hands are off", kFile[s], g_Hand[s].error.c_str());
				return false;
			}
			if (!g_Drv[s].Bind(g_Hand[s]))
			{
				VRLog::Msg("VRHands: %s lacks the finger poses - Cate's hands are off", kFile[s]);
				return false;
			}
			g_nMesh[s] = g_Hand[s].FindMesh(kMesh[s]);
			if (g_nMesh[s] < 0)
			{
				VRLog::Msg("VRHands: %s has no %s - Cate's hands are off", kFile[s], kMesh[s]);
				return false;
			}
			for (int j = 0; j < 6; ++j)
				if ((g_nPalm[s][j] = BoneIndex(g_Hand[s], kOurPalm[j], s ? 'R' : 'L')) < 0)
				{
					VRLog::Msg("VRHands: %s has no %s joint - Cate's hands are off", kFile[s], kOurPalm[j]);
					return false;
				}
		}
		// The cuffs, from each model as it stands: our hand's forearm runs up +Z (its
		// fingers along -Z, OpenXR's forward).
		g_bCuffsFound = true;
		for (int s = 0; s < 2; ++s)
		{
			const gdh::Mesh& m = g_Hand[s].meshes[g_nMesh[s]];
			float zMax = -1.0e9f;
			for (size_t i = 0; i < m.verts.size(); ++i) if (m.verts[i].pos[2] > zMax) zMax = m.verts[i].pos[2];
			g_Cap[s].clear(); g_Ring[s].clear();
			for (size_t i = 0; i < m.verts.size(); ++i)
			{
				const float z = m.verts[i].pos[2];
				if (z > zMax - 0.003f) g_Cap[s].push_back((uint32_t)i);
				else if (z > zMax - 0.025f && z < zMax - 0.012f) g_Ring[s].push_back((uint32_t)i);
			}
			if (g_Cap[s].size() < 6 || g_Ring[s].size() < 6) g_bCuffsFound = false;
			VRLog::Msg("VRHands: %s cuff - %u vertices on its end, %u in the ring behind it",
					   s ? "right" : "left", (unsigned)g_Cap[s].size(), (unsigned)g_Ring[s].size());
		}
		LoadGrips();
		VRLog::Msg("VRHands: Cate's hands loaded (%u + %u triangles)",
				   (unsigned)g_Hand[0].meshes[g_nMesh[0]].indices.size() / 3,
				   (unsigned)g_Hand[1].meshes[g_nMesh[1]].indices.size() / 3);
		return true;
	}

	// A hand's placement in the world: v_world = scale * rot * v_local + pos, where v_local is our
	// hand model's space converted to LithTech's axes (OpenXR's -Z forward becomes +Z: (x, y, -z)).
	// LithTech's world is left-handed and OpenXR's right-handed, so that conversion is the one
	// reflection the whole chain needs: our right hand stays a right hand.
	struct Place { double s; double R[3][3]; double t[3]; bool ok; };

	// The six palm joints of our posed hand, LithTech axes, metres.
	void OurPalm(int side, double out[6][3])
	{
		for (int j = 0; j < 6; ++j)
		{
			const gdh::Mat4& m = g_Hand[side].model[g_nPalm[side][j]];
			out[j][0] = m.m[12]; out[j][1] = m.m[13]; out[j][2] = -m.m[14];
		}
	}

	// ON THE GUN: our palm fitted onto the view weapon's own right hand, as published this frame.
	bool PlaceOnGun(const VRModelFrame& f, int nViewInst, HLOCALOBJ hVW, int side, double fFixedUnits, Place& p)
	{
		if (nViewInst < 0 || (uint32)nViewInst >= f.nCount || !hVW) return false;
		const VRModelInst& mi = f.inst[nViewInst];
		int idx[6] = { -1, -1, -1, -1, -1, -1 };
		HMODELNODE hN = INVALID_MODEL_NODE, hNx = INVALID_MODEL_NODE;
		uint32 n = 0;
		while (n < mi.nNodeCount && g_pLTClient->GetNextModelNode(hVW, hN, &hNx) == LT_OK)
		{
			hN = hNx;
			char sz[64] = "";
			g_pLTClient->GetModelNodeName(hVW, hN, sz, sizeof(sz));
			for (int j = 0; j < 6; ++j)
				if (!_stricmp(sz, kGunPalm[j])) idx[j] = (int)n;
			++n;
		}
		double theirs[6][3], ours[6][3];
		for (int j = 0; j < 6; ++j)
		{
			if (idx[j] < 0) return false;
			const VRModelNode& nd = f.nodes[mi.nNodeFirst + idx[j]];
			if (nd.m[0] == 0.0f && nd.m[1] == 0.0f && nd.m[2] == 0.0f) return false;	// unposed sentinel
			theirs[j][0] = nd.m[3]; theirs[j][1] = nd.m[7]; theirs[j][2] = nd.m[11];
		}
		OurPalm(side, ours);
		const gdh::Similarity sim = gdh::FitSimilarity(ours, theirs, 6);
		if (!sim.ok) return false;
		// THE FIT, joint by joint, once per model: how far each of our joints lands from the gun's.
		{
			static uint32 s_nSaidNodes[8] = {};
			static int s_nSaid = 0;
			bool bNew = true;
			for (int z = 0; z < s_nSaid; ++z) if (s_nSaidNodes[z] == mi.nNodeCount) bNew = false;
			if (bNew && s_nSaid < 8)
			{
				s_nSaidNodes[s_nSaid++] = mi.nNodeCount;
				for (int j = 0; j < 6; ++j)
				{
					double w[3];
					for (int r = 0; r < 3; ++r)
						w[r] = sim.scale * (sim.rot[r][0] * ours[j][0] + sim.rot[r][1] * ours[j][1] + sim.rot[r][2] * ours[j][2]) + sim.pos[r];
					VRLog::Msg("VRHands: fit %-10s node %2d at (%7.2f %7.2f %7.2f), ours lands %.2f units off; ours at (%+.3f %+.3f %+.3f) m",
							   kGunPalm[j], idx[j], theirs[j][0], theirs[j][1], theirs[j][2],
							   sqrt((w[0] - theirs[j][0]) * (w[0] - theirs[j][0]) + (w[1] - theirs[j][1]) * (w[1] - theirs[j][1])
									+ (w[2] - theirs[j][2]) * (w[2] - theirs[j][2])),
							   ours[j][0], ours[j][1], ours[j][2]);
				}
			}
		}
		// A fit that stretches our hand past plausible is a model whose names mean something
		// else: keep the controller placement instead. 10..300 world units a metre.
		if (sim.scale < 10.0 || sim.scale > 300.0)
		{
			static int s_nSaid = 0;
			if (s_nSaid++ < 3) VRLog::Msg("VRHands: the gun's hand fit was %.1f units/m - ignored", sim.scale);
			return false;
		}
		// THE SIZE IS OURS, not the fit's. NOLF's hand is short and very wide at the knuckles
		// (desk-measured: its knuckle row nearly as wide as the palm is long; ours is half that),
		// so a fitted scale is a compromise that drew our hand at half size. The fit gives the
		// place and the turn; the size is the same units per metre as the off hand (fFixedUnits).
		// VRHandsGunScale 1 uses the fitted scale instead.
		const double s = (g_vtGunScale.GetFloat() > 0.0f) ? sim.scale : fFixedUnits;
		double ms[3] = { 0, 0, 0 }, md[3] = { 0, 0, 0 };
		for (int j = 0; j < 6; ++j) for (int r = 0; r < 3; ++r) { ms[r] += ours[j][r] / 6.0; md[r] += theirs[j][r] / 6.0; }
		p.s = s;
		for (int r = 0; r < 3; ++r)
		{
			for (int c = 0; c < 3; ++c) p.R[r][c] = sim.rot[r][c];
			p.t[r] = md[r] - s * (sim.rot[r][0] * ms[0] + sim.rot[r][1] * ms[1] + sim.rot[r][2] * ms[2]);
		}
		static int s_nScaleSaid = 0;
		if ((++s_nScaleSaid % 300) == 1)
			VRLog::Msg("VRHands: on the gun, fitted scale %.1f units/m, drawn at %.1f; gun wrist (%.1f %.1f %.1f), joint centre (%.1f %.1f %.1f)",
					   sim.scale, s, theirs[0][0], theirs[0][1], theirs[0][2], md[0], md[1], md[2]);
		p.ok = true;
		return true;
	}

	// AT THE CONTROLLER: the aim pose the gun is placed from (the same position and the same axes,
	// built as the IK arms build them), times the palm in aim space the host measured (v20), times
	// the fit of our hand on the palm.
	// 0..1: how far the gun hand has turned to hold the gun (see PlaceAtController).
	float g_fGunHold = 0.0f;
	// ...and the off hand round the torch, the same way (VRTorchHoldTurn).
	float g_fTorchHold = 0.0f;

	void FillPlace(const LTVector& P, const LTVector& vR, const LTVector& vU, const LTVector& vF, float fUnits,
				   const gdh::Mat4& M, float fSize, Place& p);

	bool PlaceAtController(int h, int side, const LTVector& vEye, const LTVector& vCamR,
						   const LTVector& vCamU, const LTVector& vCamF, float fUnits, Place& p, const Grip* pHold)
	{
		const VRSharedState& st = VRShared::State();
		const VRHandState& hs = st.Hands[h];
		if (!hs.nActive) return false;
		// the controller in the camera's basis, metres
		LTVector d((hs.fPosX - st.fHeadPosX), (hs.fPosY - st.fHeadPosY), -(hs.fPosZ - st.fHeadPosZ));
		if (GetConsoleFloat((char*)"VRHeadAsMouse", 0.0f) > 0.0f)
		{
			const float y = st.fHeadYawDeg * 0.01745329f, c = cosf(y), s = sinf(y);
			d = LTVector(d.x * c - d.z * s, d.y, d.x * s + d.z * c);
		}
		const LTVector P = vEye + (vCamR * d.x + vCamU * d.y + vCamF * d.z) * fUnits;
		// the controller's axes in the world
		LTVector vR, vU, vF;
		{
			const float k = 0.01745329f;
			LTRotation rC; rC.Init();
			g_pLTClient->EulerRotateY(&rC, -hs.fYawDeg * k);
			g_pLTClient->EulerRotateX(&rC, -hs.fPitchDeg * k);
			g_pLTClient->EulerRotateZ(&rC, (hs.fRollDeg - st.fHeadRollDeg) * k);
			LTVector cu, cr, cf;
			g_pLTClient->GetRotationVectors(&rC, &cu, &cr, &cf);
			vR = vCamR * cr.x + vCamU * cr.y + vCamF * cr.z;
			vU = vCamR * cu.x + vCamU * cu.y + vCamF * cu.z;
			vF = vCamR * cf.x + vCamU * cf.y + vCamF * cf.z;
		}
		// hand model -> palm -> aim, OpenXR axes, metres
		gdh::HandAttach a;
		a.x = g_vtAtX.GetFloat(); a.y = g_vtAtY.GetFloat(); a.z = g_vtAtZ.GetFloat();
		a.pitch = g_vtAtPitch.GetFloat(); a.yaw = g_vtAtYaw.GetFloat(); a.roll = g_vtAtRoll.GetFloat();
		gdh::Mat4 M = gdh::AttachMatrix(a, side == 0);
		float palm[3] = { 0.0f, 0.0f, 0.0f };
		if (st.nGripValid[h]) for (int k = 0; k < 3; ++k) palm[k] = st.fAimToGrip[h][k];
		if (pHold)
		{
			// THE EDITOR'S HOLD: from the palm, where the gun's placement starts too (the gun goes to
			// the palm, VRGunAtPalm), so a controller whose palm sits elsewhere carries both alike.
			// Authored on the right hand; the left takes the mirror image (x flipped on both sides).
			for (int k = 0; k < 16; ++k)
			{
				const int r = k % 4, c4 = k / 4;
				const float s = ((r == 0) != (c4 == 0)) && side == 0 ? -1.0f : 1.0f;
				M.m[k] = pHold->m[k] * s;
			}
			for (int k = 0; k < 3; ++k) M.m[12 + k] += palm[k];
		}
		else if (st.nGripValid[h])
		{
			const float* g = st.fAimToGrip[h];
			gdh::Quat q = gdh::Normalize({ g[3], g[4], g[5], g[6] });
			// HOLDING A GUN, the hand turns down onto the grip. Each gun's
			// angle was tuned to the aim pose, and at the palm's own tilt her
			// hand sat up on the gun with the finger through the slide.
			// VRGunHoldTurn degrees toward the aim pose, over a moment, not in
			// a frame. (All the way, the 60 degrees of a Quest 3, put the
			// wrist above the slide.)
			const bool bGunTurn = h == 1 && g_fGunHold > 0.0f && GetConsoleFloat((char*)"VRGunAtPalm", 1.0f) > 0.0f;
			// THE TORCH lies along where the controller points (its beam does), so the fist
			// round it turns toward that too, as the gun hand does.
			const bool bTorchTurn = h == 0 && g_fTorchHold > 0.0f;
			if (bGunTurn || bTorchTurn)
			{
				const float fAng = 2.0f * (float)acos(fabs(q.w) > 1.0f ? 1.0f : fabs(q.w)) * 57.29578f;
				const float fTurn = bGunTurn ? GetConsoleFloat((char*)"VRGunHoldTurn", 22.0f)
											 : GetConsoleFloat((char*)"VRTorchHoldTurn", 22.0f);
				if (fAng > 0.5f && fTurn > 0.0f)
				{
					const float k = (fTurn < fAng ? fTurn / fAng : 1.0f) * (bGunTurn ? g_fGunHold : g_fTorchHold);
					q = gdh::Slerp(q, gdh::Quat{}, k);
				}
			}
			M = gdh::Mul(gdh::FromTR({ g[0], g[1], g[2] }, q), M);
			// ...and up the grip by VRGunHoldUp cm, so the finger lies on the
			// trigger, and forward by VRGunHoldFwd cm (the hand tuner's GUN HOLD).
			if (h == 1 && g_fGunHold > 0.0f && GetConsoleFloat((char*)"VRGunAtPalm", 1.0f) > 0.0f)
			{
				const float fUp  = 0.01f * GetConsoleFloat((char*)"VRGunHoldUp", 1.0f) * g_fGunHold;
				const float fFwd = 0.01f * GetConsoleFloat((char*)"VRGunHoldFwd", 0.0f) * g_fGunHold;
				M = gdh::Mul(gdh::FromTR({ 0.0f, fUp, -fFwd }, gdh::Quat{}), M);
			}
		}
		float fSize = (g_vtSize.GetFloat() > 0.2f && g_vtSize.GetFloat() < 5.0f) ? g_vtSize.GetFloat() : 1.0f;
		if (pHold) fSize = 1.0f;		// the editor showed her hand at its own size
		{
			AimNow& an = g_Aim[h];
			an.P = P; an.vR = vR; an.vU = vU; an.vF = vF; an.fUnits = fUnits; an.M = M; an.ok = true;
			for (int k = 0; k < 3; ++k) an.palm[k] = palm[k];
		}
		FillPlace(P, vR, vU, vF, fUnits, M, fSize, p);
		return true;
	}

	// THE OFF HAND ON THE GUN, FROM THE HOLD EDITOR: the support hold's matrix is in the gun
	// hand's aim frame from its palm, so the off hand goes exactly where the editor showed it
	// on the gun, as placed this frame (two hands aim the gun hand's frame along the gun).
	bool PlaceOnGunFront(int side, const Grip& sup, Place& p)
	{
		const AimNow& g = g_Aim[1];
		if (!g.ok) return false;
		gdh::Mat4 M;
		for (int k = 0; k < 16; ++k)
		{
			// authored for the LEFT hand on a right-hand gun: a right off hand takes the mirror
			const int r = k % 4, c4 = k / 4;
			const float s = ((r == 0) != (c4 == 0)) && side == 1 ? -1.0f : 1.0f;
			M.m[k] = sup.m[k] * s;
		}
		for (int k = 0; k < 3; ++k) M.m[12 + k] += g.palm[k];
		FillPlace(g.P, g.vR, g.vU, g.vF, g.fUnits, M, 1.0f, p);
		return true;
	}

	void FillPlace(const LTVector& P, const LTVector& vR, const LTVector& vU, const LTVector& vF, float fUnits,
				   const gdh::Mat4& M, float fSize, Place& p)
	{
		// LithTech axes of the aim frame are (+x right, +y up, +z forward) = D * OpenXR, D = diag(1,1,-1):
		// world = P + units * [vR vU vF] * D * (M * size * v)
		const LTVector col[3] = { vR, vU, vF };
		double A[3][3];
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c)
				A[r][c] = (double)(&col[c].x)[r];
		const double D[3] = { 1.0, 1.0, -1.0 };
		// our model's vertices will come in LithTech axes (x, y, -z) = D*v, so M is conjugated by D
		double MD[3][3];
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c)
				MD[r][c] = D[r] * M.m[c * 4 + r] * D[c];
		for (int r = 0; r < 3; ++r)
		{
			for (int c = 0; c < 3; ++c)
				p.R[r][c] = A[r][0] * MD[0][c] + A[r][1] * MD[1][c] + A[r][2] * MD[2][c];
			const double tl[3] = { M.m[12], M.m[13], -M.m[14] };
			p.t[r] = (double)(&P.x)[r] + fUnits * (A[r][0] * tl[0] + A[r][1] * tl[1] + A[r][2] * tl[2]);
		}
		p.s = fUnits * fSize;
		// the palm offset in M is NOT scaled by the hand size, only the hand: fold size into R, not t
		for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) p.R[r][c] *= fSize;
		p.s = fUnits;
		p.ok = true;
	}

	// Fingers from the controller. A controller without touch sensors: the finger is on the
	// trigger when it pulls, and the thumb rests down.
	void Fingers(int h, int side, float dt, bool bOnGun, const Grip* pHold)
	{
		const VRSharedState& st = VRShared::State();
		const VRHandState& hs = st.Hands[h];
		gdh::HandInput in;
		in.trigger = hs.fTrigger;
		in.grip = hs.fGrip;
		const uint32_t t = st.nTouch[h];
		if (t & VRTOUCH_KNOWN)
		{
			in.triggerTouch = (t & VRTOUCH_TRIGGER) != 0;
			in.thumbTouch = (t & VRTOUCH_THUMB) != 0;
		}
		else
		{
			in.triggerTouch = hs.fTrigger > 0.05f;
			in.thumbTouch = true;
		}
		if (pHold)
		{
			// THE EDITOR'S HOLD: the whole hand in its pose; the index on the trigger, and on to the
			// hold's pulled index as the trigger goes down (the raw trigger: the pull pose stops at
			// the trigger's own travel).
			in.holdPose = pHold->nHold[side];
			in.holdPullPose = pHold->nPull[side];
			in.grip = 1.0f;
			in.thumbTouch = true;
			in.triggerTouch = true;
			if (h == 0) in.trigger = 0.0f;		// the torch has no trigger: the forefinger stays round it
		}
		else if (bOnGun)
		{
			// round the grip, whatever the grip button says; the thumb over it
			const float c = g_vtGunCurl.GetFloat();
			if (in.grip < c) in.grip = c;
			in.thumbTouch = true;
			in.triggerTouch = true;
		}
		else if (h == 0 && VRTorchHeld())
		{
			// THE TORCH (FlashLight.cpp puts its grip in this palm): all four fingers
			// round its body, the forefinger too (it is the trigger that curls it), the
			// thumb over them. VRTorchCurl, 0..1.
			const float c = GetConsoleFloat((char*)"VRTorchCurl", 0.80f);
			if (in.grip < c) in.grip = c;
			if (in.trigger < c) in.trigger = c;
			in.thumbTouch = true;
			in.triggerTouch = true;
			static bool s_bSaid = false;
			if (!s_bSaid) { s_bSaid = true; VRLog::Msg("VRHands: the off hand closes round the torch (curl %.2f)", c); }
		}
		g_Drv[side].Update(in, dt, g_Hand[side]);
		g_Hand[side].Skin();
	}

	// Skin one hand into world-space triangles.
	uint32_t Emit(int side, const Place& p, VRHandVert* out, uint32_t nRoom, float fCentre[3])
	{
		const gdh::Hand& H = g_Hand[side];
		const gdh::Mesh& m = H.meshes[g_nMesh[side]];
		const uint32_t nIdx = (uint32_t)m.indices.size();
		if (nIdx > nRoom) return 0;
		double cx = 0, cy = 0, cz = 0;
		static std::vector<VRHandVert> s_V;
		s_V.resize(m.verts.size());
		for (size_t i = 0; i < m.verts.size(); ++i)
		{
			const gdh::Vertex& v = m.verts[i];
			float px = 0, py = 0, pz = 0, nx = 0, ny = 0, nz = 0;
			for (int k = 0; k < 4; ++k)
			{
				const float w = v.weight[k];
				if (w <= 0.0f) continue;
				const float* s = H.skin[v.bone[k]].m;
				px += w * (s[0] * v.pos[0] + s[4] * v.pos[1] + s[8] * v.pos[2] + s[12]);
				py += w * (s[1] * v.pos[0] + s[5] * v.pos[1] + s[9] * v.pos[2] + s[13]);
				pz += w * (s[2] * v.pos[0] + s[6] * v.pos[1] + s[10] * v.pos[2] + s[14]);
				nx += w * (s[0] * v.nrm[0] + s[4] * v.nrm[1] + s[8] * v.nrm[2]);
				ny += w * (s[1] * v.nrm[0] + s[5] * v.nrm[1] + s[9] * v.nrm[2]);
				nz += w * (s[2] * v.nrm[0] + s[6] * v.nrm[1] + s[10] * v.nrm[2]);
			}
			const double l[3] = { px, py, -pz }, ln[3] = { nx, ny, -nz };		// LithTech axes
			VRHandVert& o = s_V[i];
			double nn = 0;
			for (int r = 0; r < 3; ++r)
			{
				o.fPos[r] = (float)(p.s * (p.R[r][0] * l[0] + p.R[r][1] * l[1] + p.R[r][2] * l[2]) + p.t[r]);
				o.fNrm[r] = (float)(p.R[r][0] * ln[0] + p.R[r][1] * ln[1] + p.R[r][2] * ln[2]);
				nn += (double)o.fNrm[r] * o.fNrm[r];
			}
			nn = nn > 1e-20 ? 1.0 / std::sqrt(nn) : 0.0;
			for (int r = 0; r < 3; ++r) o.fNrm[r] = (float)(o.fNrm[r] * nn);
			o.fUV[0] = v.uv[0]; o.fUV[1] = v.uv[1];
			cx += o.fPos[0]; cy += o.fPos[1]; cz += o.fPos[2];
		}
		for (uint32_t i = 0; i < nIdx; ++i) out[i] = s_V[m.indices[i]];
		{
			Cuff& cf = g_Cuff[side];
			cf.ok = false;
			if (g_bCuffsFound)
			{
				LTVector c(0.0f, 0.0f, 0.0f), rc(0.0f, 0.0f, 0.0f);
				for (size_t k = 0; k < g_Cap[side].size(); ++k)
				{ const float* q = s_V[g_Cap[side][k]].fPos; c += LTVector(q[0], q[1], q[2]); }
				for (size_t k = 0; k < g_Ring[side].size(); ++k)
				{ const float* q = s_V[g_Ring[side][k]].fPos; rc += LTVector(q[0], q[1], q[2]); }
				c = c / (float)g_Cap[side].size();
				rc = rc / (float)g_Ring[side].size();
				LTVector nrm = c - rc;
				const float fL = nrm.Mag();
				if (fL > 1.0e-4f)
				{
					float fR = 0.0f, fRMax = 0.0f;
					for (size_t k = 0; k < g_Cap[side].size(); ++k)
					{
						const float* q = s_V[g_Cap[side][k]].fPos;
						const float d = (LTVector(q[0], q[1], q[2]) - c).Mag();
						fR += d;
						if (d > fRMax) fRMax = d;
					}
					cf.c = c; cf.n = nrm / fL; cf.r = fR / (float)g_Cap[side].size(); cf.rMax = fRMax; cf.ok = true;
					// the end's own points, posed, for its outline (CuffShape)
					cf.rim.resize(g_Cap[side].size());
					for (size_t k = 0; k < g_Cap[side].size(); ++k)
					{ const float* q = s_V[g_Cap[side][k]].fPos; cf.rim[k] = LTVector(q[0], q[1], q[2]); }
				}
			}
		}
		const double n = m.verts.empty() ? 1.0 : (double)m.verts.size();
		fCentre[0] = (float)(cx / n); fCentre[1] = (float)(cy / n); fCentre[2] = (float)(cz / n);
		return nIdx;
	}

	// THE GLOVE: her outfit's own when setup has made it from the game's files
	// (gdh\cate_glove_<outfit>.tga), else our painted one, which always ships.
	const char* GloveTexture()
	{
		const char* pszOver = g_vtTex.GetStr((char*)"");
		if (pszOver && pszOver[0]) return pszOver;
		static const char* const kFile[6] = { "gdh\\cate_glove.tga", "gdh\\cate_glove_action.tga", "gdh\\cate_glove_casual.tga",
											  "gdh\\cate_glove_scuba.tga", "gdh\\cate_glove_undercover2.tga", "gdh\\cate_glove_winter.tga" };
		static int s_nChecked = -1;
		static bool s_bHave = false;
		int n = (int)(g_vtOutfit.GetFloat() + 0.5f);
		// 6, THE DEFAULT: WHATEVER SHE IS WEARING. The player's own character
		// names its outfit (the model style: Action, Casual, Scuba, Undercover2,
		// Winter), so the gloves match it level by level. A fixed outfit drew
		// black Action gloves in a level where she wears purple ones.
		if (n == 6)
		{
			n = 1;
			CCharacterFX* pChar = (g_pGameClientShell && g_pGameClientShell->GetMoveMgr())
				? g_pGameClientShell->GetMoveMgr()->GetCharacterFX() : LTNULL;
			const char* pszStyle = (pChar && g_pModelButeMgr && pChar->GetModelStyle() != eModelStyleInvalid
									&& (int)pChar->GetModelStyle() < g_pModelButeMgr->GetNumStyles())
				? g_pModelButeMgr->GetStyleName(pChar->GetModelStyle()) : LTNULL;
			static const char* const kStyle[6] = { "", "Action", "Casual", "Scuba", "Undercover2", "Winter" };
			if (pszStyle)
				for (int s = 1; s < 6; ++s)
					if (_stricmp(pszStyle, kStyle[s]) == 0) { n = s; break; }
			static int s_nSaidStyle = -2;
			if (n != s_nSaidStyle)
			{
				s_nSaidStyle = n;
				VRLog::Msg("VRHands: her outfit is %s - its gloves", pszStyle ? pszStyle : "(not known yet)");
			}
		}
		if (n < 0 || n > 5) n = 0;
		if (n != s_nChecked)
		{
			s_nChecked = n;
			FILE* f = fopen(kFile[n], "rb");
			s_bHave = (f != LTNULL);
			if (f) fclose(f);
			VRLog::Msg("VRHands: glove %s %s", kFile[n], s_bHave ? "found" : "not made yet - the painted glove instead");
		}
		return s_bHave ? kFile[n] : kFile[0];
	}

	VRHandsPublishFn Entry()
	{
		static VRHandsPublishFn s_pfn = LTNULL;
		static HMODULE s_hSeen = (HMODULE)(uintptr_t)1;
		HMODULE h = GetModuleHandleA("d3dstub.ren");
		if (h != s_hSeen)
		{
			s_hSeen = h;
			s_pfn = h ? (VRHandsPublishFn)GetProcAddress(h, "R3D_PublishHands") : LTNULL;
			VRLog::Msg("VRHands: publish entry %s", s_pfn ? "resolved" : "missing");
		}
		return s_pfn;
	}
}

bool VRHands_On()
{
	InitVars();
	return g_bVars && g_vtOn.GetFloat() > 0.0f && g_bLoaded;
}

void VRHands_Publish(const VRModelFrame& f, int nViewInst, HLOCALOBJ hViewWeapon,
					 const LTVector& vEye, const LTVector& vCamR, const LTVector& vCamU,
					 const LTVector& vCamF, float fGunUnits, bool bShow)
{
	InitVars();
	if (!g_bVars) return;
	static VRHandsFrame s_out;
	static uint32 s_nFrame = 0;
	s_out.nMagic = VRHANDS_MAGIC; s_out.nVersion = VRHANDS_VERSION;
	s_out.nFrame = ++s_nFrame; s_out.nFlags = 0; s_out.nRuns = 0; s_out.nVerts = 0;
	VRHandsPublishFn pfn = Entry();

	const bool bWant = g_vtOn.GetFloat() > 0.0f;
	if (bWant && !g_bTried) { g_bTried = true; g_bLoaded = Load(); }
	if (!bWant || !g_bLoaded || !bShow || !VRShared::IsLive())
	{
		g_Req[0].h = g_Req[1].h = LTNULL;	// no hands, no cuffs to show anything on
		if (bShow) VRPhysical::AddRigToHands(s_out);	// the shoulder rig is worn with or without our hands
		if (pfn) pfn(&s_out);			// an empty frame: nothing stale is drawn
		return;
	}

	const double now = g_pLTClient->GetTime();
	float dt = (g_fLastTime < 0.0) ? 0.0f : (float)(now - g_fLastTime);
	if (dt < 0.0f || dt > 0.25f) dt = 0.25f;
	g_fLastTime = now;

	const bool bSwap = VRShared::SwapHands();
	// THE GUN HAND FIRST: an off hand on a long gun's front is put on that gun, as
	// placed this frame.
	g_Aim[0].ok = g_Aim[1].ok = false;
	for (int k = 0; k < 2; ++k)			// 0 the off hand, 1 the gun hand, as the snapshot has them
	{
		const int h = 1 - k;
		const int side = bSwap ? 1 - h : h;	// the physical hand, which model to draw
		Place p{};
		// the fingers first (the fit reads the posed palm), then where the hand goes
		// The gun hand closes round the gun whenever one is out: the gun is placed at the
		// controller by the per-weapon grip offsets tuned in the headset, so its handle is where
		// the real hand is, and so is ours, at the controller's palm.
		const bool bGunOut = (h == 1) && nViewInst >= 0;
		if (h == 1)
		{
			const float fStep = (dt > 0.0f) ? dt / 0.15f : 1.0f;
			g_fGunHold += bGunOut ? fStep : -fStep;
			if (g_fGunHold < 0.0f) g_fGunHold = 0.0f;
			if (g_fGunHold > 1.0f) g_fGunHold = 1.0f;
		}
		else
		{
			const float fStep = (dt > 0.0f) ? dt / 0.15f : 1.0f;
			g_fTorchHold += VRTorchHeld() ? fStep : -fStep;
			if (g_fTorchHold < 0.0f) g_fTorchHold = 0.0f;
			if (g_fTorchHold > 1.0f) g_fTorchHold = 1.0f;
		}
		const Grip* pHold = HoldNow(h, bGunOut);
		// two hands on a long gun: the off hand takes the editor's hold on that gun's front
		const Grip* pSup = (h == 0 && g_Aim[1].ok) ? SupportNow() : LTNULL;
		if (pSup) pHold = pSup;
		{
			static const Grip* s_pSaid[2] = { LTNULL, LTNULL };
			if (pHold != s_pSaid[h])
			{
				s_pSaid[h] = pHold;
				VRLog::Msg("VRHands: %s hand %s%s", h ? "gun" : "off", pHold ? pHold->slug : "at the palm (no hold)",
						   pSup ? " (on its front, the Hold Editor's off hand)" : "");
			}
		}
		Fingers(h, side, dt, bGunOut, pHold);
		const float fSize = (g_vtSize.GetFloat() > 0.2f && g_vtSize.GetFloat() < 5.0f) ? g_vtSize.GetFloat() : 1.0f;
		// VRHandsOnGun 1 (off by default): fit ours to the view weapon's own hand joints instead.
		// Desk-measured, NOLF's gun hand is shaped too differently from ours (short, very wide at
		// the knuckles) and posed for the flat screen, so this is kept for comparison only.
		bool bOnGun = bGunOut && g_vtOnGun.GetFloat() > 0.0f
			&& PlaceOnGun(f, nViewInst, hViewWeapon, side, (double)fGunUnits * fSize, p);
		if (!bOnGun && !PlaceAtController(h, side, vEye, vCamR, vCamU, vCamF, fGunUnits, p, pSup ? LTNULL : pHold)) continue;
		if (pSup && !bOnGun && PlaceOnGunFront(side, *pSup, p))
			bOnGun = true;		// placed; the snap below is for a gun with no editor hold
		// THE OFF HAND ON THE GUN'S FRONT. Two hands on a long gun aim it from the gun hand
		// toward the off hand, but the off hand was still drawn at its own controller, and
		// the gun is drawn from the gun hand's palm: the two lines were the palm offset apart,
		// and the hand hung off to the side of the gun. Its palm now goes onto the gun's line
		// (through the gun hand's palm, along the aim), as far along it as the player holds
		// it, VRTwoHandUp cm above the pistol grip's palm. Its own turn is kept.
		if (h == 0 && !bOnGun && VRPhysical::TwoHanded() && g_Aim[0].ok && g_Aim[1].ok
			&& GetConsoleFloat((char*)"VRTwoHandOnGun", 1.0f) > 0.0f)
		{
			const AimNow& g = g_Aim[1];
			const AimNow& o = g_Aim[0];
			const LTVector gp = g.P + (g.vR * g.palm[0] + g.vU * g.palm[1] - g.vF * g.palm[2]) * g.fUnits;
			const LTVector op = o.P + (o.vR * o.palm[0] + o.vU * o.palm[1] - o.vF * o.palm[2]) * o.fUnits;
			LTVector ax = g.vF;
			if (ax.Mag() > 1.0e-4f)
			{
				ax.Norm();
				const float fAlong = (op - gp).Dot(ax);
				const LTVector tgt = gp + ax * fAlong + g.vU * (0.01f * GetConsoleFloat((char*)"VRTwoHandUp", 3.0f) * g.fUnits);
				const LTVector dv = tgt - op;
				const float fMoveM = g.fUnits > 0.0f ? dv.Mag() / g.fUnits : 0.0f;
				if (fAlong > 0.0f && fMoveM < 0.30f)
				{
					p.t[0] += dv.x; p.t[1] += dv.y; p.t[2] += dv.z;
					static int s_nSaidFront = 0;
					if ((s_nSaidFront++ % 600) == 0)
						VRLog::Msg("VRHands: the off hand is on the long gun's front, %.2f m along it, moved %.1f cm from its controller",
							fAlong / g.fUnits, fMoveM * 100.0f);
				}
			}
		}
		// THE CAPTURE, once the item has been in the hand a moment (the hand fully round it)
		if (g_nCapState == 1 && g_nCapRole == h && !bSwap)
		{
			int nInst = -1;
			HOBJECT hObj = LTNULL;
			if (h == 1 && g_fGunHold >= 1.0f && nViewInst >= 0) { nInst = nViewInst; hObj = hViewWeapon; }
			if (h == 0 && g_fTorchHold >= 1.0f && g_hVRTorchModel)
				for (uint32 k = 0; k < f.nCount; ++k)
					if (f.inst[k].nObject == (uint32_t)(uintptr_t)g_hVRTorchModel) { nInst = (int)k; hObj = g_hVRTorchModel; break; }
			if (nInst >= 0) g_nCapState = WriteCapture(f, nInst, hObj, h, side) ? 2 : -1;
		}
		VRHandRun& run = s_out.runs[s_out.nRuns];
		const uint32_t n = Emit(side, p, s_out.verts + s_out.nVerts, VRHANDS_MAX_VERTS - s_out.nVerts, run.fLightAt);
		if (!n)
		{
			static int s_nNoRoom = 0;
			if (s_nNoRoom++ < 4)
				VRLog::Msg("VRHands: %s hand NOT drawn - its %u vertices do not fit the %u left of VRHANDS_MAX_VERTS",
					h ? "gun" : "off", (unsigned)g_Hand[side].meshes[g_nMesh[side]].indices.size(), (unsigned)(VRHANDS_MAX_VERTS - s_out.nVerts));
			continue;
		}
		if (GetConsoleFloat((char*)"VRDebugTrace", 0.0f) > 0.0f)
			VRLog::Msg("VRTrace: cate %s hand %.2f %.2f %.2f view inst %d hold %.2f world %.3f %.3f %.3f",
					   h ? "gun" : "off", run.fLightAt[0] - vEye.x, run.fLightAt[1] - vEye.y, run.fLightAt[2] - vEye.z,
					   nViewInst, g_fGunHold, run.fLightAt[0], run.fLightAt[1], run.fLightAt[2]);
		static int s_nWhere = 0;
		if ((++s_nWhere % 600) == 1)
			VRLog::Msg("VRHands: %s hand centre (%.1f %.1f %.1f), eye (%.1f %.1f %.1f), %s",
					   h ? "gun" : "off", run.fLightAt[0], run.fLightAt[1], run.fLightAt[2], vEye.x, vEye.y, vEye.z,
					   bOnGun ? "on the gun" : "at the controller");
		strncpy(run.szTex, GloveTexture(), sizeof(run.szTex) - 1);
		run.szTex[sizeof(run.szTex) - 1] = 0;
		run.nStart = s_out.nVerts;
		run.nCount = n;
		s_out.nVerts += n;
		++s_out.nRuns;
		static int s_nSaid[2] = { 0, 0 };
		if (s_nSaid[h] < 2 || (s_nSaid[h] < 6 && bOnGun != (s_nSaid[h] & 1)))
		{
			++s_nSaid[h];
			VRLog::Msg("VRHands: %s hand (%s) %s, %u vertices, %.1f units/m, at (%.0f %.0f %.0f)",
					   h ? "gun" : "off", side ? "right" : "left", bOnGun ? "ON THE GUN" : "at the controller",
					   n, p.s, run.fLightAt[0], run.fLightAt[1], run.fLightAt[2]);
		}
	}
	s_out.nFlags = (g_vtHideGun.GetFloat() > 0.0f) ? VRHANDS_F_HIDEGUNHANDS : 0u;
	VRPhysical::AddRigToHands(s_out);	// the shoulder rig's leather, after the hands
	if (pfn) pfn(&s_out);

	// THE CUFFS' SCREENS, from the cuffs just placed. Upright to the eyes (world up laid
	// on the cuff's face), a little proud of the lip so the rim does not cut it, as big
	// as fits inside the rim, and fading in as the cuff turns to the eyes (Doom VR's).
	for (int h = 0; h < 2; ++h)
	{
		CuffReq& rq = g_Req[h];
		const Cuff& cf = g_Cuff[bSwap ? 1 - h : h];
		if (rq.h && cf.ok && rq.w > 0 && rq.ht > 0)
		{
			const float fUnitsM = fGunUnits > 0.0f ? fGunUnits : 58.75f;
			// 2 mm proud of the lip: the disc closes the cuff's end
			const LTVector c = cf.c + cf.n * (GetConsoleFloat((char*)"VRCuffOut", 0.002f) * fUnitsM);
			LTVector toEye = vEye - c;
			const float fD = toEye.Mag();
			const float fFace = fD > 0.001f ? (toEye.Dot(cf.n) / fD) : 0.0f;
			const float fFrom = GetConsoleFloat((char*)"VRCuffFrom", 0.30f), fFull = GetConsoleFloat((char*)"VRCuffFull", 0.60f);
			float fA = (fFull > fFrom + 0.01f) ? (fFace - fFrom) / (fFull - fFrom) : 1.0f;
			if (fA > 1.0f) fA = 1.0f;
			LTVector up = LTVector(0.0f, 1.0f, 0.0f) - cf.n * cf.n.y;
			if (up.Mag() < 0.2f) up = vCamU - cf.n * cf.n.Dot(vCamU);	// the cuff facing straight up or down
			if (fA > 0.0f && up.Mag() > 1.0e-3f)
			{
				up.Norm();
				// the viewer's right, looking along -n with this up (n x up read mirrored at the desk)
				LTVector rt = up.Cross(cf.n);
				if (GetConsoleFloat((char*)"VRCuffFlip", 0.0f) > 0.0f) rt = -rt;
				// THE HOUSE WRIST HUD (Doom VR's look): a full round disc over the WHOLE end of the
				// cuff (out to its rim, not its average radius: an oval end read 3.5 cm across on a
				// 4.4 cm cuff), a ring round its edge as the bar, and the face with the numbers as
				// large as fits inside the ring, its black or red edges vanishing into the disc.
				// THE CUFF'S OWN SHAPE (VRCuffShaped 1): the disc and the ring follow the outline
				// of the glove's end, as the wrist is, not a circle. A circle of the rim's
				// radius when the outline cannot be read.
				static float s_fShape[VRPRIM_SHAPE_N];
				const float fFill = GetConsoleFloat((char*)"VRCuffDisc", 1.0f);
				const bool bShaped = GetConsoleFloat((char*)"VRCuffShaped", 1.0f) > 0.0f && CuffShape(cf, c, rt, up, s_fShape);
				if (!bShaped) for (int i = 0; i < VRPRIM_SHAPE_N; ++i) s_fShape[i] = cf.rMax;
				for (int i = 0; i < VRPRIM_SHAPE_N; ++i) s_fShape[i] *= fFill;
				const float fRingOutK = 0.96f, fRingInK = GetConsoleFloat((char*)"VRCuffRingIn", 0.80f);
				VRPrims_SetShapedSector(c, rt, up, s_fShape, 0.0f, 1.0f, 0.0f, 360.0f, rq.rgb, fA);
				if (rq.bar >= 0)
				{
					// from the top, clockwise as the player reads it; the rest of the ring dim
					const LTVector c3 = c + cf.n * (0.0015f * fUnitsM);
					const float fShare = (rq.bar > 1000 ? 1000 : rq.bar) / 1000.0f;
					if (fShare > 0.0f) VRPrims_SetShapedSector(c3, rt, up, s_fShape, fRingInK, fRingOutK, 90.0f, -360.0f * fShare, rq.ring, fA);
					if (fShare < 1.0f) VRPrims_SetShapedSector(c3, rt, up, s_fShape, fRingInK, fRingOutK, 90.0f - 360.0f * fShare, -360.0f * (1.0f - fShare), rq.dim, fA);
				}
				// THE FACE, as large as fits: its corners reach the ring (which sits in front and
				// hides them), measured on the outline along each corner's own direction; with no
				// ring they stay inside the disc. On a wide, low wrist it is wide and low too.
				const float a = (float)rq.ht / (float)rq.w;
				const float fEdgeK = (rq.bar >= 0) ? fRingOutK : 0.96f;
				const float fCornerDeg = (float)atan2((double)a, 1.0) * 57.29578f;		// a corner of a 1 x a box
				const float fCornerLen = (float)sqrt(1.0f + a * a);
				float fHalfW = 1.0e9f;
				const float kCorners[4] = { fCornerDeg, 180.0f - fCornerDeg, 180.0f + fCornerDeg, 360.0f - fCornerDeg };
				for (int q = 0; q < 4; ++q)
				{
					const float fStep = 360.0f / (float)VRPRIM_SHAPE_N;
					const float x = kCorners[q] / fStep;
					const int i0 = ((int)x) % VRPRIM_SHAPE_N, i1 = (i0 + 1) % VRPRIM_SHAPE_N;
					const float t = x - floorf(x);
					const float r = (s_fShape[i0] * (1.0f - t) + s_fShape[i1] * t) * fEdgeK;
					if (r / fCornerLen < fHalfW) fHalfW = r / fCornerLen;
				}
				const float fW = 2.0f * fHalfW * GetConsoleFloat((char*)"VRCuffScreenSize", 1.0f);
				const float fH = fW * a;
				const LTVector c2 = c + cf.n * (0.001f * fUnitsM);
				const float sx[4] = { -0.5f, 0.5f, 0.5f, -0.5f }, sy[4] = { 0.5f, 0.5f, -0.5f, -0.5f };
				LTVector vW[4];
				for (int k = 0; k < 4; ++k) vW[k] = c2 + rt * (sx[k] * fW) + up * (sy[k] * fH);
				VRPrims_SetSurfaceQuad(rq.h, vW, fA);
			}
			static int s_nSaidCuff[2] = { 0, 0 };
			if (s_nSaidCuff[h] < 3)
			{
				++s_nSaidCuff[h];
				VRLog::Msg("VRHands: %s cuff screen - %.1f cm across the cuff's rim (%.1f on average), ring %d/1000, faces the eyes by %.2f (alpha %.2f), %.2f m from them",
						   h ? "gun hand's" : "off hand's", 2.0f * cf.rMax / fUnitsM * 100.0f, 2.0f * cf.r / fUnitsM * 100.0f,
						   rq.bar, fFace, fA > 0.0f ? fA : 0.0f, fD / fUnitsM);
			}
		}
		rq.h = LTNULL;
	}
}

bool VRHands_CuffReady()
{
	return g_bLoaded && g_bCuffsFound && g_vtOn.GetFloat() > 0.0f
		&& GetConsoleFloat((char*)"VRCuffScreens", 1.0f) > 0.0f;
}

void VRHands_CuffScreen(int nHand, HSURFACE hSurf, int nW, int nH, const float* pDiscRGB, int nBar, const float* pRingRGB, const float* pDimRGB)
{
	if (nHand < 0 || nHand > 1) return;
	g_Req[nHand].h = hSurf; g_Req[nHand].w = nW; g_Req[nHand].ht = nH;
	g_Req[nHand].bar = pRingRGB ? nBar : -1;
	for (int a = 0; a < 3; ++a)
	{
		g_Req[nHand].rgb[a] = pDiscRGB ? pDiscRGB[a] : 0.0f;
		g_Req[nHand].ring[a] = pRingRGB ? pRingRGB[a] : 0.0f;
		static const float kGrey[3] = { 0.16f, 0.16f, 0.18f };
		g_Req[nHand].dim[a] = pDimRGB ? pDimRGB[a] : kGrey[a];
	}
}

void VRHands_RequestCapture(const char* pszSlug, int nRole, const char* pszModel, const char* pszSkin)
{
	strncpy(g_szCapSlug, pszSlug ? pszSlug : "item", sizeof(g_szCapSlug) - 1);
	strncpy(g_szCapModel, pszModel ? pszModel : "", sizeof(g_szCapModel) - 1);
	strncpy(g_szCapSkin, pszSkin ? pszSkin : "", sizeof(g_szCapSkin) - 1);
	g_nCapRole = nRole;
	g_nCapState = 1;
}

int VRHands_CaptureState()
{
	return g_nCapState;
}
