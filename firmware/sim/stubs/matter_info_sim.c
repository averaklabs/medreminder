/* Simulator Matter facts: commissioned (Apple Home + Keychain fabrics), the test setup codes, the
 * board's Basic Information */
#include <stdio.h>
#include <string.h>

#include <sdkconfig.h>

#include "matter_info.h"

bool matter_get_qr_code(char *buf, size_t len)
{
    snprintf(buf, len, "MT:Y.K9042C00KA0648G00");
    return true;
}

bool matter_get_manual_code(char *buf, size_t len)
{
    snprintf(buf, len, "34970112332");
    return true;
}

int matter_fabric_vendors(uint16_t *vendor_ids, int max)
{
    static const uint16_t fabrics[] = {0x1349, 0x1384}; /* Apple Home, Apple Keychain */
    int n = (int)(sizeof(fabrics) / sizeof(fabrics[0]));
    for (int i = 0; i < n && i < max && vendor_ids; i++) {
        vendor_ids[i] = fabrics[i];
    }
    return n;
}

bool matter_pairing_active(void)
{
    return false;
}

unsigned matter_pairing_completions(void)
{
    return 0;
}

bool matter_get_device_info(matter_device_info_t *info)
{
    memset(info, 0, sizeof(*info));
    snprintf(info->vendor_name, sizeof(info->vendor_name), "Averak Labs");
#if CONFIG_MEDREMINDER_UI_LAYOUT_ROUND
    snprintf(info->product_name, sizeof(info->product_name), "Pill Reminder Round");
#else
    snprintf(info->product_name, sizeof(info->product_name), "Pill Reminder Rect");
#endif
    info->vendor_id = 0xFFF1;  /* esp-matter's test VID/PID (no CONFIG_DEVICE_*_ID set) */
    info->product_id = 0x8000;
    return true;
}
