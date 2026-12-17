#ifndef GUARD_SHRINK_CAMERA_H
#define GUARD_SHRINK_CAMERA_H

#include "global.h"

void ShrinkCamera_SetZoom(u8 shrinkSize);
void ShrinkCamera_Update(void);
bool8 ShrinkCamera_IsZoomed(void);

#endif // GUARD_SHRINK_CAMERA_H
