#include "retro_common.h"
#include "retro_memory.h"
#include "m68000_intf.h"
#include "z80_intf.h"

// Cheevos support
static void* pMainRamData = NULL;
static size_t nMainRamSize = 0;
static bool bMainRamFound = false;
static int nMemoryCount = 0;
static struct retro_memory_descriptor sMemoryDescriptors[10] = {};
static bool bMemoryMapFound = false;

bool bLibretroSupportsSavestateContext = false;

static int StateGetMainRamAcb(BurnArea *pba)
{
	if(!pba->szName)
		return 0;

	switch (BurnDrvGetHardwareCode() & HARDWARE_PUBLIC_MASK)
	{
		case HARDWARE_CAPCOM_CPS1:
		case HARDWARE_CAPCOM_CPS1_QSOUND:
		case HARDWARE_CAPCOM_CPS1_GENERIC:
		case HARDWARE_CAPCOM_CPSCHANGER:
		case HARDWARE_CAPCOM_CPS2:
			if (strcmp(pba->szName, "CpsRamFF") == 0) {
				pMainRamData = pba->Data;
				nMainRamSize = pba->nLen;
				bMainRamFound = true;
			}
			return 0;
		case HARDWARE_CAPCOM_CPS3:
			if (strcmp(pba->szName, "Main RAM") == 0) {
				pMainRamData = pba->Data;
				nMainRamSize = pba->nLen;
				bMainRamFound = true;
			}
			return 0;
		case HARDWARE_SNK_NEOCD:
			if ((strcmp(pba->szName, "68K program RAM") == 0)) {
				sMemoryDescriptors[nMemoryCount].flags     = RETRO_MEMDESC_SYSTEM_RAM;
				sMemoryDescriptors[nMemoryCount].ptr       = pba->Data;
				sMemoryDescriptors[nMemoryCount].start     = 0x00000000;
				sMemoryDescriptors[nMemoryCount].len       = pba->nLen;
				sMemoryDescriptors[nMemoryCount].select    = 0;
				sMemoryDescriptors[nMemoryCount].addrspace = pba->szName;
				bMemoryMapFound = true;
				nMemoryCount++;
			}
			if ((strcmp(pba->szName, "Memory card") == 0)) {
				sMemoryDescriptors[nMemoryCount].flags     = RETRO_MEMDESC_SAVE_RAM;
				sMemoryDescriptors[nMemoryCount].ptr       = pba->Data;
				sMemoryDescriptors[nMemoryCount].start     = 0x00800000;
				sMemoryDescriptors[nMemoryCount].len       = pba->nLen;
				sMemoryDescriptors[nMemoryCount].select    = 0;
				sMemoryDescriptors[nMemoryCount].addrspace = pba->szName;
				bMemoryMapFound = true;
				nMemoryCount++;
			}
			return 0;
		case HARDWARE_SNK_NEOGEO:
		case HARDWARE_IGS_PGM:
			if (strcmp(pba->szName, "68K RAM") == 0) {
				pMainRamData = pba->Data;
				nMainRamSize = pba->nLen;
				bMainRamFound = true;
			}
			return 0;
		case HARDWARE_PSIKYO:
			// Psikyo (psikyosh and psikyo4 uses "All RAM")
			if ((strcmp(pba->szName, "All RAM") == 0) || (strcmp(pba->szName, "68K RAM") == 0)) {
				pMainRamData = pba->Data;
				nMainRamSize = pba->nLen;
				bMainRamFound = true;
			}
			return 0;
		case HARDWARE_CAVE_68K_Z80:
		case HARDWARE_CAVE_68K_ONLY:
			// Cave (gaia driver uses "68K RAM")
			if ((strcmp(pba->szName, "RAM") == 0) || (strcmp(pba->szName, "68K RAM") == 0)) {
				pMainRamData = pba->Data;
				nMainRamSize = pba->nLen;
				bMainRamFound = true;
			}
			return 0;
		case HARDWARE_SEGA_MEGADRIVE:
			if ((strcmp(pba->szName, "RAM") == 0)) {
				sMemoryDescriptors[nMemoryCount].flags     = RETRO_MEMDESC_SYSTEM_RAM;
				sMemoryDescriptors[nMemoryCount].ptr       = pba->Data;
				sMemoryDescriptors[nMemoryCount].start     = 0x00FF0000;
				sMemoryDescriptors[nMemoryCount].len       = pba->nLen;
				sMemoryDescriptors[nMemoryCount].select    = 0;
				sMemoryDescriptors[nMemoryCount].addrspace = pba->szName;
				bMemoryMapFound = true;
				nMemoryCount++;
			}
			if ((strcmp(pba->szName, "NV RAM") == 0)) {
				sMemoryDescriptors[nMemoryCount].flags     = RETRO_MEMDESC_SAVE_RAM;
				sMemoryDescriptors[nMemoryCount].ptr       = pba->Data;
				sMemoryDescriptors[nMemoryCount].start     = 0x00000000;
				sMemoryDescriptors[nMemoryCount].len       = pba->nLen;
				sMemoryDescriptors[nMemoryCount].select    = 0;
				sMemoryDescriptors[nMemoryCount].addrspace = pba->szName;
				bMemoryMapFound = true;
				nMemoryCount++;
			}
			return 0;
		case HARDWARE_SEGA_MASTER_SYSTEM:
		case HARDWARE_SEGA_GAME_GEAR:
			if ((strcmp(pba->szName, "sms") == 0)) {
				pMainRamData = pba->Data;
				nMainRamSize = pba->nLen;
				bMainRamFound = true;
			}
			return 0;
		case HARDWARE_NES:
		case HARDWARE_FDS:
		case HARDWARE_NVS:
			if ((strcmp(pba->szName, "CPU Ram") == 0)) {
				sMemoryDescriptors[nMemoryCount].flags     = RETRO_MEMDESC_SYSTEM_RAM;
				sMemoryDescriptors[nMemoryCount].ptr       = pba->Data;
				sMemoryDescriptors[nMemoryCount].start     = 0x00000000;
				sMemoryDescriptors[nMemoryCount].len       = pba->nLen;
				sMemoryDescriptors[nMemoryCount].select    = 0;
				sMemoryDescriptors[nMemoryCount].addrspace = pba->szName;
				bMemoryMapFound = true;
				nMemoryCount++;
			}
			if ((strcmp(pba->szName, "Work Ram") == 0)) {
				sMemoryDescriptors[nMemoryCount].flags     = RETRO_MEMDESC_SYSTEM_RAM;
				sMemoryDescriptors[nMemoryCount].ptr       = pba->Data;
				sMemoryDescriptors[nMemoryCount].start     = 0x00006000;
				sMemoryDescriptors[nMemoryCount].len       = pba->nLen;
				sMemoryDescriptors[nMemoryCount].select    = 0;
				sMemoryDescriptors[nMemoryCount].addrspace = pba->szName;
				bMemoryMapFound = true;
				nMemoryCount++;
			}
			return 0;
		case HARDWARE_SNK_NGP:
		case HARDWARE_SNK_NGPC:
			if ((strcmp(pba->szName, "Main Ram") == 0)) {
				sMemoryDescriptors[nMemoryCount].flags     = RETRO_MEMDESC_SYSTEM_RAM;
				sMemoryDescriptors[nMemoryCount].ptr       = pba->Data;
				sMemoryDescriptors[nMemoryCount].start     = 0x00004000;
				sMemoryDescriptors[nMemoryCount].len       = pba->nLen;
				sMemoryDescriptors[nMemoryCount].select    = 0;
				sMemoryDescriptors[nMemoryCount].addrspace = pba->szName;
				bMemoryMapFound = true;
				nMemoryCount++;
			}
			if ((strcmp(pba->szName, "Shared Ram") == 0)) {
				sMemoryDescriptors[nMemoryCount].flags     = RETRO_MEMDESC_SYSTEM_RAM;
				sMemoryDescriptors[nMemoryCount].ptr       = pba->Data;
				sMemoryDescriptors[nMemoryCount].start     = 0x00007000;
				sMemoryDescriptors[nMemoryCount].len       = pba->nLen;
				sMemoryDescriptors[nMemoryCount].select    = 0;
				sMemoryDescriptors[nMemoryCount].addrspace = pba->szName;
				bMemoryMapFound = true;
				nMemoryCount++;
			}
			return 0;
		case HARDWARE_TOAPLAN_RAIZING:
			if ((strcmp(pba->szName, "All Ram") == 0) || (strcmp(pba->szName, "All RAM") == 0) || (strcmp(pba->szName, "RAM") == 0)) {
				pMainRamData = pba->Data;
				nMainRamSize = pba->nLen;
				bMainRamFound = true;
			}
			return 0;
		default:
			// For all other systems (?), main ram seems to be identified by either "All Ram" or "All RAM"
			if ((strcmp(pba->szName, "All Ram") == 0) || (strcmp(pba->szName, "All RAM") == 0)) {
				pMainRamData = pba->Data;
				nMainRamSize = pba->nLen;
				bMainRamFound = true;
			}
			return 0;
	}
}

