// Fast-forwarding a Z80's wait loops (included by z80_intf.cpp only)
//
// A sound CPU spends most of its time asking whether there is anything to do: a command from
// the main CPU, a flag of the sound chip. While it asks, nothing can change the answer:
// interrupts and commands arrive between Z80Execute() calls (timers end a call where they
// fire). So once one pass through the loop has left everything as it found it, all the passes
// left in this call do the same, and they can be replaced by taking their cycles off and
// advancing R, the one register every instruction moves. The last whole pass and the partial
// one after it always run normally, so the CPU stops on the same instruction, with the same
// cycle count and the same internal state as if every pass had run. This is
// m68000_waitloops.h's reasoning, for the Z80.
//
// "Everything as it found it" is checked for each skip, between two arrivals at the loop's head
// in one call:
//  - the CPU: all a savestate holds of it but R and the cycles left;
//  - memory: every page the CPU can write in place holds what it held (a pass may write, as
//    long as it writes what was there);
//  - the rest of the machine: no port or memory handler was called, but reads of the ports the
//    entry lists.
// A pass may be of any length and take any path, an interrupt handler included: with the same
// CPU, the same memory and the same answers from outside, the next pass can only do the same,
// in the same number of cycles. Two things can't be seen at run time, and an entry promises
// them:
//  - a listed port's read has no side effects and can't change within a call;
//  - no pass reads R (ld a,r: the bytes ED 5F), the one register that differs between passes.
//    A loop that branched on it could go another way in a pass that is skipped. Search the
//    program for those bytes before adding an entry.
// So entries are per game and per exact program: the driver's name, and the CRC-32 of the
// program as the CPU reads it. A CPU with a daisy chain isn't skipped: its devices hold
// interrupt state of their own.
//
// ZET_WAIT_LOOPS_CHECK tests the skip: it runs every pass, and compares what the skip would
// have left (the CPU, the cycle count, all writable memory) with what the passes did leave,
// and notes any handler they reach but the ports of the entry. Mismatches are logged and
// counted.

#define ZET_WAIT_LOOP_IO     2		// Ports a loop may read

struct ZetWaitLoop {
	UINT16 nHead;					// An instruction every pass starts with. No pass may read R
	INT32 nPorts[ZET_WAIT_LOOP_IO];	// Ports it reads (the address's low byte), or -1: the read must
									// have no side effects and can't change within a Z80Execute()
};

struct ZetWaitLoopSet {
	const char* szDriver;			// The driver's short name
	INT32 nCPU;
	UINT32 nProgramLen;				// Bytes of program from address 0, and their CRC-32
	UINT32 nProgramCRC;
	const struct ZetWaitLoop* pLoops;
	INT32 nLoops;
};

static const struct ZetWaitLoop GunbirdZetWaitLoops[] = {
	// The sound program's main loop, while the command queue is empty ($8002 = $8003) and $8001
	// is 0. The program has no ld a,r. It reads the YM2610's second status (port 6: the ADPCM channels that have reached
	// their end, which YM2610Read() only returns) and clears a byte for each bit that is set:
	//   $06a9: call $0633 / call $1f74 / ld a,($8001) / cp 0 / jp z,$06a9
	{ 0x06a9, { 0x06, -1 } },
};

static const struct ZetWaitLoop S1945ZetWaitLoops[] = {
	// The sound program's main loop, while the command queue is empty ($8002 = $8003) and $8001
	// is 0. Gunbird's, for a board with a YMF278B: here the second call returns at once, and a
	// pass reads no port. The program has no ld a,r:
	//   $03e7: call $035a / call $12b4 / ld a,($8001) / cp 0 / jp z,$03e7
	{ 0x03e7, { -1, -1 } },
};

