#include "esp_zigbee_core.h"
#include "esp_zigbee_attribute.h"
#include "zcl/esp_zigbee_zcl_on_off.h"
#include "zcl/esp_zigbee_zcl_command.h"
#include "zcl/esp_zigbee_zcl_power_config.h"
#include "ha/esp_zigbee_ha_standard.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "led_strip.h"

#define TAG "ZIGBEE_LED"

static uint8_t ENDPOINT_ID_DOOR1 = 1;
static uint8_t ENDPOINT_ID_DOOR2 = 2;

// OnOff cluster configuration - false = closed, true = open
static bool g_door1_status = false;
static bool g_door2_status = false;

// Battery configuration
static uint8_t g_battery_percentage = 100; // 100% (0-200, where 200 = 100%)
static uint8_t g_battery_voltage = 30; // 3.0V (in units of 100mV)

// Device info
static char MODEL_ID[] = {9, 'M', 'a', 'i', 'l', 'b', 'o', 'x', 'R', 'X'};
static char MANUFACTURER_NAME[] = {7, 'T', 'a', 'r', 'b', 'e', 'l', 'l'};
static char LOCATION_DOOR1[] = {6, 'D', 'o', 'o', 'r', ' ', '1'};
static char LOCATION_DOOR2[] = {6, 'D', 'o', 'o', 'r', ' ', '2'};

// RGB LED Configuration
#define LED_GPIO 8
#define LED_STRIP_LED_NUMBERS 1

// Zigbee Configuration
#define INSTALLCODE_POLICY_ENABLE false
#define ED_AGING_TIMEOUT ESP_ZB_ED_AGING_TIMEOUT_64MIN
#define ED_KEEP_ALIVE 3000

// Default End Device config
#define ESP_ZB_ZED_CONFIG()                      \
    {                                            \
        .esp_zb_role = ESP_ZB_DEVICE_TYPE_ED,    \
        .install_code_policy = INSTALLCODE_POLICY_ENABLE, \
        .nwk_cfg = {                             \
            .zed_cfg = {                         \
                .ed_timeout = ED_AGING_TIMEOUT,  \
                .keep_alive = ED_KEEP_ALIVE,     \
            },                                   \
        },                                       \
    }

#define ESP_ZB_DEFAULT_RADIO_CONFIG()            \
    {                                            \
        .radio_mode = ZB_RADIO_MODE_NATIVE,      \
    }

#define ESP_ZB_DEFAULT_HOST_CONFIG()             \
    {                                            \
        .host_connection_mode = ZB_HOST_CONNECTION_MODE_NONE, \
    }

// Global variables
static led_strip_handle_t led_strip = NULL;
static bool zigbee_paired = false;
static uint8_t led_state = 0;

// Function to set RGB LED color
static void set_led_color(uint8_t r, uint8_t g, uint8_t b) {
    if (led_strip) {
        ESP_ERROR_CHECK(led_strip_set_pixel(led_strip, 0, r, g, b));
        ESP_ERROR_CHECK(led_strip_refresh(led_strip));
    }
}

// Initialize RGB LED
static esp_err_t init_rgb_led(void) {
    led_strip_config_t strip_config = {
        .strip_gpio_num = LED_GPIO,
        .max_leds = LED_STRIP_LED_NUMBERS,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
        .flags = {
            .invert_out = false,
        }
    };
    
    led_strip_rmt_config_t rmt_config = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000, // 10MHz
        .mem_block_symbols = 64,
        .flags = {
            .with_dma = false,
        }
    };
    
    ESP_ERROR_CHECK(led_strip_new_rmt_device(&strip_config, &rmt_config, &led_strip));
    
    // Turn off LED initially
    set_led_color(0, 0, 0);
    return ESP_OK;
}

