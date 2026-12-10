#include "CegClientWrapper.h"

#if defined( CLIENT_DLL ) || defined( GAME_DLL )	// shared
#include "cbase.h"									// prerequisite for more than one of the below headers
#endif // defined CLIENT_DLL or GAME_DLL

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#if defined( CLIENT_DLL ) || defined( GAME_DLL )	// shared
void Init_GCVs()
{
}
#endif // defined CLIENT_DLL or GAME_DLL
