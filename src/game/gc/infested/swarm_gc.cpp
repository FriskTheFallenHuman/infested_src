//========= Copyright 1996-2005, Valve Corporation, All rights reserved. ============//
//
// Purpose: 
//
// $NoKeywords: $
//=============================================================================//
#include "cbase.h"
#include "swarm_gc.h"
#include "tier1/interface.h"
#include "infested/swarm_gcmessages.h"
#include "gcsdk/sqlaccess/schemaupdate.h"
#include "filesystem.h"
#include "tier1/tier1.h"
#include "tier2/tier2.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

using namespace GCSDK;

extern void InitGCSwarmMessageTypes();


CGCSwarm g_GCSwarm;
EXPOSE_SINGLE_INTERFACE_GLOBALVAR( CGCSwarm, IGameCoordinator, GAMECOORDINATOR_INTERFACE_VERSION, g_GCSwarm );

CGCSwarm *GGCSwarm()
{
	return &g_GCSwarm;
}


CGCSwarm::CGCSwarm( ) 
: m_kvAchievementConfig( "achievementconfig" )
{
}


CGCSwarm::~CGCSwarm()
{
}


//-----------------------------------------------------------------------------
// Purpose: Performs initialization of stuff that the game-specific GC needs to
//			init
//-----------------------------------------------------------------------------
bool CGCSwarm::OnInit()
{
	InitGCSwarmMessageTypes();

	if( !Base::OnInit() )
		return false;

	// read the achievement config file
	if ( !m_kvAchievementConfig->LoadFromFile( g_pFullFileSystem, "achievementconfig.vdf", "CONFIG" ) )
	{
		EmitError( SPEW_GC, "Unable to load cross-game achievement config file \"achievementconfig.vdf\"\n" );
		return false;
	}

	SWARM_GCSCHEMA::GenerateIntrinsicSQLSchema( GSchemaFull() );

	
	CJobUpdateSchema *pUpdateJob = new CJobUpdateSchema( this, SWARM_GCSCHEMA::ITABLE_STATS_BEGIN );
	pUpdateJob->StartJob( NULL );

	return true;
}


//-----------------------------------------------------------------------------
// Purpose: Final step before the DLL is unloaded
//-----------------------------------------------------------------------------
void CGCSwarm::OnUninit( )
{
	Base::OnUninit();
}


//-----------------------------------------------------------------------------
// Purpose: Called every frame. Mostly updates times and pulses the job manager
//-----------------------------------------------------------------------------
bool CGCSwarm::OnMainLoopOncePerFrame( CLimitTimer &limitTimer )
{
	bool bRet = CGCGameBase::OnMainLoopOncePerFrame( limitTimer );

	return bRet;
}


//-----------------------------------------------------------------------------
// Purpose: Perform any post-SQL startup work
//-----------------------------------------------------------------------------
bool CGCSwarm::BYieldingFinishStartup()
{
	if ( !Base::BYieldingFinishStartup() )
		return false;

	return BYieldingLoadStats( GetAppID() );
}


//-----------------------------------------------------------------------------
// Purpose: Loads all Swarm shared objects into the cache
//-----------------------------------------------------------------------------
bool CGCSwarm::BYieldingLoadSOCache( CGCSharedObjectCache *pSOCache )
{
	// Game servers don't have anything in their caches.
	if( !pSOCache->GetOwner().BIndividualAccount() )
		return true;

	/*
	uint32 unAccountID = pSOCache->GetOwner().GetAccountID();

	// Create the column for the hero win/loss data for the SOCache.
	static const CColumnSet csHeroStandings = CSET_3_COL( CSchGameHeroStandings, k_iField_unHeroID, k_iField_unWins, k_iField_unLosses );

	// Build the query. We only need to do that once.
	static CFmtStr1024 sLoadQuery;
	if ( sLoadQuery.Length() == 0 )
	{
		sLoadQuery.Append( 
		"DECLARE @AccountID int "
		"SET @AccountID = ? " );

		CFmtStr1024 sStatement;

		// Load the hero data record(s) for this user - Table(0).
		BuildSelectStatementText( &sStatement, csHeroStandings );
		sStatement.Append( " WHERE AccountID = @AccountID " );
		sLoadQuery.Append( sStatement );

		// Load the hero data record(s) for this user - Table(0).
		BuildSelectStatementText( &sStatement, CSET_FULL( CSchGameAccountClient ) );
		sStatement.Append( " WHERE AccountID = @AccountID " );
		sLoadQuery.Append( sStatement );
	}

	// Load the cache from SQL.
	CSQLAccess sqlAccess;
	sqlAccess.AddBindParam( unAccountID );
	if( !sqlAccess.BYieldingExecute( "CGCSwarm::BYieldingLoadSOCache", sLoadQuery ) )
		return false;

	// Did we get the number of results we expect?
	if ( sqlAccess.GetResultSetCount() != 2 )
		return false;

	// Ensure space for the population of the cache.
	uint32 nRecordCount = sqlAccess.GetResultSetRowCount( 0 );
	pSOCache->GetTypeCache( CSwarmHeroStandings::k_iTable, true )->EnsureCapacity( nRecordCount );

	// Get the hero data from the result and add them to the cache.
	for ( uint32 iRecord = 0; iRecord < nRecordCount; ++iRecord )
	{
		// Create a new hero data object.
		CSwarmHeroStandings *pHeroData = new CSwarmHeroStandings( unAccountID );
		if ( !pHeroData )
		{
//			Debug message!
			return false;
		}

		// Get the current record data and copy it.
		CSQLRecord recCurrent = sqlAccess.GetResultRecord( 0, iRecord );
		recCurrent.BWriteToRecord( &pHeroData->Obj(), csHeroStandings );

		pSOCache->AddObject( pHeroData );
	}

	// Load the player summary.
	if ( !pSOCache->BYieldingLoadSchSingleton<CSwarmGameAccountClient>( sqlAccess.GetResults()->GetResultSet( 1 ), CSET_FULL( CSchGameAccountClient ), CSwarmGameAccountClient( unAccountID ) ) )
		return false;

	*/

	return true;
}