// Send Zigbee Door 1 state update using OnOff cluster
static void send_door1_state(bool open)
{
    if (!zigbee_paired) {
        return;
    }

    ESP_LOGI(TAG, "Reporting Door 1 state: %s", open ? "OPEN" : "CLOSED");

    // Update the status (true = open/on, false = closed/off)
    g_door1_status = open;
    
    // Update local attribute value
    esp_zb_zcl_set_attribute_val(ENDPOINT_ID_DOOR1,
                                 ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
                                 ESP_ZB_ZCL_CLUSTER_CLIENT_ROLE,
                                 ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID,
                                 &g_door1_status,
                                 false);

    // Build and send the report request
    esp_zb_zcl_report_attr_cmd_t report_req;
    memset(&report_req, 0, sizeof(report_req));

    report_req.zcl_basic_cmd.dst_addr_u.addr_short = 0x0000;
    report_req.zcl_basic_cmd.dst_endpoint = 1;
    report_req.zcl_basic_cmd.src_endpoint = ENDPOINT_ID_DOOR1;
    report_req.address_mode = ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT;
    report_req.clusterID = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF;
    report_req.attributeID = ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID;

    esp_zb_zcl_report_attr_cmd_req(&report_req);
    ESP_LOGI(TAG, "Door 1 OnOff report sent");
}

// Send Zigbee Door 2 state update using OnOff cluster
static void send_door2_state(bool open)
{
    if (!zigbee_paired) {
        return;
    }

    ESP_LOGI(TAG, "Reporting Door 2 state: %s", open ? "OPEN" : "CLOSED");

    // Update the status
    g_door2_status = open;
    
    // Update local attribute value
    esp_zb_zcl_set_attribute_val(ENDPOINT_ID_DOOR2,
                                 ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
                                 ESP_ZB_ZCL_CLUSTER_CLIENT_ROLE,
                                 ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID,
                                 &g_door2_status,
                                 false);

    // Build and send the report request
    esp_zb_zcl_report_attr_cmd_t report_req;
    memset(&report_req, 0, sizeof(report_req));

    report_req.zcl_basic_cmd.dst_addr_u.addr_short = 0x0000;
    report_req.zcl_basic_cmd.dst_endpoint = 1;
    report_req.zcl_basic_cmd.src_endpoint = ENDPOINT_ID_DOOR2;
    report_req.address_mode = ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT;
    report_req.clusterID = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF;
    report_req.attributeID = ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID;

    esp_zb_zcl_report_attr_cmd_req(&report_req);
    ESP_LOGI(TAG, "Door 2 OnOff report sent");
}

// Send battery level update
static void send_battery_update()
{
    if (!zigbee_paired) {
        return;
    }

    ESP_LOGI(TAG, "Reporting battery level: %d%%", g_battery_percentage / 2);

    // Update local attribute value
    esp_zb_zcl_set_attribute_val(ENDPOINT_ID_DOOR1,
                                 ESP_ZB_ZCL_CLUSTER_ID_POWER_CONFIG,
                                 ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
                                 ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_PERCENTAGE_REMAINING_ID,
                                 &g_battery_percentage,
                                 false);

    // Build and send the report request
    esp_zb_zcl_report_attr_cmd_t report_req;
    memset(&report_req, 0, sizeof(report_req));

    report_req.zcl_basic_cmd.dst_addr_u.addr_short = 0x0000;
    report_req.zcl_basic_cmd.dst_endpoint = 1;
    report_req.zcl_basic_cmd.src_endpoint = ENDPOINT_ID_DOOR1;
    report_req.address_mode = ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT;
    report_req.clusterID = ESP_ZB_ZCL_CLUSTER_ID_POWER_CONFIG;
    report_req.attributeID = ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_PERCENTAGE_REMAINING_ID;

    esp_zb_zcl_report_attr_cmd_req(&report_req);
}

