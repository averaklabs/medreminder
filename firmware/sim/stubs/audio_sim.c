/* Simulator audio: prints the sound; volume kept in NVS like the device (audio/volume) */
#include <nvs.h>

#include <esp_log.h>

#include "audio.h"

static const char *TAG = "audio_sim";
static int s_volume = 60;

void audio_start(void)
{
    nvs_handle_t nvs;
    if (nvs_open("audio", NVS_READONLY, &nvs) == ESP_OK) {
        uint8_t v;
        if (nvs_get_u8(nvs, "volume", &v) == ESP_OK && v <= 100) {
            s_volume = v;
        }
        nvs_close(nvs);
    }
    ESP_LOGI(TAG, "volume %d", s_volume);
}

void audio_play(audio_sound_t sound)
{
    static const char *const names[AUDIO_SOUND_COUNT] = {"click", "preview", "ALERT"};
    if (s_volume == 0) {
        return;
    }
    ESP_LOGI(TAG, "sound: %s (volume %d)", (unsigned)sound < AUDIO_SOUND_COUNT ? names[sound] : "?", s_volume);
}

int audio_get_volume(void)
{
    return s_volume;
}

void audio_set_volume(int volume)
{
    if (volume < 0) {
        volume = 0;
    } else if (volume > 100) {
        volume = 100;
    }
    s_volume = volume;
    nvs_handle_t nvs;
    if (nvs_open("audio", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_u8(nvs, "volume", (uint8_t)volume);
        nvs_commit(nvs);
        nvs_close(nvs);
    }
    ESP_LOGI(TAG, "volume %d (saved)", volume);
}
