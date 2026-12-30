#ifndef AD_RT24_H
#define AD_RT24_H
/* Observation only. Raw DPS word retained without addressing information.
 * RT unknown samples count but do not clear the last known state. */
struct rt24_item { unsigned ms; uint16_t mask,dps; uint8_t ap,meta,known,valid; };
#endif