static const struct ZetWaitLoopSet ZetWaitLoopSets[] = {
	{ "gunbird", 0, 0x8000, 0x28fc5633, GunbirdZetWaitLoops, sizeof(GunbirdZetWaitLoops) / sizeof(GunbirdZetWaitLoops[0]) },
	{ "s1945", 0, 0x8000, 0x0ba3e1ed, S1945ZetWaitLoops, sizeof(S1945ZetWaitLoops) / sizeof(S1945ZetWaitLoops[0]) },
};

static INT32 nZetWaitLoopMode = ZET_WAIT_LOOPS_SKIP;
static struct ZetWaitLoopStats ZetWaitLoopStatsNow;

// The active entries' set per CPU (NULL: none), their heads by the address's low byte, and the
// ports their passes may read
static const struct ZetWaitLoopSet* pZetWaitLoopSet[MAX_Z80];
static UINT8 ZetWaitLoopHeads[MAX_Z80][0x100];
static UINT8 ZetWaitLoopPorts[MAX_Z80][0x100];

// Set by every handler call but a read of such a port (z80_intf.cpp, where handlers are called)
static UINT8 bZetWaitLoopTouched;

// All of the CPU a savestate holds, but R and the cycles left in the call
#define ZET_WAIT_LOOP_KEY 30

static void ZetWaitLoopKey(const Z80_Regs* p, UINT32* pKey)
{
	const UINT32 nKey[ZET_WAIT_LOOP_KEY] = {
		p->prvpc.d, p->pc.d, p->sp.d, p->af.d, p->bc.d, p->de.d, p->hl.d, p->ix.d, p->iy.d,
		p->af2.d, p->bc2.d, p->de2.d, p->hl2.d, p->wz.d,
		p->r2, p->iff1, p->iff2, p->halt, p->im, p->i,
		p->nmi_state, p->nmi_pending, p->irq_state, p->vector, p->after_ei, p->after_retn,
		(UINT32)p->cycles_left, (UINT32)p->end_run, p->EA, (UINT32)p->hold_irq
	};

	memcpy(pKey, nKey, sizeof(nKey));
}

// The last arrival at a head in this Z80Execute()
static struct {
	const struct ZetWaitLoop* pLoop;
	INT32 nCycles;
	UINT8 nR;
	UINT32 nKey[ZET_WAIT_LOOP_KEY];
	UINT8* pRAM;					// The writable pages as they were then
	INT32 nRAMSize;
} ZetWaitLoopPass;

// Checking mode: what a skip would leave, until the passes get there
static struct {
	const struct ZetWaitLoop* pLoop;	// NULL: no check in progress
	INT32 nCycles;
	INT32 nPasses;
	UINT8 nR;
	UINT32 nKey[ZET_WAIT_LOOP_KEY];
	UINT8* pRAM;					// The writable pages as they are when the skip is made
	INT32 nRAMSize;
} ZetWaitLoopCheck;

static void ZetWaitLoopMismatch(const struct ZetWaitLoop* pLoop, const char* szWhat, UINT32 nExpected, UINT32 nFound)
{
	ZetWaitLoopStatsNow.nMismatches++;
	if (ZetWaitLoopStatsNow.nMismatches <= 20) {
		bprintf(PRINT_ERROR, _T("Z80 wait loop %04x: the skip gets the %hs wrong (%08x, the loop: %08x)\n"), pLoop->nHead, szWhat, nExpected, nFound);
	}
}

// Copies (pTo) or compares the open CPU's writable pages; returns their size, or for a
// difference the page's address with bit 31 set
static UINT32 ZetWaitLoopRAM(UINT8* pTo, const UINT8* pWith)
{
	UINT8** pMemMap = ZetCPUContext[nOpenedCPU]->pZetMemMap;
	UINT32 nSize = 0;

	for (UINT32 i = 0; i < 0x100; i++) {
		const UINT8* pPage = pMemMap[0x100 + i];
		if (pPage == NULL) continue;
		if (pTo) memcpy(pTo + nSize, pPage, 0x100);
		if (pWith && memcmp(pWith + nSize, pPage, 0x100)) return 0x80000000 | (i << 8);
		nSize += 0x100;
	}

	return nSize;
}

