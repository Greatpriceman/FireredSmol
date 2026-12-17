#include "global.h"
#include "bg.h"
#include "event_object_movement.h"
#include "field_camera.h"
#include "field_player_avatar.h"
#include "gflib.h"
#include "gpu_regs.h"
#include "overworld.h"
#include "shrink_camera.h"
#include "shrink_player.h"
#include "sprite.h"

#define SHRINK_CAMERA_MAPBASE_BG2 16
#define SHRINK_CAMERA_MAPBASE_BG3 20
#define SHRINK_CAMERA_CHARBASE_BG2 3
#define SHRINK_CAMERA_CHARBASE_BG3 1
#define SHRINK_CAMERA_WINDOW_TILES 16
#define SHRINK_CAMERA_CENTER_TILE 16
#define SHRINK_CAMERA_CACHE_TILES 256

static EWRAM_DATA u8 sSourceVram[BG_VRAM_SIZE] = {};
static EWRAM_DATA u8 sBg2TileCache[SHRINK_CAMERA_CACHE_TILES * TILE_SIZE_8BPP] = {};
static EWRAM_DATA u8 sBg3TileCache[SHRINK_CAMERA_CACHE_TILES * TILE_SIZE_8BPP] = {};
static EWRAM_DATA u32 sBg2CacheKeys[SHRINK_CAMERA_CACHE_TILES] = {};
static EWRAM_DATA u16 sBg3CacheKeys[SHRINK_CAMERA_CACHE_TILES] = {};
static EWRAM_DATA u16 sBg2CacheCount;
static EWRAM_DATA u16 sBg3CacheCount;
static EWRAM_DATA u8 sZoomSize = SHRINK_SIZE_NORMAL;
static EWRAM_DATA bool8 sZoomActive;

struct SavedBgConfig
{
    u8 charBase;
    u8 mapBase;
    u8 screenSize;
    u8 paletteMode;
    u8 priority;
};

static EWRAM_DATA struct SavedBgConfig sSavedBg1;
static EWRAM_DATA struct SavedBgConfig sSavedBg2;
static EWRAM_DATA struct SavedBgConfig sSavedBg3;
static EWRAM_DATA u8 sSavedBgMode;

static u8 sZoomMatrices[OBJECT_EVENTS_COUNT];
static u8 sZoomMatrixValid[OBJECT_EVENTS_COUNT];

static void SaveBgConfig(struct SavedBgConfig *dst, u8 bg)
{
    dst->charBase = GetBgControlAttribute(bg, BG_CTRL_ATTR_CHARBASEINDEX);
    dst->mapBase = GetBgControlAttribute(bg, BG_CTRL_ATTR_MAPBASEINDEX);
    dst->screenSize = GetBgControlAttribute(bg, BG_CTRL_ATTR_SCREENSIZE);
    dst->paletteMode = GetBgControlAttribute(bg, BG_CTRL_ATTR_PALETTEMODE);
    dst->priority = GetBgControlAttribute(bg, BG_CTRL_ATTR_PRIORITY);
}

static void RestoreBgConfig(const struct SavedBgConfig *src, u8 bg)
{
    SetBgControlAttributes(bg, src->charBase, src->mapBase, src->screenSize,
                            src->paletteMode, src->priority, 0, 0);
}

static u8 GetZoomFactor(u8 size)
{
    switch (size)
    {
    case SHRINK_SIZE_SHOE:
        return 2;
    case SHRINK_SIZE_RICE:
        return 4;
    case SHRINK_SIZE_SPECK:
        return 8;
    default:
        return 1;
    }
}

static u16 GetSourceTile(u8 bg, u8 x, u8 y)
{
    u16 *buffer;
    switch (bg)
    {
    case 1:
        buffer = gBGTilemapBuffers1;
        break;
    case 2:
        buffer = gBGTilemapBuffers2;
        break;
    default:
        buffer = gBGTilemapBuffers3;
        break;
    }
    return buffer[y * 32 + x];
}

static u8 Read4bppPixel(u16 entry, u8 charBase, u8 x, u8 y)
{
    u16 tile = entry & 0x3FF;
    u8 palette = entry >> 12;
    u8 srcX = (entry & 0x400) ? 7 - x : x;
    u8 srcY = (entry & 0x800) ? 7 - y : y;
    const u8 *pixels = sSourceVram + charBase * BG_CHAR_SIZE + tile * TILE_SIZE_4BPP;
    u8 packed = pixels[srcY * 4 + (srcX >> 1)];
    u8 nibble = (srcX & 1) ? packed >> 4 : packed & 0xF;
    return (palette << 4) | nibble;
}

