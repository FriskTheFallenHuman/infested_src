#include "tier0/platform.h"
#include "tier1/utlstring.h"
#include "cdll_int.h"
#include "puzzlemaker.h"

#include "tier0/memdbgon.h"

class CPuzzleMakerStub : public IPuzzleMaker
{
public:
	CPuzzleMakerStub() {}
	virtual ~CPuzzleMakerStub() {}

public: // IPuzzleMaker
	// 'AppSystem lite' Connect function, to set up global interface pointers for the PuzzleMaker DLL:
	virtual void Connect(	IFileSystem *_g_pFullFileSystem, IVEngineClient *_engine, IMaterialSystem *_materials, CGlobalVarsBase *_gpGlobals,
							IMDLCache *_g_pMDLCache, IVModelInfoClient *_modelinfo, IVModelRender *_modelrender, IStudioRender *_g_pStudioRender,
							vgui::ISurface *_g_pVGuiSurface, vgui::IInput *_g_pVGuiInput, vgui::IVGUILocalize *_g_pVGuiLocalize,
							IProcessUtils *_g_pProcessUtils, ICvar *_g_pCVar, IGameEventManager2 *_g_pGameEventManager ) {}

	// Call this from the parent frame's 'ApplySchemeSettings' to set up the puzzlemaker's UI (fonts, etc)
	virtual void ApplySchemeSettings( vgui::IScheme *pScheme ) {}

	// Show/hide the puzzlemaker
	virtual void Show(bool bShow) {};

	// Returns FALSE if the puzzlemaker is fully inactive (invisible), otherwise TRUE
	virtual bool IsVisible( void ) { return false; }

	// Update state once per frame (only render the puzzlemaker if this returns TRUE)
	virtual bool FrameUpdate( bool bIgnore = false ) { return false; }

	// Puzzlemaker render calls, in the order in which they should be called:
	//  1. Render the puzzlemaker's main 3D view (optionally with shadows)
	//  2. Render geometry to be highlighted with a screen-space glow outline
	//  3. Render the UI and localized UI text (call this from the parent frame's 'Paint')
	virtual void RenderPuzzleMaker( FlashlightState_t	*pFlashlight	= NULL,
									CTextureReference	*pDepthTexture	= NULL,
									CTextureReference	*pColorTexture	= NULL,
									VMatrix				*pWorldToShadow	= NULL) {}
	virtual void RenderPuzzleMakerGlow( void ) {}
	virtual void RenderPuzzleMakerUI( int xOrigin, int yOrigin ) {}

	// Should the main in-game world be rendered? (sometimes returns true even while the puzzlemaker is visible)
	virtual bool ShouldRenderWorld( void ) { return true; }

	// Call this after rendering the main in-game world, so the puzzlemaker can update the full-frame texture
	virtual void UpdateSnapshot( ITexture *pTexture ) {}

	// Get the parameters for the shadow camera (returns FALSE if no shadows desired):
	virtual bool GetDepthShadowState( FlashlightState_t &flashlightState ) { return false; }

	// Input-handling
	virtual void OnKeyCodeTyped(		ButtonCode_t code ) {}
	virtual void OnKeyCodeReleased(		ButtonCode_t code ) {}
	virtual void OnMousePressed(		ButtonCode_t code ) {}
	virtual void OnMouseReleased(		ButtonCode_t code ) {}
	virtual void OnMouseDoublePressed(	ButtonCode_t code ) {}
	virtual void OnMouseWheeled(		int delta ) {}
	virtual void OnCursorMoved(			int x, int y ) {}

	// UI communication
	virtual void NewPuzzle( bool bFromGameMenu ) {}
	virtual void LoadPuzzle( const char *name ) {}
	virtual void SavePuzzle( bool bGenerateFileName ) {}
	virtual void CompilePuzzle( void ) {}
	virtual void CancelCompile( void ) {}
	virtual bool IsCompiling( void ) { return false; }
	virtual void SetActive( bool bActive ) {}
	virtual bool GetActive() const { return false; }
	virtual bool HasUnsavedChanges( void ) { return false; }
	virtual bool HasUncompiledChanges( void ) { return false; }
	virtual bool HasErrors( void ) { return false; }
	virtual bool IsOverLimits( void ) { return false; }
	virtual bool IsSaving( void ) { return false; }
	virtual void TakeScreenshotAsync( void(*pt2Callback)( const char * ), bool bUsePuzzleName, bool bAutoSave = false ) {}
	virtual const PuzzleFilesInfo_t& GetPuzzleInfo() const { static PuzzleFilesInfo_t dummyPuzzleFilesInfo; return dummyPuzzleFilesInfo; }
	virtual void SetPuzzleInfo( const PuzzleFilesInfo_t &publishInfo ) {}
	virtual bool CanShowInGameMenu( void ) { return true; }
	virtual void RestartSounds( void ) {}
	virtual void StopSounds( void ) {}
	virtual float GetCurrentCompileProgress( int *pnFailedErrorCode, CUtlString *pstrFailedProcess, PuzzleCompileSteps *peCompileStep ) { return 1.f; }
	virtual void GetTagsForCurrentPuzzle( CUtlVector< const char * > &vecTags ) {}
	virtual bool RequestQuitGame( PuzzleMakerQuitReason_t reason ) { return true; }
	virtual bool CanQuitGame( void ) { return true; }
	virtual void QuitGame( void ) {}

	// CBaseGameSystem hooks (should be called by a wrapper gamesystem)
	// NOTES: PostInit must happen after all other VGui initialization (i.e after InitGameSystems).
	//        Assets are loaded on entry to puzzlemaker mode and unloaded on exit to the main menu.
	virtual void PostInit( CPuzzleMakerFrame *pFrame ) {}
	virtual void LevelInitPreEntity( void ) {}
	virtual void LevelInitPostEntity( void ) {}
	virtual void LevelShutdownPostEntity( void ) {}
	virtual void Shutdown( void ) {}

	// Methods for development-only concommands (non-UI backdoors for Load/Save/Export/Compile/Publish):
	virtual void LoadPuzzle_Dev( const char *name ) {}
	virtual void SavePuzzle_Dev( const char *name ) {}
	virtual void ExportPuzzle_Dev( const char *name ) {}
	virtual void PublishPuzzle_Dev( void ) {}
	virtual void AutoSave_Dev( void ) {}

	virtual void UpdateSaveFileVersion( KeyValues *pKeyValues, const char* pFileName ) {}
	virtual bool IsInCoopSession( void ) { return false; }
};

// CPuzzleMakerStub Singleton
static CPuzzleMakerStub s_PuzzleMakerStub;
PUZZLEMAKER_EXPORT IPuzzleMaker* g_pPuzzleMaker = &s_PuzzleMakerStub;
