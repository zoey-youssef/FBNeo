// Fast-forwarding a 68000's wait loops (included by m68000_intf.cpp only)
//
// Many games end a frame's work by spinning on a flag until the next interrupt. While they do,
// nothing can change what the loop sees: interrupts are taken only when a SekRun() starts, and
// other devices run between SekRun() calls or from the I/O handlers the loop doesn't touch. So
// once one pass has left every register as it found it, all the passes left in this SekRun()
// do the same, and they can be replaced by taking their cycles off and advancing the counters
// the loop keeps. The last whole pass and the partial one after it always run normally, so the
// CPU stops on the same instruction, with the same cycle count and the same internal state
// (raw flags and prefetch included) as if every pass had run.
//
// What can't be seen at run time (which addresses the loop reads, and that its I/O reads have
// no side effects and can't change during a SekRun()) is promised by the entry, so entries
// are per game and per exact program: the driver's name, and the CRC-32 of the program as the
// CPU reads it. The loop's own code is compared again before each skip, so a program changed
// later (cheats) isn't skipped in either.
//
// A copy loop (SEK_WAIT_LOOP_COPY) doesn't wait, but is as predictable: `move.l (As)+,(Ad)+ /
// dbf Dn`, moving a block between two plain memories a long at a time. Once one pass has run in
// this SekRun(), the passes that fit in its cycles and in the count are done as one copy, in
// the loop's own order (so a block that overlaps itself comes out the same), again leaving the
// last whole pass to run. The flags are left as they were: that pass sets all four the moves
// change.
//
// SEK_WAIT_LOOPS_CHECK tests an entry's promises: it runs every pass, and compares what the skip
// would have left with what the passes did leave. Mismatches are logged and counted.

#define SEK_WAIT_LOOP_WORDS 8		// Longest loop, in 16-bit words
#define SEK_WAIT_LOOP_IO    2		// I/O addresses a loop may read

#define SEK_WAIT_LOOP_WAIT  0		// Every pass leaves the registers as they were
#define SEK_WAIT_LOOP_COPY  1		// move.l (As)+,(Ad)+ / dbf Dn: the registers come from nCode

struct SekWaitLoop {
	INT32 nKind;
	UINT32 nHead;					// Where the backward branch goes: the pass starts here
	UINT32 nBranch;					// The backward branch, the pass's last instruction
	INT32 nPassCycles;				// Cycles of one pass
	UINT32 nCounter;				// A 32-bit counter in RAM the pass adds 1 to, or 0 for none
	UINT32 nIO[SEK_WAIT_LOOP_IO];	// Addresses it reads through handlers (words), or 0: the read must
									// have no side effects and can't change within a SekRun()
	INT32 nWords;					// The loop's code, nHead to the end of the branch
	UINT16 nCode[SEK_WAIT_LOOP_WORDS];
};

struct SekWaitLoopSet {
	const char* szDriver;			// The driver's short name
	INT32 nCPU;
	UINT32 nProgramLen;				// Bytes of program from address 0, and their CRC-32
	UINT32 nProgramCRC;
	const struct SekWaitLoop* pLoops;
	INT32 nLoops;
};

static const struct SekWaitLoop GunbirdWaitLoops[] = {
	// Main loop, until the vblank interrupt sets the word at $fffe0230:
	//   addq.l #1, $fffe0214 / tst.w $fffe0230 / beq
	{ SEK_WAIT_LOOP_WAIT, 0x15e6a, 0x15e76, 20, 0xfffe0214, { 0, 0 }, 7,
		{ 0x52b9, 0xfffe, 0x0214, 0x4a79, 0xfffe, 0x0230, 0x67f2 } },
	// Until the board reports vblank (bit 7 of $c00007, which changes between SekRun()s):
	//   move.l $c00004, d0 / andi.l #$80, d0 / bne
	{ SEK_WAIT_LOOP_WAIT, 0x004ca, 0x004d6, 14, 0, { 0xc00004, 0xc00006 }, 7,
		{ 0x2039, 0x00c0, 0x0004, 0x0280, 0x0000, 0x0080, 0x66f2 } },
	// Then the sprite list goes to the board, 1920 longs from $fffee000 to $400000, each frame:
	//   move.l (a1)+, (a0)+ / dbf d1
	{ SEK_WAIT_LOOP_COPY, 0x004d8, 0x004da, 14, 0, { 0, 0 }, 3,
		{ 0x20d9, 0x51c9, 0xfffc } },
};

