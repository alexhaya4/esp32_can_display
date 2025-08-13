
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_err.h"
#include "esp_log.h"
#include "driver/twai.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "lvgl.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_panel_ops.h"

static const char *TAG = "CAN_DISPLAY";

// Display pins for Waveshare ESP32-S3-LCD-4
#define PIN_NUM_SCLK    12
#define PIN_NUM_MOSI    11
#define PIN_NUM_MISO    13
#define PIN_NUM_LCD_DC  10
#define PIN_NUM_LCD_RST 14
#define PIN_NUM_LCD_CS  9
#define PIN_NUM_BK_LIGHT 2

// CAN pins
#define CAN_TX_GPIO_NUM 17
#define CAN_RX_GPIO_NUM 18
#define CAN_TARGET_ID   0x138

// Display size
#define LCD_H_RES 480
#define LCD_V_RES 480

// Global variables
static lv_obj_t *arc_gauge;
static lv_obj_t *value_label;
static QueueHandle_t can_queue;
static esp_lcd_panel_handle_t panel_handle = NULL;

// Function prototypes
static void init_display(void);
static void init_can(void);
static void create_ui(void);
static void can_task(void *arg);
static void lvgl_task(void *arg);
static void update_display(float value);
static lv_color_t get_color(float value);
static void lvgl_flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_map);

void app_main(void)
{
    ESP_LOGI(TAG, "Starting CAN Display");
    
    init_display();
    init_can();
    create_ui();
    
    can_queue = xQueueCreate(10, sizeof(float));
    
    xTaskCreate(can_task, "can_task", 4096, NULL, 5, NULL);
    xTaskCreate(lvgl_task, "lvgl_task", 4096, NULL, 4, NULL);
    
    ESP_LOGI(TAG, "Application started");
}

static void init_display(void)
{
    ESP_LOGI(TAG, "Initializing display");
    
    // Backlight
    gpio_config_t bk_gpio_config = {
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = 1ULL << PIN_NUM_BK_LIGHT
    };
    gpio_config(&bk_gpio_config);
    gpio_set_level(PIN_NUM_BK_LIGHT, 1);
    
    // SPI bus
    spi_bus_config_t bus_cfg = {
        .sclk_io_num = PIN_NUM_SCLK,
        .mosi_io_num = PIN_NUM_MOSI,
        .miso_io_num = PIN_NUM_MISO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_H_RES * 80 * sizeof(uint16_t),
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus_cfg, SPI_DMA_CH_AUTO));
    
    // LCD panel IO
    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_lcd_panel_io_spi_config_t io_config = {
        .dc_gpio_num = PIN_NUM_LCD_DC,
        .cs_gpio_num = PIN_NUM_LCD_CS,
        .pclk_hz = 20 * 1000 * 1000,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 10,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io_config, &io_handle));
    
    // LCD panel
    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = PIN_NUM_LCD_RST,
        .rgb_endian = LCD_RGB_ENDIAN_BGR,
        .bits_per_pixel = 16,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io_handle, &panel_config, &panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel_handle, true));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_handle, true));
    
    // LVGL init
    lv_init();
    
    // Display buffer
    static lv_disp_draw_buf_t draw_buf;
    static lv_color_t *buf1;
    buf1 = heap_caps_malloc(LCD_H_RES * 60 * sizeof(lv_color_t), MALLOC_CAP_DMA);
    lv_disp_draw_buf_init(&draw_buf, buf1, NULL, LCD_H_RES * 60);
    
    // Display driver
    static lv_disp_drv_t disp_drv;
    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = LCD_H_RES;
    disp_drv.ver_res = LCD_V_RES;
    disp_drv.flush_cb = lvgl_flush_cb;
    disp_drv.draw_buf = &draw_buf;
    disp_drv.user_data = panel_handle;
    lv_disp_drv_register(&disp_drv);
}

