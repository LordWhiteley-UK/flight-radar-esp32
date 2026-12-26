/*
 * main.c — ESP32-S3 target entry point and WiFi/I2C/task glue.
 *
 * Portable UI/radar/opensky/settings logic lives in app_state.c, radar.c and
 * opensky_client.c (shared with the SDL2 simulator). This file holds only the
 * ESP-only pieces: board bring-up (I2C/backlight/LCD), NVS flash init, WiFi
 * scan/connect, SNTP, the OpenSky fetch + dead-reckon FreeRTOS tasks, and the
 * WiFi-status LVGL timer.
 */
#include "waveshare_rgb_lcd_port.h"
#include "ui.h"
#include "ui_style.h"
#include "driver/gpio.h"
#include "driver/i2c.h"
#include <stdio.h>
#include <math.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "nvs_flash.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include <time.h>
#include <stdlib.h>
#include <string.h>

/* Local time zone for the clock and the auto-night schedule, as a POSIX TZ
   string (handles daylight saving). Without this the board runs on UTC.
     UK / Ireland      "GMT0BST,M3.5.0/1,M10.5.0"
     Central Europe    "CET-1CEST,M3.5.0,M10.5.0/3"
     US Eastern        "EST5EDT,M3.2.0,M11.1.0"
     US Pacific        "PST8PDT,M3.2.0,M11.1.0"
     Australia (Syd.)  "AEST-10AEDT,M10.1.0,M4.1.0/3"
   More: https://github.com/nayarsystems/posix_tz_db/blob/master/zones.csv */
#ifndef FT_TIMEZONE
#define FT_TIMEZONE "GMT0BST,M3.5.0/1,M10.5.0"
#endif

#include "opensky_client.h"
#include "webserver.h"
#include "radar.h"
#include "flight_info.h"
#include "airports.h"
#include "main.h"
#include "platform.h"

static const char *WIFI_TAG = "WIFI";

#define MAX_WIFI_NETWORKS 30
#define DEFAULT_SCAN_LIST_SIZE 30

#define WIFI_NAMESPACE "wifi"

// #define I2C_MASTER_NUM              I2C_NUM_0
#define I2C_MASTER_SDA_IO 15
#define I2C_MASTER_SCL_IO 16
// #define I2C_MASTER_FREQ_HZ         100000
#define I2C_MASTER_TX_BUF_DISABLE 0
#define I2C_MASTER_RX_BUF_DISABLE 0

#define DEVICE_ADDR_1 0x30
#define DEVICE_ADDR_2 0x5D

#define LCD_BL_PIN 19

volatile bool wifiConnectedEvent = false;
bool wifiConnectedState = false;

typedef struct
{
    char ssid[33];
    int rssi;
} WifiNetwork;

static char selectedSSID[33] = "";
static char savedPassword[65] = "";
static WifiNetwork wifiNetworks[MAX_WIFI_NETWORKS];
static uint16_t wifiNetworkCount = 0;

char bootSSID[33] = {0};
char bootPass[65] = {0};

void SaveWifiCredentials(
    const char *ssid,
    const char *password)
{
    nvs_handle_t handle;

    if (nvs_open(
            WIFI_NAMESPACE,
            NVS_READWRITE,
            &handle) == ESP_OK)
    {
        nvs_set_str(handle, "ssid", ssid);
        nvs_set_str(handle, "pass", password);

        nvs_commit(handle);
        nvs_close(handle);

        ESP_LOGI("WIFI", "Credentials saved");
    }
}

bool LoadWifiCredentials(
    char *ssid,
    size_t ssidLen,
    char *password,
    size_t passLen)
{
    nvs_handle_t handle;

    if (nvs_open(
            WIFI_NAMESPACE,
            NVS_READONLY,
            &handle) != ESP_OK)
    {
        return false;
    }

    esp_err_t err1 =
        nvs_get_str(
            handle,
            "ssid",
            ssid,
            &ssidLen);

    esp_err_t err2 =
        nvs_get_str(
            handle,
            "pass",
            password,
            &passLen);

    nvs_close(handle);

    return (err1 == ESP_OK &&
            err2 == ESP_OK);
}

