#include "rtaa/version.h"

#ifndef RTAA_BUILD_GIT_SHA
#define RTAA_BUILD_GIT_SHA "unknown"
#endif

const char *rtaa_version_string(void)
{
    return RTAA_VERSION_STRING;
}

const char *rtaa_build_git_sha(void)
{
    return RTAA_BUILD_GIT_SHA;
}
