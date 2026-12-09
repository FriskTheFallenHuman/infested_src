//====== Copyright ©, Valve Corporation, All rights reserved. =======
//
// Purpose: Contains code for the TF2 promo item system
//
//=============================================================================
#include "cbase.h"

#include "econ_promos.h"
#include "filesystem.h"

#include "gcsdk/accountdetails.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

using namespace GCSDK;

// --------------------- CEconPromo ------------------------

// ------------------------------------------------------
// Purpose: Constructor
// ------------------------------------------------------
CEconPromo::CEconPromo()
: m_unItemsCreated( 0 )
{

}


// ------------------------------------------------------
// Purpose: destructor
// ------------------------------------------------------
CEconPromo::~CEconPromo()
{

}


// ------------------------------------------------------
// Purpose: Initializes the promo type from the provided
//			KeyValues block
// ------------------------------------------------------
bool CEconPromo::BParseKeyValues( KeyValues *pkvConfig, CEconItemSchema &pschema )
{
	KeyValues *pkvItemUploadData = pkvConfig->FindKey( "item", NULL );
	if( !pkvItemUploadData )
	{
		EmitError( SPEW_PROMO, "Unable to find an 'item' block for promo %s", pkvConfig->GetName() );
		return false;
	}

	CUtlVector< CUtlString > vecErrors;
	m_pItem = new CEconItem;
	if( !m_pItem->BDeserializeFromKV( pkvItemUploadData, pschema, &vecErrors, false ) )
	{
		EmitError( SPEW_PROMO, "Failed to parse 'item' block in promo %s", pkvConfig->GetName() );
		return false;
	}

	m_unKeyID = pkvConfig->GetInt( "webapi_key_id", 0 );
	m_unPromoID = Q_atoi( pkvConfig->GetName() );
	m_unMaxItems = pkvConfig->GetInt( "max_item_count", 0 );
	m_sName = pkvConfig->GetString( "name", "Unnamed" );
	m_unPromoIDToReplace = pkvConfig->GetInt( "promo_to_replace", 0 );
	m_bReplacementRequired = pkvConfig->GetInt( "replacement_required", 0 ) != 0;
	m_bGrantPremium = pkvConfig->GetInt( "grant_premium", 0 ) != 0;

	if ( pkvConfig->GetBool( "allow_free_accounts_to_trade", false ) )
	{
		m_pItem->SetFlag( kEconItemFlag_CanBeTradedByFreeAccounts );
	}

	m_lock.SetName( m_sName );

	return true;
}


// ------------------------------------------------------
// Purpose: Gives the lock to the current job. If the lock
//			is held by another job, wait until it's free
// ------------------------------------------------------
bool CEconPromo::BYieldingGetLock()
{
	// if the current job already has the lock, just return
	if( m_lock.GetJobLocking() == &GJobCur() )
		return true;

	return GJobCur().BYieldingAcquireLock( &m_lock );
}


// ------------------------------------------------------
// Purpose: Adds one to the item created count.  The current
//			job must have the promo lock before calling this
//			method
// ------------------------------------------------------
void CEconPromo::IncrementItemsCreated()
{
	AssertRunningJob();
	Assert( m_lock.GetJobLocking() == &GJobCur() );
	m_unItemsCreated++;
}


// ------------------------------------------------------
// Purpose: constructor
// ------------------------------------------------------
CEconPromoManager::CEconPromoManager()
: m_pFactory( NULL ), m_mapPromos( DefLessFunc( uint32 ) )
{

}

// ------------------------------------------------------
// Purpose: destructor
// ------------------------------------------------------
CEconPromoManager::~CEconPromoManager()
{
	FOR_EACH_MAP_FAST( m_mapPromos, nPromo )
	{
		delete m_mapPromos[nPromo];
	}
	m_mapPromos.Purge();
}

