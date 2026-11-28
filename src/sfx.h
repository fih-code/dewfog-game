#ifndef SFX_H
#define SFX_H

#include "slime.h"

/* Sound effects synthesised at startup, so no sound files are needed.
   Call after InitAudioDevice(); safe to call when audio is unavailable. */
void SfxLoad(void);
void SfxUnload(void);
void SfxSlimeShot(int kind);   /* each SlimeKind has its own sound */
void SfxRefill(void);          /* filling up at a slime pool */
void SfxEmpty(void);           /* the slime fetcher is empty */
void SfxObserve(void);         /* observing: the wave functions collapse */
void SfxEye(void);             /* picked up an observer eye */
void SfxBuild(int kind);       /* placed a block (BlockKind: ice, stone, hedge) */
void SfxUnbuild(void);         /* picked a block back up */
void SfxFanfare(void);         /* finale: all molecules built */

#endif