static void init_can(void)
{
    ESP_LOGI(TAG, "Initializing CAN bus");
    
    twai_timing_config_t timing_config = TWAI_TIMING_CONFIG_500KBITS();
    
    twai_filter_config_t filter_config = {
        .acceptance_code = (CAN_TARGET_ID << 21),
        .acceptance_mask = 0x1FFFFFFF,
        .single_filter = true
    };
    
    twai_general_config_t general_config = {
        .mode = TWAI_MODE_NORMAL,
        .tx_io = CAN_TX_GPIO_NUM,
        .rx_io = CAN_RX_GPIO_NUM,
        .clkout_io = TWAI_IO_UNUSED,
        .bus_off_io = TWAI_IO_UNUSED,
        .tx_queue_len = 5,
        .rx_queue_len = 20,
        .alerts_enabled = TWAI_ALERT_NONE,
        .clkout_divider = 0,
        .intr_flags = ESP_INTR_FLAG_LEVEL1
    };
    
    ESP_ERROR_CHECK(twai_driver_install(&general_config, &timing_config, &filter_config));
    ESP_ERROR_CHECK(twai_start());
    
    ESP_LOGI(TAG, "CAN bus initialized");
}

static void create_ui(void)
{
    ESP_LOGI(TAG, "Creating UI");
    
    lv_obj_set_style_bg_color(lv_scr_act(), lv_color_black(), 0);
    
    // Arc gauge
    arc_gauge = lv_arc_create(lv_scr_act());
    lv_obj_set_size(arc_gauge, 300, 300);
    lv_obj_center(arc_gauge);
    lv_arc_set_range(arc_gauge, 0, 1000);
    lv_arc_set_value(arc_gauge, 0);
    lv_arc_set_bg_angles(arc_gauge, 135, 45);
    lv_obj_set_style_arc_width(arc_gauge, 15, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc_gauge, 15, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc_gauge, lv_color_make(40, 40, 40), LV_PART_MAIN);
    lv_obj_remove_style(arc_gauge, NULL, LV_PART_KNOB);
    lv_obj_clear_flag(arc_gauge, LV_OBJ_FLAG_CLICKABLE);
    
    // Value label
    value_label = lv_label_create(lv_scr_act());
    lv_label_set_text(value_label, "0.00");
    lv_obj_set_style_text_font(value_label, &lv_font_montserrat_48, 0);
    lv_obj_set_style_text_color(value_label, lv_color_white(), 0);
    lv_obj_align(value_label, LV_ALIGN_CENTER, 0, 0);
    
    ESP_LOGI(TAG, "UI created");
}

static void can_task(void *arg)
{
    ESP_LOGI(TAG, "CAN task started");
    
    twai_message_t rx_msg;
    
    while (1) {
        if (twai_receive(&rx_msg, pdMS_TO_TICKS(1000)) == ESP_OK) {
            if (rx_msg.identifier == CAN_TARGET_ID && rx_msg.data_length_code >= 4) {
                // Extract bytes 2-3 (Intel byte order)
                int16_t raw_value = ((int16_t)rx_msg.data[3] << 8) | rx_msg.data[2];
                
                if (raw_value >= 0 && raw_value <= 1000) {
                    float processed_value = raw_value * 0.01f;
                    xQueueSend(can_queue, &processed_value, 0);
                    ESP_LOGI(TAG, "CAN Raw:%d, Processed:%.2f", raw_value, processed_value);
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static void lvgl_task(void *arg)
{
    ESP_LOGI(TAG, "LVGL task started");
    
    float new_value;
    
    while (1) {
        if (xQueueReceive(can_queue, &new_value, 0) == pdTRUE) {
            update_display(new_value);
        }
        
        lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static void update_display(float value)
{
    char value_str[16];
    snprintf(value_str, sizeof(value_str), "%.2f", value);
    lv_label_set_text(value_label, value_str);
    
    int arc_value = (int)(value * 100);
    lv_arc_set_value(arc_gauge, arc_value);
    
    lv_color_t color = get_color(value);
    lv_obj_set_style_arc_color(arc_gauge, color, LV_PART_INDICATOR);
    lv_obj_set_style_text_color(value_label, color, 0);
}

static lv_color_t get_color(float value)
{
    if (value <= 5.0f) {
        return lv_color_make(0, 255, 0);    // Green
    } else if (value <= 7.0f) {
        return lv_color_make(255, 255, 0);  // Yellow
    } else {
        return lv_color_make(255, 0, 0);    // Red
    }
}

static void lvgl_flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_map)
{
    esp_lcd_panel_handle_t panel_handle = (esp_lcd_panel_handle_t) drv->user_data;
    int offsetx1 = area->x1;
    int offsetx2 = area->x2;
    int offsety1 = area->y1;
    int offsety2 = area->y2;
    esp_lcd_panel_draw_bitmap(panel_handle, offsetx1, offsety1, offsetx2 + 1, offsety2 + 1, color_map);
    lv_disp_flush_ready(drv);
}