/* All connection attempts are started from ui_status_timer_cb(), a moment after
   they are requested, so a failing network can't spin in a tight
   connect/fail/connect loop. */
#define WIFI_SETUP_ATTEMPTS  3      /* on the setup screen, then report why */
#define WIFI_RETRY_MS        5000   /* saved network lost: keep trying */

static wifi_config_t wantedWifi;
static volatile bool wifiAttemptDue = false;
static volatile uint32_t wifiAttemptAtMs = 0;
static volatile bool wifiJoining = false;    /* Connect pressed, no result yet */
static volatile int wifiAttempts = 0;
static volatile uint32_t wifiRequestedMs = 0;
static volatile int wifiFailReason = 0;      /* for the status timer to show */
static char pendingIp[16];
static volatile bool pendingIpReady = false;

static void ScheduleWifiAttempt(uint32_t delayMs)
{
    wifiAttemptAtMs = platform_now_ms() + delayMs;
    wifiAttemptDue = true;
}

static void StartWifiAttempt(void)
{
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &wantedWifi);
    if (err == ESP_OK)
        err = esp_wifi_connect();
    ESP_LOGI(WIFI_TAG, "Connecting to %.32s: %s",
             (const char *)wantedWifi.sta.ssid, esp_err_to_name(err));
    if (err != ESP_OK)
        ScheduleWifiAttempt(1000);     /* driver busy: ask again shortly */
}

void ConnectToWifi(
    const char *ssid,
    const char *password)
{
    memset(&wantedWifi, 0, sizeof(wantedWifi));
    strncpy((char *)wantedWifi.sta.ssid, ssid, sizeof(wantedWifi.sta.ssid));
    strncpy((char *)wantedWifi.sta.password, password, sizeof(wantedWifi.sta.password));

    /* mesh/multi-AP homes: scan every channel and take the strongest */
    wantedWifi.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wantedWifi.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    /* WPA3 and WPA2/WPA3 mixed routers */
    wantedWifi.sta.pmf_cfg.capable = true;
    wantedWifi.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;

    wifiRequestedMs = platform_now_ms();
    esp_wifi_disconnect();             /* drop any attempt still in progress */
    ScheduleWifiAttempt(300);
}

static const char *WifiFailText(int reason)
{
    switch (reason) {
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_MIC_FAILURE:
        return "Check the password and try again";
    case WIFI_REASON_NO_AP_FOUND:
        return "Network not found (2.4 GHz only)";
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
        return "Router security type not supported";
    default:
        return "Could not connect";
    }
}

void InitTime(void)
{
    esp_sntp_setoperatingmode(
        SNTP_OPMODE_POLL);

    esp_sntp_setservername(
        0,
        "pool.ntp.org");

    esp_sntp_init();
}

static void wifi_event_handler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data)
{

    if (event_base == WIFI_EVENT &&
        event_id == WIFI_EVENT_STA_START)
    {
        ESP_LOGI("WIFI", "STA Started");
    }

    if (event_base == WIFI_EVENT &&
        event_id == WIFI_EVENT_STA_CONNECTED)
    {
        ESP_LOGI("WIFI", "Connected");

        wifiJoining = false;
        wifiAttemptDue = false;
        wifiConnectedEvent = true;
        wifiConnectedState = true;
    }

    if (event_base == WIFI_EVENT &&
        event_id == WIFI_EVENT_STA_DISCONNECTED)
    {
        int reason = ((wifi_event_sta_disconnected_t *)event_data)->reason;
        ESP_LOGW("WIFI", "Disconnected, reason %d (attempt %d)", reason, wifiAttempts + 1);
        wifiConnectedEvent = true;
        wifiConnectedState = false;

        /* our own esp_wifi_disconnect(), just before a new attempt */
        if (reason == WIFI_REASON_ASSOC_LEAVE &&
            platform_now_ms() - wifiRequestedMs < 1000)
            return;

        if (!wifiJoining)
        {
            ScheduleWifiAttempt(WIFI_RETRY_MS);
        }
        else if (++wifiAttempts < WIFI_SETUP_ATTEMPTS)
        {
            ScheduleWifiAttempt(1000);
        }
        else
        {
            wifiJoining = false;
            wifiFailReason = reason;
        }
    }

    if (event_base == IP_EVENT &&
        event_id == IP_EVENT_STA_GOT_IP)
    {
        ip_event_got_ip_t *event =
            (ip_event_got_ip_t *)event_data;

        /* shown by ui_status_timer_cb(): LVGL must not be touched here */
        snprintf(
            pendingIp,
            sizeof(pendingIp),
            IPSTR,
            IP2STR(&event->ip_info.ip));
        pendingIpReady = true;

        ESP_LOGW(
            "WIFI",
            "IP: %s",
            pendingIp);

        InitTime();
    }
}