// ------------------------------------------------------
// Purpose: Reads the promos from disk and loads the current
//			count handed out in each promo from the DB.
// ------------------------------------------------------
bool CEconPromoManager::BYieldingInit( CEconItemFactory *pFactory )
{
	m_pFactory = pFactory;

	KeyValuesAD pkvPromos( "promos" );
	if ( !pkvPromos->LoadFromFile( g_pFullFileSystem, "scripts/items/unencrypted/promos.txt", "GAME" ) )
	{
		EmitError( SPEW_GC, "Unable to read the promos from promos.txt\n" );
		return false;
	}

	FOR_EACH_TRUE_SUBKEY( pkvPromos, pkvPromo )
	{
		CEconPromo *pPromo = new CEconPromo();
		if( !pPromo->BParseKeyValues( pkvPromo, m_pFactory->GetSchema() ) )
		{
			EmitError( SPEW_GC, "Failed to parse promo %s\n", pkvPromo->GetName() );
			delete pPromo;
			return false;
		}

		uint32 unPromoID = Q_atoi( pkvPromo->GetName() );
		m_mapPromos.Insert( unPromoID, pPromo );
	}

	const char *pchQuery = "SELECT PromoID, COUNT(*) "
		"FROM PromoItems "
		"GROUP BY PromoID ";

	CSQLAccess sqlAccess;
	if( !sqlAccess.BYieldingExecute( "LoadPromoTotals", pchQuery ) )
	{
		EmitError( SPEW_GC, "Unable to read promo counts\n" );
		return false;
	}

	FOR_EACH_SQL_RESULT( sqlAccess, 0, record )
	{
		uint16 usPromoID;
		uint32 unCount;

		record.BGetUint16Value( 0, &usPromoID );
		record.BGetUint32Value( 1, &unCount );

		CEconPromo *pPromo = FindPromo( usPromoID );
		if( !pPromo )
		{
			EmitWarning( SPEW_GC, LOG_ALWAYS, "DB had promo count for promo %d, which isn't in the file\n", usPromoID );
		}
		else
		{
			pPromo->SetItemsCreated( unCount );
		}
	}

	return true;
}

CEconPromo *CEconPromoManager::FindPromo( uint32 unPromoID )
{
	int nIndex = m_mapPromos.Find( unPromoID );
	if( m_mapPromos.IsValidIndex( nIndex ) )
		return m_mapPromos[nIndex];
	else
		return NULL;
}



// -----------------------------------------------------------------------------
// Purpose: Gets a summary the status of each promo
// -----------------------------------------------------------------------------
class CJobWG_GetPromoSummary : public CGCWGEconJob
{
public:
	CJobWG_GetPromoSummary( CGCEcon *pGC ) : CGCWGEconJob( pGC ) {}

	virtual bool BYieldingRunJobFromRequest( KeyValues *pkvRequest, KeyValues *pkvResponse );

private:
};


bool CJobWG_GetPromoSummary::BYieldingRunJobFromRequest( KeyValues *pkvRequest, KeyValues *pkvResponse )
{
	KeyValues *pkvPromos = pkvResponse->FindKey( "promos", true );

	CUtlMap< uint32, CEconPromo * > & mapPromos = GEconManager()->GetPromoManager().GetPromos();
	FOR_EACH_MAP( mapPromos, nPromo )
	{
		CEconPromo *pPromo = mapPromos[nPromo];

		KeyValues *pkvPromo = pkvPromos->CreateNewKey();
		pkvPromo->SetInt( "id", pPromo->GetPromoID() );
		pkvPromo->SetInt( "key_id", pPromo->GetKeyID() );
		pkvPromo->SetInt( "items_created", pPromo->GetItemsCreated() );
		pkvPromo->SetInt( "max_items", pPromo->GetMaxItems() );
		pkvPromo->SetString( "name", pPromo->GetName() );

		CEconItemDefinition *pDef = pPromo->GetItem() ? GEconManager()->GetItemSchema()->GetItemDefinition( pPromo->GetItem()->GetDefinitionIndex() ) : NULL;
		if ( pDef )
		{
			pkvPromo->SetString( "icon_url", pDef->GetIconURLSmall() );
			pkvPromo->SetString( "item_name", GGCEcon()->LocalizeToken( pDef->GetDefinitionName(), k_Lang_English ) );
		}
	}

	return true;
}

