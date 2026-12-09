#ifndef SOURCE_APP_INFO_H
#define SOURCE_APP_INFO_H
#ifdef _WIN32
#pragma once
#endif

enum ESourceApp
{
	k_App_SDK_BASE = 0,
	k_App_INFESTED,
	k_App_MAX
};

const int GetAppSteamAppId( ESourceApp eSourceApp );
const char *GetAppModName( ESourceApp eSourceApp );
const char *GetAppFullName( ESourceApp eSourceApp );

#endif