static const struct SekWaitLoop S1945WaitLoops[] = {
	// Main loop, until the vblank interrupt sets the word at $fffe71f8 (Gunbird's, at other
	// addresses):
	//   addq.l #1, $fffe6bb4 / tst.w $fffe71f8 / beq
	{ SEK_WAIT_LOOP_WAIT, 0x1995e, 0x1996a, 20, 0xfffe6bb4, { 0, 0 }, 7,
		{ 0x52b9, 0xfffe, 0x6bb4, 0x4a79, 0xfffe, 0x71f8, 0x67f2 } },
};

static const struct SekWaitLoopSet WaitLoopSets[] = {
	{ "gunbird", 0, 0x100000, 0xfa1e4587, GunbirdWaitLoops, sizeof(GunbirdWaitLoops) / sizeof(GunbirdWaitLoops[0]) },
	{ "s1945", 0, 0x080000, 0x8d027c1b, S1945WaitLoops, sizeof(S1945WaitLoops) / sizeof(S1945WaitLoops[0]) },
};

static INT32 nWaitLoopMode = SEK_WAIT_LOOPS_SKIP;
static struct SekWaitLoopStats WaitLoopStats;

// The active entries' set per CPU (NULL: none), and their heads by bits 1 to 8 of the address
static const struct SekWaitLoopSet* pWaitLoopSet[SEK_MAX];
static UINT8 WaitLoopHeads[SEK_MAX][0x100];

// The registers a pass could change. No instruction of a loop in the table changes others.
struct SekWaitLoopRegs {
	UINT32 nReg[17];				// d0-d7, a0-a7, sr
};

// The last pass seen to start in this SekRun()
static struct {
	const struct SekWaitLoop* pLoop;
	INT32 nCycles;
	struct SekWaitLoopRegs Regs;
} WaitLoopPass;

// Checking mode: what a skip would leave, until the passes get there
static struct {
	const struct SekWaitLoop* pLoop;	// NULL: no check in progress
	INT32 nCycles;
	INT32 nPasses;
	struct SekWaitLoopRegs Regs;
	UINT32 nCounter;
	UINT32 nStrayIO;				// An address outside the entry's nIO that reached a handler, plus 1
	UINT8* pRAM;					// The writable pages as they are after the skip
	INT32 nRAMSize;
	UINT32* pSaved;					// A copy loop's destination, while the skip is tried on it
	INT32 nSavedSize;
	struct SekExt Handlers;			// The CPU's own handlers, while the recording ones are in
} WaitLoopCheck;

static void WaitLoopGetRegs(struct SekWaitLoopRegs* pRegs)
{
	for (INT32 i = 0; i < 16; i++) {
		pRegs->nReg[i] = m68k_get_reg(NULL, (m68k_register_t)(M68K_REG_D0 + i));
	}
	pRegs->nReg[16] = m68k_get_reg(NULL, M68K_REG_SR);
}

static bool WaitLoopIsRAM(UINT32 a)
{
	a &= nSekAddressMaskActive;
	return (uintptr_t)FIND_R(a) >= SEK_MAXHANDLER && FIND_R(a) == FIND_W(a);
}

// A copy loop's registers, from its code
static INT32 WaitLoopCopyFrom(const struct SekWaitLoop* pLoop) { return 8 + (pLoop->nCode[0] & 7); }
static INT32 WaitLoopCopyTo(const struct SekWaitLoop* pLoop) { return 8 + ((pLoop->nCode[0] >> 9) & 7); }
static INT32 WaitLoopCopyCount(const struct SekWaitLoop* pLoop) { return pLoop->nCode[1] & 7; }

static bool WaitLoopCopyIsValid(const struct SekWaitLoop* pLoop)
{
	return pLoop->nWords == 3 && pLoop->nCounter == 0
		&& (pLoop->nCode[0] & 0xf1f8) == 0x20d8 && (pLoop->nCode[1] & 0xfff8) == 0x51c8 && pLoop->nCode[2] == 0xfffc
		&& pLoop->nBranch == pLoop->nHead + 2 && WaitLoopCopyFrom(pLoop) != WaitLoopCopyTo(pLoop);
}