// Makes room for the writable pages; false if there is none
static bool ZetWaitLoopRoom(UINT8** ppRAM, INT32* pSize)
{
	const INT32 nSize = (INT32)ZetWaitLoopRAM(NULL, NULL);

	if (nSize != *pSize || *ppRAM == NULL) {
		free(*ppRAM);
		*ppRAM = (UINT8*)malloc(nSize ? nSize : 1);
		*pSize = *ppRAM ? nSize : 0;
	}

	return *ppRAM != NULL;
}

static void ZetWaitLoopCheckStart(const struct ZetWaitLoop* pLoop, INT32 nCycles, INT32 nPasses, UINT8 nR, const UINT32* pKey)
{
	if (!ZetWaitLoopRoom(&ZetWaitLoopCheck.pRAM, &ZetWaitLoopCheck.nRAMSize)) {
		ZetWaitLoopMismatch(pLoop, "memory (no room to check it)", 0, 0);
		return;
	}

	// The memory a skip would leave is today's
	ZetWaitLoopRAM(ZetWaitLoopCheck.pRAM, NULL);

	ZetWaitLoopCheck.pLoop = pLoop;
	ZetWaitLoopCheck.nCycles = nCycles;
	ZetWaitLoopCheck.nPasses = nPasses;
	ZetWaitLoopCheck.nR = nR;
	memcpy(ZetWaitLoopCheck.nKey, pKey, sizeof(ZetWaitLoopCheck.nKey));
	bZetWaitLoopTouched = 0;
}

// The passes have used the cycles the skip would have taken: compare
static void ZetWaitLoopCheckResult(UINT8 nR, const UINT32* pKey)
{
	const struct ZetWaitLoop* pLoop = ZetWaitLoopCheck.pLoop;

	ZetWaitLoopCheck.pLoop = NULL;
	ZetWaitLoopStatsNow.nSkips++;
	ZetWaitLoopStatsNow.nPasses += ZetWaitLoopCheck.nPasses;

	for (INT32 i = 0; i < ZET_WAIT_LOOP_KEY; i++) {
		if (pKey[i] != ZetWaitLoopCheck.nKey[i]) {
			ZetWaitLoopMismatch(pLoop, "CPU state", ZetWaitLoopCheck.nKey[i], pKey[i]);
		}
	}
	if (nR != ZetWaitLoopCheck.nR) {
		ZetWaitLoopMismatch(pLoop, "R register", ZetWaitLoopCheck.nR, nR);
	}
	const UINT32 nRAM = ZetWaitLoopRAM(NULL, ZetWaitLoopCheck.pRAM);
	if (nRAM & 0x80000000) {
		ZetWaitLoopMismatch(pLoop, "memory of a page", nRAM & 0x7fffffff, nRAM & 0x7fffffff);
	}
	if (bZetWaitLoopTouched) {
		ZetWaitLoopMismatch(pLoop, "I/O (a handler was called)", 0, 1);
	}
}