static u8 CacheCompositeTile(u16 bottomEntry, u16 middleEntry, u8 bottomCharBase, u8 middleCharBase)
{
    u32 key = ((u32)bottomEntry << 16) | middleEntry;
    u8 i;

    for (i = 1; i < sBg2CacheCount; i++)
    {
        if (sBg2CacheKeys[i] == key)
            return i;
    }

    if (sBg2CacheCount >= SHRINK_CAMERA_CACHE_TILES)
        return 0;

    sBg2CacheKeys[sBg2CacheCount] = key;
    for (i = 0; i < 64; i++)
    {
        u8 x = i & 7;
        u8 y = i >> 3;
        u8 middle = Read4bppPixel(middleEntry, middleCharBase, x, y);
        u8 pixel = (middle & 0xF) != 0
                 ? middle
                 : Read4bppPixel(bottomEntry, bottomCharBase, x, y);
        sBg2TileCache[sBg2CacheCount * TILE_SIZE_8BPP + i] = pixel;
    }
    return sBg2CacheCount++;
}

static u8 CacheTopTile(u16 entry, u8 charBase)
{
    u8 i;

    for (i = 1; i < sBg3CacheCount; i++)
    {
        if (sBg3CacheKeys[i] == entry)
            return i;
    }

    if (sBg3CacheCount >= SHRINK_CAMERA_CACHE_TILES)
        return 0;

    sBg3CacheKeys[sBg3CacheCount] = entry;
    for (i = 0; i < 64; i++)
    {
        u8 x = i & 7;
        u8 y = i >> 3;
        sBg3TileCache[sBg3CacheCount * TILE_SIZE_8BPP + i] =
            Read4bppPixel(entry, charBase, x, y);
    }
    return sBg3CacheCount++;
}

static void BuildZoomTilemaps(void)
{
    u8 cameraX, cameraY;
    u8 sourceX, sourceY;
    u8 x, y;
    u8 bg1CharBase = sSavedBg1.charBase;
    u8 bg2CharBase = sSavedBg2.charBase;
    u8 bg3CharBase = sSavedBg3.charBase;
    u8 *bg2Map = (u8 *)BG_SCREEN_ADDR(SHRINK_CAMERA_MAPBASE_BG2);
    u8 *bg3Map = (u8 *)BG_SCREEN_ADDR(SHRINK_CAMERA_MAPBASE_BG3);

    FieldCameraGetTilemapOffset(&cameraX, &cameraY);

    CpuFastFill(0, bg2Map, BG_SCREEN_SIZE);
    CpuFastFill(0, bg3Map, BG_SCREEN_SIZE);

    sBg2CacheCount = 1;
    sBg3CacheCount = 1;
    sBg2CacheKeys[0] = 0;
    sBg3CacheKeys[0] = 0;
    CpuFastFill(0, sBg2TileCache, TILE_SIZE_8BPP);
    CpuFastFill(0, sBg3TileCache, TILE_SIZE_8BPP);

    for (y = 0; y < SHRINK_CAMERA_WINDOW_TILES; y++)
    {
        for (x = 0; x < SHRINK_CAMERA_WINDOW_TILES; x++)
        {
            sourceX = (cameraX + x - 8) & 31;
            sourceY = (cameraY + y - 8) & 31;

            bg2Map[(y + 8) * 32 + (x + 8)] =
                CacheCompositeTile(
                    GetSourceTile(3, sourceX, sourceY),
                    GetSourceTile(1, sourceX, sourceY),
                    sSavedBg3.charBase,
                    sSavedBg1.charBase);

            bg3Map[(y + 8) * 32 + (x + 8)] =
                CacheTopTile(GetSourceTile(2, sourceX, sourceY), sSavedBg2.charBase);
        }
    }

    CpuCopy16(sBg2TileCache, BG_CHAR_ADDR(SHRINK_CAMERA_CHARBASE_BG2),
              SHRINK_CAMERA_CACHE_TILES * TILE_SIZE_8BPP);
    CpuCopy16(sBg3TileCache, BG_CHAR_ADDR(SHRINK_CAMERA_CHARBASE_BG3),
              SHRINK_CAMERA_CACHE_TILES * TILE_SIZE_8BPP);
}