// The registers nPasses passes of a copy loop leave, the flags as after a last long of nLast
static void WaitLoopCopyRegs(const struct SekWaitLoop* pLoop, struct SekWaitLoopRegs* pRegs, INT32 nPasses, UINT32 nLast)
{
	UINT32* pCount = &pRegs->nReg[WaitLoopCopyCount(pLoop)];

	pRegs->nReg[WaitLoopCopyFrom(pLoop)] += nPasses * 4;
	pRegs->nReg[WaitLoopCopyTo(pLoop)] += nPasses * 4;
	*pCount = (*pCount & 0xffff0000) | ((*pCount - nPasses) & 0xffff);
	pRegs->nReg[16] = (pRegs->nReg[16] & ~0x0f) | ((nLast & 0x80000000) ? 0x08 : 0) | (nLast ? 0 : 0x04);
}

// How many of nPasses passes a copy loop can be spared from these registers: no more than
// branch back, all between plain memories the CPU reads and writes in place, at even
// addresses that don't wrap
static INT32 WaitLoopCopyPasses(const struct SekWaitLoop* pLoop, const struct SekWaitLoopRegs* pRegs, INT32 nPasses)
{
	const UINT32 nFrom = pRegs->nReg[WaitLoopCopyFrom(pLoop)] & nSekAddressMaskActive;
	const UINT32 nTo = pRegs->nReg[WaitLoopCopyTo(pLoop)] & nSekAddressMaskActive;
	const INT32 nCount = pRegs->nReg[WaitLoopCopyCount(pLoop)] & 0xffff;

	if (nPasses > nCount) nPasses = nCount;
	if (nPasses <= 0 || ((nFrom | nTo) & 1)) return 0;
	if ((nSekAddressMaskActive - nFrom) / 4 < (UINT32)nPasses || (nSekAddressMaskActive - nTo) / 4 < (UINT32)nPasses) return 0;

	for (UINT32 a = nFrom & ~SEK_PAGEM; a < nFrom + nPasses * 4; a += SEK_PAGE_SIZE) {
		if ((uintptr_t)FIND_R(a) < SEK_MAXHANDLER) return 0;
	}
	for (UINT32 a = nTo & ~SEK_PAGEM; a < nTo + nPasses * 4; a += SEK_PAGE_SIZE) {
		if (!WaitLoopIsRAM(a)) return 0;
	}

	return nPasses;
}

// Does the moves of nPasses passes, and returns the last long moved
static UINT32 WaitLoopCopy(const struct SekWaitLoop* pLoop, const struct SekWaitLoopRegs* pRegs, INT32 nPasses)
{
	const UINT32 nFrom = pRegs->nReg[WaitLoopCopyFrom(pLoop)];
	const UINT32 nTo = pRegs->nReg[WaitLoopCopyTo(pLoop)];
	UINT32 nLast = 0;

	for (INT32 i = 0; i < nPasses; i++) {
		nLast = ReadLong(nFrom + i * 4);
		WriteLong(nTo + i * 4, nLast);
	}

	return nLast;
}

static void WaitLoopMismatch(const struct SekWaitLoop* pLoop, const char* szWhat, UINT32 nExpected, UINT32 nFound)
{
	WaitLoopStats.nMismatches++;
	if (WaitLoopStats.nMismatches <= 20) {
		bprintf(PRINT_ERROR, _T("Wait loop %06x: the skip gets the %hs wrong (%08x, the loop: %08x)\n"), pLoop->nHead, szWhat, nExpected, nFound);
	}
}

// Handlers that note which address was asked for, then do what the CPU's own do
static void WaitLoopNoteIO(UINT32 a, bool bRead)
{
	const struct SekWaitLoop* pLoop = WaitLoopCheck.pLoop;

	if (pLoop && bRead) {
		for (INT32 i = 0; i < SEK_WAIT_LOOP_IO; i++) {
			if (pLoop->nIO[i] && (a & ~1) == pLoop->nIO[i]) return;
		}
	}
	if (WaitLoopCheck.nStrayIO == 0) WaitLoopCheck.nStrayIO = a + 1;
}

