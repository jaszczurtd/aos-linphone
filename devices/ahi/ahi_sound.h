/*
 * ahi_sound - AHI sound cards for mediastreamer2 on AROS and MorphOS.
 *
 * Each of the four units of ahi.device is a card, named "unit 0" to
 * "unit 3" with the driver "AHI" (ids "AHI: unit 0 [Unknown]" and so on).
 * The AHI preferences set the audio mode, input and output of each unit;
 * unit 0 is the default one of AHI and the first card. Each playback filter
 * has its own writer thread, which opens the unit of its card and keeps two
 * linked CMD_WRITE requests of 40 ms going.
 *
 * Given a sound source (source.h), a card also captures: each capture
 * filter has its own reader thread, which takes portions of 20 ms from the
 * source at the rate and number of channels the source delivers, and
 * mediastreamer2 resamples them for the call. Without a source the card
 * only plays.
 */
#ifndef AOS_AHI_SOUND_H
#define AOS_AHI_SOUND_H

#include "ahi/ahi_source.h"
#include "source.h"

#include <mediastreamer2/msfactory.h>

/* Registers the cards with the sound card manager of the factory and
   detects them. Call it before the sound devices are (re)loaded. capture
   holds, per unit, the source of the sound that unit's card captures, e.g.
   an ahi_source of the same unit; capture itself or an entry may be NULL,
   and that card only plays. The sources must stay valid as long as the
   factory. They apply to the cards detected from then on, also in other
   factories: a program registers one set. */
void aos_ahi_register(MSFactory *factory, const struct aos_audio_source *const capture[AOS_AHI_UNITS]);

/* aos_ahi_card_unit() (ahi_units.h) gives the unit from a card's name. */

#endif