static void wifi_ssid_btn_cb(
    lv_event_t *e)
{
    WifiNetwork *network =
        (WifiNetwork *)
            lv_event_get_user_data(e);

    strcpy(
        selectedSSID,
        network->ssid);

    lv_label_set_text(
        uic_wifiName,
        selectedSSID);
}

void PopulateWifiList(void)
{
    lv_obj_clean(uic_ContainerSSIDs);

    for (int i = 0; i < wifiNetworkCount; i++)
    {
        lv_obj_t *btn =
            lv_btn_create(uic_ContainerSSIDs);

        lv_obj_set_width(btn, lv_pct(100));
        lv_obj_set_height(btn, 44);
        ui_style_btn(btn, false);

        lv_obj_t *label =
            lv_label_create(btn);

        char text[64];

        snprintf(
            text,
            sizeof(text),
            "%.32s  (%d dBm)",          /* SSIDs are at most 32 chars */
            wifiNetworks[i].ssid,
            wifiNetworks[i].rssi);

        lv_label_set_text(label, text);

        lv_obj_center(label);

        lv_obj_add_event_cb(
            btn,
            wifi_ssid_btn_cb,
            LV_EVENT_CLICKED,
            &wifiNetworks[i]);
    }
}

void ScanWifiNetworks(void)
{

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    esp_netif_create_default_wifi_sta();

    ESP_ERROR_CHECK(
        esp_event_handler_instance_register(
            IP_EVENT,
            IP_EVENT_STA_GOT_IP,
            &wifi_event_handler,
            NULL,
            NULL));

    ESP_ERROR_CHECK(
        esp_event_handler_instance_register(
            WIFI_EVENT,
            ESP_EVENT_ANY_ID,
            &wifi_event_handler,
            NULL,
            NULL));

    wifi_init_config_t cfg =
        WIFI_INIT_CONFIG_DEFAULT();

    ESP_LOGI(WIFI_TAG, "Internal RAM before Wi-Fi: %u free, largest block %u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));

    ESP_ERROR_CHECK(
        esp_wifi_init(&cfg));

    /* the app keeps its own copy of the credentials, so the driver needn't
       write to flash on every attempt (flash writes disturb the display) */
    ESP_ERROR_CHECK(
        esp_wifi_set_storage(WIFI_STORAGE_RAM));

    ESP_ERROR_CHECK(
        esp_wifi_set_mode(WIFI_MODE_STA));

    ESP_ERROR_CHECK(
        esp_wifi_start());

    ESP_LOGI(WIFI_TAG, "Internal RAM after Wi-Fi: %u free, largest block %u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));

    if (LoadWifiCredentials(
            bootSSID,
            sizeof(bootSSID),
            bootPass,
            sizeof(bootPass)))
    {
        ESP_LOGI(
            "WIFI",
            "Found saved network: %s",
            bootSSID);

        ConnectToWifi(
            bootSSID,
            bootPass);

        if (platform_lvgl_lock(-1))
        {
            lv_scr_load_anim(
                ui_Screen1,
                LV_SCR_LOAD_ANIM_FADE_IN,
                300,
                0,
                false);
            platform_lvgl_unlock();
        }
        return;
    }

    /* No saved network: first boot on a brand-new device (or the user just
       tapped "Forget WiFi"). Do NOT fall back to a hardcoded network — that
       would silently bind a new owner to someone else's WiFi. Stay on the
       Screen2 WiFi setup and let the user pick their own SSID. The scan
       below fills uic_ContainerSSIDs, and the Connect button saves the
       chosen credentials once ESP connects. */
    ESP_LOGI(WIFI_TAG, "No saved credentials; showing WiFi setup on Screen2");

    wifi_scan_config_t scan_config =
        {
            .ssid = NULL,
            .bssid = NULL,
            .channel = 0,
            .show_hidden = true,
            .scan_type = WIFI_SCAN_TYPE_ACTIVE};

    ESP_LOGI(WIFI_TAG, "Starting WiFi scan...");

    ESP_ERROR_CHECK(
        esp_wifi_scan_start(
            &scan_config,
            true));

    uint16_t ap_count =
        DEFAULT_SCAN_LIST_SIZE;

    wifi_ap_record_t *ap_records =
        malloc(
            sizeof(wifi_ap_record_t) *
            DEFAULT_SCAN_LIST_SIZE);

    if (ap_records == NULL)
    {
        ESP_LOGE(
            WIFI_TAG,
            "Failed to allocate AP list");

        return;
    }

    ESP_ERROR_CHECK(
        esp_wifi_scan_get_ap_records(
            &ap_count,
            ap_records));

    wifiNetworkCount = 0;

    ESP_LOGI(
        WIFI_TAG,
        "Found %u APs",
        ap_count);

    for (int i = 0; i < ap_count; i++)
    {
        if (strlen((char *)ap_records[i].ssid) == 0)
            continue;

        if (wifiNetworkCount >= MAX_WIFI_NETWORKS)
            break;

        strncpy(
            wifiNetworks[wifiNetworkCount].ssid,
            (char *)ap_records[i].ssid,
            sizeof(wifiNetworks[wifiNetworkCount].ssid) - 1);

        wifiNetworks[wifiNetworkCount].ssid[32] = '\0';

        wifiNetworks[wifiNetworkCount].rssi =
            ap_records[i].rssi;

        ESP_LOGI(
            WIFI_TAG,
            "%s (%d dBm)",
            wifiNetworks[wifiNetworkCount].ssid,
            wifiNetworks[wifiNetworkCount].rssi);

        wifiNetworkCount++;
    }

    free(ap_records);

    if (platform_lvgl_lock(-1))
    {
        PopulateWifiList();
        platform_lvgl_unlock();
    }
}

void wifi_connect_btn_cb(
    lv_event_t *e)
{
    const char *password =
        lv_textarea_get_text(
            uic_wifiPassword);

    if (selectedSSID[0] == '\0')
    {
        lv_label_set_text(uic_wifiStatus, "Choose a network first");
        return;
    }

    strncpy(
        savedPassword,
        password,
        sizeof(savedPassword) - 1);

    wifiAttempts = 0;
    wifiFailReason = 0;
    wifiJoining = true;
    lv_label_set_text(uic_wifiStatus, "Connecting...");

    ConnectToWifi(
        selectedSSID,
        savedPassword);
}

// I2C init
void i2c_master_init()
{
    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = I2C_MASTER_SDA_IO,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_io_num = I2C_MASTER_SCL_IO,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = I2C_MASTER_FREQ_HZ,
    };
    ESP_ERROR_CHECK(i2c_param_config(I2C_MASTER_NUM, &conf));
    ESP_ERROR_CHECK(i2c_driver_install(I2C_MASTER_NUM, conf.mode,
                                       I2C_MASTER_RX_BUF_DISABLE,
                                       I2C_MASTER_TX_BUF_DISABLE, 0));
}

// Scan a specific I2C address to see if there is a response.
bool i2c_scan_address(uint8_t address)
{
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (address << 1) | I2C_MASTER_WRITE, true);
    i2c_master_stop(cmd);
    esp_err_t ret = i2c_master_cmd_begin(I2C_MASTER_NUM, cmd, pdMS_TO_TICKS(100));
    i2c_cmd_link_delete(cmd);
    return ret == ESP_OK;
}