void CheevosInit()
{
	INT32 nMin = 0;
	BurnAcb = StateGetMainRamAcb;
	BurnAreaScan(ACB_FULLSCAN, &nMin);
	if (bMainRamFound) {
		HandleMessage(RETRO_LOG_INFO, "[Cheevos] System RAM set to %p, size is %zu\n", pMainRamData, nMainRamSize);
	}
	if (bMemoryMapFound) {
		struct retro_memory_map sMemoryMap = {};
		sMemoryMap.descriptors = sMemoryDescriptors;
		sMemoryMap.num_descriptors = nMemoryCount;
		environ_cb(RETRO_ENVIRONMENT_SET_MEMORY_MAPS, &sMemoryMap);
	}
}

void CheevosExit()
{
	pMainRamData = NULL;
	nMainRamSize = 0;
	bMainRamFound = false;
	nMemoryCount = 0;
	memset(sMemoryDescriptors, 0, sizeof(sMemoryDescriptors));
	bMemoryMapFound = false;
}

void *retro_get_memory_data(unsigned id)
{
	return id == RETRO_MEMORY_SYSTEM_RAM ? pMainRamData : NULL;
}

size_t retro_get_memory_size(unsigned id)
{
	return id == RETRO_MEMORY_SYSTEM_RAM ? nMainRamSize : 0;
}

