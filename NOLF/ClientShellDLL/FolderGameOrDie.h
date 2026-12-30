// FolderGameOrDie.h: the Game Or Die Options page of the game's menus.
//
// A page of the main menu (and so of the pause menu, which is the same page),
// like every other, so the game's Back, its folder history, the headset's menu
// screen and the hand pointer all work on it as they do everywhere. What it
// shows is the house menu's own picture (GameOrDieOptions.cpp), drawn where the
// other pages lay out their 640 x 480 page; its keys and pointer go to the
// house menu instead of to the game's controls.
//
// The picture needs our renderer (d3dstub.ren hands over a surface's pixels).
// Without it, Available() is false and the main menu's row opens VR
// Fine-Tuning instead, so the settings are never out of reach.

#ifndef _FOLDERGAMEORDIE_H_
#define _FOLDERGAMEORDIE_H_

#include "BaseFolder.h"

class CFolderGameOrDie : public CBaseFolder
{
public:
	CFolderGameOrDie();
	virtual ~CFolderGameOrDie();

	static bool		Available();

	LTBOOL	Build();
	void	Term();
	void	OnFocus(LTBOOL bFocus);
	LTBOOL	Render(HSURFACE hDestSurf);
	void	Escape();

	LTBOOL	HandleKeyDown(int key, int rep);
	LTBOOL	OnLButtonDown(int x, int y);
	LTBOOL	OnLButtonUp(int x, int y);
	LTBOOL	OnLButtonDblClick(int x, int y) { return OnLButtonDown(x, y); }
	LTBOOL	OnRButtonDown(int x, int y);
	LTBOOL	OnRButtonUp(int x, int y);
	LTBOOL	OnMouseMove(int x, int y);

	// The next time it opens, on this page (Back from Buttons comes back to
	// Controls).
	void	ReturnTo(const char* pPage);

	// THE DESK: the picture as it is now, to a 32-bit TGA file.
	static bool	SavePicture(const char* pPath);

protected:
	void	After(int nWhat);
	void	Leave();
	bool	ToPicture(int x, int y, int* pX, int* pY) const;
	void	FreePicture();

	HSURFACE	m_hPicture;
	uint32*		m_pBits;
	int			m_nPitch;		// in pixels
	int			m_nPicW, m_nPicH;
	int			m_nAreaX, m_nAreaY, m_nAreaW, m_nAreaH;	// where it goes on the screen
	unsigned	m_nHeld;		// the pointer's buttons
	char		m_szReturn[64];
	bool		m_bOpen;
};

#endif