template <INT32 n> static UINT8 __fastcall WaitLoopReadByte(UINT32 a) { WaitLoopNoteIO(a, true); return WaitLoopCheck.Handlers.ReadByte[n](a); }
template <INT32 n> static UINT16 __fastcall WaitLoopReadWord(UINT32 a) { WaitLoopNoteIO(a, true); return WaitLoopCheck.Handlers.ReadWord[n](a); }
template <INT32 n> static UINT32 __fastcall WaitLoopReadLong(UINT32 a) { WaitLoopNoteIO(a, true); WaitLoopNoteIO(a + 2, true); return WaitLoopCheck.Handlers.ReadLong[n](a); }
template <INT32 n> static void __fastcall WaitLoopWriteByte(UINT32 a, UINT8 d) { WaitLoopNoteIO(a, false); WaitLoopCheck.Handlers.WriteByte[n](a, d); }
template <INT32 n> static void __fastcall WaitLoopWriteWord(UINT32 a, UINT16 d) { WaitLoopNoteIO(a, false); WaitLoopCheck.Handlers.WriteWord[n](a, d); }
template <INT32 n> static void __fastcall WaitLoopWriteLong(UINT32 a, UINT32 d) { WaitLoopNoteIO(a, false); WaitLoopCheck.Handlers.WriteLong[n](a, d); }

template <INT32 n> static void WaitLoopSetHandlers(struct SekExt* ps)
{
	ps->ReadByte[n] = WaitLoopReadByte<n>;
	ps->ReadWord[n] = WaitLoopReadWord<n>;
	ps->ReadLong[n] = WaitLoopReadLong<n>;
	ps->WriteByte[n] = WaitLoopWriteByte<n>;
	ps->WriteWord[n] = WaitLoopWriteWord<n>;
	ps->WriteLong[n] = WaitLoopWriteLong<n>;
	WaitLoopSetHandlers<n - 1>(ps);
}

template <> void WaitLoopSetHandlers<-1>(struct SekExt*) { }

// Copies (pTo) or compares the CPU's writable pages; returns their size, or for a difference the
// page's address with bit 31 set
static UINT32 WaitLoopRAM(UINT8* pTo, const UINT8* pWith)
{
	UINT32 nSize = 0;

	for (UINT32 i = 0; i < SEK_PAGE_COUNT; i++) {
		const UINT8* pPage = pSekExt->MemMap[i + SEK_WADD];
		if ((uintptr_t)pPage < SEK_MAXHANDLER) continue;
		if (pTo) memcpy(pTo + nSize, pPage, SEK_PAGE_SIZE);
		if (pWith && memcmp(pWith + nSize, pPage, SEK_PAGE_SIZE)) return 0x80000000 | (i << SEK_SHIFT);
		nSize += SEK_PAGE_SIZE;
	}

	return nSize;
}

static void WaitLoopCheckEnd()
{
	struct SekExt* ps = pSekExt;

	memcpy(ps->ReadByte, WaitLoopCheck.Handlers.ReadByte, sizeof(ps->ReadByte));
	memcpy(ps->ReadWord, WaitLoopCheck.Handlers.ReadWord, sizeof(ps->ReadWord));
	memcpy(ps->ReadLong, WaitLoopCheck.Handlers.ReadLong, sizeof(ps->ReadLong));
	memcpy(ps->WriteByte, WaitLoopCheck.Handlers.WriteByte, sizeof(ps->WriteByte));
	memcpy(ps->WriteWord, WaitLoopCheck.Handlers.WriteWord, sizeof(ps->WriteWord));
	memcpy(ps->WriteLong, WaitLoopCheck.Handlers.WriteLong, sizeof(ps->WriteLong));
	WaitLoopCheck.pLoop = NULL;
}

