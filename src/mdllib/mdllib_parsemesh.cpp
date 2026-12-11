//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Parse an MDL/VVD/VTX model into the mdllib mesh representation.
//
//=============================================================================

#include "mdllib_common.h"

#include "studio.h"
#include "optimize.h"
#include "tier0/dbg.h"

#include <stddef.h>

namespace
{

template < typename T >
bool GetFileArray( const byte *pBase, size_t nFileSize, size_t nOffset, int nCount, const T *&pArray )
{
	pArray = NULL;

	if ( !pBase || nCount < 0 || nOffset > nFileSize )
		return false;

	const size_t nAvailableElements = ( nFileSize - nOffset ) / sizeof( T );
	if ( static_cast<size_t>( nCount ) > nAvailableElements )
		return false;

	pArray = reinterpret_cast< const T * >( pBase + nOffset );
	return true;
}

template < typename T >
bool GetRelativeArray( const byte *pBase, size_t nFileSize, const void *pParent, int nRelativeOffset, int nCount, const T *&pArray )
{
	pArray = NULL;

	if ( !pBase || !pParent || nRelativeOffset < 0 )
		return false;

	const byte *pParentBytes = reinterpret_cast< const byte * >( pParent );
	const ptrdiff_t nParentOffset = pParentBytes - pBase;
	if ( nParentOffset < 0 || static_cast<size_t>( nParentOffset ) > nFileSize )
		return false;

	const size_t nParent = static_cast<size_t>( nParentOffset );
	const size_t nRelative = static_cast<size_t>( nRelativeOffset );
	if ( nRelative > nFileSize - nParent )
		return false;

	return GetFileArray<T>( pBase, nFileSize, nParent + nRelative, nCount, pArray );
}

bool GetBufferData( const CUtlBuffer &buffer, const byte *&pData, size_t &nSize )
{
	pData = NULL;
	nSize = 0;

	const int nStart = buffer.TellGet();
	const int nEnd = buffer.TellPut();
	if ( !buffer.IsValid() || !buffer.Base() || nStart < 0 || nEnd < nStart )
		return false;

	pData = reinterpret_cast< const byte * >( buffer.Base() ) + nStart;
	nSize = static_cast<size_t>( nEnd - nStart );
	return true;
}

bool ParseFailure( const char *pReason )
{
	DevWarning( 1, "mdllib: ParseMdlMesh failed: %s\n", pReason );
	return false;
}

} // namespace


