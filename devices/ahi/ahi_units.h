/*
 * ahi_units - the audio modes the AHI preferences give the units of
 * ahi.device, to show the user what each unit plays and records through.
 *
 * The AHI preferences program saves one AHIU chunk per unit in
 * ENV:Sys/ahi.prefs; ahi.device reads the mode of a unit from there when
 * the unit opens, and takes the best real-time mode for a unit the file
 * does not set.
 */
#ifndef AOS_AHI_UNITS_H
#define AOS_AHI_UNITS_H

#define AOS_AHI_PREFS_FILE "ENV:Sys/ahi.prefs"

/* The AHI sound cards (ahi_sound.h) are named this and the unit number. */
#define AOS_AHI_CARD_NAME_PREFIX "unit "

struct aos_ahi_unit_info {
    /* Name of the audio mode, e.g. "HDAudio: 16 bit stereo++"; "" when
       unknown. */
    char mode[64];
    char driver[32]; /* AHI driver name */
    unsigned long audio_id;
    int configured; /* the preferences set this unit */
    int records;    /* the mode can record */
};

/* Fills info for unit `unit` (0-3): its mode from the preferences, or the
   mode ahi.device picks without them, with its name and whether it records.
   Returns 0, or -1 when ahi.device cannot be opened or knows no such mode;
   info->mode is then "". It opens and closes ahi.device itself. */
int aos_ahi_unit_info(unsigned unit, struct aos_ahi_unit_info *info);

/* Whether separate units with these modes would try to allocate the
   same HDAudio card twice. */
int aos_ahi_modes_share_hda(const struct aos_ahi_unit_info *a, const struct aos_ahi_unit_info *b);

/* The unit of ahi.device an AHI sound card plays through, from the name
   of the card (e.g. "unit 2"), or -1 when the name is not one of these
   cards. */
int aos_ahi_card_unit(const char *name);

/* The audio mode the preferences file at path gives unit `unit`. Returns 0
   with *mode set, or -1 when the file cannot be read, is not a preferences
   file or has no setting for the unit. The first setting of a unit counts,
   as for ahi.device. */
int aos_ahi_prefs_unit_mode(const char *path, unsigned unit, unsigned long *mode);

#endif