DECLARE_GCWG_JOB( CGCEcon, CJobWG_GetPromoSummary, "GetPromoSummary", k_EGCWebApiPriv_Support )
END_DECLARE_GCWG_JOB( CJobWG_GetPromoSummary);

//
// All APIs for item access
//
BEGIN_GCWEB_INTERFACE_BLOCK( ITFPromos )

DECLARE_GCWEBAPI_METHOD( "GrantItem", 1, k_EHTTPMethodPOST, "CTFGrantPromoItem", k_EWebApiPriv_Key )
	REQUIRED_GCWEBAPI_PARAM( "SteamID", k_EWebApiParamTypeUInt64, "The Steam ID to fetch items for" );
	REQUIRED_GCWEBAPI_PARAM( "PromoID", k_EWebApiParamTypeUInt32, "The promo ID to grant an item for" );
END_GCWEBAPI_METHOD()

DECLARE_GCWEBAPI_METHOD( "GetItemID", 1, k_EHTTPMethodGET, "CTFGetPromoItemID", k_EWebApiPriv_Key )
	REQUIRED_GCWEBAPI_PARAM( "SteamID", k_EWebApiParamTypeUInt64, "The Steam ID to fetch items for" );
	REQUIRED_GCWEBAPI_PARAM( "PromoID", k_EWebApiParamTypeUInt32, "The promo ID to grant an item for" );
END_GCWEBAPI_METHOD()

END_GCWEB_INTERFACE_BLOCK( ITFPromos )


//-----------------------------------------------------------------------------
// Purpose: WebAPI GrantItem handler class
//-----------------------------------------------------------------------------
class CTFGrantPromoItem : public CWebAPIJob
{
public:
	CTFGrantPromoItem( CGCEcon *pGC ) : m_pGCEcon( pGC ), CWebAPIJob( pGC ) {}
	virtual ~CTFGrantPromoItem() {}

	BEGIN_WEBAPI_JOB_VERSION_ADAPTERS( "ITFPromos", "GrantItem" )
		WEBAPI_JOB_VERSION_ADAPTER( 1, BYieldingHandleGrantItemV001 )
	END_WEBAPI_JOB_VERSION_ADAPTERS()

	bool BYieldingHandleGrantItemV001( CHTTPRequest *pHTTPRequest, CWebAPIResponse *pAPIResponse );

protected:
	CGCEcon *m_pGCEcon;
};


REG_WEBAPI_JOB( CGCEcon, CTFGrantPromoItem, "CTFGrantPromoItem", k_EServerTypeGC ) 