static void SetAffineCamera(void)
{
    u8 zoom = GetZoomFactor(sZoomSize);
    s16 scale = 256 / zoom;
    u32 sourceCenter = (SHRINK_CAMERA_CENTER_TILE * 8 + 4) << 8;

    SetBgAffine(2, sourceCenter, sourceCenter, DISPLAY_WIDTH / 2, DISPLAY_HEIGHT / 2,
                scale, scale, 0);
    SetBgAffine(3, sourceCenter, sourceCenter, DISPLAY_WIDTH / 2, DISPLAY_HEIGHT / 2,
                scale, scale, 0);
}

static void FreeZoomMatrices(void)
{
    u8 i;
    for (i = 0; i < OBJECT_EVENTS_COUNT; i++)
    {
        if (sZoomMatrixValid[i])
        {
            FreeOamMatrix(sZoomMatrices[i]);
            sZoomMatrixValid[i] = FALSE;
        }
    }
}

static void ScaleObjectSprites(void)
{
    u8 i;
    u16 scale = 256 / GetZoomFactor(sZoomSize);
    u8 playerObj = GetPlayerAvatarObjectId();

    for (i = 0; i < OBJECT_EVENTS_COUNT; i++)
    {
        u8 spriteId;
        struct Sprite *sprite;

        if (!gObjectEvents[i].active)
            continue;

        spriteId = gObjectEvents[i].spriteId;
        if (spriteId >= MAX_SPRITES || (playerObj < OBJECT_EVENTS_COUNT && spriteId == gObjectEvents[playerObj].spriteId))
            continue;

        sprite = &gSprites[spriteId];
        if (!sZoomMatrixValid[i])
        {
            sZoomMatrices[i] = AllocOamMatrix();
            if (sZoomMatrices[i] == 0xFF)
                continue;
            sZoomMatrixValid[i] = TRUE;
        }

        sprite->oam.affineMode = 1;
        sprite->oam.matrixNum = sZoomMatrices[i];
        SetOamMatrixRotationScaling(sZoomMatrices[i], scale, scale, 0);
    }
}

static void EnterZoomMode(void)
{
    sSavedBgMode = GetBgMode();
    SaveBgConfig(&sSavedBg1, 1);
    SaveBgConfig(&sSavedBg2, 2);
    SaveBgConfig(&sSavedBg3, 3);

    CpuCopy16((void *)BG_VRAM, sSourceVram, BG_VRAM_SIZE);

    SetBgMode(2);
    SetBgControlAttributes(2, SHRINK_CAMERA_CHARBASE_BG2, SHRINK_CAMERA_MAPBASE_BG2,
                            0, 1, 3, 0, 0);
    SetBgControlAttributes(3, SHRINK_CAMERA_CHARBASE_BG3, SHRINK_CAMERA_MAPBASE_BG3,
                            0, 1, 0, 0, 0);
    ShowBg(2);
    ShowBg(3);

    BuildZoomTilemaps();
    SetAffineCamera();
    ScaleObjectSprites();
    sZoomActive = TRUE;
}

static void ExitZoomMode(void)
{
    FreeZoomMatrices();
    RestoreBgConfig(&sSavedBg1, 1);
    RestoreBgConfig(&sSavedBg2, 2);
    RestoreBgConfig(&sSavedBg3, 3);
    SetBgMode(sSavedBgMode);
    DrawWholeMapView();
    FieldUpdateBgTilemapScroll();
    sZoomActive = FALSE;
    sZoomSize = SHRINK_SIZE_NORMAL;
}

void ShrinkCamera_SetZoom(u8 shrinkSize)
{
    if (shrinkSize >= SHRINK_SIZE_COUNT)
        shrinkSize = SHRINK_SIZE_NORMAL;

    if (gBGTilemapBuffers1 == NULL || gBGTilemapBuffers2 == NULL || gBGTilemapBuffers3 == NULL)
    {
        sZoomSize = shrinkSize;
        return;
    }

    if (shrinkSize == SHRINK_SIZE_NORMAL)
    {
        if (sZoomActive)
            ExitZoomMode();
        return;
    }

    sZoomSize = shrinkSize;
    if (!sZoomActive)
        EnterZoomMode();
    else
    {
        BuildZoomTilemaps();
        SetAffineCamera();
        ScaleObjectSprites();
    }
}

void ShrinkCamera_Update(void)
{
    if (!sZoomActive)
        return;

    BuildZoomTilemaps();
    SetAffineCamera();
    ScaleObjectSprites();
}

bool8 ShrinkCamera_IsZoomed(void)
{
    return sZoomActive;
}
