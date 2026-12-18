#include "global.h"
#include "event_data.h"
#include "gflib.h"
#include "event_object_movement.h"
#include "field_player_avatar.h"
#include "shrink_player.h"
#include "shrink_camera.h"
#include "sprite.h"
#include "overworld.h"
#include "constants/event_objects.h"
#include "constants/maps.h"
#include "constants/songs.h"
#include "strings.h"

static u8 sPlayerShrinkOamMatrix = 0xFF;

static const u8 *const sShrinkSizeNames[SHRINK_SIZE_COUNT] = {
    [SHRINK_SIZE_NORMAL] = gText_ShrinkSizeNormal,
    [SHRINK_SIZE_SHOE]   = gText_ShrinkSizeShoe,
    [SHRINK_SIZE_RICE]   = gText_ShrinkSizeRice,
    [SHRINK_SIZE_SPECK]  = gText_ShrinkSizeSpeck,
};

static u16 GetShrinkAffineScale(u8 size)
{
    switch (size)
    {
    case SHRINK_SIZE_SHOE:
        return 64;
    case SHRINK_SIZE_RICE:
        return 16;
    case SHRINK_SIZE_SPECK:
        return 4;
    default:
        return 256;
    }
}

u8 GetPlayerShrinkSize(void)
{
    return gSaveBlock1Ptr->unused_3D24[0] < SHRINK_SIZE_COUNT
        ? gSaveBlock1Ptr->unused_3D24[0]
        : SHRINK_SIZE_NORMAL;
}

const u8 *GetPlayerShrinkSizeName(void)
{
    return sShrinkSizeNames[GetPlayerShrinkSize()];
}

void ApplyPlayerShrinkVisuals(void)
{
    VarSet(VAR_SHRINK_SIZE, GetPlayerShrinkSize());
    u8 objectEventId;
    u8 spriteId;
    u16 scale;
    struct Sprite *sprite;

    objectEventId = GetPlayerAvatarObjectId();
    if (objectEventId >= OBJECT_EVENTS_COUNT)
        return;

    spriteId = gObjectEvents[objectEventId].spriteId;
    if (spriteId >= MAX_SPRITES)
        return;

    sprite = &gSprites[spriteId];
    scale = GetShrinkAffineScale(GetPlayerShrinkSize());
    ShrinkCamera_SetZoom(GetPlayerShrinkSize());

    if (GetPlayerShrinkSize() == SHRINK_SIZE_NORMAL)
    {
        if (sprite->oam.affineMode != 0)
        {
            sprite->oam.affineMode = 0;
            if (sPlayerShrinkOamMatrix != 0xFF)
            {
                FreeOamMatrix(sPlayerShrinkOamMatrix);
                sPlayerShrinkOamMatrix = 0xFF;
            }
        }
        return;
    }

    if (sPlayerShrinkOamMatrix == 0xFF)
        sPlayerShrinkOamMatrix = AllocOamMatrix();

    if (sPlayerShrinkOamMatrix == 0xFF)
        return;

    sprite->oam.affineMode = 1;
    sprite->oam.matrixNum = sPlayerShrinkOamMatrix;
    SetOamMatrixRotationScaling(sPlayerShrinkOamMatrix, scale, scale, 0);
}

void SetPlayerShrinkSize(u8 size)
{
    if (size >= SHRINK_SIZE_COUNT)
        size = SHRINK_SIZE_NORMAL;

    gSaveBlock1Ptr->unused_3D24[0] = size;
    VarSet(VAR_SHRINK_SIZE, size);
    ApplyPlayerShrinkVisuals();
}

void CyclePlayerShrinkSize(void)
{
    SetPlayerShrinkSize((GetPlayerShrinkSize() + 1) % SHRINK_SIZE_COUNT);
}

static bool8 IsSabrinaInDirection(u8 direction)
{
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    s16 x = player->currentCoords.x;
    s16 y = player->currentCoords.y;
    s16 sx = x;
    s16 sy = y;
    u8 i;

    switch (direction)
    {
    case DIR_NORTH: sy--; break;
    case DIR_SOUTH: sy++; break;
    case DIR_WEST:  sx--; break;
    case DIR_EAST:  sx++; break;
    default: return FALSE;
    }

    for (i = 0; i < OBJECT_EVENTS_COUNT; i++)
    {
        struct ObjectEvent *obj = &gObjectEvents[i];
        if (!obj->active || obj->isPlayer)
            continue;
        if (obj->graphicsId != OBJ_EVENT_GFX_SABRINA)
            continue;
        if (obj->currentCoords.x == sx && obj->currentCoords.y == sy)
            return TRUE;
    }

    return FALSE;
}

void TryEnterSabrinaBody(u8 direction)
{
    if (GetPlayerShrinkSize() == SHRINK_SIZE_NORMAL)
        return;

    if (!IsSabrinaInDirection(direction))
        return;

    PlaySE(SE_WALL_HIT);
    SetWarpDestinationToMapWarp(MAP_GROUP(MAP_SABRINA_BODY_BOOT_SOLES), MAP_NUM(MAP_SABRINA_BODY_BOOT_SOLES), 0);
    WarpIntoMap();
    SetMainCallback2(CB2_LoadMap);
}