//-----------------------------------------------------------------------------
// Purpose: Handler for v001 of GrantItem
//-----------------------------------------------------------------------------
bool CTFGrantPromoItem::BYieldingHandleGrantItemV001( CHTTPRequest *pHTTPRequest, CWebAPIResponse *pAPIResponse )
{
	CSteamID steamID( pHTTPRequest->GetPOSTParamUInt64( "SteamID", 0 ) );
	if( !steamID.IsValid() )
	{
		pAPIResponse->SetStatusCode( k_EHTTPStatusCode404NotFound );
		return true;
	}

	uint32 unPromoID = pHTTPRequest->GetPOSTParamUInt32( "PromoID", 0 );
	CEconPromo *pPromo = GEconManager()->GetPromoManager().FindPromo( unPromoID );
	if( !pPromo )
	{
		EmitError( SPEW_PROMO, "Request attempted to use PromoID %d, which is invalid\n", unPromoID );
		pAPIResponse->SetStatusCode( k_EHTTPStatusCode404NotFound );
		return true;
	}

	if( m_webAPIKey.GetID() != pPromo->GetKeyID() )
	{
		EmitError( SPEW_PROMO, "Request attempted to use PromoID %d by key %d. Expecting key %d\n", unPromoID, m_webAPIKey.GetID(), pPromo->GetKeyID() );
		pAPIResponse->SetStatusCode( k_EHTTPStatusCode401Unauthorized );
		return true;
	}

	pAPIResponse->SetStatusCode( k_EHTTPStatusCode200OK );
	CWebAPIValues *pRoot = pAPIResponse->CreateRootValue( "result" );

	// get the promo lock so only one of these jobs can perform the 
	// following checks at a time
	if( !pPromo->BYieldingGetLock() )
	{
		pRoot->CreateChildObject( "status" )->SetInt32Value( k_EResultLockingFailed );
		pRoot->CreateChildObject( "statusDetail" )->SetStringValue( "Failed to acquire promo lock." );
		return true;
	}

	// if all the items have been given out, we're done
	if( pPromo->GetItemsCreated() >= pPromo->GetMaxItems() )
	{
		pRoot->CreateChildObject( "status" )->SetInt32Value( k_EResultLimitExceeded );
		pRoot->CreateChildObject( "statusDetail" )->SetStringValue( CFmtStr( "%d of %d items have been granted already", pPromo->GetItemsCreated(), pPromo->GetMaxItems() ) );
		return true;
	}

	CEconSharedObjectCache *pSOCache = m_pGCEcon->YieldingFindOrLoadEconSOCache( steamID );
	if( !pSOCache )
	{
		pRoot->CreateChildObject( "status" )->SetInt32Value( k_EResultFail );
		pRoot->CreateChildObject( "statusDetail" )->SetStringValue( "Unable to load account" );
		return true;
	}

	// do all our DB work in a transaction
	CSQLAccess sqlAccess;
	sqlAccess.BBeginTransaction( "Grant Promo Item" );

	// if the promo has a promo item to replace, find that item
	CEconItem *pReplacedItem = NULL;
	if( pPromo->GetPromoIDToReplace() )
	{
		CEconPromo *pPromoToReplace = GEconManager()->GetPromoManager().FindPromo( pPromo->GetPromoIDToReplace() );
		if( !pPromoToReplace )
		{
			pRoot->CreateChildObject( "status" )->SetInt32Value( k_EResultFail );
			pRoot->CreateChildObject( "statusDetail" )->SetStringValue( "Replacement Promo misconfigured" );
			return true;
		}
		
		CSharedObjectTypeCache *pTypeCache = pSOCache->GetTypeCache( CEconItem::k_nTypeID, true );
		for( uint32 i=0; i<pTypeCache->GetCount(); i++ )
		{
			CEconItem *pTestItem = (CEconItem *)pTypeCache->GetObject( i );
			if( pTestItem->GetDefinitionIndex() == pPromoToReplace->GetItem()->GetDefinitionIndex() )
			{
				pReplacedItem = pTestItem;
				break;
			}
		}

		if( !pReplacedItem )
		{
			if( pPromoToReplace->IsReplacementRequired() )
			{
				pRoot->CreateChildObject( "status" )->SetInt32Value( k_EResultFail );
				pRoot->CreateChildObject( "statusDetail" )->SetStringValue( "Item to replace not found" );
				return true;
			}
		}
		else
		{
			pReplacedItem->BYieldingAddRemoveToTransaction( sqlAccess );
			YieldingAddAuditRecord( &sqlAccess, pReplacedItem, steamID.GetAccountID(), k_EItemActionUpgradeThirdPartyPromo, pPromo->GetPromoID() );
		}
	}

	// make the item
	CEconItem *pItem = new CEconItem();
	if( !pItem )
	{
		pRoot->CreateChildObject( "status" )->SetInt32Value( k_EResultInvalidParam );
		pRoot->CreateChildObject( "statusDetail" )->SetStringValue( "Unable to create item" );
		return true;
	}
	*pItem = *pPromo->GetItem();
	pItem->SetItemID( GEconManager()->GetItemFactory().GetNextID() );
	pItem->SetAccountID( steamID.GetAccountID() );

	// if we have an item we're replacing, remember that item's fields
	if( pReplacedItem )
	{
		if( pReplacedItem->GetCustomName() )
			pItem->SetCustomName( pReplacedItem->GetCustomName() );
		if( pReplacedItem->GetCustomDesc() )
			pItem->SetCustomDesc( pReplacedItem->GetCustomDesc() );
		FOR_EACH_VEC( pReplacedItem->CustomAttributes(), nAttr )
		{
			const CEconItem::attribute_t & attr = pReplacedItem->CustomAttributes()[ nAttr ];
			pItem->AddOrSetCustomIntAttribute( attr.m_unDefinitionIndex, attr.m_value.asUint32 );
		}
	}

	// forget the SO cache. We don't have a lock on it, so it may or may not survive the yields below
	pSOCache = NULL;

	// record that this item came from a promo
	pItem->SetInventoryToken( GetUnacknowledgedPositionFor( UNACK_ITEM_PROMOTION ) );
	pItem->SetOrigin( kEconItemOrigin_ThirdPartyPromotion );

	// make this guy own it
	pItem->SetAccountID( steamID.GetAccountID() );

	if( !pItem->BYieldingAddInsertToTransaction( sqlAccess ) )
	{
		sqlAccess.RollbackTransaction();
		pRoot->CreateChildObject( "status" )->SetInt32Value( k_EResultFail );
		pRoot->CreateChildObject( "statusDetail" )->SetStringValue( "Unable to add item" );
		delete pItem;
		return true;
	}

	YieldingAddAuditRecord( &sqlAccess, pItem, steamID.GetAccountID(), k_EItemActionAwardThirdPartyPromo, pPromo->GetPromoID() );

	// add the promo record
	CSchPromoItems schPromoItem;
	schPromoItem.m_usPromoID = pPromo->GetPromoID();
	schPromoItem.m_ulItemID = pItem->GetItemID();
	sqlAccess.BYieldingInsertRecord( &schPromoItem );

	// commit the item and audit record
	if( !sqlAccess.BCommitTransaction() )
	{
		EmitError( SPEW_GC, "Failed to add item for %s for promo %d\n", steamID.Render(), pPromo->GetPromoID() );
		pRoot->CreateChildObject( "status" )->SetInt32Value( k_EResultFail );
		pRoot->CreateChildObject( "statusDetail" )->SetStringValue( "Unable to add item grant" );
		delete pItem;
		return false;
	}


	pRoot->CreateChildObject( "item_id" )->SetUInt64Value( pItem->GetItemID() );
	pRoot->CreateChildObject( "status" )->SetInt32Value( k_EResultOK );

	pPromo->IncrementItemsCreated();

	// after we're all done with the create work, grab the SOCache again so we
	// can add the item
	pSOCache = m_pGCEcon->YieldingFindOrLoadEconSOCache( steamID );
	if( pSOCache )
	{
		// if loading the cache fails for some reason we'll just load the new item
		// the next time the GC restarts (or the user is loaded from the DB.)
		ADDOBJECT( pSOCache, pItem );
		if( pReplacedItem )
		{
			pSOCache->BDestroyObject( *pReplacedItem, false );
		}

		// if we're supposed to set the account premium, do that too
		if( pSOCache->GetIsFreeAccount() && pPromo->ShouldGrantPremium() )
		{
			extern bool BYieldingAddAppropriateFreeSubscription( CGCBase *, const CSteamID& );
			BYieldingAddAppropriateFreeSubscription( m_pGCEcon, pSOCache->GetOwner() );
		}
	}

	return true;
}