static void WaitLoopCheckStart(const struct SekWaitLoop* pLoop, INT32 nCycles, INT32 nPasses, const struct SekWaitLoopRegs* pRegs)
{
	const INT32 nSize = (INT32)WaitLoopRAM(NULL, NULL);

	if (nSize != WaitLoopCheck.nRAMSize) {
		free(WaitLoopCheck.pRAM);
		WaitLoopCheck.pRAM = (UINT8*)malloc(nSize);
		WaitLoopCheck.nRAMSize = WaitLoopCheck.pRAM ? nSize : 0;
	}
	if (WaitLoopCheck.pRAM == NULL) {
		WaitLoopMismatch(pLoop, "memory (no room to check it)", 0, 0);
		return;
	}

	// The memory a skip would leave: today's, with the counter advanced or the block copied
	UINT32 nCounter = 0;
	struct SekWaitLoopRegs After = *pRegs;
	if (pLoop->nKind == SEK_WAIT_LOOP_COPY) {
		const UINT32 nTo = pRegs->nReg[WaitLoopCopyTo(pLoop)];

		if (nPasses > WaitLoopCheck.nSavedSize) {
			free(WaitLoopCheck.pSaved);
			WaitLoopCheck.pSaved = (UINT32*)malloc(nPasses * sizeof(UINT32));
			WaitLoopCheck.nSavedSize = WaitLoopCheck.pSaved ? nPasses : 0;
		}
		if (WaitLoopCheck.pSaved == NULL) {
			WaitLoopMismatch(pLoop, "memory (no room to check it)", 0, 0);
			return;
		}
		// Only the destination is written, so putting it back undoes the copy, overlap or not
		for (INT32 i = 0; i < nPasses; i++) {
			WaitLoopCheck.pSaved[i] = ReadLong(nTo + i * 4);
		}
		WaitLoopCopyRegs(pLoop, &After, nPasses, WaitLoopCopy(pLoop, pRegs, nPasses));
		WaitLoopRAM(WaitLoopCheck.pRAM, NULL);
		for (INT32 i = 0; i < nPasses; i++) {
			WriteLong(nTo + i * 4, WaitLoopCheck.pSaved[i]);
		}
	} else if (pLoop->nCounter) {
		const UINT32 nBefore = ReadLong(pLoop->nCounter);
		nCounter = nBefore + nPasses;
		WriteLong(pLoop->nCounter, nCounter);
		WaitLoopRAM(WaitLoopCheck.pRAM, NULL);
		WriteLong(pLoop->nCounter, nBefore);
	} else {
		WaitLoopRAM(WaitLoopCheck.pRAM, NULL);
	}

	WaitLoopCheck.pLoop = pLoop;
	WaitLoopCheck.nCycles = nCycles - nPasses * pLoop->nPassCycles;
	WaitLoopCheck.nPasses = nPasses;
	WaitLoopCheck.Regs = After;
	WaitLoopCheck.nCounter = nCounter;
	WaitLoopCheck.nStrayIO = 0;
	WaitLoopCheck.Handlers = *pSekExt;
	WaitLoopSetHandlers<SEK_MAXHANDLER - 1>(pSekExt);
}

// The passes have used the cycles the skip would have taken: compare
static void WaitLoopCheckResult(const struct SekWaitLoopRegs* pRegs)
{
	const struct SekWaitLoop* pLoop = WaitLoopCheck.pLoop;

	WaitLoopCheckEnd();
	WaitLoopStats.nSkips++;
	WaitLoopStats.nPasses += WaitLoopCheck.nPasses;

	for (INT32 i = 0; i < 17; i++) {
		if (pRegs->nReg[i] != WaitLoopCheck.Regs.nReg[i]) {
			WaitLoopMismatch(pLoop, "register", WaitLoopCheck.Regs.nReg[i], pRegs->nReg[i]);
		}
	}
	if (pLoop->nCounter && ReadLong(pLoop->nCounter) != WaitLoopCheck.nCounter) {
		WaitLoopMismatch(pLoop, "counter", WaitLoopCheck.nCounter, ReadLong(pLoop->nCounter));
	}
	const UINT32 nRAM = WaitLoopRAM(NULL, WaitLoopCheck.pRAM);
	if (nRAM & 0x80000000) {
		WaitLoopMismatch(pLoop, "memory of a page", nRAM & 0x7fffffff, nRAM & 0x7fffffff);
	}
	if (WaitLoopCheck.nStrayIO) {
		WaitLoopMismatch(pLoop, "I/O access", 0, WaitLoopCheck.nStrayIO - 1);
	}
}