// Write a byte to a certain address
esp_err_t i2c_write_byte(uint8_t device_addr, uint8_t data)
{
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (device_addr << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, data, true);
    i2c_master_stop(cmd);
    esp_err_t ret = i2c_master_cmd_begin(I2C_MASTER_NUM, cmd, pdMS_TO_TICKS(100));
    i2c_cmd_link_delete(cmd);
    return ret;
}

static void ui_status_timer_cb(lv_timer_t *t)
{
    if (wifiAttemptDue && (int32_t)(platform_now_ms() - wifiAttemptAtMs) >= 0)
    {
        wifiAttemptDue = false;
        StartWifiAttempt();
    }

    if (wifiFailReason)
    {
        int reason = wifiFailReason;
        wifiFailReason = 0;
        lv_label_set_text_fmt(uic_wifiStatus, "%s (code %d)", WifiFailText(reason), reason);
    }

    if (pendingIpReady)
    {
        pendingIpReady = false;
        lv_label_set_text(ui_LabelIPData, pendingIp);

        /* Show the "API not configured" dialog only when no credentials are stored.
           (It is hidden by default in ui_Screen1_screen_init.) */
        if (!OpenSky_HasCredentials())
            lv_obj_clear_flag(uic_DialogConfigReq, LV_OBJ_FLAG_HIDDEN);
    }

    if (wifiConnectedEvent)
    {
        wifiConnectedEvent = false;

        if (wifiConnectedState)
        {

            if (lv_scr_act() == ui_Screen2)
            {
                SaveWifiCredentials(
                    selectedSSID,
                    savedPassword);

                lv_scr_load_anim(
                    ui_Screen1,
                    LV_SCR_LOAD_ANIM_FADE_IN,
                    300,
                    500,
                    false);

                lv_label_set_text(
                    uic_wifiStatus,
                    "Connected");

                lv_label_set_text(
                    uic_LabelWifiName,
                    selectedSSID);

                ESP_LOGI(
                    "WIFI",
                    "Connected newly to %s, updating Screen1 WiFi info",
                    selectedSSID);
            }
            else if (lv_scr_act() == ui_Screen1)
            {
                ESP_LOGI(
                    "WIFI",
                    "Already on Screen1, updating BOOT WiFi info");

                lv_label_set_text(
                    uic_LabelWifiName,
                    bootSSID);

                lv_label_set_text(
                    uic_LabelConnection,
                    "Connected");

                lv_obj_set_style_text_color(uic_LabelConnection, lv_color_hex(UI_C_OK), 0);
            }

            OpenSky_Init();

            ESP_LOGI(
                "OpenSky",
                "Has creds: %d",
                OpenSky_HasCredentials());

            if (!OpenSky_HasCredentials())
            {
                StartWebServer();
            }
        }
        else
        {
            lv_label_set_text(
                uic_LabelConnection,
                "Disconnected");

            lv_obj_set_style_text_color(
                uic_LabelConnection,
                lv_color_hex(UI_C_ERR),
                LV_PART_MAIN);
        }
    }
}

