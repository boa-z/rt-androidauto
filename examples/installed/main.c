#include <rtaa/receiver.h>
#include <rtaa/version.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    const rtaa_geometry display = { 1280, 720, 0, 0, 0, 0, 1280, 720 };
    if (strcmp(rtaa_version_string(), RTAA_VERSION_STRING) ||
        rtaa_geometry_validate(&display) != RTAA_OK)
        return 1;
    printf("rt-androidauto %s %s\n", rtaa_version_string(), rtaa_build_git_sha());
    printf("Android Auto viewport %u x %u\n", display.viewport_width, display.viewport_height);
    return 0;
}