void CGCSwarm::YieldingSessionStartPlaying( CGCUserSession *pSession )
{
	CGCBase::YieldingSessionStartPlaying( pSession );
//	EmitInfo( SPEW_GC, 3, 3, "SessionStartPlaying(%s)\n", pSession->GetSteamID().Render() );
	
	// subscribe the owner of the cache to its own cache
	pSession->GetSOCache()->AddSubscriber( pSession->GetSteamID() );
}


void CGCSwarm::YieldingSessionStopPlaying( CGCUserSession *pSession )
{
	CGCBase::YieldingSessionStopPlaying( pSession );
//	EmitInfo( SPEW_GC, 3, 3, "SessionStopPlaying(%s)\n", pSession->GetSteamID().Render() );
	pSession->GetSOCache()->RemoveSubscriber( pSession->GetSteamID() );
}


void CGCSwarm::YieldingSessionStartServer( CGCGSSession *pSession )
{
	CGCBase::YieldingSessionStartServer( pSession );
//	EmitInfo( SPEW_GC, 3, 3, "SessionStartServer(%s)\n", pSession->GetSteamID().Render() );
}


void CGCSwarm::YieldingSessionStopServer( CGCGSSession *pSession )
{
	CGCBase::YieldingSessionStopServer( pSession );
	//	EmitInfo( SPEW_GC, 3, 3, "SessionStopServer(%s)\n", pSession->GetSteamID().Render() );
	RemoveSOCache( pSession->GetSteamID() );
	pSession->RemoveSOCache();
}


//-----------------------------------------------------------------------------
// Purpose: 
// Input  :  - 
//-----------------------------------------------------------------------------
void CGCSwarm::YieldingPreTestSetup()
{
	CSQLAccess sqlAccess;
	for ( int iTable = SWARM_GCSCHEMA::ITABLE_STATS_BEGIN - 1; iTable >= 0; iTable-- )
	{
		CSchema &refSchema = GCSDK::GSchemaFull().GetSchema( iTable );

		// And it's policy is to wipe ...
		if ( refSchema.GetTestWipePolicy() != GCSDK::k_EWipePolicyPreserveAlways )
		{
			// Wipe the table.
			bool bSuccess = sqlAccess.BYieldingWipeTable( iTable );
			Assert( bSuccess );

			EmitInfo( SPEW_GC, 4, 4, "Wiping table %s ... %s\n", refSchema.GetPchName(), bSuccess ? "successful" : "failed" );
		}
	}
}


//-----------------------------------------------------------------------------
// Purpose: Creates a Swarm-specific subclass of CGCUserSession so it can store
//			extra stuff.
// Input  : steamID - the user to create a session for
//			pSOCache - the shared object cache of that user
//-----------------------------------------------------------------------------
CGCUserSession *CGCSwarm::CreateUserSession( const CSteamID & steamID, CGCSharedObjectCache *pSOCache ) const
{
	CSwarmUserSession *pSession = new CSwarmUserSession( steamID, pSOCache );
	if ( !pSession->BInit() )
	{
		delete pSession;
		return NULL;
	}
	else
	{
		return pSession;
	}
}


//-----------------------------------------------------------------------------
// Purpose: Creates a Swarm-specific subclass of CGCUserSession so it can store
//			extra stuff.
// Input  : steamID - the user to create a session for
//			pSOCache - the shared object cache of that user
//-----------------------------------------------------------------------------
CGCGSSession *CGCSwarm::CreateGSSession( const CSteamID & steamID, CGCSharedObjectCache *pSOCache, uint32 unServerAddr, uint16 usServerPort ) const
{
	return new CSwarmGSSession( steamID, pSOCache, unServerAddr, usServerPort );
}

//-----------------------------------------------------------------------------
// Purpose: Reloads the stats and achievements schema after Steam refreshes app metadata.
//-----------------------------------------------------------------------------
bool CGCSwarmJobAppInfoUpdated::BYieldingRunGCJob()
{
	return m_pGCSwarm->BYieldingLoadStats( m_pGCSwarm->GetAppID(), true );
}

GC_REG_JOB( CGCSwarm, CGCSwarmJobAppInfoUpdated, "CGCSwarmJobAppInfoUpdated", k_EGCMsgAppInfoUpdated, k_EServerTypeGC );