static void radar_update_timer_cb(void *pvParameters)
{
    static char json[65536];

    while (1)
    {
        if (wifiConnectedState &&
            OpenSky_HasCredentials())
        {
            float minLat, maxLat, minLon, maxLon;

            ComputeBBox(
                GetRadarLat(),
                GetRadarLon(),
                GetRadarRange(),
                &minLat, &maxLat, &minLon, &maxLon);

            if (OpenSky_GetAircraftJson(
                    minLat, maxLat, minLon, maxLon,
                    json, sizeof(json)))
            {
                /* Everything below touches gAircraft[] or LVGL objects, which the
                   LVGL task reads every frame: do it all under the lock.
                   (Previously the parse and the banner ran unlocked, which LVGL
                   reported as "modifying dirty areas in render".) The parse only
                   takes a few ms. A 0 ms timeout here used to fail almost always
                   because the radar redraws every 30 ms. */
                if (platform_lvgl_lock(1000))
                {
                    OpenSky_ParseAircraft(json);
                    AppState_RecordApiUpdate();

                    /* hide the "waiting for API" banner after the first fetch */
                    static bool bannerHidden = false;
                    if (!bannerHidden) {
                        AppState_HideWaitingBanner();
                        bannerHidden = true;
                    }

                    /* Reconcile FIRST: the parse rebuilt gAircraft[] from scratch,
                       so re-find the selected ICAO24 before refreshing the panel. */
                    Radar_ReconcileSelection();
                    UpdateSelectedAircraftUI();
                    Radar_Refresh();
                    platform_lvgl_unlock();
                }
            }
        }

        /* Wait for the next fetch. Meanwhile, look up the type and route of a
           newly selected aircraft. Doing it in this task means only one HTTPS
           connection is ever open. */
        TickType_t start = xTaskGetTickCount();
        while (xTaskGetTickCount() - start < pdMS_TO_TICKS(GetRefreshInterval() * 1000))
        {
            if (wifiConnectedState)
                FlightInfo_Service();
            vTaskDelay(pdMS_TO_TICKS(250));
        }
    }
}

