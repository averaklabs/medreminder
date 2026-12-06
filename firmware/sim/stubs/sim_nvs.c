/* Simulator NVS: one file per namespace/key, ~/.medreminder-sim/<layout>/<namespace>/<key>.
 * Values are the raw bytes (u8: 1, u32: 4 little-endian, blob: as given), so a file's size says
 * its length. Writes go straight to the file; commit is a no-op, as data is already on disk. */
#include <dirent.h>
#include <stdbool.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <esp_log.h>
#include <nvs.h>

static const char *TAG = "nvs";

#define MAX_HANDLES 32
#define NS_MAX 15 /* NVS_KEY_NAME_MAX_SIZE - 1, as on the device */

static char s_root[PATH_MAX];
static struct {
    bool used;
    bool writable;
    char ns[NS_MAX + 1];
} s_handles[MAX_HANDLES];

static int rm_tree(const char *path)
{
    DIR *d = opendir(path);
    if (!d) {
        return unlink(path) == 0 || errno == ENOENT ? 0 : -1;
    }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) {
            continue;
        }
        char p[PATH_MAX];
        snprintf(p, sizeof(p), "%s/%s", path, e->d_name);
        rm_tree(p);
    }
    closedir(d);
    return rmdir(path);
}

static void mkdirs(const char *path)
{
    char p[PATH_MAX];
    snprintf(p, sizeof(p), "%s", path);
    for (char *s = p + 1; *s; s++) {
        if (*s == '/') {
            *s = '\0';
            mkdir(p, 0755);
            *s = '/';
        }
    }
    mkdir(p, 0755);
}

void sim_nvs_init(const char *layout, int reset)
{
    const char *home = getenv("HOME");
    snprintf(s_root, sizeof(s_root), "%s/.medreminder-sim/%s", home ? home : ".", layout);
    if (reset) {
        rm_tree(s_root);
        ESP_LOGI(TAG, "reset: wiped %s", s_root);
    }
    mkdirs(s_root);
    ESP_LOGI(TAG, "stored in %s", s_root);
}

static bool valid(nvs_handle_t h)
{
    return h >= 1 && h <= MAX_HANDLES && s_handles[h - 1].used;
}

static bool key_ok(const char *key)
{
    return key && key[0] && strlen(key) <= NS_MAX && !strchr(key, '/');
}

static void key_path(nvs_handle_t h, const char *key, char *out, size_t len)
{
    snprintf(out, len, "%s/%s/%s", s_root, s_handles[h - 1].ns, key);
}

esp_err_t nvs_open(const char *ns, nvs_open_mode_t mode, nvs_handle_t *out)
{
    if (!s_root[0]) {
        ESP_LOGE(TAG, "nvs_open before sim_nvs_init");
        return ESP_ERR_INVALID_STATE;
    }
    if (!key_ok(ns)) {
        return ESP_ERR_INVALID_ARG;
    }
    char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), "%s/%s", s_root, ns);
    struct stat st;
    if (stat(dir, &st) != 0) {
        if (mode == NVS_READONLY) {
            return ESP_ERR_NVS_NOT_FOUND; /* as the device: read-only open of a new namespace */
        }
        mkdirs(dir);
    }
    for (int i = 0; i < MAX_HANDLES; i++) {
        if (!s_handles[i].used) {
            s_handles[i].used = true;
            s_handles[i].writable = mode == NVS_READWRITE;
            snprintf(s_handles[i].ns, sizeof(s_handles[i].ns), "%s", ns);
            *out = (nvs_handle_t)(i + 1);
            return ESP_OK;
        }
    }
    ESP_LOGE(TAG, "out of handles (a missing nvs_close?)");
    return ESP_ERR_NO_MEM;
}

void nvs_close(nvs_handle_t h)
{
    if (valid(h)) {
        s_handles[h - 1].used = false;
    }
}

esp_err_t nvs_commit(nvs_handle_t h)
{
    return valid(h) ? ESP_OK : ESP_ERR_INVALID_ARG;
}

static esp_err_t write_key(nvs_handle_t h, const char *key, const void *data, size_t len)
{
    if (!valid(h) || !key_ok(key)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_handles[h - 1].writable) {
        return ESP_ERR_INVALID_STATE; /* ESP_ERR_NVS_READ_ONLY on the device */
    }
    char path[PATH_MAX], tmp[PATH_MAX];
    key_path(h, key, path, sizeof(path));
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        ESP_LOGE(TAG, "can't write %s", tmp);
        return ESP_FAIL;
    }
    bool ok = fwrite(data, 1, len, f) == len;
    ok &= fclose(f) == 0;
    if (!ok || rename(tmp, path) != 0) {
        unlink(tmp);
        return ESP_FAIL;
    }
    return ESP_OK;
}

/* Reads a key of exactly `len` bytes (want_exact) or up to *len bytes (blobs) */
static esp_err_t read_key(nvs_handle_t h, const char *key, void *out, size_t *len, bool want_exact)
{
    if (!valid(h) || !key_ok(key)) {
        return ESP_ERR_INVALID_ARG;
    }
    char path[PATH_MAX];
    key_path(h, key, path, sizeof(path));
    struct stat st;
    if (stat(path, &st) != 0) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    size_t size = (size_t)st.st_size;
    if (want_exact ? size != *len : false) {
        return ESP_ERR_NVS_NOT_FOUND; /* stored as another type */
    }
    if (out == NULL) { /* blob length query */
        *len = size;
        return ESP_OK;
    }
    if (size > *len) {
        return ESP_ERR_NVS_INVALID_LENGTH;
    }
    FILE *f = fopen(path, "rb");
    if (!f) {
        return ESP_FAIL;
    }
    bool ok = fread(out, 1, size, f) == size;
    fclose(f);
    *len = size;
    return ok ? ESP_OK : ESP_FAIL;
}

esp_err_t nvs_get_u8(nvs_handle_t h, const char *key, uint8_t *out)
{
    size_t len = 1;
    return read_key(h, key, out, &len, true);
}

esp_err_t nvs_set_u8(nvs_handle_t h, const char *key, uint8_t value)
{
    return write_key(h, key, &value, 1);
}

esp_err_t nvs_get_u32(nvs_handle_t h, const char *key, uint32_t *out)
{
    uint8_t b[4];
    size_t len = 4;
    esp_err_t err = read_key(h, key, b, &len, true);
    if (err == ESP_OK) {
        *out = b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
    }
    return err;
}

esp_err_t nvs_set_u32(nvs_handle_t h, const char *key, uint32_t value)
{
    uint8_t b[4] = {value & 0xff, (value >> 8) & 0xff, (value >> 16) & 0xff, value >> 24};
    return write_key(h, key, b, 4);
}

esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *out, size_t *len)
{
    return read_key(h, key, out, len, false);
}

esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *value, size_t len)
{
    if (len == 0) {
        return ESP_ERR_INVALID_SIZE; /* the device rejects zero-length blobs too (doses.c relies on it) */
    }
    return write_key(h, key, value, len);
}

esp_err_t nvs_erase_key(nvs_handle_t h, const char *key)
{
    if (!valid(h) || !key_ok(key)) {
        return ESP_ERR_INVALID_ARG;
    }
    char path[PATH_MAX];
    key_path(h, key, path, sizeof(path));
    return unlink(path) == 0 ? ESP_OK : ESP_ERR_NVS_NOT_FOUND;
}
