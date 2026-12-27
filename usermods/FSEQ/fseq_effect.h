#pragma once

#include "wled.h"

// "FSEQ Player" effect: plays an indexed .fseq file from the SD card on the current segment.
void mode_fseq_player();

// Call regularly to free the resources of segments that no longer use the effect.
void FSEQ_releaseUnusedSegments(uint8_t fseqEffectId);

extern const char _data_FX_MODE_FSEQ_PLAYER[];