// Called by m68k_execute_wait_loops() before an instruction that may start a pass
static void WaitLoopHead(unsigned int pc)
{
	const struct SekWaitLoopSet* pSet = pWaitLoopSet[nSekActive];
	const struct SekWaitLoop* pLoop = NULL;

	for (INT32 i = 0; i < pSet->nLoops; i++) {
		if (pSet->pLoops[i].nHead == pc) {
			pLoop = &pSet->pLoops[i];
			break;
		}
	}
	if (pLoop == NULL) return;

	const INT32 nCycles = m68k_cycles_remaining();
	struct SekWaitLoopRegs Regs;
	WaitLoopGetRegs(&Regs);

	if (WaitLoopCheck.pLoop) {
		if (WaitLoopCheck.pLoop == pLoop && nCycles > WaitLoopCheck.nCycles) return;
		if (WaitLoopCheck.pLoop != pLoop || nCycles != WaitLoopCheck.nCycles) {
			WaitLoopMismatch(WaitLoopCheck.pLoop, "cycle count", WaitLoopCheck.nCycles, nCycles);
		}
		WaitLoopCheckResult(&Regs);
		WaitLoopPass.pLoop = NULL;
		return;
	}

	// One whole pass since the last time: reached by the loop's own branch, in exactly a
	// pass's cycles (leaving the loop and coming back takes more), with every register as it
	// was, or for a copy loop as one pass's move leaves them.
	bool bRepeats = WaitLoopPass.pLoop == pLoop
		&& WaitLoopPass.nCycles - nCycles == pLoop->nPassCycles
		&& m68k_get_reg(NULL, M68K_REG_PPC) == pLoop->nBranch;
	if (bRepeats) {
		if (pLoop->nKind == SEK_WAIT_LOOP_COPY) {
			WaitLoopCopyRegs(pLoop, &WaitLoopPass.Regs, 1, 0);
			WaitLoopPass.Regs.nReg[16] = (WaitLoopPass.Regs.nReg[16] & ~0x0f) | (Regs.nReg[16] & 0x0f);
		}
		bRepeats = memcmp(&WaitLoopPass.Regs, &Regs, sizeof(Regs)) == 0;
	}

	WaitLoopPass.pLoop = pLoop;
	WaitLoopPass.nCycles = nCycles;
	WaitLoopPass.Regs = Regs;

	if (!bRepeats) return;

	// All the whole passes that start with cycles left but the last one
	INT32 nPasses = (nCycles - 1) / pLoop->nPassCycles - 1;
	if (nPasses <= 0) return;

	if (pLoop->nKind == SEK_WAIT_LOOP_COPY) {
		nPasses = WaitLoopCopyPasses(pLoop, &Regs, nPasses);
		if (nPasses <= 0) return;
	}

	if (pLoop->nCounter) {
		if (!WaitLoopIsRAM(pLoop->nCounter) || !WaitLoopIsRAM(pLoop->nCounter + 2)) return;

		// Stop short of the counter changing sign or wrapping: the flags could differ
		const UINT32 nLeft = 0x7fffffff - (ReadLong(pLoop->nCounter) & 0x7fffffff);
		if ((UINT32)nPasses >= nLeft) nPasses = (INT32)nLeft - 1;
		if (nPasses <= 0) return;
	}

	for (INT32 i = 0; i < pLoop->nWords; i++) {
		if (FetchWord(pLoop->nHead + i * 2) != pLoop->nCode[i]) return;
	}

	if (nWaitLoopMode == SEK_WAIT_LOOPS_CHECK) {
		WaitLoopCheckStart(pLoop, nCycles, nPasses, &Regs);
		return;
	}

	if (pLoop->nCounter) {
		WriteLong(pLoop->nCounter, ReadLong(pLoop->nCounter) + nPasses);
	}
	if (pLoop->nKind == SEK_WAIT_LOOP_COPY) {
		// The flags stay: the pass that follows sets them
		const UINT32 nSR = Regs.nReg[16];
		WaitLoopCopyRegs(pLoop, &Regs, nPasses, WaitLoopCopy(pLoop, &Regs, nPasses));
		Regs.nReg[16] = nSR;
		m68k_set_reg((m68k_register_t)(M68K_REG_D0 + WaitLoopCopyFrom(pLoop)), Regs.nReg[WaitLoopCopyFrom(pLoop)]);
		m68k_set_reg((m68k_register_t)(M68K_REG_D0 + WaitLoopCopyTo(pLoop)), Regs.nReg[WaitLoopCopyTo(pLoop)]);
		m68k_set_reg((m68k_register_t)(M68K_REG_D0 + WaitLoopCopyCount(pLoop)), Regs.nReg[WaitLoopCopyCount(pLoop)]);
	}
	m68k_cycles_remaining_set(nCycles - nPasses * pLoop->nPassCycles);
	WaitLoopStats.nSkips++;
	WaitLoopStats.nPasses += nPasses;
	WaitLoopPass.pLoop = NULL;
}

