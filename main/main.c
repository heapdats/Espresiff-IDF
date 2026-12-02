#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2c_master.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_err.h"

static const char *TAG = "AHT20";

// I2C Configuration
#define I2C_PORT            I2C_NUM_0
#define I2C_SDA_PIN         GPIO_NUM_21
#define I2C_SCL_PIN         GPIO_NUM_22
#define I2C_FREQ_HZ         100000

// AHT20 Commands & Address
#define AHT20_ADDR          0x38
#define AHT20_CMD_STATUS    0x71
#define AHT20_CMD_INIT      0xBE
#define AHT20_CMD_TRIGGER   0xAC

static void i2c_scan_bus(i2c_master_bus_handle_t bus_handle)
{
    ESP_LOGI(TAG, "Scanning I2C bus (SDA=GPIO%d, SCL=GPIO%d)...", I2C_SDA_PIN, I2C_SCL_PIN);
    int devices_found = 0;

    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        if (i2c_master_probe(bus_handle, addr, 50) == ESP_OK) {
            ESP_LOGI(TAG, " -> Found I2C device at address 0x%02X", addr);
            devices_found++;
        }
    }

    if (devices_found == 0) {
        ESP_LOGE(TAG, "No I2C devices found! Check SDA/SCL pins, wiring, and 3.3V power.");
    }
}

static esp_err_t aht20_init(i2c_master_dev_handle_t dev_handle)
{
    vTaskDelay(pdMS_TO_TICKS(50));

    uint8_t status_cmd = AHT20_CMD_STATUS;
    uint8_t status = 0;
    esp_err_t ret = i2c_master_transmit_receive(dev_handle, &status_cmd, 1, &status, 1, 100);
    if (ret != ESP_OK) {
        return ret;
    }

    if ((status & 0x08) == 0) {
        ESP_LOGI(TAG, "Calibrating AHT20...");
        uint8_t init_cmd[3] = {AHT20_CMD_INIT, 0x08, 0x00};
        ret = i2c_master_transmit(dev_handle, init_cmd, sizeof(init_cmd), 100);
        if (ret != ESP_OK) {
            return ret;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    return ESP_OK;
}

static esp_err_t aht20_read(i2c_master_dev_handle_t dev_handle, float *temperature, float *humidity)
{
    uint8_t trigger_cmd[3] = {AHT20_CMD_TRIGGER, 0x33, 0x00};
    esp_err_t ret = i2c_master_transmit(dev_handle, trigger_cmd, sizeof(trigger_cmd), 100);
    if (ret != ESP_OK) {
        return ret;
    }

    vTaskDelay(pdMS_TO_TICKS(80));

    uint8_t data[6] = {0};
    int retries = 10;
    while (retries-- > 0) {
        ret = i2c_master_receive(dev_handle, data, sizeof(data), 100);
        if (ret != ESP_OK) {
            return ret;
        }
        if ((data[0] & 0x80) == 0) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    if (data[0] & 0x80) {
        ESP_LOGW(TAG, "Sensor busy timeout");
        return ESP_ERR_TIMEOUT;
    }

    uint32_t raw_hum = ((uint32_t)data[1] << 12) |
                       ((uint32_t)data[2] << 4)  |
                       ((uint32_t)data[3] >> 4);

    uint32_t raw_temp = (((uint32_t)data[3] & 0x0F) << 16) |
                        ((uint32_t)data[4] << 8)           |
                        (uint32_t)data[5];

    *humidity = ((float)raw_hum / 1048576.0f) * 100.0f;
    *temperature = (((float)raw_temp / 1048576.0f) * 200.0f) - 50.0f;

    return ESP_OK;
}

void app_main(void)
{
    i2c_master_bus_config_t bus_cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = I2C_PORT,
        .sda_io_num = I2C_SDA_PIN,
        .scl_io_num = I2C_SCL_PIN,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus_handle;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus_handle));

    // Scan bus first to verify wiring
    i2c_scan_bus(bus_handle);

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AHT20_ADDR,
        .scl_speed_hz = I2C_FREQ_HZ,
    };
    i2c_master_dev_handle_t aht20_handle;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus_handle, &dev_cfg, &aht20_handle));

    // Wait until AHT20 responds on the bus
    while (aht20_init(aht20_handle) != ESP_OK) {
        ESP_LOGW(TAG, "AHT20 not responding at 0x%02X, retrying in 2s...", AHT20_ADDR);
        vTaskDelay(pdMS_TO_TICKS(2000));
    }

    ESP_LOGI(TAG, "AHT20 initialized successfully!");

    float temperature = 0.0f;
    float humidity = 0.0f;

    while (1) {
        if (aht20_read(aht20_handle, &temperature, &humidity) == ESP_OK) {
            ESP_LOGI(TAG, "Temperature: %.2f C | Humidity: %.2f %%", temperature, humidity);
        } else {
            ESP_LOGE(TAG, "Failed to read from AHT20");
        }
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}