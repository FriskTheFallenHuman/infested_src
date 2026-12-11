//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: 
//
//=============================================================================

#include "mdllib_common.h"
#include "tier0/dbg.h"

//-----------------------------------------------------------------------------
// Global instance
//-----------------------------------------------------------------------------
static CMdlLib g_MdlLib;
EXPOSE_SINGLE_INTERFACE_GLOBALVAR( CMdlLib, IMdlLib, MDLLIB_INTERFACE_VERSION, g_MdlLib );




//-----------------------------------------------------------------------------
// Destructor
//-----------------------------------------------------------------------------
CMdlLib::~CMdlLib()
{
}


//-----------------------------------------------------------------------------
// Connect, disconnect
//-----------------------------------------------------------------------------
bool CMdlLib::Connect( CreateInterfaceFn factory )
{
// 	g_pFileSystem = (IFileSystem*)factory( FILESYSTEM_INTERFACE_VERSION, NULL );
// 	return ( g_pFileSystem != NULL );
	return true;
}

void CMdlLib::Disconnect()
{
//	g_pFileSystem = NULL;
	return;
}


//-----------------------------------------------------------------------------
// Purpose: Startup
//-----------------------------------------------------------------------------
InitReturnVal_t CMdlLib::Init()
{
	return INIT_OK;
}


//-----------------------------------------------------------------------------
// Purpose: Cleanup
//-----------------------------------------------------------------------------
void CMdlLib::Shutdown()
{
	return;
}

//-----------------------------------------------------------------------------
// Query interface
//-----------------------------------------------------------------------------
void *CMdlLib::QueryInterface( const char *pInterfaceName )
{
	return Sys_GetFactoryThis()( pInterfaceName, NULL );
}



// PS3 model preparation needs to emit the EDGE DMA input stream described by
// vertexFileHeader_t::ps3edgeDmaInputDesc. The required EDGE SDK serializer is
// not included in this source tree, so do not modify any input buffers or claim
// success until that implementation is available.
bool CMdlLib::PrepareModelForPs3( CUtlBuffer &, CUtlBuffer &, CUtlBuffer &, IMdlStripInfo ** )
{
	DevWarning( 1, "mdllib: PrepareModelForPs3 requires the PS3 EDGE DMA input serializer from the PS3 SDK.\n" );
	return false;
}