// LED blink task
static void led_blink_task(void *pvParameters) {
    while (1) {
        if (zigbee_paired) {
            // Turn LED on (blue) - Door 1 OPEN
            set_led_color(0, 0, 255);
            led_state = 1;
            send_door1_state(true);
            ESP_LOGI(TAG, "LED ON (Blue) - Door 1 OPEN");
            
            vTaskDelay(pdMS_TO_TICKS(1000));
            
            // Turn LED off - Door 1 CLOSED
            set_led_color(0, 0, 0);
            led_state = 0;
            send_door1_state(false);
            ESP_LOGI(TAG, "LED OFF - Door 1 CLOSED");
            
            vTaskDelay(pdMS_TO_TICKS(5000));
        } else {
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}

// Zigbee attribute write handler
static esp_err_t zb_attribute_handler(const esp_zb_zcl_set_attr_value_message_t *message)
{
    esp_err_t ret = ESP_OK;
    
    ESP_LOGI(TAG, "Attribute write - endpoint:%d, cluster:0x%x, attr:0x%x",
             message->info.dst_endpoint, message->info.cluster,
             message->attribute.id);
    
    return ret;
}

// Zigbee action handler
static esp_err_t zb_action_handler(esp_zb_core_action_callback_id_t callback_id, const void *message)
{
    esp_err_t ret = ESP_OK;
    
    switch (callback_id) {
    case ESP_ZB_CORE_SET_ATTR_VALUE_CB_ID:
        ret = zb_attribute_handler((esp_zb_zcl_set_attr_value_message_t *)message);
        break;
    default:
        ESP_LOGW(TAG, "Receive Zigbee action(0x%x) callback", callback_id);
        break;
    }
    
    return ret;
}

// Zigbee signal handler
void esp_zb_app_signal_handler(esp_zb_app_signal_t *signal_struct) {
    uint32_t *p_sg_p = signal_struct->p_app_signal;
    esp_err_t err_status = signal_struct->esp_err_status;
    esp_zb_app_signal_type_t sig_type = (esp_zb_app_signal_type_t)*p_sg_p;
    
    switch (sig_type) {
    case ESP_ZB_ZDO_SIGNAL_SKIP_STARTUP:
        ESP_LOGI(TAG, "Zigbee stack initialized");
        esp_zb_bdb_start_top_level_commissioning(ESP_ZB_BDB_MODE_INITIALIZATION);
        break;
        
    case ESP_ZB_BDB_SIGNAL_DEVICE_FIRST_START:
    case ESP_ZB_BDB_SIGNAL_DEVICE_REBOOT:
        if (err_status == ESP_OK) {
            ESP_LOGI(TAG, "Device started. Checking pairing status...");
            if (esp_zb_bdb_dev_joined()) {
                ESP_LOGI(TAG, "Already paired! Starting normal operation.");
                zigbee_paired = true;
                set_led_color(0, 0, 0); // Turn off LED
            } else {
                ESP_LOGI(TAG, "Not paired. Starting commissioning (pairing mode)...");
                set_led_color(0, 255, 0); // Green for pairing mode
                esp_zb_bdb_start_top_level_commissioning(ESP_ZB_BDB_MODE_NETWORK_STEERING);
            }
        } else {
            ESP_LOGE(TAG, "Failed to initialize Zigbee stack (status: %s)", esp_err_to_name(err_status));
        }
        break;
        
    case ESP_ZB_BDB_SIGNAL_STEERING:
        if (err_status == ESP_OK) {
            esp_zb_ieee_addr_t extended_pan_id;
            esp_zb_get_extended_pan_id(extended_pan_id);
            ESP_LOGI(TAG, "Joined network successfully (Extended PAN ID: %02x:%02x:%02x:%02x:%02x:%02x:%02x:%02x)",
                     extended_pan_id[7], extended_pan_id[6], extended_pan_id[5], extended_pan_id[4],
                     extended_pan_id[3], extended_pan_id[2], extended_pan_id[1], extended_pan_id[0]);
            zigbee_paired = true;
            set_led_color(0, 0, 0); // Turn off LED once paired
        } else {
            ESP_LOGI(TAG, "Network steering was not successful (status: %s)", esp_err_to_name(err_status));
            // Retry after 1 second
            vTaskDelay(pdMS_TO_TICKS(1000));
            esp_zb_bdb_start_top_level_commissioning(ESP_ZB_BDB_MODE_NETWORK_STEERING);
        }
        break;
        
    default:
        ESP_LOGI(TAG, "ZDO signal: %s (0x%x), status: %s", 
                 esp_zb_zdo_signal_to_string(sig_type), sig_type, esp_err_to_name(err_status));
        break;
    }
}

// Create Zigbee endpoints
static void esp_zb_task(void *pvParameters)
{
    // Initialize Zigbee stack
    esp_zb_cfg_t zb_nwk_cfg = ESP_ZB_ZED_CONFIG();
    esp_zb_init(&zb_nwk_cfg);
    
    uint16_t zeroAttr = 0;
    
    // Create endpoint list
    esp_zb_ep_list_t *ep_list = esp_zb_ep_list_create();
    
    // ==================== ENDPOINT 1: Door 1 + Battery ====================
    // Basic cluster
    esp_zb_basic_cluster_cfg_t basic_cfg;
    basic_cfg.zcl_version = ESP_ZB_ZCL_BASIC_ZCL_VERSION_DEFAULT_VALUE;
    basic_cfg.power_source = 3; // Battery
    esp_zb_attribute_list_t *basic_cluster = esp_zb_basic_cluster_create(&basic_cfg);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_MANUFACTURER_NAME_ID, MANUFACTURER_NAME);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID, MODEL_ID);
    esp_zb_basic_cluster_add_attr(basic_cluster, ESP_ZB_ZCL_ATTR_BASIC_LOCATION_DESCRIPTION_ID, LOCATION_DOOR1);
    
    // Identify cluster
    esp_zb_attribute_list_t *identify_cluster1 = esp_zb_zcl_attr_list_create(ESP_ZB_ZCL_CLUSTER_ID_IDENTIFY);
    esp_zb_identify_cluster_add_attr(identify_cluster1, ESP_ZB_ZCL_ATTR_IDENTIFY_IDENTIFY_TIME_ID, &zeroAttr);

    // OnOff cluster for Door 1 (as CLIENT role, like Aqara)
    esp_zb_attribute_list_t *onoff_cluster1 = esp_zb_zcl_attr_list_create(ESP_ZB_ZCL_CLUSTER_ID_ON_OFF);
    esp_zb_on_off_cluster_add_attr(onoff_cluster1, ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID, &g_door1_status);
    
    // Power Configuration cluster (battery)
    esp_zb_power_config_cluster_cfg_t power_cfg = {
        .main_voltage = 0,
        .main_freq = 0,
    };
    esp_zb_attribute_list_t *power_cluster = esp_zb_power_config_cluster_create(&power_cfg);
    esp_zb_power_config_cluster_add_attr(power_cluster, ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_VOLTAGE_ID, &g_battery_voltage);
    esp_zb_power_config_cluster_add_attr(power_cluster, ESP_ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_PERCENTAGE_REMAINING_ID, &g_battery_percentage);
    
    // Create cluster list for Door 1
    esp_zb_cluster_list_t *cluster_list1 = esp_zb_zcl_cluster_list_create();
    esp_zb_cluster_list_add_basic_cluster(cluster_list1, basic_cluster, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    esp_zb_cluster_list_add_identify_cluster(cluster_list1, identify_cluster1, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    esp_zb_cluster_list_add_on_off_cluster(cluster_list1, onoff_cluster1, ESP_ZB_ZCL_CLUSTER_CLIENT_ROLE);
    esp_zb_cluster_list_add_power_config_cluster(cluster_list1, power_cluster, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);

    // Configure endpoint 1 - Use custom device ID like Aqara
    esp_zb_endpoint_config_t endpoint_config1 = {
        .endpoint = ENDPOINT_ID_DOOR1,
        .app_profile_id = ESP_ZB_AF_HA_PROFILE_ID,
        .app_device_id = 0x5F01,  // Aqara's custom device type for contact sensor
        .app_device_version = 0,
    };
    esp_zb_ep_list_add_ep(ep_list, cluster_list1, endpoint_config1);
    
    // ==================== ENDPOINT 2: Door 2 ====================
    // Basic cluster for Door 2
    esp_zb_basic_cluster_cfg_t basic_cfg2;
    basic_cfg2.zcl_version = ESP_ZB_ZCL_BASIC_ZCL_VERSION_DEFAULT_VALUE;
    basic_cfg2.power_source = 3; // Battery
    esp_zb_attribute_list_t *basic_cluster2 = esp_zb_basic_cluster_create(&basic_cfg2);
    esp_zb_basic_cluster_add_attr(basic_cluster2, ESP_ZB_ZCL_ATTR_BASIC_LOCATION_DESCRIPTION_ID, LOCATION_DOOR2);
    
    // Identify cluster for Door 2
    esp_zb_attribute_list_t *identify_cluster2 = esp_zb_zcl_attr_list_create(ESP_ZB_ZCL_CLUSTER_ID_IDENTIFY);
    esp_zb_identify_cluster_add_attr(identify_cluster2, ESP_ZB_ZCL_ATTR_IDENTIFY_IDENTIFY_TIME_ID, &zeroAttr);

    // OnOff cluster for Door 2 (as CLIENT role, like Aqara)
    esp_zb_attribute_list_t *onoff_cluster2 = esp_zb_zcl_attr_list_create(ESP_ZB_ZCL_CLUSTER_ID_ON_OFF);
    esp_zb_on_off_cluster_add_attr(onoff_cluster2, ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID, &g_door2_status);
    
    // Create cluster list for Door 2
    esp_zb_cluster_list_t *cluster_list2 = esp_zb_zcl_cluster_list_create();
    esp_zb_cluster_list_add_basic_cluster(cluster_list2, basic_cluster2, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    esp_zb_cluster_list_add_identify_cluster(cluster_list2, identify_cluster2, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    esp_zb_cluster_list_add_on_off_cluster(cluster_list2, onoff_cluster2, ESP_ZB_ZCL_CLUSTER_CLIENT_ROLE);

    // Configure endpoint 2 - Use custom device ID like Aqara
    esp_zb_endpoint_config_t endpoint_config2 = {
        .endpoint = ENDPOINT_ID_DOOR2,
        .app_profile_id = ESP_ZB_AF_HA_PROFILE_ID,
        .app_device_id = 0x5F01,  // Aqara's custom device type for contact sensor
        .app_device_version = 0,
    };
    esp_zb_ep_list_add_ep(ep_list, cluster_list2, endpoint_config2);
    
    // Register device
    esp_zb_device_register(ep_list);
    
    // Register action handler
    esp_zb_core_action_handler_register(zb_action_handler);

    // Configure default channels
    ESP_ERROR_CHECK(esp_zb_set_primary_network_channel_set(ESP_ZB_TRANSCEIVER_ALL_CHANNELS_MASK));

    // Start Zigbee stack
    ESP_ERROR_CHECK(esp_zb_start(false));

    // Run Zigbee main loop
    esp_zb_stack_main_loop();
}


extern "C" void app_main(void) {
    // Initialize default NVS partition
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
    
    // UNCOMMENT THESE TWO LINES TO RESET ZIGBEE PAIRING (then re-comment and reflash)
    // ESP_LOGI(TAG, "Erasing Zigbee pairing data...");
    // esp_zb_nvram_erase_at_start(true);
        
    ESP_LOGI(TAG, "ESP32-C6 Zigbee LED Controller Starting...");
    
    // Initialize RGB LED
    init_rgb_led();
    
    // Create LED blink task
    xTaskCreate(led_blink_task, "led_blink", 2048, NULL, 5, NULL);
    
    // Start Zigbee stack
    esp_zb_platform_config_t config = {
        .radio_config = ESP_ZB_DEFAULT_RADIO_CONFIG(),
        .host_config = ESP_ZB_DEFAULT_HOST_CONFIG(),
    };
    ESP_ERROR_CHECK(esp_zb_platform_config(&config));
    
    xTaskCreate(esp_zb_task, "Zigbee_main", 4096, NULL, 5, NULL);
}