// Called by Z80ExecuteWaitLoops() before an instruction that may start a pass
static void ZetWaitLoopHead(unsigned int pc)
{
	const struct ZetWaitLoopSet* pSet = pZetWaitLoopSet[nOpenedCPU];
	const struct ZetWaitLoop* pLoop = NULL;

	for (INT32 i = 0; i < pSet->nLoops; i++) {
		if (pSet->pLoops[i].nHead == pc) {
			pLoop = &pSet->pLoops[i];
			break;
		}
	}
	if (pLoop == NULL) return;

	Z80_Regs Regs;
	UINT32 nKey[ZET_WAIT_LOOP_KEY];
	Z80GetContext(&Regs);
	ZetWaitLoopKey(&Regs, nKey);
	const INT32 nCycles = Regs.ICount;

	if (ZetWaitLoopCheck.pLoop) {
		if (ZetWaitLoopCheck.pLoop == pLoop && nCycles > ZetWaitLoopCheck.nCycles) return;
		if (ZetWaitLoopCheck.pLoop != pLoop || nCycles != ZetWaitLoopCheck.nCycles) {
			ZetWaitLoopMismatch(ZetWaitLoopCheck.pLoop, "cycle count", ZetWaitLoopCheck.nCycles, nCycles);
		}
		ZetWaitLoopCheckResult(Regs.r, nKey);
		ZetWaitLoopPass.pLoop = NULL;
		return;
	}

	// Since the last arrival in this call: the CPU is as it was, the memory it can write holds
	// what it held, and nothing else of the machine was asked or told anything
	const INT32 nPassCycles = ZetWaitLoopPass.nCycles - nCycles;
	const bool bRepeats = ZetWaitLoopPass.pLoop == pLoop
		&& nPassCycles > 0
		&& !bZetWaitLoopTouched
		&& Regs.daisy == NULL
		&& memcmp(ZetWaitLoopPass.nKey, nKey, sizeof(nKey)) == 0
		&& (INT32)ZetWaitLoopRAM(NULL, NULL) == ZetWaitLoopPass.nRAMSize
		&& ZetWaitLoopRAM(NULL, ZetWaitLoopPass.pRAM) == (UINT32)ZetWaitLoopPass.nRAMSize;
	const UINT8 nPassR = (UINT8)(Regs.r - ZetWaitLoopPass.nR);

	// All the whole passes that start with cycles left but the last one
	const INT32 nPasses = bRepeats ? (nCycles - 1) / nPassCycles - 1 : 0;

	if (nPasses <= 0) {
		// This arrival is what the next one is compared with
		ZetWaitLoopPass.pLoop = NULL;
		if (!ZetWaitLoopRoom(&ZetWaitLoopPass.pRAM, &ZetWaitLoopPass.nRAMSize)) return;
		ZetWaitLoopRAM(ZetWaitLoopPass.pRAM, NULL);
		ZetWaitLoopPass.pLoop = pLoop;
		ZetWaitLoopPass.nCycles = nCycles;
		ZetWaitLoopPass.nR = Regs.r;
		memcpy(ZetWaitLoopPass.nKey, nKey, sizeof(nKey));
		bZetWaitLoopTouched = 0;
		return;
	}

	// What the skip leaves, for the skip and for its check alike. R counts instructions in 8
	// bits here (the program sees 7), so it wraps as the passes do.
	const INT32 nSkipCycles = nPasses * nPassCycles;
	const UINT8 nR = (UINT8)(Regs.r + nPasses * nPassR);

	ZetWaitLoopPass.pLoop = NULL;

	if (nZetWaitLoopMode == ZET_WAIT_LOOPS_CHECK) {
		ZetWaitLoopCheckStart(pLoop, nCycles - nSkipCycles, nPasses, nR, nKey);
		return;
	}

	Z80WaitLoopSkip(nSkipCycles, nR);
	ZetWaitLoopStatsNow.nSkips++;
	ZetWaitLoopStatsNow.nPasses += nPasses;
}

static INT32 ZetWaitLoopExecute(INT32 nCycles)
{
	// Nothing carries over from the last Z80Execute(): an interrupt, another device or a loaded
	// state may have changed anything since
	ZetWaitLoopPass.pLoop = NULL;

	const INT32 nRet = Z80ExecuteWaitLoops(nCycles, ZetWaitLoopHeads[nOpenedCPU], ZetWaitLoopHead);

	if (ZetWaitLoopCheck.pLoop) {
		ZetWaitLoopMismatch(ZetWaitLoopCheck.pLoop, "end (the loop was left)", ZetWaitLoopCheck.nCycles, nCycles - nRet);
		ZetWaitLoopCheck.pLoop = NULL;
	}

	return nRet;
}

