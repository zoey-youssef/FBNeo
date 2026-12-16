#include "tiles_generic.h"
#include "m68000_intf.h"
#include "z80_intf.h"

// General
enum {
	PSIKYO_HW_SAMURAIA,
	PSIKYO_HW_GUNBIRD,
	PSIKYO_HW_S1945,
	PSIKYO_HW_S1945BL,
	PSIKYO_HW_TENGAI
};

extern INT32 PsikyoHardwareVersion;

// palette
INT32 PsikyoPalInit();
INT32 PsikyoPalExit();
INT32 PsikyoPalUpdate();

void __fastcall PsikyoPalWriteByte(UINT32 nAddress, UINT8 byteValue);
void __fastcall PsikyoPalWriteWord(UINT32 nAddress, UINT16 wordValue);

extern UINT8* PsikyoPalSrc;
extern UINT8 PsikyoRecalcPalette;
extern UINT32* PsikyoPalette;

// Tile rendering
INT32 PsikyoTileRender();
void PsikyoSetTileBank(INT32 nLayer, INT32 nBank);
INT32 PsikyoTileInit(UINT32 nROMSize);
void PsikyoTileExit();

extern UINT8* PsikyoTileROM;
extern UINT8* PsikyoTileRAM[3];

// Sprite rendering
INT32 PsikyoSpriteInit(INT32 nROMSize);
void PsikyoSpriteExit();
INT32 PsikyoSpriteBuffer();
void PsikyoSpriteScan(INT32 nAction, INT32* pnMin);
INT32 PsikyoSpriteRender(INT32 nLowPriority, INT32 nHighPriority);

extern UINT8* PsikyoSpriteROM;
extern UINT8* PsikyoSpriteRAM;
extern UINT8* PsikyoSpriteLUT;

// Owner plane (game-transformer-harness's sprite masks): for each pixel of pTransDraw (320 x
// 224), who drew the colour it ends the frame with. PSIKYO_OWNER_BACKDROP where only
// PsikyoTileRender()'s clear reached it, 1 + the entry's index in the sprite list drawn for
// a sprite, PSIKYO_OWNER_LAYER + n for tilemap layer n. Every pixel the renderers write to
// pTransDraw sets it (PLOTPIXEL in psikyo_render.h), so it follows priority and the sprite
// z-buffer exactly. Not saved: it is rebuilt by each drawn frame. A host reads it as the
// area "Psikyo owner plane" (PsikyoSpriteScan, retro_memory.cpp).
//
// Keeping it costs time, so the renderers do only on request: BurnOwnerPlane(1) (state.h),
// which a host calls through its control "owner plane" (retro_memory.cpp). The area exists
// only then, and holds PSIKYO_OWNER_NOT_DRAWN until the first frame drawn after it: a host
// that doesn't ask, or reads too early, can't take an empty plane for a frame's.
#define PSIKYO_OWNER_BACKDROP 0x0000
#define PSIKYO_OWNER_LAYER 0xFF00
#define PSIKYO_OWNER_NOT_DRAWN 0xFFFF
extern UINT16* PsikyoOwnerPlane;
extern bool bPsikyoOwnerPlane;					// Whether it is kept
extern UINT16 nPsikyoOwner;
