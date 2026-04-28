#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "ch346_vendor.h"
#include "input_source.h"

typedef struct {
    int fd;
    unsigned char version[100];
    CHIP_TYPE chiptype;
    uint32_t dev_id;
    bool enabled;
    size_t io_chunk_bytes;
} ch346_input_impl_t;

static bool ch346_print_device_info(ch346_input_impl_t *impl)
{
    uint16_t vendor;
    uint16_t product;
    uint8_t mode;

    if (!CH34x_GetDriverVersion(impl->fd, impl->version)) {
        printf("CH34x_GetDriverVersion error.\n");
        return false;
    }
    printf("Driver version: %s\n", impl->version);

    if (!CH34x_GetChipType(impl->fd, &impl->chiptype)) {
        printf("CH34x_GetChipType error.\n");
        return false;
    }
    if (impl->chiptype != CHIP_CH346C) {
        printf("Current chip is not CH346C.\n");
        return false;
    }

    if (!CH34X_GetDeviceID(impl->fd, &impl->dev_id)) {
        printf("CH34X_GetDeviceID error.\n");
        return false;
    }

    vendor = (uint16_t)impl->dev_id;
    product = (uint16_t)(impl->dev_id >> 16);
    printf("Vendor ID: 0x%04x, Product ID: 0x%04x\n", vendor, product);

    if (!CH346_GetMode(impl->fd, &mode)) {
        printf("CH346_GetMode error.\n");
        return false;
    }

    printf("CH346 mode: %s\n", mode == 0x00 ? "FIFO" : "SPI");
    return true;
}

static bool ch346_open_source(input_source_t *source, const app_config_t *cfg)
{
    ch346_input_impl_t *impl = source->impl;

    impl->fd = CH346OpenDevice(cfg->device_path);
    if (impl->fd < 0) {
        printf("CH346OpenDevice failed for %s\n", cfg->device_path);
        return false;
    }

    impl->io_chunk_bytes = cfg->io_chunk_bytes;
    if (!ch346_print_device_info(impl))
        return false;
    if (!CH346_SlaveInit(impl->fd)) {
        printf("CH346_SlaveInit failed.\n");
        return false;
    }
    if (strstr(cfg->device_path, "ch34x_pis") != NULL) {
        if (!CH34xSetTimeout(impl->fd, 2000, 2000)) {
            printf("CH34xSetTimeout failed.\n");
            return false;
        }
    }
    if (!CH346_Slave_FIFOReset(impl->fd)) {
        printf("CH346_Slave_FIFOReset failed.\n");
        return false;
    }
    if (!CH346_Slave_Control(impl->fd, true)) {
        printf("CH346_Slave_Control enable failed.\n");
        return false;
    }

    impl->enabled = true;
    printf("CH346 live input started on %s\n", cfg->device_path);
    return true;
}

static ssize_t ch346_read_bytes(input_source_t *source, uint8_t *buffer, size_t max_bytes)
{
    ch346_input_impl_t *impl = source->impl;
    uint32_t available = 0;
    uint32_t perlen;

    if (!CH346_Slave_QueryData(impl->fd, &available)) {
        printf("CH346_Slave_QueryData failed.\n");
        return -1;
    }
    if (available == 0) {
        usleep(1000);
        return 0;
    }

    perlen = (uint32_t)((available < max_bytes) ? available : max_bytes);
    if (!CH346_Slave_ReadData(impl->fd, buffer, &perlen)) {
        printf("CH346_Slave_ReadData failed.\n");
        return -1;
    }
    return (ssize_t)perlen;
}

static void ch346_close_source(input_source_t *source)
{
    ch346_input_impl_t *impl = source->impl;

    if (impl == NULL)
        return;

    if (impl->enabled) {
        CH346_Slave_Control(impl->fd, false);
        impl->enabled = false;
    }
    if (impl->fd > 0) {
        CH346CloseDevice(impl->fd);
        impl->fd = -1;
    }
}

bool input_source_init_ch346(input_source_t *source)
{
    ch346_input_impl_t *impl = calloc(1, sizeof(*impl));
    if (impl == NULL)
        return false;

    impl->fd = -1;
    source->impl = impl;
    source->emits_samples = false;
    source->open = ch346_open_source;
    source->read_bytes = ch346_read_bytes;
    source->read_samples = NULL;
    source->close = ch346_close_source;
    return true;
}
