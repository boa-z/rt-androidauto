/** @file version.h
 * @brief Compile-time version constants and linked library build identification.
 */
#ifndef RTAA_VERSION_H
#define RTAA_VERSION_H

/** Major version number. */
#define RTAA_VERSION_MAJOR 0
/** Minor version number. */
#define RTAA_VERSION_MINOR 1
/** Patch version number. */
#define RTAA_VERSION_PATCH 0
/** Version suffix including its leading separator, or an empty string. */
#define RTAA_VERSION_SUFFIX "-dev"
/** @brief Stringify tokens without macro expansion.
 * @param value Tokens to quote.
 */
#define RTAA_VERSION_STRINGIFY_VALUE(value) #value
/** @brief Expand a version component before stringifying it.
 * @param value Component to expand and quote.
 */
#define RTAA_VERSION_STRINGIFY(value) RTAA_VERSION_STRINGIFY_VALUE(value)
/** Header version string in major.minor.patch form with the version suffix appended. */
#define RTAA_VERSION_STRING                                                                       \
    RTAA_VERSION_STRINGIFY(RTAA_VERSION_MAJOR)                                                    \
    "." RTAA_VERSION_STRINGIFY(RTAA_VERSION_MINOR) "." RTAA_VERSION_STRINGIFY(RTAA_VERSION_PATCH) \
        RTAA_VERSION_SUFFIX

#ifdef __cplusplus
extern "C"
{
#endif
/** @brief Query the version compiled into the linked library.
     * @return Non-NULL, NUL-terminated string in static library-owned storage. Do not modify or free it.
     */
const char *rtaa_version_string(void);
/** @brief Query the Git revision recorded at library build time.
     * @return Static, library-owned NUL-terminated revision string, or "unknown"
     * if no revision was supplied. Never NULL; do not modify or free it.
     */
const char *rtaa_build_git_sha(void);
#ifdef __cplusplus
}
#endif
#endif