// game-transformer-harness: a private environment command (RETRO_ENVIRONMENT_PRIVATE, which
// libretro.h reserves for frontend/core-private extensions) hands the frontend a lookup of
// the driver's named state areas, the ones BurnAcb sees when a savestate is taken. The
// harness reads a board's buffered sprite list through it as a training label. A frontend
// that doesn't know the command answers false, and nothing else changes.
static const char* pszGthAreaName = NULL;
static const void* pGthAreaData = NULL;
static size_t nGthAreaSize = 0;
static INT32 nGthAreaMatches = 0;

static int GthAreaAcb(BurnArea *pba)
{
	if (pba->szName && strcmp(pba->szName, pszGthAreaName) == 0) {
		if (nGthAreaMatches == 0) {
			pGthAreaData = pba->Data;
			nGthAreaSize = pba->nLen;
		}
		nGthAreaMatches++;
	}
	return 0;
}

// Finds the area named `name`: false when no area or more than one has that name. The scan
// passes neither ACB_READ nor ACB_WRITE, as CheevosInit's does, so it copies nothing and
// changes no state. Areas whose data is allocated at driver init (as the sprite lists are)
// stay valid until the game is unloaded.
static bool GthGetArea(const char *name, const void **data, size_t *size)
{
	if (nBurnDrvActive == ~0U || name == NULL || data == NULL || size == NULL)
		return false;

	pszGthAreaName = name;
	pGthAreaData = NULL;
	nGthAreaSize = 0;
	nGthAreaMatches = 0;

	// Restore the callback, as retro_pgm2_cards.cpp does: a stray BurnAcb call mustn't
	// reach GthAreaAcb with no name to compare.
	INT32 (__cdecl *prev_burn_acb)(struct BurnArea*) = BurnAcb;
	INT32 nMin = 0;
	BurnAcb = GthAreaAcb;
	BurnAreaScan(ACB_FULLSCAN, &nMin);
	BurnAcb = prev_burn_acb;
	pszGthAreaName = NULL;

	if (nGthAreaMatches != 1)
		return false;
	*data = pGthAreaData;
	*size = nGthAreaSize;
	return true;
}