//-----------------------------------------------------------------------------
// Purpose: WebAPI GetPlayerItems handler class
//-----------------------------------------------------------------------------
class CTFGetPromoItemID : public CWebAPIJob
{
public:
	CTFGetPromoItemID( CGCEcon *pGC ) : m_pGCEcon( pGC ), CWebAPIJob( pGC ) {}
	virtual ~CTFGetPromoItemID() {}

	BEGIN_WEBAPI_JOB_VERSION_ADAPTERS( "ITFPromos", "GetItemID" )
		WEBAPI_JOB_VERSION_ADAPTER( 1, BYieldingHandleGetItemIDV001 )
	END_WEBAPI_JOB_VERSION_ADAPTERS()

	bool BYieldingHandleGetItemIDV001( CHTTPRequest *pHTTPRequest, CWebAPIResponse *pAPIResponse );

protected:
	CGCEcon *m_pGCEcon;
};


REG_WEBAPI_JOB( CGCEcon, CTFGetPromoItemID, "CTFGetPromoItemID", k_EServerTypeGC ) 


//-----------------------------------------------------------------------------
// Purpose: Handler for v001 of GrantItem
//-----------------------------------------------------------------------------
bool CTFGetPromoItemID::BYieldingHandleGetItemIDV001( CHTTPRequest *pHTTPRequest, CWebAPIResponse *pAPIResponse )
{
	CSteamID steamID( pHTTPRequest->GetGETParamUInt64( "SteamID", 0 ) );
	if( !steamID.IsValid() )
	{
		pAPIResponse->SetStatusCode( k_EHTTPStatusCode404NotFound );
		return true;
	}

	uint32 unPromoID = pHTTPRequest->GetGETParamUInt32( "PromoID", 0 );
	CEconPromo *pPromo = GEconManager()->GetPromoManager().FindPromo( unPromoID );
	if( !pPromo )
	{
		EmitError( SPEW_PROMO, "Request attempted to use PromoID %d, which is invalid\n", unPromoID );
		pAPIResponse->SetStatusCode( k_EHTTPStatusCode404NotFound );
		return true;
	}

	if( m_webAPIKey.GetID() != pPromo->GetKeyID() )
	{
		EmitError( SPEW_PROMO, "Request attempted to use PromoID %d by key %d. Expecting key %d\n", unPromoID, m_webAPIKey.GetID(), pPromo->GetKeyID() );
		pAPIResponse->SetStatusCode( k_EHTTPStatusCode401Unauthorized );
		return true;
	}

	pAPIResponse->SetStatusCode( k_EHTTPStatusCode200OK );
	CWebAPIValues *pRoot = pAPIResponse->CreateRootValue( "result" );

	CSQLAccess sqlAccess;
	CSchItemAudit schAudit;
	schAudit.m_unOwnerID = steamID.ConvertToUint64();
	schAudit.m_eAction = k_EItemActionAwardThirdPartyPromo;
	schAudit.m_unData = pPromo->GetPromoID();

	static CColumnSet csRead = CSET_1_COL( CSchItemAudit, k_iField_ulItemID );
	static CColumnSet csWhere = CSET_3_COL( CSchItemAudit, k_iField_unOwnerID, k_iField_eAction, k_iField_unData );

	if( sqlAccess.BYieldingReadRecordWithWhereColumns( &schAudit, csRead, csWhere ) )
	{
		pRoot->CreateChildObject( "item_id" )->SetUInt64Value( schAudit.m_ulItemID );
	}
	else
	{
		pRoot->CreateChildObject( "item_id" )->SetUInt64Value( INVALID_ITEM_ID );

	}
	pRoot->CreateChildObject( "status" )->SetInt32Value( k_EResultOK );

	return true;
}