#ifndef VERSION_H
#define VERSION_H

/**
 * @file version.h
 * @brief Firmware semantic version definitions.
 *
 * Centralises the firmware version numbers for IEC 62304 traceability.
 * Update these macros with each software release.
 */

/** Major version for incompatible API changes. */
#define FW_VERSION_MAJOR 1

/** Minor version for backward compatible functionality. */
#define FW_VERSION_MINOR 0

/** Patch version for backward compatible bug fixes. */
#define FW_VERSION_PATCH 0

/** Helper macros for string conversion. */
#define FW_STR_HELPER(x) #x
#define FW_STR(x)        FW_STR_HELPER(x)

/** Semantic version string, e.g., "1.0.0". */
#define FW_VERSION_STRING \
    FW_STR(FW_VERSION_MAJOR) "." FW_STR(FW_VERSION_MINOR) "." FW_STR(FW_VERSION_PATCH)

#endif /* VERSION_H */