void GthAreaInit()
{
	struct gth_area_interface iface;
	iface.version = GTH_AREA_INTERFACE_VERSION;
	iface.get_area = GthGetArea;
	environ_cb(GTH_ENVIRONMENT_SET_AREA_INTERFACE, &iface);
}

// game-transformer-harness: a second private command hands the frontend named settings and
// counters, for what a core option doesn't fit: a tool turns them on for one run, they change no
// game and no savestate, and recordings don't list them. They are back at their defaults each
// time a game is loaded. Both functions answer false for a name they don't know, and
// set_control for a value out of range or a counter.
//
//   owner plane           1 keeps the Psikyo renderers' owner plane and offers its area, 0
//                         (default) does neither (psikyo.h); unknown on other boards
//   wait loops            0 runs the 68000's and the Z80's known wait loops, 1 (default) skips
//                         them, 2 runs them and compares with what the skip would have done
//   wait loops known      the 68000's loops known for the loaded program (counter)
//   wait loop skips       skips made, or compared when checking, since the load (counter)
//   wait loop passes      loop passes those skips stood for (counter)
//   wait loop mismatches  differences checking has found; the log says what (counter)
//   z80 wait loops known, z80 wait loop skips, z80 wait loop passes, z80 wait loop mismatches
//                         the same four for the Z80's loops (counters)
static bool GthGetControl(const char *name, int64_t *value)
{
	if (nBurnDrvActive == ~0U || name == NULL || value == NULL)
		return false;

	struct ZetWaitLoopStats zstats;
	ZetWaitLoopsGetStats(&zstats);

	if (strcmp(name, "wait loops") == 0) { *value = ZetWaitLoopsGetMode(); return true; }
	if (strcmp(name, "z80 wait loops known") == 0) { *value = zstats.nKnown; return true; }
	if (strcmp(name, "z80 wait loop skips") == 0) { *value = zstats.nSkips; return true; }
	if (strcmp(name, "z80 wait loop passes") == 0) { *value = zstats.nPasses; return true; }
	if (strcmp(name, "z80 wait loop mismatches") == 0) { *value = zstats.nMismatches; return true; }
#ifndef USE_CYCLONE	// another 68000, without the skip
	struct SekWaitLoopStats stats;
	SekWaitLoopsGetStats(&stats);

	if (strcmp(name, "wait loops known") == 0) { *value = stats.nKnown; return true; }
	if (strcmp(name, "wait loop skips") == 0) { *value = stats.nSkips; return true; }
	if (strcmp(name, "wait loop passes") == 0) { *value = stats.nPasses; return true; }
	if (strcmp(name, "wait loop mismatches") == 0) { *value = stats.nMismatches; return true; }
#endif
	if (strcmp(name, "owner plane") == 0 && BurnOwnerPlane) { *value = BurnOwnerPlane(-1); return true; }
	return false;
}

