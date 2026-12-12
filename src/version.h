#ifndef VERSION_H
#define VERSION_H

#define VERSION_NUMBER "0.1.0"
#define VERSION_STRING VERSION_NUMBER "-pager"
#define BUILD_ID "pager-dev"

// Reported to CHIRP in the hello reply. The tools/chirp driver matches the prefix.
#define CHIRP_ID_PREFIX "uv-k5-pager-"
#define CHIRP_FIRMWARE_ID CHIRP_ID_PREFIX VERSION_NUMBER

#endif