static UINT32 ZetWaitLoopCRC(UINT32 nCRC, UINT8 nByte)
{
	nCRC ^= nByte;
	for (INT32 j = 0; j < 8; j++) {
		nCRC = (nCRC >> 1) ^ ((nCRC & 1) ? 0xedb88320 : 0);
	}
	return nCRC;
}

// Finds the open CPU's entries. Called at its resets, when the program is loaded and mapped.
static void ZetWaitLoopFind()
{
	const char* szDriver = BurnDrvGetTextA(DRV_NAME);
	UINT8** pMemMap;

	// Some drivers reset with no CPU open
	if (nOpenedCPU < 0) return;

	pMemMap = ZetCPUContext[nOpenedCPU]->pZetMemMap;
	pZetWaitLoopSet[nOpenedCPU] = NULL;

	for (UINT32 i = 0; i < sizeof(ZetWaitLoopSets) / sizeof(ZetWaitLoopSets[0]); i++) {
		const struct ZetWaitLoopSet* pSet = &ZetWaitLoopSets[i];
		UINT32 nCRC = 0xffffffff;
		bool bMapped = true;

		if (szDriver == NULL || strcmp(szDriver, pSet->szDriver) || nOpenedCPU != pSet->nCPU) continue;

		for (UINT32 a = 0; a < pSet->nProgramLen && bMapped; a++) {
			const UINT8* pOp = pMemMap[0x200 | (a >> 8)];
			if (pOp == NULL) {
				bMapped = false;
			} else {
				nCRC = ZetWaitLoopCRC(nCRC, pOp[a & 0xff]);
			}
		}
		if (!bMapped) continue;
		if (~nCRC != pSet->nProgramCRC) {
			bprintf(PRINT_NORMAL, _T("Z80 wait loops: another program (CRC-32 %08x) than the one they are known for, so none are skipped\n"), ~nCRC);
			continue;
		}

		memset(ZetWaitLoopHeads[nOpenedCPU], 0, sizeof(ZetWaitLoopHeads[nOpenedCPU]));
		memset(ZetWaitLoopPorts[nOpenedCPU], 0, sizeof(ZetWaitLoopPorts[nOpenedCPU]));
		for (INT32 j = 0; j < pSet->nLoops; j++) {
			ZetWaitLoopHeads[nOpenedCPU][pSet->pLoops[j].nHead & 0xff] = 1;
			for (INT32 k = 0; k < ZET_WAIT_LOOP_IO; k++) {
				if (pSet->pLoops[j].nPorts[k] >= 0) ZetWaitLoopPorts[nOpenedCPU][pSet->pLoops[j].nPorts[k] & 0xff] = 1;
			}
		}
		pZetWaitLoopSet[nOpenedCPU] = pSet;
		return;
	}
}

static void ZetWaitLoopExit()
{
	memset(pZetWaitLoopSet, 0, sizeof(pZetWaitLoopSet));
	free(ZetWaitLoopCheck.pRAM);
	free(ZetWaitLoopPass.pRAM);
	memset(&ZetWaitLoopCheck, 0, sizeof(ZetWaitLoopCheck));
	memset(&ZetWaitLoopPass, 0, sizeof(ZetWaitLoopPass));
	memset(&ZetWaitLoopStatsNow, 0, sizeof(ZetWaitLoopStatsNow));
	nZetWaitLoopMode = ZET_WAIT_LOOPS_SKIP;
}

void ZetWaitLoopsSetMode(INT32 nMode)
{
	nZetWaitLoopMode = nMode;
}

INT32 ZetWaitLoopsGetMode()
{
	return nZetWaitLoopMode;
}

void ZetWaitLoopsGetStats(struct ZetWaitLoopStats* pStats)
{
	*pStats = ZetWaitLoopStatsNow;
	pStats->nKnown = 0;
	for (INT32 i = 0; i < MAX_Z80; i++) {
		if (pZetWaitLoopSet[i]) pStats->nKnown += pZetWaitLoopSet[i]->nLoops;
	}
}