static bool GthSetControl(const char *name, int64_t value)
{
	if (nBurnDrvActive == ~0U || name == NULL)
		return false;

	// One setting for both CPUs: their modes have the same numbers
	if (strcmp(name, "wait loops") == 0) {
		if (value < ZET_WAIT_LOOPS_RUN || value > ZET_WAIT_LOOPS_CHECK)
			return false;
		ZetWaitLoopsSetMode((INT32)value);
#ifndef USE_CYCLONE
		SekWaitLoopsSetMode((INT32)value);
#endif
		return true;
	}
	if (strcmp(name, "owner plane") == 0 && BurnOwnerPlane && (value == 0 || value == 1)) {
		BurnOwnerPlane((INT32)value);
		return true;
	}
	return false;
}

void GthControlInit()
{
	ZetWaitLoopsSetMode(ZET_WAIT_LOOPS_SKIP);
#ifndef USE_CYCLONE
	SekWaitLoopsSetMode(SEK_WAIT_LOOPS_SKIP);
#endif

	struct gth_control_interface iface;
	iface.version = GTH_CONTROL_INTERFACE_VERSION;
	iface.get_control = GthGetControl;
	iface.set_control = GthSetControl;
	environ_cb(GTH_ENVIRONMENT_SET_CONTROL_INTERFACE, &iface);
}

// Savestates support
#define SS_CONTEXT_NUM 5
static UINT8 *pStateBuffer;
static UINT32 nStateLen[SS_CONTEXT_NUM];
static UINT32 nStateTmpLen[SS_CONTEXT_NUM];
static UINT32 nTempSize;
static bool bScanOk;
static int nSavestateContext = RETRO_SAVESTATE_CONTEXT_NORMAL;

static int StateWriteAcb(BurnArea *pba)
{
	nStateTmpLen[nSavestateContext] += pba->nLen;
	// size is bigger than the buffer we are writing to, abort
	if (nStateTmpLen[nSavestateContext] > nTempSize)
	{
		bScanOk = false;
		return 1;
	}
	memcpy(pStateBuffer, pba->Data, pba->nLen);
	pStateBuffer += pba->nLen;

	return 0;
}

static int StateReadAcb(BurnArea *pba)
{
	nStateTmpLen[nSavestateContext] += pba->nLen;
	// size is bigger than the buffer we are loading from, abort
	if (nStateTmpLen[nSavestateContext] > nTempSize)
	{
		bScanOk = false;
		return 1;
	}
	memcpy(pba->Data, pStateBuffer, pba->nLen);
	pStateBuffer += pba->nLen;

	return 0;
}

static int StateLenAcb(BurnArea *pba)
{
	nStateLen[nSavestateContext] += pba->nLen;
#ifdef FBNEO_DEBUG
	HandleMessage(RETRO_LOG_INFO, "state debug: name %s, len %d, total %d\n", pba->szName, pba->nLen, nStateLen[nSavestateContext]);
#endif

	return 0;
}

static INT32 LibretroAreaScan(INT32 nAction)
{
	nStateTmpLen[nSavestateContext] = 0;

	// The following value is sometimes used in game logic (xmen6p, ...),
	// and will lead to various issues if not handled properly.
	// On standalone, this value is stored in savestate files headers
	// (and has special logic in runahead feature ?).
	// Due to core's logic, this value is increased at each frame iteration,
	// including multiple iterations of the same frame through runahead,
	// but it needs to stay synced between multiple iterations of a given frame
	SCAN_VAR(nCurrentFrame);

	BurnAreaScan(nAction, 0);

	// We want to serialize this for single-instance runahead, otherwise the counter increases faster
	if (nAction & ACB_RUNAHEAD)
		SCAN_VAR(nDiagInputHoldCounter);

	return 0;
}

