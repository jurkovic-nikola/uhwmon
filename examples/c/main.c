#include "../../bindings/c/uhwmon_client.h"
#include <stdio.h>
#include <unistd.h>

int main(void)
{
    const struct uh_sensor channels[] = {
        {UH_TEMPERATURE, 0, "Coolant"},
        {UH_HUMIDITY, 0, "Humidity"},
        {UH_FREQUENCY, 0, "Clock"},
    };
    const __s64 values[] = {32500, 47500, 24000000};
    int fd = uhwmon_create("uhwmon_c_example", channels, 3, 10000);
    if (fd < 0) {
        perror("create");
        return 1;
    }
    for (;;) {
        if (uhwmon_update(fd, values, 3, 7)) {
            perror("update");
            close(fd);
            return 1;
        }
        sleep(1);
    }
}
