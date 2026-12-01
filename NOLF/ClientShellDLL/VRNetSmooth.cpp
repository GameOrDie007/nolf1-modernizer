// VRNetSmooth.cpp: see VRNetSmooth.h.

#include "stdafx.h"
#include "VRNetSmooth.h"
#include "VRLog.h"
#include "CommonUtilities.h"
#include "ClientUtilities.h"

#include <map>
#include <math.h>

namespace VRNetSmooth
{
namespace
{
	const int   kHist = 4;
	const float kSnap = 3.0f * 58.75f;		// a jump this far is a respawn or a teleport

	struct Sample { LTVector p; float q[4]; double t; };
	struct Track
	{
		Sample	s[kHist];		// oldest first
		int		n;
		float	fInt;			// the time between updates, smoothed
		long	nSeen;
	};
	struct Xf { LTVector vRaw, vDraw; LTMatrix mD; };

	std::map<HOBJECT, Track> s_tracks;
	std::map<HOBJECT, Xf>    s_frame;
	long   s_nFrame = 0;
	bool   s_bOn = false;
	double s_tNow = 0.0;
	long   s_nSmoothed = 0, s_nSnaps = 0, s_nSamples = 0;

	double Now()
	{
		static LARGE_INTEGER f = { 0 };
		if (!f.QuadPart) QueryPerformanceFrequency(&f);
		LARGE_INTEGER q; QueryPerformanceCounter(&q);
		return (double)q.QuadPart / (double)f.QuadPart;
	}

