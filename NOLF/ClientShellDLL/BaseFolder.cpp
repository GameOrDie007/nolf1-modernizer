// BaseFolder.cpp: implementation of the CBaseFolder class.
//
//////////////////////////////////////////////////////////////////////
#include "stdafx.h"

extern VarTrack g_vtVRMenuHDFont;
extern VarTrack g_vtVRMenuBigSubs;
#include "VRLog.h"
#include "VRShared.h"
#include "InterfaceResMgr.h"
static int m_bVRSaidPage = 0;

// HOW MUCH OF THE PAGE ONE ITEM COSTS.
//
// Measured, not guessed: the placement loops advance a LAYOUT-space
// accumulator by the control's SCREEN-pixel height. At 640x480 those are the
// same number and nobody ever had to care; at 1384 tall the layout is stretched
// by 2.883 and the glyphs are not, so the step is whatever the font sheet
// happens to be. The log below printed y=148,200,...,408 with size.y=52 and
// spacing=0 against a page ending at 385 - which is why the HD font dropped
// "Quit" off the pause menu and "Intelligence gallery" off Single Player.
//
// So charge the page what the ORIGINAL font would have charged. The glyph still
// draws at 52; only the paging arithmetic is put back, which keeps every
// folder's page breaks exactly where they were before the HD font.
static int VRPageStep(int nHeight)
{
	// ONLY THE FONT THAT ACTUALLY GREW MAY BE DISCOUNTED.
	//
	// The first version of this divided EVERY control height by 52/28, which is
	// wrong: most Options sub-folders set FontSize 0 or 1 in LayoutNew.txt and
	// draw with the small or medium font, and those have no HD art and did not
	// change size. Discounting them let more items onto a page than before,
	// which is a paging change nobody asked for and that no screenshot would
	// have shown. Only the HD large sheet is 52 tall; the original large is 28
	// and small and medium are smaller still.
	// THE SCALED SHEETS FIRST. With a 2x/3x/4x sheet in use (InitFonts,
	// VRMenuFontScale) every glyph is N times its authored height, so the
	// layout-space charge is the pixel height over N - the height the
	// original sheet would have cost. Charging the raw pixels made every
	// folder paginate at 4x: the briefing card drew 3 of its 4 items and the
	// paragraph was the one dropped (the mission
	// briefing was broken; the log said "drew 3 of 4 <- DROPPED" on
	// 54 folders in one run). The HD-large rule below is for the sheet the
	// scaled sheets replaced, and must not stack on top of this.
	if (g_pInterfaceResMgr && g_pInterfaceResMgr->ScaledFontsActive())
	{
		const int nScale = g_pInterfaceResMgr->GetFontScale();
		if (nScale > 1) return (nHeight + nScale / 2) / nScale;
	}
	if (g_vtVRMenuHDFont.GetFloat(1.0f) > 0.0f && nHeight >= 40)
		return (nHeight * 28) / 52;
	return nHeight;
}

// Did this folder manage to draw everything it has? Reported once per folder
// per (first,last,total), so walking the tree in one run produces one line per
// screen and a DROPPED marker on any that paginates.
static void VRFolderVerdict(int nFolder, int nFirst, int nLast, int nTotal,
							int nTop, int nBottom, int nSpacing)
{
	struct Seen { int nFolder, nFirst, nLast, nTotal; };
	static Seen s_seen[96];
	static int  s_nSeen = 0;
	for (int i = 0; i < s_nSeen; ++i)
		if (s_seen[i].nFolder == nFolder && s_seen[i].nFirst == nFirst
			&& s_seen[i].nLast == nLast && s_seen[i].nTotal == nTotal) return;
	if (s_nSeen >= 96) return;
	Seen& e = s_seen[s_nSeen++];
	e.nFolder = nFolder; e.nFirst = nFirst; e.nLast = nLast; e.nTotal = nTotal;
	const int nDrawn = (nLast >= nFirst) ? (nLast - nFirst + 1) : 0;
	VRLog::Msg("MENU FOLDER %d: drew %d of %d (items %d..%d), page %d..%d,"
			   " spacing %d%s", nFolder, nDrawn, nTotal, nFirst, nLast,
			   nTop, nBottom, nSpacing,
			   (nDrawn < nTotal) ? "   <- DROPPED" : "");
}
#include "BaseFolder.h"
#include "FolderMgr.h"
#include "FolderCommands.h"
#include "SoundMgr.h"
#include "InterfaceMgr.h"
#include "VKDefs.h"
#include "GameClientShell.h"
#include "ClientRes.h"
#include "SDL.h"

extern CGameClientShell* g_pGameClientShell;
extern VarTrack g_vtUseGOTYMenu;

LTBOOL      CBaseFolder::m_bReadLayout = LTFALSE;
LTRect      CBaseFolder::m_HelpRect;
LTIntPt     CBaseFolder::m_BackPos;
LTIntPt     CBaseFolder::m_ContinuePos;
LTIntPt     CBaseFolder::m_MainPos;
HLTCOLOR    CBaseFolder::m_hShadeColor;
HLTCOLOR    CBaseFolder::m_hBarColor;
int			CBaseFolder::m_nBarHt;
int			CBaseFolder::m_nTopShadeHt;
int			CBaseFolder::m_nBottomShadeHt;
char		CBaseFolder::m_sArrowBack[128];
char		CBaseFolder::m_sArrowNext[128];
LTIntPt		CBaseFolder::m_ArrowBackPos;
LTIntPt     CBaseFolder::m_ArrowNextPos;
HSURFACE	CBaseFolder::m_hHelpSurf = LTNULL;

namespace
{
	LTIntPt offscreen(-64,-64);
    LTVector g_vPos, g_vU, g_vR, g_vF;
    LTRotation g_rRot;