static void RadarPredictTask(
    void *pvParameters)
{
    while (1)
    {
        if (platform_lvgl_lock(-1))
        {
            Radar_PredictAircraft();   /* writes positions the renderer reads */
            Radar_Refresh();
            AppState_UpdateAgeLabel();
            platform_lvgl_unlock();
        }

        /* 1 s is plenty: at 50 km range an airliner moves ~1 px/s, and each
           Radar_Refresh() redraws the whole 460x460 scope. */
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void LcdInitTask(void *caller)
{
    waveshare_esp32_s3_rgb_lcd_init();
    xTaskNotifyGive((TaskHandle_t)caller);
    vTaskDelete(NULL);
}

void app_main()
{
    setenv("TZ", FT_TIMEZONE, 1);   /* before anything reads the clock */
    tzset();


    vTaskDelay(pdMS_TO_TICKS(50));

    i2c_master_init();
    vTaskDelay(pdMS_TO_TICKS(50));

    i2c_write_byte(0x30, 0x18);
    i2c_write_byte(0x30, 0x10);

    gpio_reset_pin(LCD_BL_PIN);
    gpio_set_direction(LCD_BL_PIN, GPIO_MODE_OUTPUT);

    /* The interrupts that feed the display run on the core that sets it up.
       Use core 1: on core 0 they compete with Wi-Fi, and when one runs late
       the rest of that frame, down to the bottom of the screen, shifts. */
    xTaskCreatePinnedToCore(LcdInitTask, "lcd_init", 6144,
                            xTaskGetCurrentTaskHandle(), 5, NULL, 1);
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    esp_err_t ret = nvs_flash_init();

    if (ret == ESP_ERR_NVS_NO_FREE_PAGES ||
        ret == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_ERROR_CHECK(
            nvs_flash_erase());

        ret = nvs_flash_init();
    }

    ESP_ERROR_CHECK(ret);

    // Lock the mutex due to the LVGL APIs are not thread-safe
    if (platform_lvgl_lock(-1))
    {
        UI_ThemeLoad();          /* palette + backlight before anything is built */
        ui_init();

        /* Show the "waiting for API" banner immediately on boot. It will be
           hidden by the fetch task after the first successful OpenSky
           round-trip. */
        AppState_ShowWaitingBanner();

        lv_timer_create(
            ui_status_timer_cb,
            500,
            NULL);

        Radar_AttachToObject(
            uic_Imageradar);

        lv_timer_create(
            AppState_SweepTimerCb,
            30,
            NULL);

        lv_timer_create(
            AppState_AircraftUiTimerCb,
            500,
            NULL);

        Radar_SetCenter(
            50.881130f,
            -1.265500f,
            50.0f);

        UI_ThemeStartTimer();    /* auto-night schedule */

        platform_lvgl_unlock();
    }

    /* these update LVGL labels/switches, so they need the lock too */
    if (platform_lvgl_lock(-1))
    {
        LoadUnits();
        LoadTrail();
        Airports_Load();
        LoadRefreshInterval();
        LoadLcdClock();

        float lat = 50.881130f, lon = -1.265500f, range = 50.0f;
        LoadRadarSettings(&lat, &lon, &range);
        SetRadarSettings(lat, lon, range);
        platform_lvgl_unlock();
    }

    xTaskCreate(
        radar_update_timer_cb,
        "RadarTask",
        12288,
        NULL,
        5,
        NULL);

    xTaskCreatePinnedToCore(
        RadarPredictTask,
        "RadarPredict",
        4096,
        NULL,
        1,
        NULL,
        0);

    ScanWifiNetworks();
}