	// LTRotation's m_Quat is x y z w.
	void QSlerp(const float* a, const float* b0, float t, float* o)
	{
		float b[4] = { b0[0], b0[1], b0[2], b0[3] };
		float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
		if (d < 0.0f) { d = -d; for (int k = 0; k < 4; ++k) b[k] = -b[k]; }
		float wa = 1.0f - t, wb = t;
		if (d < 0.9995f)
		{
			const float th = (float)acos(d), sn = (float)sin(th);
			wa = (float)sin((1.0f - t) * th) / sn;
			wb = (float)sin(t * th) / sn;
		}
		float len = 0.0f;
		for (int k = 0; k < 4; ++k) { o[k] = a[k] * wa + b[k] * wb; len += o[k] * o[k]; }
		len = (float)sqrt(len);
		if (len > 0.0f) for (int k = 0; k < 4; ++k) o[k] /= len;
	}
	// The engine's own matrix for a rotation, so D is composed the engine's way.
	void QMatrix(const float* q, LTMatrix& m)
	{
		LTRotation r;
		r.m_Quat[QX] = q[0]; r.m_Quat[QY] = q[1]; r.m_Quat[QZ] = q[2]; r.m_Quat[QW] = q[3];
		if (g_pMathLT) g_pMathLT->SetupRotationMatrix(m, r); else m.Identity();
	}
}

void BeginFrame(bool bOnline)
{
	++s_nFrame;
	s_frame.clear();
	s_bOn = bOnline && GetConsoleFloat("VRNetSmooth", 1.0f) > 0.0f;
	s_tNow = Now();
	if (!s_bOn) { if (!s_tracks.empty()) s_tracks.clear(); return; }
	if ((s_nFrame % 600) == 0)
	{
		for (std::map<HOBJECT, Track>::iterator it = s_tracks.begin(); it != s_tracks.end();)
			if (s_nFrame - it->second.nSeen > 300) it = s_tracks.erase(it); else ++it;
		if (s_nSmoothed)
			VRLog::Msg("VRNetSmooth: %ld characters drawn smoothly over 600 frames, %ld updates seen, %ld jumps not"
					   " smoothed", s_nSmoothed, s_nSamples, s_nSnaps);
		s_nSmoothed = s_nSnaps = s_nSamples = 0;
	}
}

void Note(HOBJECT h)
{
	if (!s_bOn || !h) return;
	LTVector p; g_pLTClient->GetObjectPos(h, &p);
	LTRotation r; g_pLTClient->GetObjectRotation(h, &r);
	const float q[4] = { r.m_Quat[QX], r.m_Quat[QY], r.m_Quat[QZ], r.m_Quat[QW] };

	Track& t = s_tracks[h];
	if (t.n == 0) t.fInt = 1.0f / 30.0f;
	t.nSeen = s_nFrame;
	// A NEW UPDATE: the engine's place or facing changed.
	bool bNew = (t.n == 0);
	if (!bNew)
	{
		const Sample& z = t.s[t.n - 1];
		const float dq = fabsf(z.q[0] * q[0] + z.q[1] * q[1] + z.q[2] * q[2] + z.q[3] * q[3]);
		bNew = (p - z.p).MagSqr() > 0.0001f || dq < 0.999999f;
		if (bNew && (p - z.p).Mag() > kSnap) { t.n = 0; ++s_nSnaps; }
	}
	if (bNew)
	{
		if (t.n > 0)
		{
			const double dt = s_tNow - t.s[t.n - 1].t;
			if (dt > 0.004 && dt < 0.15) t.fInt = t.fInt * 0.85f + (float)dt * 0.15f;
		}
		if (t.n == kHist) { for (int k = 1; k < kHist; ++k) t.s[k - 1] = t.s[k]; --t.n; }
		Sample& s = t.s[t.n++];
		s.p = p; s.q[0] = q[0]; s.q[1] = q[1]; s.q[2] = q[2]; s.q[3] = q[3]; s.t = s_tNow;
		++s_nSamples;
	}
	if (t.n < 2) return;

	// ONE UPDATE BEHIND THE NEWEST, between the two either side of then.
	float fInt = t.fInt;
	if (fInt < 1.0f / 120.0f) fInt = 1.0f / 120.0f;
	if (fInt > 0.1f) fInt = 0.1f;
	const double tr = s_tNow - fInt;
	LTVector vDraw = t.s[t.n - 1].p;
	float qDraw[4] = { t.s[t.n - 1].q[0], t.s[t.n - 1].q[1], t.s[t.n - 1].q[2], t.s[t.n - 1].q[3] };
	for (int k = t.n - 2; k >= 0; --k)
	{
		const Sample& a = t.s[k];
		const Sample& b = t.s[k + 1];
		if (tr >= b.t) break;			// newer than the newest pair: the newest
		if (tr < a.t && k > 0) continue;
		// After standing still the older update can be long ago: move from it
		// over one interval, not over the whole wait.
		double t0 = a.t;
		if (b.t - t0 > 2.0 * fInt) t0 = b.t - fInt;
		double f = (tr - t0) / (b.t - t0 > 0.0001 ? b.t - t0 : 0.0001);
		if (f < 0.0) f = 0.0;
		if (f > 1.0) f = 1.0;
		vDraw = a.p + (b.p - a.p) * (float)f;
		QSlerp(a.q, b.q, (float)f, qDraw);
		break;
	}

	// D = drawn * raw^-1, as matrices (a rotation's inverse is its transpose)
	Xf x;
	x.vRaw = p;
	x.vDraw = vDraw;
	LTMatrix mDraw, mRaw;
	QMatrix(qDraw, mDraw);
	QMatrix(q, mRaw);
	x.mD.Identity();
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			x.mD.m[i][j] = mDraw.m[i][0] * mRaw.m[j][0] + mDraw.m[i][1] * mRaw.m[j][1] + mDraw.m[i][2] * mRaw.m[j][2];
	s_frame[h] = x;
	++s_nSmoothed;

	// WHAT HANGS ON IT moves with it (CCharacterFX has already put it there).
	ILTCommon* pCommon = g_pLTClient->Common();
	HLOCALOBJ kids[8];
	uint32 nKids = 0, nTotal = 0;
	if (pCommon && pCommon->GetAttachments(h, kids, 8, nKids, nTotal) == LT_OK)
	{
		if (nKids > 8) nKids = 8;
		for (uint32 k = 0; k < nKids; ++k)
			if (kids[k]) s_frame[kids[k]] = x;
	}
}

bool Get(HOBJECT h, LTVector& vRaw, LTVector& vDraw, LTMatrix& mD)
{
	if (!s_bOn || s_frame.empty()) return false;
	std::map<HOBJECT, Xf>::const_iterator it = s_frame.find(h);
	if (it == s_frame.end()) return false;
	vRaw = it->second.vRaw;
	vDraw = it->second.vDraw;
	mD = it->second.mD;
	return true;
}

}	// namespace VRNetSmooth
