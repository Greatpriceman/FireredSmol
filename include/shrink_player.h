#ifndef GUARD_SHRINK_PLAYER_H
#define GUARD_SHRINK_PLAYER_H

#include "global.h"

enum ShrinkPlayerSize
{
    SHRINK_SIZE_NORMAL = 0,
    SHRINK_SIZE_SHOE,
    SHRINK_SIZE_RICE,
    SHRINK_SIZE_SPECK,
};

#define SHRINK_SIZE_COUNT 4

u8 GetPlayerShrinkSize(void);
void SetPlayerShrinkSize(u8 size);
void CyclePlayerShrinkSize(void);
void ApplyPlayerShrinkVisuals(void);
const u8 *GetPlayerShrinkSizeName(void);

void TryEnterSabrinaBody(u8 direction);

#endif // GUARD_SHRINK_PLAYER_H