	HSTRING hDemoBuildVersion;
	LTIntPt DemoBuildPos;
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CBaseFolder::CBaseFolder()
{
    m_bInit = LTFALSE;
    m_bBuilt = LTFALSE;
	m_bHaveFocus = LTFALSE;

    m_pFolderMgr = LTNULL;

    m_hTitleString = LTNULL;

	m_hTransparentColor = SETRGB_T(255,0,255);
    m_hTitleColor = LTNULL;

	m_titlePos.x = 0;
	m_titlePos.y = 0;
	m_nTitleAlign = LTF_JUSTIFY_LEFT;

	m_nFolderID = FOLDER_ID_NONE;
	m_nContinueID = FOLDER_ID_NONE;

	m_dwCurrHelpID = 0;

	// Array of controls that this folder owns
	m_fixedControlArray.SetSize(0);
	m_skipControlArray.SetSize(0);
	m_controlArray.SetSize(0);

	m_nSelection = kNoSelection;
    m_pCaptureCtrl = LTNULL;
	m_nFirstDrawn = 0;
	m_nLastDrawn = -1;
	m_nRMouseDownItemSel =  kNoSelection;
	m_nRMouseDownItemSel =  kNoSelection;

	m_nItemSpacing = 0;
    m_bScrollWrap = LTTRUE;

    m_sBackground[0] = LTNULL;

	m_hSelectedColor		= kWhite;
	m_hNonSelectedColor		= kBlack;
	m_hDisabledColor		= kGray;
	m_nAlignment			= LTF_JUSTIFY_LEFT;

    m_pUpArrow = LTNULL;
    m_pDownArrow = LTNULL;
	m_pBackArrow = LTNULL;
	m_pContinueArrow = LTNULL;
    m_pBack = LTNULL;
    m_pContinue = LTNULL;
    m_pMain = LTNULL;

	m_nNumAttachments = 0;
}

CBaseFolder::~CBaseFolder()
{
	if ( m_bInit )
	{
		Term();
	}

}


// ----------------------------------------------------------------------- //
//
//	ROUTINE:	CBaseFolder::Init
//
//	PURPOSE:	initialize the folder
//
// ----------------------------------------------------------------------- //

LTBOOL CBaseFolder::Init(int nFolderID)
{
	if (!m_bReadLayout)
	{
        m_bReadLayout   = LTTRUE;
		m_HelpRect		= g_pLayoutMgr->GetHelpRect();
		m_BackPos		= g_pLayoutMgr->GetBackPos();
		m_ContinuePos	= g_pLayoutMgr->GetContinuePos();
		m_MainPos		= g_pLayoutMgr->GetMainPos();
		m_hShadeColor	= g_pLayoutMgr->GetShadeColor();
		m_hBarColor		= g_pLayoutMgr->GetBarColor();
		m_nBarHt		= g_pLayoutMgr->GetBarHeight();
		m_nTopShadeHt	= g_pLayoutMgr->GetTopShadeHeight();
		m_nBottomShadeHt= g_pLayoutMgr->GetBottomShadeHeight();
		g_pLayoutMgr->GetArrowBackBmp(m_sArrowBack,128);
		g_pLayoutMgr->GetArrowNextBmp(m_sArrowNext,128);
		m_ArrowBackPos	= g_pLayoutMgr->GetArrowBackPos();
		m_ArrowNextPos	= g_pLayoutMgr->GetArrowNextPos();

#ifdef _DEMO
	    hDemoBuildVersion = g_pLTClient->FormatString(IDS_DEMOVERSION);
		DemoBuildPos = g_pLayoutMgr->GetFolderCustomPoint(FOLDER_ID_MAIN,"VersionPos");
#endif

	}
	m_UpArrowPos	= offscreen;
	m_DownArrowPos	= offscreen;

	m_nFolderID=nFolderID;
	m_pFolderMgr = g_pInterfaceMgr->GetFolderMgr();

	SetTitleColor(kWhite);

	//set up layout variables
    LTIntPt tpos = g_pLayoutMgr->GetFolderTitlePos((eFolderID)nFolderID);
	SetTitlePos(tpos.x,tpos.y);

	SetTitleAlignment(g_pLayoutMgr->GetFolderTitleAlign((eFolderID)nFolderID));

	char back[128] = "";
	g_pLayoutMgr->GetFolderBackground((eFolderID)nFolderID,back,sizeof(back));
	SetBackground(back);

	m_PageRect  = g_pLayoutMgr->GetFolderPageRect((eFolderID)nFolderID);

	SetItemSpacing(g_pLayoutMgr->GetFolderItemSpacing((eFolderID)nFolderID));

	m_nAlignment = g_pLayoutMgr->GetFolderItemAlign((eFolderID)nFolderID);

	// THE HELP STRIP AND THE TITLE ARE THE TEXT THAT STAYED SMALL. The item
	// text took the HD large sheet under VRMenuBigSubs; the help line under
	// the panel and the page title did not, because the help surface is
	// created at its 640x480 layout size and drawn unscaled, and the title
	// font has no HD art. At 3840x2076 both were a few pixels tall - the
	// sub-menu font size, third headset test. Under VRMenuBigSubs the
	// help surface is made at the layout rect times the screen ratio, the
	// help text is drawn into it with the large HD font, and the title uses
	// the same font; see GetHelpFont, GetTitleFont and UpdateHelpText.
	const float fHS = HelpScale();
	int nWidth = (int)((m_HelpRect.right - m_HelpRect.left) * fHS);
	int nHeight = (int)((m_HelpRect.bottom - m_HelpRect.top) * fHS);
	if (!m_hHelpSurf)
		m_hHelpSurf = g_pLTClient->CreateSurface((uint32)nWidth,(uint32)nHeight);

	m_bInit=TRUE;
    return LTTRUE;
}



// ----------------------------------------------------------------------- //
//
//	ROUTINE:	CBaseFolder::Term
//
//	PURPOSE:	Terminate the folder
//
// ----------------------------------------------------------------------- //

void CBaseFolder::Term()
{
	RemoveAll();

	if (!m_bBuilt)
	{
		if (m_pUpArrow)
		{
			debug_delete(m_pUpArrow);
            m_pUpArrow = LTNULL;
		}
		if (m_pDownArrow)
		{
			debug_delete(m_pDownArrow);
            m_pDownArrow = LTNULL;
		}
		if (m_pBack)
		{
			debug_delete(m_pBack);
            m_pBack = LTNULL;
		}
		if (m_pBackArrow)
		{
			debug_delete(m_pBackArrow);
			m_pBackArrow = LTNULL;
		}
		if (m_pContinueArrow)
		{
			debug_delete(m_pContinueArrow);
			m_pContinueArrow = LTNULL;
		}
	}

	// Free the title string
	if (m_hTitleString)
	{
        g_pLTClient->FreeString(m_hTitleString);
        m_hTitleString=LTNULL;
	}

	if (m_hHelpSurf)
	{
        g_pLTClient->DeleteSurface (m_hHelpSurf);
        m_hHelpSurf = LTNULL;
	}

	m_bInit=FALSE;
}

// ----------------------------------------------------------------------- //
//
//	ROUTINE:	CBaseFolder::Escape
//
//	PURPOSE:	back out of the folder
//
// ----------------------------------------------------------------------- //

void CBaseFolder::Escape()
{
	if (!m_pFolderMgr->PreviousFolder())
	{
        HLOCALOBJ hPlayerObj = g_pLTClient->GetClientObject();
		if (g_pGameClientShell->IsInWorld() && hPlayerObj && 
			(!g_pGameClientShell->IsPlayerDead() || g_pGameClientShell->GetGameType() != SINGLE))
		{
			g_pInterfaceMgr->ChangeState(GS_PLAYING);
		}
	}
	else
	{
		g_pInterfaceMgr->RequestInterfaceSound(IS_PAGE);
	}
}

// ----------------------------------------------------------------------- //
//
//	ROUTINE:	CBaseFolder::Render
//
//	PURPOSE:	Renders the folder to a surface
//
// ----------------------------------------------------------------------- //

LTBOOL CBaseFolder::Render(HSURFACE hDestSurf)
{
	if (!hDestSurf)
	{
        return LTFALSE;
	}

	int xo = g_pInterfaceResMgr->GetXOffset();
	float yr = g_pInterfaceResMgr->GetYRatio();

	g_pInterfaceResMgr->DrawFolderBars();

	// Render the title
	CLTGUIFont *pTitleFont=GetTitleFont();

	if (pTitleFont && m_hTitleString)
	{
		int xPos= (m_titlePos.x * yr) + xo;
		int yPos= m_titlePos.y * yr;
		// Align the text as needed
		switch (m_nTitleAlign)
		{
		case LTF_JUSTIFY_CENTER:
			{
                LTIntPt size=pTitleFont->GetTextExtents(m_hTitleString);
				xPos-=size.x/2;
			} break;
		case LTF_JUSTIFY_RIGHT:
			{
                LTIntPt size=pTitleFont->GetTextExtents(m_hTitleString);
				xPos-=size.x;
			} break;
		}
		pTitleFont->Draw(m_hTitleString, hDestSurf, xPos+2, yPos+2, LTF_JUSTIFY_LEFT,kBlack);
		pTitleFont->Draw(m_hTitleString, hDestSurf, xPos, yPos, LTF_JUSTIFY_LEFT,kWhite);
	}


	//render list of ctrls
	unsigned int i;
	for ( i = 0; i < m_fixedControlArray.GetSize(); i++ )
	{
		// Some controls do not like to be repositioned!
		if (m_fixedControlArray[i]->GetParam2() != FC_DONT_REPOS) {
			// By the law that governs this bit of code, I demand that these be the same.
			LTIntPt pos = m_fixedControlPositions[i];

			pos.x = (int)((float)pos.x * g_pInterfaceResMgr->GetYRatio()) +g_pInterfaceResMgr->Get4x3Offset();
			pos.y = (int)((float)pos.y * g_pInterfaceResMgr->GetYRatio());
		
			m_fixedControlArray[i]->SetPos(pos);
		}

		m_fixedControlArray[i]->Render ( hDestSurf );
	}

	int x= GetPageLeft();
	int y= GetPageTop();
    LTIntPt  size;
	for ( i = m_nFirstDrawn; i < m_controlArray.GetSize(); i++ )
	{
		if (m_controlArray[i]->GetID() == FOLDER_CMD_BREAK)
		{
			i++;
			break;
		}
		size.x=m_controlArray[i]->GetWidth();
		size.y=m_controlArray[i]->GetHeight();

		// WHAT THE PAGE ARITHMETIC ACTUALLY IS. Derived from screenshots it
		// did not close - the rendered pitch and the accumulator disagreed by
		// a factor - so it is printed rather than inferred. Once per folder.
		const int nStep = VRPageStep(size.y);
		if ( y+nStep <= GetPageBottom() )
		{

			// Set the position for the control
			m_controlArray[i]->SetPos((x*yr) + xo, y * yr);
			m_controlArray[i]->Render ( hDestSurf );
			y+=nStep+m_nItemSpacing;
		}
		else
		{
			break;
		}
	}

	m_nLastDrawn = i-1;

	// ONE VERDICT PER FOLDER, so a single run can walk the whole menu tree and
	// the log says which screens lose an item. Said once per folder per item
	// count, not per frame.
	VRFolderVerdict(m_nFolderID, m_nFirstDrawn, m_nLastDrawn,
					m_controlArray.GetSize(), GetPageTop(), GetPageBottom(),
					m_nItemSpacing);

	// THE HIT RECT OF THE FIRST ITEM, once per folder. GetControlUnderPoint
	// tests GetPos() and GetWidth()/GetHeight(), and a text item's size comes
	// from its font's extents (CalculateSize) - so this is the number that
	// says whether a scaled font sheet also scaled the clickable area. A
	// screen-position click cannot test it here: the menu is always drawn as
	// a fitted stereo pair, so the drawn pixel is not the client-space point.
	{
		static int s_nRectSaid[96];
		static int s_nRectCount = 0;
		bool bSaid = false;
		for (int k = 0; k < s_nRectCount; ++k) if (s_nRectSaid[k] == m_nFolderID) bSaid = true;
		if (!bSaid && s_nRectCount < 96 && m_nLastDrawn >= m_nFirstDrawn
			&& m_nFirstDrawn >= 0 && m_nFirstDrawn < (int)m_controlArray.GetSize())
		{
			s_nRectSaid[s_nRectCount++] = m_nFolderID;
			CLTGUICtrl* pC = m_controlArray[m_nFirstDrawn];
			VRLog::Msg("MENU FOLDER %d: first item hit rect at %d,%d size %dx%d",
					   m_nFolderID, pC->GetPos().x, pC->GetPos().y,
					   pC->GetWidth(), pC->GetHeight());
		}
	}

	if (m_hHelpSurf && m_dwCurrHelpID)
	{
		g_pLTClient->SetOptimized2DBlend(LTSURFACEBLEND_MASK);
        g_pLTClient->DrawSurfaceToSurface(hDestSurf, m_hHelpSurf, LTNULL, (m_HelpRect.left*yr)+xo,(m_HelpRect.top*yr));
		g_pLTClient->SetOptimized2DBlend(LTSURFACEBLEND_ALPHA);
	}

#ifdef _DEMO
	if (hDemoBuildVersion)
	{
		CLTGUIFont* pFont = g_pInterfaceResMgr->GetHelpFont();
		pFont->Draw(hDemoBuildVersion, hDestSurf, DemoBuildPos.x+g_pInterfaceResMgr->GetXOffset(), 
			DemoBuildPos.y+g_pInterfaceResMgr->GetYOffset(), LTF_JUSTIFY_RIGHT, kBlack);
	}
#endif

    return LTTRUE;
}


// ----------------------------------------------------------------------- //
//
//	ROUTINE:	CBaseFolder::CreateTitle
//
//	PURPOSE:	Creates the string to display as the folders title
//
// ----------------------------------------------------------------------- //

LTBOOL CBaseFolder::CreateTitle(HSTRING hString)
{
	if (!hString)
        return LTFALSE;

	// Free the title string if there is one
	if (m_hTitleString)
	{
        g_pLTClient->FreeString(m_hTitleString);
        m_hTitleString=LTNULL;
	}


    m_hTitleString=g_pLTClient->CopyString(hString);


    return LTTRUE;
}

LTBOOL CBaseFolder::CreateTitle(char *lpszTitle)
{
    HSTRING hString=g_pLTClient->CreateString(lpszTitle);

    LTBOOL created = CreateTitle(hString);

    g_pLTClient->FreeString(hString);
	return created;
}

LTBOOL CBaseFolder::CreateTitle(int nStringID)
{
    HSTRING hString=g_pLTClient->FormatString(nStringID);

    LTBOOL created = CreateTitle(hString);

    g_pLTClient->FreeString(hString);
	return created;
}


// ----------------------------------------------------------------------- //
//
//	ROUTINE:	CBaseFolder::Build
//
//	PURPOSE:	Construct the basic folder elements
//
// ----------------------------------------------------------------------- //

LTBOOL CBaseFolder::Build()
{
	m_UpArrowPos		= g_pLayoutMgr->GetUpArrowPos((eFolderID)m_nFolderID);
	m_DownArrowPos		= g_pLayoutMgr->GetDownArrowPos((eFolderID)m_nFolderID);

    m_bBuilt=LTTRUE;

    UseArrows(LTTRUE);
    UseBack(LTTRUE);
    UseMain(LTFALSE);

	return TRUE;
}

// Handles a user entered character
LTBOOL CBaseFolder::HandleChar(char c)
{
    LTBOOL handled = LTFALSE;

	if (m_pCaptureCtrl)
	{
		if (m_pCaptureCtrl->HandleChar(c))
            handled = LTTRUE;
	}
	return handled;
}

// Handles a key press.  Returns FALSE if the key was not processed through this method.
// Left, Up, Down, Right, and Enter are automatically passed through OnUp(), OnDown(), etc.
LTBOOL CBaseFolder::HandleKeyDown(int key, int rep)
{
    LTBOOL handled = LTFALSE;

	if (m_pCaptureCtrl)
	{
		if (key == VK_RETURN)
			handled = m_pCaptureCtrl->OnEnter();
		else if (m_pCaptureCtrl->HandleKeyDown(key,rep))
            handled = LTTRUE;
		return handled;
	}


	switch (key)
	{
	case VK_LEFT:
		{
			handled = OnLeft();
			break;
		}
	case VK_RIGHT:
		{
			handled = OnRight();
			break;
		}
	case VK_UP:
		{
			handled = OnUp();
			break;
		}
	case VK_DOWN:
		{
			handled = OnDown();
			break;
		}
	case VK_RETURN:
		{
			handled = OnEnter();
			break;
		}
	case VK_PRIOR:
		{
			handled = OnPageUp();
			break;
		}
	case VK_NEXT:
		{
			handled = OnPageDown();
			break;
		}
	default:
		{
            handled = LTFALSE;
			break;
		}
	}

	// Handled the key
	return handled;
}

/******************************************************************/


/******************************************************************/

LTBOOL CBaseFolder::OnUp()
{
	CLTGUICtrl* pCtrl = GetSelectedControl();
	if (pCtrl && pCtrl->OnUp())
		return LTTRUE;

	int sel = m_nSelection;
	return (sel != PreviousSelection());
}

/******************************************************************/

LTBOOL CBaseFolder::OnDown()
{
	CLTGUICtrl* pCtrl = GetSelectedControl();
	if (pCtrl && pCtrl->OnDown())
		return LTTRUE;

	int sel = m_nSelection;
	return (sel != NextSelection());
}

/******************************************************************/

LTBOOL CBaseFolder::OnLeft()
{
    LTBOOL handled = LTFALSE;
	CLTGUICtrl* pCtrl = GetSelectedControl();
	if (pCtrl)
		handled = pCtrl->OnLeft();
	if (handled)
		g_pInterfaceMgr->RequestInterfaceSound(IS_SELECT);
	return handled;
}


/******************************************************************/

LTBOOL CBaseFolder::OnRight()
{
    LTBOOL handled = LTFALSE;
	CLTGUICtrl* pCtrl = GetSelectedControl();
	if (pCtrl)
		handled = pCtrl->OnRight();
	if (handled)
		g_pInterfaceMgr->RequestInterfaceSound(IS_SELECT);
	return handled;
}

/******************************************************************/

LTBOOL CBaseFolder::OnTab()
{
    return LTFALSE;
}
/******************************************************************/

LTBOOL CBaseFolder::OnPageUp()
{
	if (!IsFirstPage())
	{
		PreviousPage();
		if (m_nSelection >= 0)
			SetSelection(m_nFirstDrawn,LTTRUE);
        return LTTRUE;
	}
	else
        return LTFALSE;
}

/******************************************************************/

LTBOOL CBaseFolder::OnPageDown()
{
	if (!IsLastPage())
	{
		NextPage();
		if (m_nSelection >= 0)
			SetSelection(m_nFirstDrawn,LTTRUE);
        return LTTRUE;
	}
	else
        return LTFALSE;
}


/******************************************************************/

LTBOOL CBaseFolder::OnEnter()
{
    LTBOOL handled = LTFALSE;
	CLTGUICtrl* pCtrl = GetSelectedControl();
	if (pCtrl)
	{
		handled = pCtrl->OnEnter();
		if (handled)
		{
			if (pCtrl == m_pContinue || pCtrl == m_pBack || pCtrl == m_pMain)
				g_pInterfaceMgr->RequestInterfaceSound(IS_PAGE);
			else
				g_pInterfaceMgr->RequestInterfaceSound(IS_SELECT);
		}
	}
	return handled;
}


// VRMenuBigSubs swaps every menu font for the large HD sheet because, until
// 12 September, that was the only sheet with HD art. Once InterfaceResMgr has
// loaded real scaled sheets (tools/hdfont.py, 2x/3x/4x of every menu font)
// each font is the right size on its own and the swap would make sub-pages
// LARGER than the main menu. So the swap applies only while no scaled sheet
// is in use. The help-surface scale is a different mechanism and stays.
static bool BigSubsApply()
{
	return g_vtVRMenuBigSubs.GetFloat(0.0f) > 0.0f
		&& g_pInterfaceResMgr && !g_pInterfaceResMgr->ScaledFontsActive();
}

CLTGUIFont* CBaseFolder::GetTitleFont()
{
    if (!g_pInterfaceResMgr) return LTNULL;
	// The title font has no HD art; under VRMenuBigSubs the page title is
	// set in the large HD font like everything else on the page.
	if (BigSubsApply())
		return g_pInterfaceResMgr->GetLargeFont();
	return g_pInterfaceResMgr->GetTitleFont();
}

float CBaseFolder::HelpScale()
{
	if (!g_pInterfaceResMgr) return 1.0f;
	// The help surface is created at its 640x480 layout size and drawn
	// unscaled, so it has to be made at the screen ratio whenever the text
	// going into it is screen-sized - under BigSubs OR under scaled sheets.
	if (g_vtVRMenuBigSubs.GetFloat(0.0f) > 0.0f || g_pInterfaceResMgr->ScaledFontsActive())
		return g_pInterfaceResMgr->GetYRatio();
	return 1.0f;
}

CLTGUIFont* CBaseFolder::GetSmallFont()
{
    if (!g_pInterfaceResMgr) return LTNULL;
	// THE PAGES THAT ASK FOR THE SMALL SHEET BY NAME. GetDefaultFont already
	// keeps the large sheet under VRMenuBigSubs, but the Load and Save pages
	// (and twenty-six others) call GetSmallFont / GetMediumFont directly for
	// their lists - which is why the tiny font on the Load page survived
	// the page-default change. Fourth headset test.
	// Same answer: only the large sheet has HD art, so that is the one.
	if (BigSubsApply())
		return g_pInterfaceResMgr->GetLargeFont();
	return g_pInterfaceResMgr->GetSmallFont();
}

CLTGUIFont* CBaseFolder::GetMediumFont()
{
    if (!g_pInterfaceResMgr) return LTNULL;
	if (BigSubsApply())
		return g_pInterfaceResMgr->GetLargeFont();
	return g_pInterfaceResMgr->GetMediumFont();
}


CLTGUIFont* CBaseFolder::GetHelpFont()
{
    if (!g_pInterfaceResMgr) return LTNULL;
	// See HelpScale: the help surface is scaled up with the screen, so the
	// text drawn into it can be the large HD font.
	if (BigSubsApply())
		return g_pInterfaceResMgr->GetLargeFont();
	return g_pInterfaceResMgr->GetHelpFont();
}

CLTGUIFont* CBaseFolder::GetLargeFont()
{
    if (!g_pInterfaceResMgr) return LTNULL;
	return g_pInterfaceResMgr->GetLargeFont();
}

// THE VALUE COLUMN, MEASURED. Every options page places its values at a column
// the layout file authored for the 640x480 font (ColumnWidth, scaled by the
// screen ratio) or at a bare number. With the screen-ratio font sheets the
// labels are wider than that, so they ran into their values on the Display,
// Sound, Performance, Mouse and Interface pages.
// This returns the wider of the authored column and the widest label actually
// drawn plus a margin, so a page's values always clear its labels.
int CBaseFolder::LabelColumn(int nGap, const int* pStringIds, int nIds, CLTGUIFont* pFont)
{
	if (!pFont) pFont = GetDefaultFont();
	if (!pFont || !pStringIds) return nGap;
	int nWidest = 0;
	for (int i = 0; i < nIds; ++i)
	{
		HSTRING hStr = g_pLTClient->FormatString(pStringIds[i]);
		if (!hStr) continue;
		// The font library caches ONE result keyed by the HSTRING's address.
		// A freed string's address comes straight back for the next one, so a
		// bare measure returns the previous label's width. Measure a second
		// live string first: two live handles cannot share an address.
		HSTRING hPrime = g_pLTClient->CreateString((char*)"|");
		if (hPrime) pFont->GetTextExtents(hPrime);
		const LTIntPt sz = pFont->GetTextExtents(hStr);
		if (hPrime) g_pLTClient->FreeString(hPrime);
		g_pLTClient->FreeString(hStr);
		if (sz.x > nWidest) nWidest = sz.x;
	}
	const int nMargin = (int)(20.0f * g_pInterfaceResMgr->GetYRatio());
	const int nCol = (nWidest + nMargin > nGap) ? nWidest + nMargin : nGap;
	VRLog::Msg("LabelColumn: folder %d authored %d widest %d -> %d", (int)m_nFolderID, nGap, nWidest, nCol);
	return nCol;
}

int CBaseFolder::LabelColumnText(int nGap, const char* const* pLabels, int nLabels, CLTGUIFont* pFont)
{
	if (!pFont) pFont = GetDefaultFont();
	if (!pFont || !pLabels) return nGap;
	int nWidest = 0;
	for (int i = 0; i < nLabels; ++i)
	{
		HSTRING hStr = g_pLTClient->CreateString((char*)pLabels[i]);
		if (!hStr) continue;
		// See LabelColumn: a second live string, so the cache cannot hand
		// back the width of the label measured before this one.
		HSTRING hPrime = g_pLTClient->CreateString((char*)"|");
		if (hPrime) pFont->GetTextExtents(hPrime);
		const LTIntPt sz = pFont->GetTextExtents(hStr);
		if (hPrime) g_pLTClient->FreeString(hPrime);
		g_pLTClient->FreeString(hStr);
		if (sz.x > nWidest) nWidest = sz.x;
	}
	const int nMargin = (int)(20.0f * g_pInterfaceResMgr->GetYRatio());
	const int nCol = (nWidest + nMargin > nGap) ? nWidest + nMargin : nGap;
	VRLog::Msg("LabelColumn: folder %d authored %d widest %d -> %d", (int)m_nFolderID, nGap, nWidest, nCol);
	return nCol;
}

CLTGUIFont* CBaseFolder::GetDefaultFont()
{
	CLTGUIFont *pFont = GetLargeFont();

	// VR: IGNORE THE AUTHORED FONT SIZE AND KEEP THE LARGE SHEET.
	//
	// Sub-folders ask for the small or medium font, and only the large one has
	// HD art - so at 2560x1384 the main menu is comfortable and everything
	// under it is a third the size. That is exactly what headset testing reported.
	//
	// DEFAULT OFF, because this is a LAYOUT change and not a cosmetic one: the
	// large font is 52 tall against the small sheet's, so fewer items fit a
	// page and a folder can silently paginate. VRFolderVerdict below already
	// reports every folder's first/last/total with a DROPPED marker when it
	// does, so switching this on and walking the menu tree says immediately
	// whether anything fell off - which is the check to run before this
	// becomes the default.
	if (g_vtVRMenuBigSubs.GetFloat(0.0f) > 0.0f)
		return pFont;

	if (g_pLayoutMgr->HasCustomValue((eFolderID)m_nFolderID, "FontSize"))
	{
		if (g_pLayoutMgr->GetFolderCustomInt((eFolderID)m_nFolderID, "FontSize") == 0)
			pFont = GetSmallFont();
		else if (g_pLayoutMgr->GetFolderCustomInt((eFolderID)m_nFolderID, "FontSize") == 1)
			pFont = GetMediumFont();
	}

	return pFont;
}

int CBaseFolder::NextSelection()
{
	int select = m_nSelection;
	if (select == kNoSelection)
		select = 0;
	int oldSelect = select;
	LTBOOL bFixed = (m_nSelection < 0);
	
	CLTGUICtrl* pCtrl = LTNULL;	
	do
	{
		if (bFixed)
		{
			select--;
			int fixSel = FixedIndex(select);
			if (fixSel >= (int)m_fixedControlArray.GetSize())
			{
				if (m_controlArray.GetSize())
				{
					select = 0;
					bFixed = LTFALSE;
				}
				else
					select = -1;
			}
	
		}
		else
		{
			select++;
			if (select >= (int)m_controlArray.GetSize())
			{
				if (m_fixedControlArray.GetSize())
				{
					select = -1;
					bFixed = LTTRUE;
				}
				else
					select = 0;
			}
	
		}
		pCtrl = GetControl(select);	

	} while (select != oldSelect && pCtrl && (!pCtrl->IsEnabled() || SkipControl(pCtrl) ));


	if (!pCtrl || !pCtrl->IsEnabled() || SkipControl(pCtrl))
		select = m_nSelection;

	return SetSelection(select);

}

int CBaseFolder::PreviousSelection()
{
	int select = m_nSelection;
	if (select == kNoSelection)
		select = 0;
	int oldSelect = select;
	LTBOOL bFixed = (m_nSelection < 0);
	
	CLTGUICtrl* pCtrl = LTNULL;	
	do
	{
		if (bFixed)
		{
			select++;
			if (select == 0)
			{
				if (m_controlArray.GetSize())
				{
					select = (int)m_controlArray.GetSize()-1;
					bFixed = LTFALSE;
				}
				else
					select = -1 * (int)m_fixedControlArray.GetSize();
			}
	
		}
		else
		{
			select--;
			if (select < 0)
			{
				if (m_fixedControlArray.GetSize())
				{
					select = -1 * (int)m_fixedControlArray.GetSize();
					bFixed = LTTRUE;
				}
				else
					select = (int)m_controlArray.GetSize()-1;

			}
	
		}
		pCtrl = GetControl(select);	

	} while (select != oldSelect && pCtrl && (!pCtrl->IsEnabled() || SkipControl(pCtrl) ));


	if (!pCtrl || !pCtrl->IsEnabled() || SkipControl(pCtrl))
		select = m_nSelection;

	return SetSelection(select);

}

/******************************************************************/
LTBOOL CBaseFolder::OnLButtonDown(int x, int y)
{
	// Get the control that the click was on
	int nControlIndex=0;
	if (GetControlUnderPoint(x, y, &nControlIndex))
	{
		CLTGUICtrl* pCtrl = GetControl(nControlIndex);
		if (m_pCaptureCtrl && pCtrl != m_pCaptureCtrl)
            return LTFALSE;

		// Select the control
		SetSelection(nControlIndex);

		// Record this control as the one being selected from the mouse click.
		// If the mouse is still over it on the UP message, then the "enter" message will be sent.
		m_nLMouseDownItemSel=nControlIndex;
		return pCtrl->OnLButtonDown(x,y);

	}
	else
		m_nLMouseDownItemSel=kNoSelection;

    return LTFALSE;
}

/******************************************************************/
LTBOOL CBaseFolder::OnLButtonUp(int x, int y)
{
	// Get the control that the click was on
	int nControlIndex=0;
	if (GetControlUnderPoint(x, y, &nControlIndex))
	{
		CLTGUICtrl* pCtrl = GetControl(nControlIndex);
		if (m_pCaptureCtrl && pCtrl != m_pCaptureCtrl)
            return LTFALSE;
		// If the mouse is over the same control now as it was when the down message was called
		// then send the "enter" message to the control.
		if (nControlIndex == m_nLMouseDownItemSel)
		{
			if (pCtrl->IsEnabled() )
			{
				SetSelection(nControlIndex);
				LTBOOL bHandled = pCtrl->OnLButtonUp(x,y);
				if (bHandled)
				{
					if (pCtrl == m_pContinue || pCtrl == m_pBack || pCtrl == m_pMain)
						g_pInterfaceMgr->RequestInterfaceSound(IS_PAGE);
					else
						g_pInterfaceMgr->RequestInterfaceSound(IS_SELECT);
				}
				return bHandled;

			}
		}
	}
	else
	{
		m_nLMouseDownItemSel= kNoSelection;
	}
    return LTFALSE;
}

/******************************************************************/
LTBOOL CBaseFolder::OnRButtonDown(int x, int y)
{
	// Get the control that the click was on
	int nControlIndex=0;
	if (GetControlUnderPoint(x, y, &nControlIndex))
	{
		CLTGUICtrl* pCtrl = GetControl(nControlIndex);
		if (m_pCaptureCtrl && pCtrl != m_pCaptureCtrl)
            return LTFALSE;

		// Select the control
		SetSelection(nControlIndex);

		// Record this control as the one being selected from the mouse click.
		// If the mouse is still over it on the UP message, then the "enter" message will be sent.
		m_nRMouseDownItemSel=nControlIndex;

		return pCtrl->OnRButtonDown(x,y);
	}
	else
		m_nRMouseDownItemSel=kNoSelection;

    return LTFALSE;
}

/******************************************************************/
LTBOOL CBaseFolder::OnRButtonUp(int x, int y)
{
	// Get the control that the click was on
	int nControlIndex=0;
	if (GetControlUnderPoint(x, y, &nControlIndex))
	{
		CLTGUICtrl* pCtrl = GetControl(nControlIndex);
		if (m_pCaptureCtrl && pCtrl != m_pCaptureCtrl)
            return LTFALSE;

		// If the mouse is over the same control now as it was when the down message was called
		// then send the "left" message to the control.
		if (nControlIndex == m_nRMouseDownItemSel)
		{
			if (pCtrl->IsEnabled())
			{
				SetSelection(nControlIndex);
				LTBOOL bHandled = pCtrl->OnRButtonUp(x,y);
				if (pCtrl == m_pContinue || pCtrl == m_pBack || pCtrl == m_pMain)
					g_pInterfaceMgr->RequestInterfaceSound(IS_PAGE);
				else
					g_pInterfaceMgr->RequestInterfaceSound(IS_SELECT);
				return bHandled;
			}
		}
	}
	else
	{
		m_nRMouseDownItemSel= kNoSelection;
	}
    return LTFALSE;
}

/******************************************************************/
LTBOOL CBaseFolder::OnLButtonDblClick(int x, int y)
{
	CLTGUICtrl* pCtrl = GetSelectedControl();
	if (m_pCaptureCtrl && pCtrl != m_pCaptureCtrl)
        return LTFALSE;

	if (pCtrl)
		return pCtrl->OnLButtonDblClick(x, y);
	else
        return LTFALSE;
}

/******************************************************************/
LTBOOL CBaseFolder::OnRButtonDblClick(int x, int y)
{
	CLTGUICtrl* pCtrl = GetSelectedControl();
	if (m_pCaptureCtrl && pCtrl != m_pCaptureCtrl)
        return LTFALSE;

	if (pCtrl)
		return pCtrl->OnRButtonDblClick(x, y);
	else
        return LTFALSE;
}

HSTRING CBaseFolder::GetHelpString(uint32 dwHelpId, int nControlIndex)
{
    return g_pLTClient->FormatString(dwHelpId);
}

/******************************************************************/
LTBOOL CBaseFolder::OnMouseMove(int x, int y)
{
	int nControlUnderPoint=kNoSelection;
	//SDL_Log("Mouse at %d/%d", x, y);
    LTBOOL onCtrl = GetControlUnderPoint(x,y,&nControlUnderPoint);
	if (onCtrl)
	{
		CLTGUICtrl* pCtrl = GetControl(nControlUnderPoint);
		if (m_pCaptureCtrl && m_pCaptureCtrl != pCtrl)
            return LTFALSE;

		pCtrl->OnMouseMove(x,y);
	}
	else if (m_pCaptureCtrl)
        return LTFALSE;

	if (onCtrl)
	{
		if (GetSelection() != nControlUnderPoint)
		{

			if (GetControl(nControlUnderPoint)->IsEnabled())
			{
				SetSelection(nControlUnderPoint);
			}
			else
			{
//				SetSelection(kNoSelection);
			}
		}
        return LTTRUE;
	}
//	SetSelection(kNoSelection);
    return LTFALSE;
}

int CBaseFolder::SetSelection(int select, LTBOOL bFindSelectable)
{
	if (select == m_nSelection) return select;

	int nOldSelect=m_nSelection;

	if (select == kNoSelection)
	{
		if (nOldSelect != kNoSelection)
			GetControl(nOldSelect)->Select(FALSE);
		m_nSelection = kNoSelection;
		UpdateHelpText();
		return kNoSelection;
	}



	int fixedSel = FixedIndex(select);
	CLTGUICtrl *pSelCtrl;


	if (select >= 0)
	{
		if (select >= (int)m_controlArray.GetSize())
			select = m_controlArray.GetSize()-1;
	}
	else
	{
		if (fixedSel >= (int)m_fixedControlArray.GetSize())
			select = FixedIndex((int)m_fixedControlArray.GetSize()-1);
	}


	pSelCtrl = GetControl(select);
	if (!pSelCtrl)
	{
		UpdateHelpText();
		return nOldSelect;
	}
	//check to see if we can select this item
	if (!pSelCtrl->IsEnabled())
	{
		//if we don't need to find a selectable item return
		if (!bFindSelectable)
		{
			UpdateHelpText();
			return nOldSelect;
		}
		//if we don't know, find the last item on screen
		if (m_nLastDrawn < m_nFirstDrawn)
			CalculateLastDrawn();

		//keep looking until we run out of on screen items or find a selectable one
		while (pSelCtrl && !pSelCtrl->IsEnabled() && select < m_nLastDrawn)
		{
			select++;
			pSelCtrl = GetControl(select);
		}
		if (!pSelCtrl || !pSelCtrl->IsEnabled())
		{
			UpdateHelpText();
			return nOldSelect;
		}
	}


	if (nOldSelect != kNoSelection)
		GetControl(nOldSelect)->Select(LTFALSE);


	m_nSelection=select;

	if (m_nSelection == kNoSelection)
	{
		UpdateHelpText();
		return nOldSelect;
	}

	pSelCtrl->Select(TRUE);


	if (m_nSelection != nOldSelect)
		g_pInterfaceMgr->RequestInterfaceSound(IS_CHANGE);


	if (select >= 0)
	{
		// Figure out if we should change the page
		while ( m_nSelection < m_nFirstDrawn )
		{
            PreviousPage(LTFALSE);
		}
		if (m_nLastDrawn < m_nFirstDrawn)
			CalculateLastDrawn();

		while (m_nLastDrawn < m_nSelection )
		{
            NextPage(LTFALSE);
			if (m_nLastDrawn < 0)
			{
				//no items are drawn
				_ASSERT(0);
				break;
			}
		}
	}

	CheckArrows();

	UpdateHelpText();
	return m_nSelection;
}

void CBaseFolder::CalculateLastDrawn()
{
    LTIntPt  size;
	int x= GetPageLeft();
	int y= GetPageTop();
	unsigned int i;
	for ( i = m_nFirstDrawn; i < m_controlArray.GetSize(); i++ )
	{
		if (m_controlArray[i]->GetID() == FOLDER_CMD_BREAK)
		{
			i++;
			break;
		}

		size.x=m_controlArray[i]->GetWidth();
		size.y=m_controlArray[i]->GetHeight();

		const int nStep2 = VRPageStep(size.y);
		if ( y+nStep2 <= GetPageBottom() )
		{

			// Set the position for the control
			m_controlArray[i]->SetPos(x, y);
			y+=nStep2+m_nItemSpacing;
		}
		else
		{
			break;
		}
	}
	m_nLastDrawn = i-1;



}

// Gets the index of the control that is under the specific screen point.
// Returns FALSE if there isn't one under the specified point.
LTBOOL CBaseFolder::GetControlUnderPoint(int xPos, int yPos, int *pnIndex)
{
	_ASSERT(pnIndex);

	

	// See if the user clicked on any of the controls.
	int i;
	for (i=m_nFirstDrawn; i <= m_nLastDrawn; i++)
	{
		int nLeft=m_controlArray[i]->GetPos().x;
		int nTop=m_controlArray[i]->GetPos().y;
		int nRight=nLeft+m_controlArray[i]->GetWidth();
		int nBottom=nTop+m_controlArray[i]->GetHeight();

		// Check to see if the click is in the bounding box for the control
		if (xPos >= nLeft && xPos <= nRight && yPos >= nTop && yPos <= nBottom)
		{
			*pnIndex=i;

            return LTTRUE;
		}
	}
	for (i=0; i < (int)m_fixedControlArray.GetSize(); i++)
	{
		int nLeft=m_fixedControlArray[i]->GetPos().x;
		int nTop=m_fixedControlArray[i]->GetPos().y;
		int nRight=nLeft+m_fixedControlArray[i]->GetWidth();
		int nBottom=nTop+m_fixedControlArray[i]->GetHeight();

		// Check to see if the click is in the bounding box for the control
		if (xPos >= nLeft && xPos <= nRight && yPos >= nTop && yPos <= nBottom)
		{
			*pnIndex=-1-i;

            return LTTRUE;
		}
	}

    return LTFALSE;
}

// Return a control at a specific index
CLTGUICtrl *CBaseFolder::GetControl ( int nIndex )
{
	if (nIndex >= 0 && nIndex < (int)m_controlArray.GetSize() )
		return m_controlArray[nIndex];
	if (nIndex < 0)
	{
		int nFix = FixedIndex(nIndex);
		if (nFix < (int)m_fixedControlArray.GetSize() )
			return m_fixedControlArray[nFix];
	}
    return LTNULL;
}




void CBaseFolder::SetBackground(char *lpszBitmap)
{
	strncpy(m_sBackground,lpszBitmap,sizeof(m_sBackground));
}

void CBaseFolder::RemoveAll()
{
	// Terminate the ctrls
	RemoveFree();
	RemoveFixed();
}
void CBaseFolder::RemoveFree()
{
	// Terminate the ctrls
	unsigned int i;
	for (i=0; i < m_controlArray.GetSize(); i++)
	{
		m_controlArray[i]->Destroy();
		debug_delete(m_controlArray[i]);
	}
	m_controlArray.SetSize(0);
	if (m_nSelection >= 0)
		m_nSelection = kNoSelection;
}
void CBaseFolder::RemoveFixed()
{
	// Terminate the ctrls
	unsigned int i;
	for (i=0; i < m_fixedControlArray.GetSize(); i++)
	{
		m_fixedControlArray[i]->Destroy();
		debug_delete(m_fixedControlArray[i]);
	}
	m_skipControlArray.RemoveAll();
	m_fixedControlArray.SetSize(0);
	if (m_nSelection < 0)
		m_nSelection = kNoSelection;

	// Remove the saved positions
	m_fixedControlPositions.clear();
}

LTBOOL CBaseFolder::NextPage(LTBOOL bChangeSelection)
{

	int oldFirst = m_nFirstDrawn;
	if (!IsLastPage())
	{
		m_nFirstDrawn = m_nLastDrawn+1;
		CalculateLastDrawn();
		g_pInterfaceMgr->RequestInterfaceSound(IS_DOWN);

		CheckArrows();

		if (bChangeSelection)
		{
            LTIntPt cPos = g_pInterfaceMgr->GetCursorPos();
			OnMouseMove(cPos.x,cPos.y);
		}
	}


	return (oldFirst != m_nFirstDrawn);
}

LTBOOL CBaseFolder::PreviousPage(LTBOOL bChangeSelection)
{
	int oldFirst = m_nFirstDrawn;
	if (!IsFirstPage())
	{
		int height = GetPageBottom() - GetPageTop();
		unsigned int i = m_nFirstDrawn-1;
		if (m_controlArray[i]->GetID() == FOLDER_CMD_BREAK)
		{
			i--;
		}

		while (i > 0)
		{
			if (m_controlArray[i]->GetID() == FOLDER_CMD_BREAK)
			{
				i++;
				break;
			}
			// The same charge as the placement loops, or a page back
			// would hold a different number of items than a page forward.
			int y=VRPageStep(m_controlArray[i]->GetHeight());

			if ( height > y )
			{
				i--;
				height -= y;
			}
			else
			{
				break;
			}
		}

		m_nFirstDrawn = i;
		CalculateLastDrawn();
		g_pInterfaceMgr->RequestInterfaceSound(IS_UP);

		CheckArrows();

		if (bChangeSelection)
		{
            LTIntPt cPos = g_pInterfaceMgr->GetCursorPos();
			OnMouseMove(cPos.x,cPos.y);

		}
	}
	return (oldFirst != m_nFirstDrawn);

}

int CBaseFolder::AddFixedControl(CLTGUICtrl* pCtrl, LTIntPt pos, LTBOOL bSelectable)
{
	if (!pCtrl) return 0;

	// Make sure the control wasn't already added...
	

	for (int i = (int)m_fixedControlArray.GetSize()-1; i >=0; i--)
	{
		if (m_fixedControlArray[i] == pCtrl)
		{
			return 0;
		}
	}

	pCtrl->SetPos(pos);
	
	m_fixedControlArray.Add(pCtrl);

	// Keep track of the original position
	m_fixedControlPositions.push_back(pos);
	
	if (!bSelectable) {
		m_skipControlArray.Add(pCtrl);
	}
	
	int num = m_fixedControlArray.GetSize();
	
	return FixedIndex(num-1);

}

int	CBaseFolder::AddFreeControl(CLTGUICtrl* pCtrl)
{
	m_controlArray.Add(pCtrl);
	int num = m_controlArray.GetSize();
	if (num == m_nSelection+1)
        pCtrl->Select(LTTRUE);
	return num-1;

}


// Calls UpdateData on each control in the menu
void CBaseFolder::UpdateData(LTBOOL bSaveAndValidate)
{
	unsigned int i;
	for (i=0; i < m_fixedControlArray.GetSize(); i++)
	{
		m_fixedControlArray[i]->UpdateData(bSaveAndValidate);
	}
	for (i=0; i < m_controlArray.GetSize(); i++)
	{
		m_controlArray[i]->UpdateData(bSaveAndValidate);
	}
}


CLTGUITextItemCtrl* CBaseFolder::CreateTextItem(HSTRING hString, uint32 commandID, int helpID, LTBOOL bFixed, CLTGUIFont *pFont, int *pnValue)
{
	CLTGUITextItemCtrl* pCtrl=debug_new(CLTGUITextItemCtrl);

    if (pFont == LTNULL)
		pFont = GetDefaultFont();


    if (!pCtrl->Create(g_pLTClient, commandID, hString, pFont, this, pnValue))
	{
		debug_delete(pCtrl);
        return LTNULL;
	}
	if (bFixed)
		pCtrl->SetColor(m_hNonSelectedColor,m_hNonSelectedColor,m_hNonSelectedColor);
	else
		pCtrl->SetColor(m_hSelectedColor,m_hNonSelectedColor,m_hDisabledColor);
	pCtrl->SetHelpID(helpID);
	pCtrl->SetTransparentColor(m_hTransparentColor);

	return pCtrl;
}

CLTGUITextItemCtrl* CBaseFolder::CreateTextItem(int stringID, uint32 commandID, int helpID, LTBOOL bFixed, CLTGUIFont *pFont, int *pnValue)
{
    HSTRING hStr=g_pLTClient->FormatString(stringID);
	CLTGUITextItemCtrl* pCtrl=CreateTextItem(hStr, commandID, helpID, bFixed, pFont, pnValue);
    g_pLTClient->FreeString(hStr);

	return pCtrl;

}

CLTGUITextItemCtrl* CBaseFolder::CreateTextItem(char *pString, uint32 commandID, int helpID, LTBOOL bFixed, CLTGUIFont *pFont, int *pnValue)
{
    HSTRING hStr=g_pLTClient->CreateString(pString);
	CLTGUITextItemCtrl* pCtrl=CreateTextItem(hStr, commandID, helpID, bFixed, pFont, pnValue);
    g_pLTClient->FreeString(hStr);

	return pCtrl;

}

CStaticTextCtrl* CBaseFolder::CreateStaticTextItem(HSTRING hString, uint32 commandID, int helpID, int width, int height, LTBOOL bFixed, CLTGUIFont *pFont)
{
	CStaticTextCtrl* pCtrl=debug_new(CStaticTextCtrl);

    if (pFont == LTNULL)
		pFont = GetDefaultFont();

	// THE WRAP WIDTH IS IN 640x480 PIXELS FOR THE SMALL SHEET. Under
	// VRMenuBigSubs the text is set in the large HD font and the width was
	// left as authored, so the briefing and the difficulty reminder wrapped
	// every word or two (desk: "The level / of / difficulty / may be").
	// In the headset the briefing text read as garbled or missing. Scaled with the
	// screen like the help box (HelpScale), and kept inside the screen.
	if (width > 0 && g_vtVRMenuBigSubs.GetFloat(0.0f) > 0.0f && g_pInterfaceResMgr)
	{
		width = (int)(width * g_pInterfaceResMgr->GetYRatio());
		const int nMax = (int)(g_pInterfaceResMgr->GetScreenWidth() * 0.9f);
		if (width > nMax) width = nMax;
	}

    if (!pCtrl->Create(g_pLTClient,commandID,hString,pFont,this,width,height))
	{
		debug_delete(pCtrl);
        return LTNULL;
	}


	if (bFixed)
		pCtrl->SetColor(m_hNonSelectedColor,m_hNonSelectedColor,m_hNonSelectedColor);
	else
		pCtrl->SetColor(m_hSelectedColor,m_hNonSelectedColor,m_hDisabledColor);
	pCtrl->SetHelpID(helpID);
	pCtrl->SetTransparentColor(SETRGB_T(0,255,0));

	return pCtrl;
}

CStaticTextCtrl* CBaseFolder::CreateStaticTextItem(int stringID, uint32 commandID, int helpID, int width, int height, LTBOOL bFixed, CLTGUIFont *pFont)
{
    HSTRING hStr=g_pLTClient->FormatString(stringID);
	CStaticTextCtrl* pCtrl=CreateStaticTextItem(hStr, commandID, helpID, width, height, bFixed, pFont);
    g_pLTClient->FreeString(hStr);

	return pCtrl;

}

CStaticTextCtrl* CBaseFolder::CreateStaticTextItem(char *pString, uint32 commandID, int helpID, int width, int height, LTBOOL bFixed, CLTGUIFont *pFont)
{
    HSTRING hStr=g_pLTClient->CreateString(pString);
	CStaticTextCtrl* pCtrl=CreateStaticTextItem(hStr, commandID, helpID, width, height, bFixed, pFont);
    g_pLTClient->FreeString(hStr);

	return pCtrl;

}



CLTGUIEditCtrl* CBaseFolder::CreateEditCtrl(HSTRING hDescription, uint32 commandID, int helpID, char *pBuffer, int nBufferSize,
									int	nTextOffset, LTBOOL bFixed, CLTGUIFont *pFont)
{

	CLTGUIEditCtrl* pCtrl=debug_new(CLTGUIEditCtrl);

    if (pFont == LTNULL)
		pFont = GetDefaultFont();

    if (!pCtrl->Create(g_pLTClient, commandID, hDescription, pFont, nTextOffset, nBufferSize, this, pBuffer))
	{
		debug_delete(pCtrl);
        return LTNULL;
	}
	if (bFixed)
		pCtrl->SetColor(m_hNonSelectedColor,m_hNonSelectedColor,m_hNonSelectedColor);
	else
		pCtrl->SetColor(m_hSelectedColor,m_hNonSelectedColor,m_hDisabledColor);
	pCtrl->SetHelpID(helpID);
	pCtrl->SetTransparentColor(m_hTransparentColor);

	return pCtrl;
}

CLTGUIEditCtrl* CBaseFolder::CreateEditCtrl(int nDescriptionID, uint32 commandID, int helpID, char *pBuffer, int nBufferSize,
									int	nTextOffset, LTBOOL bFixed, CLTGUIFont *pFont)
{
    HSTRING hStr=g_pLTClient->FormatString(nDescriptionID);
	CLTGUIEditCtrl* pCtrl=CreateEditCtrl(hStr, commandID, helpID, pBuffer, nBufferSize, nTextOffset, bFixed, pFont);
    g_pLTClient->FreeString(hStr);

	return pCtrl;

}
CLTGUIEditCtrl* CBaseFolder::CreateEditCtrl(char *pszDescription, uint32 commandID, int helpID, char *pBuffer, int nBufferSize,
									int	nTextOffset, LTBOOL bFixed, CLTGUIFont *pFont)
{
    HSTRING hStr=g_pLTClient->CreateString(pszDescription);
	CLTGUIEditCtrl* pCtrl=CreateEditCtrl(hStr, commandID, helpID, pBuffer, nBufferSize, nTextOffset, bFixed, pFont);
    g_pLTClient->FreeString(hStr);

	return pCtrl;

}

// Adds a Cycle control
CCycleCtrl *CBaseFolder::CreateCycleItem(HSTRING hText, int helpID, int nHeaderWidth, int nSpacerWidth, int *pnValue, LTBOOL bFixed, CLTGUIFont *pFont)
{
	// Create the new menu option
	CCycleCtrl *pCtrl=debug_new(CCycleCtrl);

    if (pFont == LTNULL)
		pFont = GetDefaultFont();

    if ( !pCtrl->Create(g_pLTClient, hText, pFont, nHeaderWidth, nSpacerWidth ,pnValue, m_nAlignment ) )
	{
		debug_delete(pCtrl);
        return LTNULL;
	}
	if (bFixed)
		pCtrl->SetColor(m_hNonSelectedColor,m_hNonSelectedColor,m_hNonSelectedColor);
	else
		pCtrl->SetColor(m_hSelectedColor,m_hNonSelectedColor,m_hDisabledColor);
	pCtrl->SetHelpID(helpID);
	pCtrl->SetTransparentColor(m_hTransparentColor);

	return pCtrl;

}

CCycleCtrl *CBaseFolder::CreateCycleItem(int stringID, int helpID, int nHeaderWidth, int nSpacerWidth, int *pnValue, LTBOOL bFixed, CLTGUIFont *pFont)
{
    HSTRING hStr=g_pLTClient->FormatString(stringID);
	CCycleCtrl* pCtrl=CreateCycleItem(hStr, helpID, nHeaderWidth, nSpacerWidth, pnValue, bFixed, pFont);
    g_pLTClient->FreeString(hStr);

	return pCtrl;
}

CCycleCtrl *CBaseFolder::CreateCycleItem(char *pString, int helpID, int nHeaderWidth, int nSpacerWidth, int *pnValue, LTBOOL bFixed, CLTGUIFont *pFont)
{
    HSTRING hStr=g_pLTClient->CreateString(pString);
	CCycleCtrl* pCtrl=CreateCycleItem(hStr, helpID, nHeaderWidth, nSpacerWidth, pnValue, bFixed, pFont);
    g_pLTClient->FreeString(hStr);

	return pCtrl;
}



// Adds an on/off control
CToggleCtrl *CBaseFolder::CreateToggle(HSTRING hText, int helpID, int nRightColumnOffset, LTBOOL *pbValue, LTBOOL bFixed, CLTGUIFont *pFont)
{
    if (pFont == LTNULL)
		pFont = GetDefaultFont();

	// Create the new menu control
	CToggleCtrl *pCtrl=debug_new(CToggleCtrl);
    if ( !pCtrl->Create(g_pLTClient, hText, pFont, nRightColumnOffset, pbValue, m_nAlignment ) )
	{
		debug_delete(pCtrl);
        return LTNULL;
	}

	if (bFixed)
		pCtrl->SetColor(m_hNonSelectedColor,m_hNonSelectedColor,m_hNonSelectedColor);
	else
		pCtrl->SetColor(m_hSelectedColor,m_hNonSelectedColor,m_hDisabledColor);
	pCtrl->SetHelpID(helpID);
	pCtrl->SetTransparentColor(m_hTransparentColor);

	return pCtrl;
}

CToggleCtrl *CBaseFolder::CreateToggle(int stringID, int helpID, int nRightColumnOffset, LTBOOL *pbValue, LTBOOL bFixed, CLTGUIFont *pFont)
{
    HSTRING hStr=g_pLTClient->FormatString(stringID);
	CToggleCtrl* pCtrl=CreateToggle(hStr, helpID, nRightColumnOffset, pbValue, bFixed, pFont);
    g_pLTClient->FreeString(hStr);

	return pCtrl;
}

CToggleCtrl *CBaseFolder::CreateToggle(char *pString, int helpID, int nRightColumnOffset, LTBOOL *pbValue, LTBOOL bFixed, CLTGUIFont *pFont)
{
    HSTRING hStr=g_pLTClient->CreateString(pString);
	CToggleCtrl* pCtrl=CreateToggle(hStr, helpID, nRightColumnOffset, pbValue, bFixed, pFont);
    g_pLTClient->FreeString(hStr);

	return pCtrl;
}


CSliderCtrl* CBaseFolder::CreateSlider(HSTRING hText, int helpID, int nSliderOffset, int nSliderWidth, int *pnValue, LTBOOL bFixed, CLTGUIFont *pFont)
{
    if (pFont == LTNULL)
		pFont = GetDefaultFont();

	// In VR every slider is at least as wide as the VR page's: 150 scaled by
	// the screen ratio. The layout widths (150-200) were authored for 640x480
	// and are never scaled, so beside the screen-ratio font sheets each bar was
	// a small box. The VR page already passes 150 * yr and is unchanged.
	if (VRShared::IsLive() || GetConsoleInt("VRStereo", 0) > 0)
	{
		const int nMin = (int)(150.0f * g_pInterfaceResMgr->GetYRatio());
		if (nSliderWidth < nMin) nSliderWidth = nMin;
	}

	CSliderCtrl *pCtrl=debug_new(CSliderCtrl);
    if ( !pCtrl->Create(hText, pFont, nSliderOffset, nSliderWidth, LTFALSE, pnValue) )
	{
		debug_delete(pCtrl);
        return LTNULL;
	}
	if (bFixed)
		pCtrl->SetColor(m_hNonSelectedColor,m_hNonSelectedColor,m_hNonSelectedColor);
	else
		pCtrl->SetColor(m_hSelectedColor,m_hNonSelectedColor,m_hDisabledColor);
	pCtrl->SetHelpID(helpID);
	pCtrl->SetTransparentColor(m_hTransparentColor);

	return pCtrl;
}

CSliderCtrl* CBaseFolder::CreateSlider(int stringID, int helpID, int nSliderOffset, int nSliderWidth, int *pnValue, LTBOOL bFixed, CLTGUIFont *pFont)
{
    HSTRING hStr=g_pLTClient->FormatString(stringID);
	CSliderCtrl* pCtrl=CreateSlider(hStr, helpID, nSliderOffset, nSliderWidth, pnValue, bFixed, pFont);
    g_pLTClient->FreeString(hStr);

	return pCtrl;
}

CSliderCtrl* CBaseFolder::CreateSlider(char *pString, int helpID, int nSliderOffset, int nSliderWidth, int *pnValue, LTBOOL bFixed, CLTGUIFont *pFont)
{
    HSTRING hStr=g_pLTClient->CreateString(pString);
	CSliderCtrl* pCtrl=CreateSlider(hStr, helpID, nSliderOffset, nSliderWidth, pnValue, bFixed, pFont);
    g_pLTClient->FreeString(hStr);

	return pCtrl;
}

CLTGUIColumnTextCtrl*	CBaseFolder::CreateColumnText(DWORD dwCommandID, int helpID, LTBOOL bFixed, CLTGUIFont *pFont, DWORD dwParam1, DWORD dwParam2)
{
    if (pFont == LTNULL)
		pFont = GetDefaultFont();

	CLTGUIColumnTextCtrl *pCtrl=debug_new(CLTGUIColumnTextCtrl);
    if ( !pCtrl->Create(g_pLTClient, dwCommandID, pFont, this, dwParam1, dwParam2) )
	{
		debug_delete(pCtrl);

        return LTNULL;
	}
	if (bFixed)
		pCtrl->SetColor(m_hNonSelectedColor,m_hNonSelectedColor,m_hNonSelectedColor);
	else
		pCtrl->SetColor(m_hSelectedColor,m_hNonSelectedColor,m_hDisabledColor);
	pCtrl->SetHelpID(helpID);
	pCtrl->SetTransparentColor(m_hTransparentColor);

	return pCtrl;
}

CGroupCtrl*	CBaseFolder::CreateGroup(int nWidth, int nHeight, int helpID)
{
	// Create the new menu option
	CGroupCtrl *pCtrl=debug_new(CGroupCtrl);
	if ( !pCtrl->Create(nWidth,nHeight))
	{
		debug_delete(pCtrl);
        return LTNULL;
	}

	pCtrl->SetHelpID(helpID);

	return pCtrl;
}

void CBaseFolder::AddPageBreak()
{
	CPageBreakCtrl* pCtrl = debug_new(CPageBreakCtrl);
	pCtrl->Create(FOLDER_CMD_BREAK);
    pCtrl->Enable(LTFALSE);
	AddFreeControl(pCtrl);
}

void CBaseFolder::AddBlankLine()
{
    CStaticTextCtrl* pCtrl = AddStaticTextItem(" ",LTNULL,LTNULL, 0,0, LTTRUE, GetSmallFont());
    pCtrl->Enable(LTFALSE);
}

void CBaseFolder::UseArrows(LTBOOL bArrows, LTBOOL bLeft, LTBOOL bRight)
{
	if (bArrows)
	{
		if (bLeft)
		{
			CreateUpArrow();
		}
		else
		{
			RemoveFixedControl(m_pUpArrow);
			debug_delete(m_pUpArrow);
            m_pUpArrow = LTNULL;
		}

		if (bRight)
		{
			CreateDownArrow();
		}
		else
		{
			RemoveFixedControl(m_pDownArrow);
			debug_delete(m_pDownArrow);
            m_pDownArrow = LTNULL;
		}

		if (IsBuilt())
		{
            AddFixedControl(m_pUpArrow,m_UpArrowPos,LTFALSE);
            AddFixedControl(m_pDownArrow,m_DownArrowPos,LTFALSE);
		}
	}
	else
	{
		if (m_pUpArrow)
		{
			RemoveFixedControl(m_pUpArrow);
			debug_delete(m_pUpArrow);
            m_pUpArrow = LTNULL;
		}
		if (m_pDownArrow)
		{
			RemoveFixedControl(m_pDownArrow);
			debug_delete(m_pDownArrow);
            m_pDownArrow = LTNULL;
		}
	}
}
void CBaseFolder::UseBack(LTBOOL bBack,LTBOOL bOK,LTBOOL bReturn)
{
	if (bBack)
	{
		CreateBack(bOK,bReturn);

		if (IsBuilt())
		{
			AddFixedControl(m_pBack, { -100, -100 }, LTFALSE);
		}
	}
	else
	{
		if (m_pBack)
		{
			RemoveFixedControl(m_pBack);
			debug_delete(m_pBack);
            m_pBack = LTNULL;
		}
	}
}
void CBaseFolder::UseMain(LTBOOL bMain)
{
	if (bMain)
	{
		CreateMain();

		if (IsBuilt())
		{
            AddFixedControl(m_pMain,m_MainPos,LTTRUE);
		}
	}
	else
	{
		if (m_pMain)
		{
			RemoveFixedControl(m_pMain);
			debug_delete(m_pMain);
            m_pMain = LTNULL;
		}
	}
}
void CBaseFolder::UseContinue(int nContinueID, int nHelpID, int nStringID)
{
	if (nContinueID != FOLDER_ID_NONE)
	{
		CreateContinue(nStringID,nHelpID);
		m_nContinueID = nContinueID;

		if (IsBuilt())
		{
			LTBOOL bBack = (m_pBack != LTNULL);
			if (bBack) UseBack(LTFALSE);
			AddFixedControl(m_pContinue, { -100, -100 }, LTTRUE);
			if (bBack) UseBack(LTTRUE);
		}
	}
	else
	{
		if (m_pContinue)
		{
			RemoveFixedControl(m_pContinue);
			debug_delete(m_pContinue);
            m_pContinue = LTNULL;
		}
	}
}


void CBaseFolder::CreateUpArrow()
{
	if (!m_pUpArrow)
	{
		m_pUpArrow = debug_new(CBitmapCtrl);
        m_pUpArrow->Create(g_pLTClient,"interface\\ArrowUp.pcx","interface\\ArrowUpH.pcx","interface\\ArrowUpD.pcx", this, FOLDER_CMD_LEFT_ARROW);
		m_pUpArrow->SetHelpID(IDS_HELP_LEFT);
	}
}

void CBaseFolder::CreateDownArrow()
{
	if (!m_pDownArrow)
	{
		m_pDownArrow = debug_new(CBitmapCtrl);
        m_pDownArrow->Create(g_pLTClient,"interface\\ArrowDn.pcx","interface\\ArrowDnH.pcx","interface\\ArrowDnD.pcx", this, FOLDER_CMD_RIGHT_ARROW);
		m_pDownArrow->SetHelpID(IDS_HELP_RIGHT);
	}
}

void CBaseFolder::CreateBack(LTBOOL bOK, LTBOOL bReturn)
{
	if (m_pBack)
	{
        HSTRING hStr = LTNULL;
		if (bOK)
			hStr = g_pLTClient->FormatString(IDS_OK);
		else
			hStr = g_pLTClient->FormatString(IDS_BACK);
		m_pBack->RemoveAll();
		m_pBack->AddString(hStr);
		if (bReturn)
			m_pBack->SetHelpID(IDS_HELP_RETURN);
		else if (bOK)
			m_pBack->SetHelpID(IDS_HELP_OK);
		else
			m_pBack->SetHelpID(IDS_HELP_BACK);
        g_pLTClient->FreeString(hStr);
	}
	else
	{
		CLTGUIFont *pFont = GetMediumFont();
        HSTRING hStr = LTNULL;
		if (bOK)
			hStr = g_pLTClient->FormatString(IDS_OK);
		else
			hStr = g_pLTClient->FormatString(IDS_BACK);
		m_pBack = debug_new(CLTGUITextItemCtrl);
        m_pBack->Create(g_pLTClient, FOLDER_CMD_BACK, hStr, pFont, this);

		m_pBack->SetColor(m_hNonSelectedColor,m_hNonSelectedColor,m_hNonSelectedColor);

		if (bOK)
			m_pBack->SetHelpID(IDS_HELP_OK);
		else
			m_pBack->SetHelpID(IDS_HELP_BACK);
        g_pLTClient->FreeString(hStr);
	}
}

void CBaseFolder::CreateContinue(int nStringID, int nHelpID)
{
	if (!nStringID)
		nStringID = IDS_CONTINUE;
    HSTRING hStr=g_pLTClient->FormatString(nStringID);

	if (!nHelpID)
		nHelpID = IDS_HELP_CONTINUE;
	if (m_pContinue)
	{
		m_pContinue->RemoveAll();
		m_pContinue->AddString(hStr);
	}
	else
	{
		CLTGUIFont *pFont = GetMediumFont();
		m_pContinue = debug_new(CLTGUITextItemCtrl);
        m_pContinue->Create(g_pLTClient, FOLDER_CMD_CONTINUE, hStr, pFont, this);

		m_pContinue->SetColor(m_hNonSelectedColor,m_hNonSelectedColor,m_hNonSelectedColor);

        g_pLTClient->FreeString(hStr);
	}
	if (!nHelpID)
		nHelpID = IDS_HELP_CONTINUE;
	m_pContinue->SetHelpID(nHelpID);
}

void CBaseFolder::CreateMain()
{
	if (!m_pMain)
	{
		CLTGUIFont *pFont = GetMediumFont();
        HSTRING hStr=g_pLTClient->FormatString(IDS_MAIN);
		m_pMain = debug_new(CLTGUITextItemCtrl);
        m_pMain->Create(g_pLTClient, FOLDER_CMD_MAIN, hStr, pFont, this);

		m_pMain->SetColor(m_hSelectedColor,m_hNonSelectedColor,m_hDisabledColor);

		m_pMain->SetHelpID(IDS_HELP_MAIN);
        g_pLTClient->FreeString(hStr);
	}
}


void CBaseFolder::RemoveFixedControl(CLTGUICtrl* pControl)
{
	if (!IsBuilt() || !pControl) return;

	uint32 findIndex = m_fixedControlArray.FindElement(pControl);
	if (findIndex < m_fixedControlArray.GetSize())
	{
		m_fixedControlArray.Remove(findIndex);
		m_fixedControlPositions.erase(m_fixedControlPositions.begin() + findIndex);
	}
	findIndex = m_skipControlArray.FindElement(pControl);
	if (findIndex < m_skipControlArray.GetSize())
	{
		m_skipControlArray.Remove(findIndex);
	}


}

uint32 CBaseFolder::OnCommand(uint32 dwCommand, uint32 dwParam1, uint32 dwParam2)
{
	switch(dwCommand)
	{
	case FOLDER_CMD_BACK:
		{
			m_pFolderMgr->EscapeCurrentFolder();
			break;
		}
	case FOLDER_CMD_MAIN:
		{
			m_pFolderMgr->SetCurrentFolder(g_pInterfaceMgr->GetMainFolder());
			break;
		}
	case FOLDER_CMD_CONTINUE:
		{
			if (m_nContinueID != FOLDER_ID_NONE)
			{
				m_pFolderMgr->SetCurrentFolder((eFolderID)m_nContinueID);
				return 1;
			}
			else
				return 0;
		} break;

	case FOLDER_CMD_LEFT_ARROW:
		{
			PreviousPage();
			if (m_nSelection >= 0)
				SetSelection(m_nFirstDrawn,LTTRUE);

			break;
		}
	case FOLDER_CMD_RIGHT_ARROW:
		{
			NextPage();
			if (m_nSelection >= 0)
				SetSelection(m_nFirstDrawn,LTTRUE);
			break;
		}
	default:
		return 0;
	}

	return 1;
}


void CBaseFolder::ForceMouseUpdate()
{
//	SetSelection(kNoSelection);
	m_dwCurrHelpID = 0;
    LTIntPt cPos = g_pInterfaceMgr->GetCursorPos();
	OnMouseMove(cPos.x,cPos.y);
}

// This is called when the folder gets or loses focus
void CBaseFolder::OnFocus(LTBOOL bFocus)
{
    m_pCaptureCtrl = LTNULL;
	if (bFocus)
	{
		if (m_nSelection == kNoSelection)
		{
			if (m_pContinue)
				SetSelection(GetIndex(m_pContinue));
			else
			{
				SetSelection(0,LTTRUE);
				if (m_nSelection == kNoSelection && m_pBack)
				{
					SetSelection(GetIndex(m_pBack));
				}
		
			}
		}

		
		if (m_nLastDrawn < m_nFirstDrawn)
			CalculateLastDrawn();
		CheckArrows();
		ForceMouseUpdate();
		UpdateHelpText();
		CreateInterfaceSFX();
		m_bHaveFocus = LTTRUE;
	}
	else
	{
		SetSelection(kNoSelection);
		m_nLastDrawn = -1;
		m_nFirstDrawn = 0;
		RemoveInterfaceSFX();
		m_bHaveFocus = LTFALSE;

	}
}

void CBaseFolder::CheckArrows()
{
	if (m_pUpArrow)
	{
		m_pUpArrow->Enable(!IsFirstPage());
		if (m_pUpArrow->IsEnabled())
		{
			m_pUpArrow->SetHelpID(IDS_HELP_LEFT);
			m_pUpArrow->SetPos(m_UpArrowPos);
		}
		else
		{
			m_pUpArrow->SetHelpID(0);
            m_pUpArrow->SetPos(offscreen);
		}
	}

	if (m_pDownArrow)
	{
		m_pDownArrow->Enable(!IsLastPage());
		if (m_pDownArrow->IsEnabled())
		{
			m_pDownArrow->SetHelpID(IDS_HELP_RIGHT);
			m_pDownArrow->SetPos(m_DownArrowPos);
		}
		else
		{
			m_pDownArrow->SetHelpID(0);
            m_pDownArrow->SetPos(offscreen);
		}
	}

}

// ----------------------------------------------------------------------- //
//
//	ROUTINE:	CBaseFolder::CreateInterfaceSFX
//
//	PURPOSE:	Create the SFX to render on this screen
//
// ----------------------------------------------------------------------- //

void CBaseFolder::CreateInterfaceSFX()
{

	int n = 0;
	char szAttName[30];
	char szFXName[128];


	HOBJECT hCamera = g_pGameClientShell->GetInterfaceCamera();
	if (!hCamera) return;

	// VR: a card is placed for a camera facing straight ahead, so undo the
	// pause-look's turn first (GameClientShell.cpp).
	g_pGameClientShell->VRSquareInterfaceCameraFor(m_nFolderID);

    g_pLTClient->GetObjectPos(hCamera, &g_vPos);
    g_pLTClient->GetObjectRotation(hCamera, &g_rRot);
    g_pLTClient->GetRotationVectors(&g_rRot, &g_vU, &g_vR, &g_vF);


	sprintf(szAttName,"ScaleName%d",n);
	while (g_pLayoutMgr->HasCustomValue((eFolderID)m_nFolderID,szAttName))
	{
		g_pLayoutMgr->GetFolderCustomString((eFolderID)m_nFolderID,szAttName,szFXName,128);
		if (strlen(szFXName))
		{
			CreateScaleFX(szFXName);
		}

		n++;
		sprintf(szAttName,"ScaleName%d",n);

	}

	// Arrow SFXs
	if (m_pBack)
	{
#if 1
		if (!m_pBackArrow) {
			m_pBackArrow = debug_new(CScalableBitmapCtrl);
			m_pBackArrow->Create(g_pLTClient, "interface\\ArrowBack.pcx", "interface\\ArrowBackH.pcx", "interface\\ArrowBack.pcx", this, FOLDER_CMD_BACK);
			m_pBackArrow->SetHelpID(IDS_HELP_BACK);
			m_pBackArrow->SetTransparentColor(m_hTransparentColor);

			AddFixedControl(m_pBackArrow, m_ArrowBackPos, LTTRUE);
		}
#else
		g_pLayoutMgr->GetArrowBackSFX(szFXName,128);
		if (strlen(szFXName))
		{
			CreateScaleFX(szFXName);
		}
#endif
	}
	if (m_pContinue)
	{
#if 1
		if (!m_pContinueArrow) {
			m_pContinueArrow = debug_new(CScalableBitmapCtrl);
			m_pContinueArrow->Create(g_pLTClient, "interface\\ArrowContinue.pcx", "interface\\ArrowContinueH.pcx", "interface\\ArrowContinue.pcx", this, FOLDER_CMD_CONTINUE);
			m_pContinueArrow->SetHelpID(IDS_HELP_CONTINUE);
			m_pContinueArrow->SetTransparentColor(m_hTransparentColor);
			m_pContinueArrow->SetScale(g_pInterfaceResMgr->GetYRatio(), g_pInterfaceResMgr->GetYRatio());

			AddFixedControl(m_pContinueArrow, m_ArrowNextPos, LTTRUE);
		}
#else
		g_pLayoutMgr->GetArrowNextSFX(szFXName,128);
		if (strlen(szFXName))
		{
			CreateScaleFX(szFXName);
		}
#endif
	}

	INT_CHAR *pChar = g_pLayoutMgr->GetFolderCharacter((eFolderID)m_nFolderID);
	if (pChar)
	{
		CreateCharFX(pChar);
		if (m_CharSFX.GetObject())
		{
			int reqID[MAX_INT_ATTACHMENTS];
			int numReq = g_pAttachButeMgr->GetRequirementIDs(pChar->szModel,pChar->szStyle,reqID,MAX_INT_ATTACHMENTS);
			int i;
			for (i = 0; i < numReq; i++)
			{
				INT_ATTACH acs;
				acs.fScale = pChar->fScale;
				acs.nAttachmentID = g_pAttachButeMgr->GetRequirementAttachment(reqID[i]);
				CString socket = g_pAttachButeMgr->GetRequirementSocket(reqID[i]);
				acs.pszSocket = (char *)(LPCTSTR)socket;

				CreateAttachFX(&acs);
			}

			int numAtt = g_pLayoutMgr->GetFolderNumAttachments((eFolderID)m_nFolderID);
			for (i = 0; i < numAtt; i++)
			{
				char szTemp[128];
				char *pName = LTNULL;
				char *pSocket = LTNULL;
				g_pLayoutMgr->GetFolderAttachment( (eFolderID)m_nFolderID, i, szTemp, 128);

				pName = strtok(szTemp,";");
				pSocket = strtok(NULL,";");

				INT_ATTACH acs;

				acs.fScale = pChar->fScale;
				acs.nAttachmentID = g_pAttachButeMgr->GetAttachmentIDByName(pName);
				acs.pszSocket = pSocket;

				CreateAttachFX(&acs);
			}

		}
	}

	


}

void CBaseFolder::RemoveInterfaceSFX()
{
	while (m_SFXArray.GetSize() > 0)
	{
		CSpecialFX *pSFX = m_SFXArray[0];
		g_pInterfaceMgr->RemoveInterfaceSFX(pSFX);
		debug_delete(pSFX);
		m_SFXArray.Remove(0);
	}

	g_pInterfaceMgr->RemoveInterfaceSFX(&m_CharSFX);
	m_CharSFX.Reset();
	m_CharSFX.Term();

	ClearAttachFX();
}

void CBaseFolder::ClearAttachFX()
{
	for (int i = 0; i < MAX_INT_ATTACHMENTS; i++)
	{
		g_pInterfaceMgr->RemoveInterfaceSFX(&m_aAttachment[i].sfx);
		m_aAttachment[i].sfx.Reset();
		m_aAttachment[i].sfx.Term();
		m_aAttachment[i].socket = INVALID_MODEL_SOCKET;
	}
	m_nNumAttachments = 0;

}

void CBaseFolder::UpdateInterfaceSFX()
{

	for (int i = 0; i < m_nNumAttachments; i++)
	{
		CBaseScaleFX *pSFX = &m_aAttachment[i].sfx;
		
		HMODELSOCKET hSocket = m_aAttachment[i].socket;
		LTVector vPos;
		LTRotation rRot;
		LTransform transform;
		if (g_pModelLT->GetSocketTransform(m_CharSFX.GetObject(), hSocket, transform, LTTRUE) == LT_OK)
		{
			g_pTransLT->Get(transform, vPos, rRot);
            g_pLTClient->SetObjectPos(pSFX->GetObject(), &vPos, LTTRUE);
            g_pLTClient->SetObjectRotation(pSFX->GetObject(), &rRot);

		}
	}


}


int CBaseFolder::GetIndex(CLTGUICtrl* pCtrl)
{
	uint32 dwIndex = m_controlArray.FindElement(pCtrl);
	if (dwIndex < m_controlArray.GetSize())
		return (int)dwIndex;
	dwIndex = m_fixedControlArray.FindElement(pCtrl);
	if (dwIndex < m_fixedControlArray.GetSize())
		return FixedIndex((int)dwIndex);
	return kNoSelection;
}


void CBaseFolder::CreateScaleFX(char *szFXName)
{
	CScaleFX* pScaleFX = g_pFXButeMgr->GetScaleFX(szFXName);
	if (pScaleFX)
	{
		// Hack: Allow switching between NOLF and GOTY titlescreen!
		if (!g_vtUseGOTYMenu.GetFloat())
		{
			if (stricmp(szFXName, "InterfaceSpr1") == 0) {
				char		szFile[FXBMGR_MAX_FILE_PATH] = "menu\\Spr\\mainmenu1b.spr";
				strncpy(pScaleFX->szFile, szFile, sizeof(szFile));
			}
			else if (stricmp(szFXName, "mainnolftext") == 0) {
				char		szFile[FXBMGR_MAX_FILE_PATH] = "menu\\Spr\\nolfb.spr";
				strncpy(pScaleFX->szFile, szFile, sizeof(szFile));
			}
		}
		else // This allows us to "undo" the change in-game
		{
			if (stricmp(szFXName, "InterfaceSpr1") == 0) {
				char		szFile[FXBMGR_MAX_FILE_PATH] = "menu\\Spr\\mainmenu1.spr";
				strncpy(pScaleFX->szFile, szFile, sizeof(szFile));
			}
			else if (stricmp(szFXName, "mainnolftext") == 0) {
				char		szFile[FXBMGR_MAX_FILE_PATH] = "menu\\Spr\\nolf.spr";
				strncpy(pScaleFX->szFile, szFile, sizeof(szFile));
			}
		}

		// THE HELP BOX GOES ON THE CARD. FX.txt puts the blue help-text box
		// (HelpTextBoxSpr1/2) 28.75 units from the eye as a really-close sprite,
		// while the help text printed on it is 2D and takes the card's depth
		// (the backdrop sprites at DirOffset 150; InterfaceMgr's VRMenuEyeUnits
		// parallax). In the headset the box and its own words sat at two
		// distances, which is hard to read. On the front-end menus in VR the box
		// is pushed back along its own line of sight to just in front of the
		// card, every offset and scale times the same factor, so it covers the
		// same part of the screen and sits flat with its text. Over a level the
		// halves are identical and the box keeps its authored place.
		CScaleFX vrHelp;
		if (strnicmp(szFXName, "HelpTextBoxSpr", 14) == 0
			&& (VRShared::IsLive() || GetConsoleInt("VRStereo", 0) > 0)
			&& GetConsoleInt("VRMenuHelpOnCard", 1) != 0
			&& g_pGameClientShell && !g_pGameClientShell->IsInWorld()
			&& pScaleFX->fDirOffset > 1.0f && pScaleFX->fDirOffset < 140.0f)
		{
			vrHelp = *pScaleFX;
			const float k = GetConsoleFloat("VRMenuHelpDepth", 149.0f) / 28.75f;
			vrHelp.fDirOffset *= k; vrHelp.fDirROffset *= k; vrHelp.fDirUOffset *= k;
			vrHelp.vInitialScale *= k; vrHelp.vFinalScale *= k;
			vrHelp.bReallyClose = LTFALSE;
			static int s_nSaidHelp = 0;
			if (s_nSaidHelp++ < 4)
				VRLog::Msg("VRMenuHelp: %s moved from %.2f to %.2f units (x%.3f), onto the card",
						   szFXName, pScaleFX->fDirOffset, vrHelp.fDirOffset, k);
			pScaleFX = &vrHelp;
		}

		CBaseScaleFX *pSFX = debug_new(CBaseScaleFX);
		g_pFXButeMgr->CreateScaleFX(pScaleFX,g_vPos, g_vF, LTNULL, &g_rRot, pSFX);
		m_SFXArray.Add(pSFX);
		g_pInterfaceMgr->AddInterfaceSFX(pSFX, IFX_NORMAL);				

		//adjust the object's position based on screen res
		HOBJECT hSFX = pSFX->GetObject();
		if (hSFX)
		{
			LTVector vNewPos;
			g_pLTClient->GetObjectPos(hSFX, &vNewPos);
			//vNewPos.z *= g_pInterfaceResMgr->GetYRatio();
			g_pLTClient->SetObjectPos(hSFX, &vNewPos);
		}

	}
}

void CBaseFolder::CreateCharFX(INT_CHAR *pChar)
{
	if (pChar)
	{

		BSCREATESTRUCT bcs;
	    LTVector vPos, vTemp, vScale(1.0f,1.0f,1.0f);
	    LTRotation rRot = g_rRot;

		char modName[128];
		char skinName[128];
		char skin2Name[128];

		ModelId eModelId = g_pModelButeMgr->GetModelId(pChar->szModel);
		ModelStyle	eModelStyle = g_pModelButeMgr->GetStyle(pChar->szStyle);
		const char* pFilename = g_pModelButeMgr->GetModelFilename(eModelId, eModelStyle);
		SAFE_STRCPY(modName, pFilename);
		const char* pSkin = g_pModelButeMgr->GetBodySkinFilename(eModelId, eModelStyle);
		SAFE_STRCPY(skinName, pSkin);
		const char* pSkin2 = g_pModelButeMgr->GetHeadSkinFilename(eModelId, eModelStyle);
		SAFE_STRCPY(skin2Name, pSkin2);

		VEC_COPY(vPos,g_vPos);
		VEC_SET(vScale,1.0f,1.0f,1.0f);
		VEC_MULSCALAR(vScale, vScale, pChar->fScale);

		LTVector vModPos = pChar->vPos;
	    LTFLOAT fRot = pChar->fRot;
		fRot  = MATH_PI + DEG2RAD(fRot);
	    g_pLTClient->RotateAroundAxis(&rRot, &g_vU, fRot);

		VEC_MULSCALAR(vTemp, g_vF, vModPos.z);
		VEC_MULSCALAR(vTemp, vTemp, 1);//g_pInterfaceResMgr->GetXRatio());
		VEC_ADD(vPos, vPos, vTemp);

		VEC_MULSCALAR(vTemp, g_vR, vModPos.x);
		VEC_ADD(vPos, vPos, vTemp);

		VEC_MULSCALAR(vTemp, g_vU, vModPos.y);
		VEC_ADD(vPos, vPos, vTemp);

		VEC_COPY(bcs.vPos, vPos);
		bcs.rRot = rRot;
		VEC_COPY(bcs.vInitialScale, vScale);
		VEC_COPY(bcs.vFinalScale, vScale);
		VEC_SET(bcs.vInitialColor, 1.0f, 1.0f, 1.0f);
		VEC_SET(bcs.vFinalColor, 1.0f, 1.0f, 1.0f);
		bcs.bUseUserColors = LTTRUE;

		bcs.pFilename = modName;
		bcs.pSkin = skinName;
		bcs.pSkin2 = skin2Name;
		bcs.dwFlags = FLAG_VISIBLE | FLAG_FOGDISABLE | FLAG_NOLIGHT;

		bcs.nType = OT_MODEL;
		bcs.fInitialAlpha = 1.0f;
		bcs.fFinalAlpha = 1.0f;
		bcs.fLifeTime = 1000000.0f;
		bcs.bLoop = LTTRUE;


		if (m_CharSFX.Init(&bcs))
		{
			m_CharSFX.CreateObject(g_pLTClient);
			if (m_CharSFX.GetObject())
			{
				g_pInterfaceMgr->AddInterfaceSFX(&m_CharSFX, IFX_WORLD);
			}
		}

	}
}

void CBaseFolder::CreateAttachFX(INT_ATTACH *pAttach)
{
	if (m_nNumAttachments < MAX_INT_ATTACHMENTS)
	{

		BSCREATESTRUCT bcs;
	    LTVector vPos, vTemp, vScale(1.0f,1.0f,1.0f);
	    LTRotation rRot = g_rRot;

		CString str = "";
		char szModel[128];
		char szSkin[128];

		str = g_pAttachButeMgr->GetAttachmentModel(pAttach->nAttachmentID);
		strncpy(szModel, (char*)(LPCSTR)str, 128);

		str = g_pAttachButeMgr->GetAttachmentSkin(pAttach->nAttachmentID);
		strncpy(szSkin, (char*)(LPCSTR)str, 128);

		VEC_SET(vScale,1.0f,1.0f,1.0f);
		VEC_MULSCALAR(vScale, vScale, pAttach->fScale);

		VEC_COPY(bcs.vInitialScale, vScale);
		VEC_COPY(bcs.vFinalScale, vScale);
		VEC_SET(bcs.vInitialColor, 1.0f, 1.0f, 1.0f);
		VEC_SET(bcs.vFinalColor, 1.0f, 1.0f, 1.0f);
		bcs.bUseUserColors = LTTRUE;

		bcs.pFilename = szModel;
		bcs.pSkin = szSkin;
		bcs.dwFlags = FLAG_VISIBLE | FLAG_FOGDISABLE | FLAG_NOLIGHT;

		str = g_pAttachButeMgr->GetAttachmentProperties(pAttach->nAttachmentID);

		bcs.fInitialAlpha = 1.0f;
		bcs.fFinalAlpha = 1.0f;
		bcs.nType = OT_MODEL;
		bcs.fLifeTime = 1000000.0f;
		bcs.bLoop = LTTRUE;

		CBaseScaleFX *pSFX = &m_aAttachment[m_nNumAttachments].sfx;

		if (!pSFX->Init(&bcs)) return;
		
		pSFX->CreateObject(g_pLTClient);
		if (!pSFX->GetObject()) return;

		HOBJECT hChar = m_CharSFX.GetObject();
		if (!hChar) return;
		if (g_pModelLT->GetSocket(hChar, pAttach->pszSocket, m_aAttachment[m_nNumAttachments].socket) != LT_OK)
			return;


		g_pInterfaceMgr->AddInterfaceSFX(pSFX, IFX_ATTACH);
		m_nNumAttachments++;


	}
}

void CBaseFolder::UpdateHelpText()
{
	CLTGUICtrl *pCtrl = GetSelectedControl();
    uint32 dwID = 0;
	if (pCtrl)
		dwID = pCtrl->GetHelpID();

	if (dwID != m_dwCurrHelpID)
	{
		m_dwCurrHelpID = dwID;

		const float fHS = HelpScale();
		int nWidth = (int)((m_HelpRect.right - m_HelpRect.left) * fHS);
		int nHeight = (int)((m_HelpRect.bottom - m_HelpRect.top) * fHS);
        LTRect rect(0,0,nWidth,nHeight);
        g_pLTClient->FillRect(m_hHelpSurf,&rect,kBlack);

		if (m_dwCurrHelpID)
		{
			HSTRING hHelpTxt = GetHelpString(m_dwCurrHelpID,m_nSelection);

            GetHelpFont()->DrawFormat(hHelpTxt,m_hHelpSurf,0,0,(uint32)nWidth,kWhite);
			g_pLTClient->OptimizeSurface(m_hHelpSurf,kBlack);
            g_pLTClient->FreeString(hHelpTxt);
		}
	}
}

