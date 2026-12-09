//====== Copyright � 1996-2004, Valve Corporation, All rights reserved. =======
//
// Purpose: languages definition
//
//=============================================================================

#include "sourceappinfo.h"
#include "tier0/dbg.h"

// NOTE: This has to be the last file included!
#include "tier0/memdbgon.h"


struct SourceAppInfo_t
{	
	char *m_pchFullName;
	char *m_pchModName;
	int m_nSteamAppId;
	ESourceApp m_ESourceApp;
};


static SourceAppInfo_t s_SteamAppInfo[] = 
{
	{	"Source SDK Base",				"sourcetest",	215,	k_App_SDK_BASE },
	{	"Infested",						"infested",		630,	k_App_INFESTED } ,
};


//-----------------------------------------------------------------------------
// Purpose: return the short string name used for this language by SteamUI
//-----------------------------------------------------------------------------
const char *GetAppFullName( ESourceApp eSourceApp )
{
	Assert( Q_ARRAYSIZE(s_SteamAppInfo) == k_App_MAX );
	if ( s_SteamAppInfo[ eSourceApp ].m_ESourceApp == eSourceApp )
	{
		return s_SteamAppInfo[ eSourceApp ].m_pchFullName;
	}

	Assert( !"enum ESourceApp order mismatched from AppInfo_t s_SteamAppInfo, fix it!" );
	return s_SteamAppInfo[0].m_pchFullName;
}

//-----------------------------------------------------------------------------
// Purpose: return the short string name used for this language by SteamUI
//-----------------------------------------------------------------------------
const char *GetAppModName( ESourceApp eSourceApp )
{
	Assert( Q_ARRAYSIZE(s_SteamAppInfo) == k_App_MAX );
	if ( s_SteamAppInfo[ eSourceApp ].m_ESourceApp == eSourceApp )
	{
		return s_SteamAppInfo[ eSourceApp ].m_pchModName;
	}

	Assert( !"enum ESourceApp order mismatched from AppInfo_t s_SteamAppInfo, fix it!" );
	return s_SteamAppInfo[0].m_pchModName;
}


//-----------------------------------------------------------------------------
// Purpose: return the short string name used for this language by SteamUI
//-----------------------------------------------------------------------------
const int GetAppSteamAppId( ESourceApp eSourceApp )
{
	Assert( Q_ARRAYSIZE(s_SteamAppInfo) == k_App_MAX );
	if ( s_SteamAppInfo[ eSourceApp ].m_ESourceApp == eSourceApp )
	{
		return s_SteamAppInfo[ eSourceApp ].m_nSteamAppId;
	}

	Assert( !"enum ESourceApp order mismatched from AppInfo_t s_SteamAppInfo, fix it!" );
	return s_SteamAppInfo[0].m_nSteamAppId;
}