static void TweakScanFlags(INT32 &nAction)
{
	// note: due to the fact all hosts would require the same version of hiscore.dat to properly scan the same memory ranges,
	//       hiscores can't work reliably in a netplay environment, and we should never enable them in that context
	nSavestateContext = RETRO_SAVESTATE_CONTEXT_NORMAL;
	if (bLibretroSupportsSavestateContext)
	{
		environ_cb(RETRO_ENVIRONMENT_GET_SAVESTATE_CONTEXT, &nSavestateContext);
		// With RETRO_ENVIRONMENT_GET_SAVESTATE_CONTEXT, we can guess accurately
		switch (nSavestateContext)
		{
			case RETRO_SAVESTATE_CONTEXT_RUNAHEAD_SAME_INSTANCE:
				nAction |= ACB_RUNAHEAD;
				break;
			case RETRO_SAVESTATE_CONTEXT_RUNAHEAD_SAME_BINARY:
				nAction |= ACB_2RUNAHEAD;
				break;
			case RETRO_SAVESTATE_CONTEXT_ROLLBACK_NETPLAY:
				EnableHiscores = false;
				kNetGame = 1;
				nAction |= ACB_NET_OPT;
				break;
		}
	}
	else
	{
		// With RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE, we can't guess accurately, so let's use the safest tweaks (netplay)
		int nAudioVideoEnable = -1;
		environ_cb(RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE, &nAudioVideoEnable);
		kNetGame = nAudioVideoEnable & 4 ? 1 : 0;
		if (kNetGame == 1)
		{
			nSavestateContext = RETRO_SAVESTATE_CONTEXT_ROLLBACK_NETPLAY;
			EnableHiscores = false;
			nAction |= ACB_NET_OPT;
		}
	}
}

size_t retro_serialize_size()
{
	if (nBurnDrvActive == ~0U)
		return 0;

	// This is the size for retro_serialize, so it wants ACB_FULLSCAN | ACB_READ
	// retro_unserialize doesn't call this function
	INT32 nAction = ACB_FULLSCAN | ACB_READ;

	// Tweaking from context
	TweakScanFlags(nAction);

	// Compute size
	nStateLen[nSavestateContext] = 0;
	BurnAcb = StateLenAcb;
	LibretroAreaScan(nAction);

	return nStateLen[nSavestateContext];
}

bool retro_serialize(void *data, size_t size)
{
	if (nBurnDrvActive == ~0U)
		return true;

#if 0
	// Used to convert a standalone savestate we are loading into something usable by the libretro port
	char convert_save_path[MAX_PATH];
	snprintf_nowarn (convert_save_path, sizeof(convert_save_path), "%s%cfbneo%c%s.save", g_save_dir, PATH_DEFAULT_SLASH_C(), PATH_DEFAULT_SLASH_C(), BurnDrvGetTextA(DRV_NAME));
	BurnStateLoad(convert_save_path, 1, NULL);
#endif

	// We want ACB_FULLSCAN | ACB_READ for saving states
	INT32 nAction = ACB_FULLSCAN | ACB_READ;

	// Tweaking from context
	TweakScanFlags(nAction);

	BurnAcb = StateWriteAcb;
	pStateBuffer = (UINT8*)data;
	nTempSize = size;
	bScanOk = true;

	LibretroAreaScan(nAction);

	// return false if scan failed
	if (!bScanOk)
		return false;

	return true;
}

bool retro_unserialize(const void *data, size_t size)
{
	if (nBurnDrvActive == ~0U)
		return true;

	// We want ACB_FULLSCAN | ACB_WRITE for loading states
	INT32 nAction = ACB_FULLSCAN | ACB_WRITE;

	// Tweaking from context
	TweakScanFlags(nAction);

	BurnAcb = StateReadAcb;
	pStateBuffer = (UINT8*)data;
	nTempSize = size;
	bScanOk = true;

	LibretroAreaScan(nAction);

	// return false if scan failed
	if (!bScanOk)
		return false;

	// Some driver require to recalc palette after loading savestates
	BurnRecalcPal();

#if 0
	// Used to convert a libretro savestate we are loading into something usable by standalone
	char convert_save_path[MAX_PATH];
	snprintf_nowarn (convert_save_path, sizeof(convert_save_path), "%s%cfbneo%c%s.save", g_save_dir, PATH_DEFAULT_SLASH_C(), PATH_DEFAULT_SLASH_C(), BurnDrvGetTextA(DRV_NAME));
	BurnStateSave(convert_save_path, 1);
#endif

	return true;
}