//----------------------------------------------------------------------------
// Parses all body parts, models and meshes at LOD 0. The VVD fixup table is
// applied first, then VTX strip-group indices are mapped through
// origMeshVertID into the model's flattened VVD vertex array.
//----------------------------------------------------------------------------
bool CMdlLib::ParseMdlMesh( CUtlBuffer &mdlBuffer, CUtlBuffer &vvdBuffer, CUtlBuffer &vtxBuffer, MdlLib::MdlMesh &mesh )
{
	const byte *pMdlData = NULL;
	const byte *pVvdData = NULL;
	const byte *pVtxData = NULL;
	size_t nMdlSize = 0;
	size_t nVvdSize = 0;
	size_t nVtxSize = 0;

	if ( !GetBufferData( mdlBuffer, pMdlData, nMdlSize ) ||
		 !GetBufferData( vvdBuffer, pVvdData, nVvdSize ) ||
		 !GetBufferData( vtxBuffer, pVtxData, nVtxSize ) )
	{
		return ParseFailure( "one or more input buffers are invalid" );
	}

	const studiohdr_t *pStudioHeader = NULL;
	if ( !GetFileArray< studiohdr_t >( pMdlData, nMdlSize, 0, 1, pStudioHeader ) )
		return ParseFailure( "MDL header is truncated" );

	// IDST is the little-endian studio header identifier.
	const int nStudioHeaderID = ( 'I' ) | ( 'D' << 8 ) | ( 'S' << 16 ) | ( 'T' << 24 );
	if ( pStudioHeader->id != nStudioHeaderID || pStudioHeader->version != STUDIO_VERSION )
		return ParseFailure( "MDL identifier or version is unsupported" );

	if ( pStudioHeader->length < static_cast<int>( sizeof( studiohdr_t ) ) ||
		 static_cast<size_t>( pStudioHeader->length ) > nMdlSize ||
		 pStudioHeader->numbodyparts < 0 )
	{
		return ParseFailure( "MDL length or body-part count is invalid" );
	}

	const size_t nValidatedMdlSize = static_cast<size_t>( pStudioHeader->length );
	const mstudiobodyparts_t *pMdlBodyParts = NULL;
	if ( !GetRelativeArray< mstudiobodyparts_t >(
			pMdlData, nValidatedMdlSize, pStudioHeader,
			pStudioHeader->bodypartindex, pStudioHeader->numbodyparts, pMdlBodyParts ) )
	{
		return ParseFailure( "MDL body-part table is outside the file" );
	}

	const vertexFileHeader_t *pVvdHeader = NULL;
	if ( !GetFileArray< vertexFileHeader_t >( pVvdData, nVvdSize, 0, 1, pVvdHeader ) )
		return ParseFailure( "VVD header is truncated" );

	if ( pVvdHeader->id != MODEL_VERTEX_FILE_ID ||
		 pVvdHeader->version != MODEL_VERTEX_FILE_VERSION ||
		 pVvdHeader->checksum != pStudioHeader->checksum )
	{
		return ParseFailure( "VVD identifier, version or checksum does not match the MDL" );
	}

	if ( pVvdHeader->numLODs <= 0 || pVvdHeader->numLODs > MAX_NUM_LODS ||
		 pVvdHeader->numFixups < 0 || pVvdHeader->numLODVertexes[ 0 ] < 0 )
	{
		return ParseFailure( "VVD LOD or fixup counts are invalid" );
	}

	const int nRootVertexCount = pVvdHeader->numLODVertexes[ 0 ];
	if ( nRootVertexCount > 0 && pVvdHeader->vertexDataStart < static_cast<int>( sizeof( vertexFileHeader_t ) ) )
		return ParseFailure( "VVD vertex-data offset is invalid" );

	const mstudiovertex_t *pRawVertices = NULL;
	if ( !GetRelativeArray< mstudiovertex_t >(
			pVvdData, nVvdSize, pVvdHeader,
			pVvdHeader->vertexDataStart, nRootVertexCount, pRawVertices ) )
	{
		return ParseFailure( "VVD vertex-data range is outside the file" );
	}

	// The root LOD uses every vertex. When fixups exist, concatenate their
	// source ranges in table order, as the engine and studiomdl do.
	CUtlVector< const mstudiovertex_t * > rootVertices;
	rootVertices.EnsureCapacity( nRootVertexCount );

	if ( pVvdHeader->numFixups > 0 )
	{
		if ( pVvdHeader->fixupTableStart < static_cast<int>( sizeof( vertexFileHeader_t ) ) )
			return ParseFailure( "VVD fixup-table offset is invalid" );

		const vertexFileFixup_t *pFixups = NULL;
		if ( !GetRelativeArray< vertexFileFixup_t >(
				pVvdData, nVvdSize, pVvdHeader,
				pVvdHeader->fixupTableStart, pVvdHeader->numFixups, pFixups ) )
		{
			return ParseFailure( "VVD fixup table is outside the file" );
		}

		long long nFixedVertexCount = 0;
		for ( int iFixup = 0; iFixup < pVvdHeader->numFixups; ++iFixup )
		{
			const vertexFileFixup_t &fixup = pFixups[ iFixup ];
			const long long nFixupEnd = static_cast<long long>( fixup.sourceVertexID ) + fixup.numVertexes;
			if ( fixup.lod < 0 || fixup.lod >= pVvdHeader->numLODs ||
				 fixup.sourceVertexID < 0 || fixup.numVertexes < 0 ||
				 nFixupEnd > nRootVertexCount )
			{
				return ParseFailure( "VVD fixup contains an invalid vertex range or LOD" );
			}

			nFixedVertexCount += fixup.numVertexes;
			if ( nFixedVertexCount > nRootVertexCount )
				return ParseFailure( "VVD fixups exceed the root-LOD vertex count" );
		}

		if ( nFixedVertexCount != nRootVertexCount )
			return ParseFailure( "VVD fixups do not cover the root-LOD vertex count" );

		for ( int iFixup = 0; iFixup < pVvdHeader->numFixups; ++iFixup )
		{
			const vertexFileFixup_t &fixup = pFixups[ iFixup ];
			for ( int iVertex = 0; iVertex < fixup.numVertexes; ++iVertex )
			{
				rootVertices.AddToTail( pRawVertices + fixup.sourceVertexID + iVertex );
			}
		}
	}
	else
	{
		for ( int iVertex = 0; iVertex < nRootVertexCount; ++iVertex )
			rootVertices.AddToTail( pRawVertices + iVertex );
	}

	const OptimizedModel::FileHeader_t *pVtxHeader = NULL;
	if ( !GetFileArray< OptimizedModel::FileHeader_t >( pVtxData, nVtxSize, 0, 1, pVtxHeader ) )
		return ParseFailure( "VTX header is truncated" );

	if ( pVtxHeader->version != OPTIMIZED_MODEL_FILE_VERSION ||
		 pVtxHeader->checkSum != pStudioHeader->checksum ||
		 pVtxHeader->numLODs <= 0 || pVtxHeader->numLODs > MAX_NUM_LODS ||
		 pVtxHeader->numBodyParts != pStudioHeader->numbodyparts )
	{
		return ParseFailure( "VTX version, checksum, LOD count or body-part count is invalid" );
	}

	const OptimizedModel::BodyPartHeader_t *pVtxBodyParts = NULL;
	if ( !GetRelativeArray< OptimizedModel::BodyPartHeader_t >(
			pVtxData, nVtxSize, pVtxHeader,
			pVtxHeader->bodyPartOffset, pVtxHeader->numBodyParts, pVtxBodyParts ) )
	{
		return ParseFailure( "VTX body-part table is outside the file" );
	}

	MdlLib::MdlMesh parsedMesh;
	parsedMesh.checksum = static_cast<unsigned long>( pStudioHeader->checksum );

	for ( int iBodyPart = 0; iBodyPart < pStudioHeader->numbodyparts; ++iBodyPart )
	{
		const mstudiobodyparts_t &mdlBodyPart = pMdlBodyParts[ iBodyPart ];
		const OptimizedModel::BodyPartHeader_t &vtxBodyPart = pVtxBodyParts[ iBodyPart ];

		if ( mdlBodyPart.nummodels < 0 || vtxBodyPart.numModels != mdlBodyPart.nummodels )
			return ParseFailure( "MDL and VTX model counts do not match" );

		const mstudiomodel_t *pMdlModels = NULL;
		if ( !GetRelativeArray< mstudiomodel_t >(
				pMdlData, nValidatedMdlSize, &mdlBodyPart,
				mdlBodyPart.modelindex, mdlBodyPart.nummodels, pMdlModels ) )
		{
			return ParseFailure( "MDL model table is outside the file" );
		}

		const OptimizedModel::ModelHeader_t *pVtxModels = NULL;
		if ( !GetRelativeArray< OptimizedModel::ModelHeader_t >(
				pVtxData, nVtxSize, &vtxBodyPart,
				vtxBodyPart.modelOffset, vtxBodyPart.numModels, pVtxModels ) )
		{
			return ParseFailure( "VTX model table is outside the file" );
		}

		for ( int iModel = 0; iModel < mdlBodyPart.nummodels; ++iModel )
		{
			const mstudiomodel_t *pMdlModel = &pMdlModels[ iModel ];
			const OptimizedModel::ModelHeader_t &vtxModel = pVtxModels[ iModel ];

			if ( pMdlModel->nummeshes < 0 ||
				 pMdlModel->numvertices < 0 ||
				 pMdlModel->vertexindex < 0 ||
				 ( pMdlModel->vertexindex % static_cast<int>( sizeof( mstudiovertex_t ) ) ) != 0 ||
				 vtxModel.numLODs <= 0 || vtxModel.numLODs > pVtxHeader->numLODs )
			{
				return ParseFailure( "MDL or VTX model vertex/LOD metadata is invalid" );
			}

			const size_t nModelVertexStart = static_cast<size_t>( pMdlModel->vertexindex ) / sizeof( mstudiovertex_t );
			if ( nModelVertexStart > static_cast<size_t>( nRootVertexCount ) ||
				 static_cast<size_t>( pMdlModel->numvertices ) > static_cast<size_t>( nRootVertexCount ) - nModelVertexStart )
			{
				return ParseFailure( "MDL model vertex range is outside the root VVD vertex pool" );
			}

			const mstudiomesh_t *pMdlMeshes = NULL;
			if ( !GetRelativeArray< mstudiomesh_t >(
					pMdlData, nValidatedMdlSize, pMdlModel,
					pMdlModel->meshindex, pMdlModel->nummeshes, pMdlMeshes ) )
			{
				return ParseFailure( "MDL mesh table is outside the file" );
			}

			const OptimizedModel::ModelLODHeader_t *pVtxLODs = NULL;
			if ( !GetRelativeArray< OptimizedModel::ModelLODHeader_t >(
					pVtxData, nVtxSize, &vtxModel,
					vtxModel.lodOffset, vtxModel.numLODs, pVtxLODs ) )
			{
				return ParseFailure( "VTX model LOD table is outside the file" );
			}

			const OptimizedModel::ModelLODHeader_t &vtxLOD0 = pVtxLODs[ 0 ];
			if ( vtxLOD0.numMeshes != pMdlModel->nummeshes || vtxLOD0.numMeshes < 0 )
				return ParseFailure( "MDL and VTX LOD 0 mesh counts do not match" );

			const OptimizedModel::MeshHeader_t *pVtxMeshes = NULL;
			if ( !GetRelativeArray< OptimizedModel::MeshHeader_t >(
					pVtxData, nVtxSize, &vtxLOD0,
					vtxLOD0.meshOffset, vtxLOD0.numMeshes, pVtxMeshes ) )
			{
				return ParseFailure( "VTX LOD 0 mesh table is outside the file" );
			}

			for ( int iMesh = 0; iMesh < pMdlModel->nummeshes; ++iMesh )
			{
				const mstudiomesh_t *pMdlMesh = &pMdlMeshes[ iMesh ];
				const OptimizedModel::MeshHeader_t &vtxMesh = pVtxMeshes[ iMesh ];

				if ( pMdlMesh->numvertices < 0 || pMdlMesh->vertexoffset < 0 ||
					 static_cast<long long>( pMdlMesh->vertexoffset ) + pMdlMesh->numvertices > pMdlModel->numvertices ||
					 vtxMesh.numStripGroups < 0 )
				{
					return ParseFailure( "MDL mesh vertex range or VTX strip-group count is invalid" );
				}

				const OptimizedModel::StripGroupHeader_t *pStripGroups = NULL;
				if ( !GetRelativeArray< OptimizedModel::StripGroupHeader_t >(
						pVtxData, nVtxSize, &vtxMesh,
						vtxMesh.stripGroupHeaderOffset, vtxMesh.numStripGroups, pStripGroups ) )
				{
					return ParseFailure( "VTX strip-group table is outside the file" );
				}

				const size_t nMeshVertexStart = nModelVertexStart + static_cast<size_t>( pMdlMesh->vertexoffset );

				for ( int iGroup = 0; iGroup < vtxMesh.numStripGroups; ++iGroup )
				{
					const OptimizedModel::StripGroupHeader_t &stripGroup = pStripGroups[ iGroup ];
					if ( stripGroup.numVerts < 0 || stripGroup.numIndices < 0 || stripGroup.numStrips < 0 )
						return ParseFailure( "VTX strip-group counts are invalid" );

					const OptimizedModel::Vertex_t *pGroupVertices = NULL;
					const unsigned short *pGroupIndices = NULL;
					const OptimizedModel::StripHeader_t *pStrips = NULL;

					if ( !GetRelativeArray< OptimizedModel::Vertex_t >(
								pVtxData, nVtxSize, &stripGroup,
								stripGroup.vertOffset, stripGroup.numVerts, pGroupVertices ) ||
						 !GetRelativeArray< unsigned short >(
								pVtxData, nVtxSize, &stripGroup,
								stripGroup.indexOffset, stripGroup.numIndices, pGroupIndices ) ||
						 !GetRelativeArray< OptimizedModel::StripHeader_t >(
								pVtxData, nVtxSize, &stripGroup,
								stripGroup.stripOffset, stripGroup.numStrips, pStrips ) )
					{
						return ParseFailure( "VTX strip-group vertex, index or strip data is outside the file" );
					}

					for ( int iStrip = 0; iStrip < stripGroup.numStrips; ++iStrip )
					{
						const OptimizedModel::StripHeader_t &strip = pStrips[ iStrip ];
						const long long nIndexEnd = static_cast<long long>( strip.indexOffset ) + strip.numIndices;
						const long long nVertexEnd = static_cast<long long>( strip.vertOffset ) + strip.numVerts;

						if ( strip.indexOffset < 0 || strip.numIndices < 0 ||
							 nIndexEnd > stripGroup.numIndices ||
							 strip.vertOffset < 0 || strip.numVerts < 0 ||
							 nVertexEnd > stripGroup.numVerts )
						{
							return ParseFailure( "VTX strip index or vertex range is invalid" );
						}

						if ( ( strip.flags & OptimizedModel::STRIP_IS_TRILIST ) == 0 ||
							 ( strip.flags & ( OptimizedModel::STRIP_IS_QUADLIST_REG | OptimizedModel::STRIP_IS_QUADLIST_EXTRA ) ) != 0 )
						{
							return ParseFailure( "VTX contains subdivision quad strips that cannot be represented as a triangle index list" );
						}

						if ( ( strip.numIndices % 3 ) != 0 )
							return ParseFailure( "VTX triangle-list index count is not divisible by three" );

						for ( int iIndex = 0; iIndex < strip.numIndices; ++iIndex )
						{
							const unsigned int nGroupVertex = pGroupIndices[ strip.indexOffset + iIndex ];
							if ( nGroupVertex >= static_cast<unsigned int>( stripGroup.numVerts ) ||
								 nGroupVertex < static_cast<unsigned int>( strip.vertOffset ) ||
								 nGroupVertex >= static_cast<unsigned int>( strip.vertOffset + strip.numVerts ) )
							{
								return ParseFailure( "VTX index references a vertex outside its strip range" );
							}

							const unsigned int nMeshVertex = pGroupVertices[ nGroupVertex ].origMeshVertID;
							if ( nMeshVertex >= static_cast<unsigned int>( pMdlMesh->numvertices ) )
								return ParseFailure( "VTX vertex references outside its MDL mesh vertex range" );

							const size_t nGlobalVertex = nMeshVertexStart + nMeshVertex;
							if ( nGlobalVertex >= static_cast<size_t>( rootVertices.Count() ) )
								return ParseFailure( "VTX vertex resolves outside the root VVD vertex pool" );

							parsedMesh.ib.AddToTail( static_cast<unsigned int>( nGlobalVertex ) );
						}
					}
				}
			}
		}
	}

	parsedMesh.vb.EnsureCapacity( rootVertices.Count() );
	for ( int iVertex = 0; iVertex < rootVertices.Count(); ++iVertex )
	{
		const mstudiovertex_t &source = *rootVertices[ iVertex ];
		MdlLib::MdlVertex vertex;

		vertex.position[ 0 ] = source.m_vecPosition[ 0 ];
		vertex.position[ 1 ] = source.m_vecPosition[ 1 ];
		vertex.position[ 2 ] = source.m_vecPosition[ 2 ];

		vertex.normal[ 0 ] = source.m_vecNormal[ 0 ];
		vertex.normal[ 1 ] = source.m_vecNormal[ 1 ];
		vertex.normal[ 2 ] = source.m_vecNormal[ 2 ];

		vertex.texcoord[ 0 ] = source.m_vecTexCoord[ 0 ];
		vertex.texcoord[ 1 ] = source.m_vecTexCoord[ 1 ];

		parsedMesh.vb.AddToTail( vertex );
	}

	// Commit the result only after every file and every index has been validated.
	mesh.checksum = parsedMesh.checksum;
	mesh.vb.Purge();
	mesh.ib.Purge();
	mesh.vb.EnsureCapacity( parsedMesh.vb.Count() );
	mesh.ib.EnsureCapacity( parsedMesh.ib.Count() );

	for ( int i = 0; i < parsedMesh.vb.Count(); ++i )
		mesh.vb.AddToTail( parsedMesh.vb[ i ] );

	for ( int i = 0; i < parsedMesh.ib.Count(); ++i )
		mesh.ib.AddToTail( parsedMesh.ib[ i ] );

	return true;
}
