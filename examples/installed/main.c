#include <rtaa/core.h>
#include <stdio.h>

int main(void)
{
    const rtaa_geometry display = {1280, 720, 0, 0, 0, 0, 1280, 720};
    if (rtaa_geometry_validate(&display) != RTAA_OK)
        return 1;
    printf("Android Auto viewport %u x %u\n", display.viewport_width, display.viewport_height);
    return 0;
}