static INT32 WaitLoopExecute(INT32 nCycles)
{
	// Nothing carries over from the last SekRun(): an interrupt, another device or a loaded
	// state may have changed anything since
	WaitLoopPass.pLoop = NULL;

	const INT32 nRet = m68k_execute_wait_loops(nCycles, WaitLoopHeads[nSekActive], WaitLoopHead);

	if (WaitLoopCheck.pLoop) {
		WaitLoopMismatch(WaitLoopCheck.pLoop, "end (the loop was left)", WaitLoopCheck.nCycles, nCycles - nRet);
		WaitLoopCheckEnd();
	}

	return nRet;
}

// CRC-32 (as zip files have it) of the program the active CPU reads from address 0
static bool WaitLoopProgramCRC(UINT32 nLen, UINT32* pCRC)
{
	UINT32 nTable[0x100], nCRC = 0xffffffff;

	for (UINT32 i = 0; i < 0x100; i++) {
		UINT32 n = i;
		for (INT32 j = 0; j < 8; j++) {
			n = (n >> 1) ^ ((n & 1) ? 0xedb88320 : 0);
		}
		nTable[i] = n;
	}

	for (UINT32 a = 0; a < nLen; a++) {
		if ((uintptr_t)FIND_F(a) < SEK_MAXHANDLER) return false;
		nCRC = (nCRC >> 8) ^ nTable[(nCRC ^ FetchByte(a)) & 0xff];
	}

	*pCRC = ~nCRC;
	return true;
}

// Finds the active CPU's entries. Called at its resets, when the program is loaded and mapped.
static void WaitLoopFind()
{
	const char* szDriver = BurnDrvGetTextA(DRV_NAME);

	pWaitLoopSet[nSekActive] = NULL;

	for (UINT32 i = 0; i < sizeof(WaitLoopSets) / sizeof(WaitLoopSets[0]); i++) {
		const struct SekWaitLoopSet* pSet = &WaitLoopSets[i];
		UINT32 nCRC;

		if (szDriver == NULL || strcmp(szDriver, pSet->szDriver) || nSekActive != pSet->nCPU) continue;
		if (!WaitLoopProgramCRC(pSet->nProgramLen, &nCRC)) continue;
		if (nCRC != pSet->nProgramCRC) {
			bprintf(PRINT_NORMAL, _T("Wait loops: another program (CRC-32 %08x) than the one they are known for, so none are skipped\n"), nCRC);
			continue;
		}

		memset(WaitLoopHeads[nSekActive], 0, sizeof(WaitLoopHeads[nSekActive]));
		for (INT32 j = 0; j < pSet->nLoops; j++) {
			if (pSet->pLoops[j].nKind == SEK_WAIT_LOOP_COPY && !WaitLoopCopyIsValid(&pSet->pLoops[j])) continue;
			WaitLoopHeads[nSekActive][(pSet->pLoops[j].nHead >> 1) & 0xff] = 1;
		}
		pWaitLoopSet[nSekActive] = pSet;
		return;
	}
}

static void WaitLoopExit()
{
	memset(pWaitLoopSet, 0, sizeof(pWaitLoopSet));
	free(WaitLoopCheck.pRAM);
	free(WaitLoopCheck.pSaved);
	memset(&WaitLoopCheck, 0, sizeof(WaitLoopCheck));
	memset(&WaitLoopStats, 0, sizeof(WaitLoopStats));
	nWaitLoopMode = SEK_WAIT_LOOPS_SKIP;
}

void SekWaitLoopsSetMode(INT32 nMode)
{
	nWaitLoopMode = nMode;
}

INT32 SekWaitLoopsGetMode()
{
	return nWaitLoopMode;
}

void SekWaitLoopsGetStats(struct SekWaitLoopStats* pStats)
{
	*pStats = WaitLoopStats;
	pStats->nKnown = 0;
	for (INT32 i = 0; i < SEK_MAX; i++) {
		if (pWaitLoopSet[i] == NULL) continue;
		for (INT32 j = 0; j < pWaitLoopSet[i]->nLoops; j++) {
			// As WaitLoopFind() takes them
			if (pWaitLoopSet[i]->pLoops[j].nKind == SEK_WAIT_LOOP_COPY && !WaitLoopCopyIsValid(&pWaitLoopSet[i]->pLoops[j])) continue;
			pStats->nKnown++;
		}
	}
}
