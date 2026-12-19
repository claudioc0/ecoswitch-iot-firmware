/**
 * @file ssd1306_i2c.c
 * @brief Implementacao compacta do controlador SSD1306 128x64 via driver/i2c_master.h (ESP-IDF v5).
 */

#include "ssd1306_i2c.h"
#include <stdio.h>
#include <string.h>
#include "app_config.h"
#include "driver/i2c_master.h"
#include "esp_log.h"

static const char *TAG = "SSD1306_I2C";

#define SSD1306_WIDTH       128
#define SSD1306_PAGES       8
#define SSD1306_FB_SIZE     (SSD1306_WIDTH * SSD1306_PAGES)

static i2c_master_bus_handle_t s_bus_handle = NULL;
static i2c_master_dev_handle_t s_dev_handle = NULL;
static uint8_t s_framebuffer[SSD1306_FB_SIZE];

/* Fonte bitmap 5x7 ASCII imprimivel (0x20 ' ' ate 0x7E '~') */
static const uint8_t s_font5x7[95][5] = {
    {0x00, 0x00, 0x00, 0x00, 0x00}, /* ' ' */
    {0x00, 0x00, 0x5F, 0x00, 0x00}, /* '!' */
    {0x00, 0x07, 0x00, 0x07, 0x00}, /* '"' */
    {0x14, 0x7F, 0x14, 0x7F, 0x14}, /* '#' */
    {0x24, 0x2A, 0x7F, 0x2A, 0x12}, /* '$' */
    {0x23, 0x13, 0x08, 0x64, 0x62}, /* '%' */
    {0x36, 0x49, 0x55, 0x22, 0x50}, /* '&' */
    {0x00, 0x05, 0x03, 0x00, 0x00}, /* ''' */
    {0x00, 0x1C, 0x22, 0x41, 0x00}, /* '(' */
    {0x00, 0x41, 0x22, 0x1C, 0x00}, /* ')' */
    {0x14, 0x08, 0x3E, 0x08, 0x14}, /* '*' */
    {0x08, 0x08, 0x3E, 0x08, 0x08}, /* '+' */
    {0x00, 0x50, 0x30, 0x00, 0x00}, /* ',' */
    {0x08, 0x08, 0x08, 0x08, 0x08}, /* '-' */
    {0x00, 0x60, 0x60, 0x00, 0x00}, /* '.' */
    {0x20, 0x10, 0x08, 0x04, 0x02}, /* '/' */
    {0x3E, 0x51, 0x49, 0x45, 0x3E}, /* '0' */
    {0x00, 0x42, 0x7F, 0x40, 0x00}, /* '1' */
    {0x42, 0x61, 0x51, 0x49, 0x46}, /* '2' */
    {0x21, 0x41, 0x45, 0x4B, 0x31}, /* '3' */
    {0x18, 0x14, 0x12, 0x7F, 0x10}, /* '4' */
    {0x27, 0x45, 0x45, 0x45, 0x39}, /* '5' */
    {0x3C, 0x4A, 0x49, 0x49, 0x30}, /* '6' */
    {0x01, 0x71, 0x09, 0x05, 0x03}, /* '7' */
    {0x36, 0x49, 0x49, 0x49, 0x36}, /* '8' */
    {0x06, 0x49, 0x49, 0x29, 0x1E}, /* '9' */
    {0x00, 0x36, 0x36, 0x00, 0x00}, /* ':' */
    {0x00, 0x56, 0x36, 0x00, 0x00}, /* ';' */
    {0x08, 0x14, 0x22, 0x41, 0x00}, /* '<' */
    {0x14, 0x14, 0x14, 0x14, 0x14}, /* '=' */
    {0x00, 0x41, 0x22, 0x14, 0x08}, /* '>' */
    {0x02, 0x01, 0x51, 0x09, 0x06}, /* '?' */
    {0x32, 0x49, 0x79, 0x41, 0x3E}, /* '@' */
    {0x7E, 0x11, 0x11, 0x11, 0x7E}, /* 'A' */
    {0x7F, 0x49, 0x49, 0x49, 0x36}, /* 'B' */
    {0x3E, 0x41, 0x41, 0x41, 0x22}, /* 'C' */
    {0x7F, 0x41, 0x41, 0x22, 0x1C}, /* 'D' */
    {0x7F, 0x49, 0x49, 0x49, 0x41}, /* 'E' */
    {0x7F, 0x09, 0x09, 0x09, 0x01}, /* 'F' */
    {0x3E, 0x41, 0x49, 0x49, 0x7A}, /* 'G' */
    {0x7F, 0x08, 0x08, 0x08, 0x7F}, /* 'H' */
    {0x00, 0x41, 0x7F, 0x41, 0x00}, /* 'I' */
    {0x20, 0x40, 0x41, 0x3F, 0x01}, /* 'J' */
    {0x7F, 0x08, 0x14, 0x22, 0x41}, /* 'K' */
    {0x7F, 0x40, 0x40, 0x40, 0x40}, /* 'L' */
    {0x7F, 0x02, 0x0C, 0x02, 0x7F}, /* 'M' */
    {0x7F, 0x04, 0x08, 0x10, 0x7F}, /* 'N' */
    {0x3E, 0x41, 0x41, 0x41, 0x3E}, /* 'O' */
    {0x7F, 0x09, 0x09, 0x09, 0x06}, /* 'P' */
    {0x3E, 0x41, 0x51, 0x21, 0x5E}, /* 'Q' */
    {0x7F, 0x09, 0x19, 0x29, 0x46}, /* 'R' */
    {0x46, 0x49, 0x49, 0x49, 0x31}, /* 'S' */
    {0x01, 0x01, 0x7F, 0x01, 0x01}, /* 'T' */
    {0x3F, 0x40, 0x40, 0x40, 0x3F}, /* 'U' */
    {0x1F, 0x20, 0x40, 0x20, 0x1F}, /* 'V' */
    {0x3F, 0x40, 0x38, 0x40, 0x3F}, /* 'W' */
    {0x63, 0x14, 0x08, 0x14, 0x63}, /* 'X' */
    {0x07, 0x08, 0x70, 0x08, 0x07}, /* 'Y' */
    {0x61, 0x51, 0x49, 0x45, 0x43}, /* 'Z' */
    {0x00, 0x7F, 0x41, 0x41, 0x00}, /* '[' */
    {0x02, 0x04, 0x08, 0x10, 0x20}, /* '\' */
    {0x00, 0x41, 0x41, 0x7F, 0x00}, /* ']' */
    {0x04, 0x02, 0x01, 0x02, 0x04}, /* '^' */
    {0x40, 0x40, 0x40, 0x40, 0x40}, /* '_' */
    {0x00, 0x01, 0x02, 0x04, 0x00}, /* '`' */
    {0x20, 0x54, 0x54, 0x54, 0x78}, /* 'a' */
    {0x7F, 0x48, 0x44, 0x44, 0x38}, /* 'b' */
    {0x38, 0x44, 0x44, 0x44, 0x20}, /* 'c' */
    {0x38, 0x44, 0x44, 0x48, 0x7F}, /* 'd' */
    {0x38, 0x54, 0x54, 0x54, 0x18}, /* 'e' */
    {0x08, 0x7E, 0x09, 0x01, 0x02}, /* 'f' */
    {0x0C, 0x52, 0x52, 0x52, 0x3E}, /* 'g' */
    {0x7F, 0x08, 0x04, 0x04, 0x78}, /* 'h' */
    {0x00, 0x44, 0x7D, 0x40, 0x00}, /* 'i' */
    {0x20, 0x40, 0x44, 0x3D, 0x00}, /* 'j' */
    {0x7F, 0x10, 0x28, 0x44, 0x00}, /* 'k' */
    {0x00, 0x41, 0x7F, 0x40, 0x00}, /* 'l' */
    {0x7C, 0x04, 0x18, 0x04, 0x78}, /* 'm' */
    {0x7C, 0x08, 0x04, 0x04, 0x78}, /* 'n' */
    {0x38, 0x44, 0x44, 0x44, 0x38}, /* 'o' */
    {0x7C, 0x14, 0x14, 0x14, 0x08}, /* 'p' */
    {0x08, 0x14, 0x14, 0x18, 0x7C}, /* 'q' */
    {0x7C, 0x08, 0x04, 0x04, 0x08}, /* 'r' */
    {0x48, 0x54, 0x54, 0x54, 0x20}, /* 's' */
    {0x04, 0x3F, 0x44, 0x40, 0x20}, /* 't' */
    {0x3C, 0x40, 0x40, 0x20, 0x7C}, /* 'u' */
    {0x1C, 0x20, 0x40, 0x20, 0x1C}, /* 'v' */
    {0x3C, 0x40, 0x30, 0x40, 0x3C}, /* 'w' */
    {0x44, 0x28, 0x10, 0x28, 0x44}, /* 'x' */
    {0x0C, 0x50, 0x50, 0x50, 0x3C}, /* 'y' */
    {0x44, 0x64, 0x54, 0x4C, 0x44}, /* 'z' */
    {0x00, 0x08, 0x36, 0x41, 0x00}, /* '{' */
    {0x00, 0x00, 0x7F, 0x00, 0x00}, /* '|' */
    {0x00, 0x41, 0x36, 0x08, 0x00}, /* '}' */
    {0x08, 0x04, 0x08, 0x10, 0x08}  /* '~' */
};

static esp_err_t ssd1306_send_cmd_list(const uint8_t *cmds, size_t count)
{
    uint8_t buf[32];
    if (count + 1 > sizeof(buf)) {
        return ESP_ERR_INVALID_SIZE;
    }
    buf[0] = 0x00; /* Control byte Co=0, D/C#=0 (stream de comandos) */
    memcpy(&buf[1], cmds, count);
    return i2c_master_transmit(s_dev_handle, buf, count + 1, 100);
}

static void fb_draw_page_text(uint8_t page, const char *text, bool invert)
{
    if (page >= SSD1306_PAGES) {
        return;
    }
    uint8_t *row = &s_framebuffer[page * SSD1306_WIDTH];
    memset(row, invert ? 0xFF : 0x00, SSD1306_WIDTH);

    int col = 2;
    for (size_t i = 0; text[i] != '\0' && (col + 6) <= SSD1306_WIDTH; ++i) {
        char c = text[i];
        if (c < 0x20 || c > 0x7E) {
            c = '?';
        }
        const uint8_t *glyph = s_font5x7[(int)(c - 0x20)];
        for (int g = 0; g < 5; ++g) {
            const uint8_t bits = (uint8_t)(glyph[g] << 1);
            row[col++] = invert ? (uint8_t)(~bits) : bits;
        }
        row[col++] = invert ? 0xFF : 0x00;
    }
}

static esp_err_t ssd1306_flush(void)
{
    for (uint8_t page = 0; page < SSD1306_PAGES; ++page) {
        const uint8_t pos_cmds[] = {
            (uint8_t)(0xB0 | page), /* Page Start Address */
            0x00,                   /* Lower Column = 0 */
            0x10                    /* Higher Column = 0 */
        };
        esp_err_t err = ssd1306_send_cmd_list(pos_cmds, sizeof(pos_cmds));
        if (err != ESP_OK) {
            return err;
        }

        uint8_t tx_buf[1 + SSD1306_WIDTH];
        tx_buf[0] = 0x40; /* Control byte Co=0, D/C#=1 (dados GDDRAM) */
        memcpy(&tx_buf[1], &s_framebuffer[page * SSD1306_WIDTH], SSD1306_WIDTH);

        err = i2c_master_transmit(s_dev_handle, tx_buf, sizeof(tx_buf), 100);
        if (err != ESP_OK) {
            return err;
        }
    }
    return ESP_OK;
}

esp_err_t ssd1306_init(void)
{
    const i2c_master_bus_config_t bus_cfg = {
        .i2c_port = APP_I2C_PORT,
        .sda_io_num = APP_PIN_I2C_SDA,
        .scl_io_num = APP_PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &s_bus_handle));

    const i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = APP_OLED_I2C_ADDR,
        .scl_speed_hz = APP_I2C_FREQ_HZ,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(s_bus_handle, &dev_cfg, &s_dev_handle));

    static const uint8_t init_seq[] = {
        0xAE,       /* Display OFF */
        0xD5, 0x80, /* Clock Divide Ratio */
        0xA8, 0x3F, /* Multiplex 64 linhas */
        0xD3, 0x00, /* Display Offset = 0 */
        0x40,       /* Start Line = 0 */
        0x8D, 0x14, /* Charge Pump interno habilitado */
        0x20, 0x02, /* Page Addressing Mode */
        0xA1,       /* Segment Remap */
        0xC8,       /* COM Output Scan Direction remapped */
        0xDA, 0x12, /* COM Pins Hardware Config (128x64) */
        0x81, 0xCF, /* Contrast */
        0xD9, 0xF1, /* Pre-charge period */
        0xDB, 0x40, /* VCOMH Deselect Level */
        0xA4,       /* Output follows RAM */
        0xA6,       /* Normal display (nao invertido) */
        0xAF        /* Display ON */
    };

    esp_err_t err = ssd1306_send_cmd_list(init_seq, sizeof(init_seq));
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Falha ao inicializar OLED SSD1306 no endereco 0x%02X (%s)",
                 APP_OLED_I2C_ADDR, esp_err_to_name(err));
        return err;
    }

    memset(s_framebuffer, 0x00, sizeof(s_framebuffer));
    fb_draw_page_text(0, " ECOSWITCH SMART IOT ", true);
    fb_draw_page_text(3, " Inicializando RTOS..", false);
    ssd1306_flush();

    ESP_LOGI(TAG, "OLED SSD1306 128x64 inicializado via I2C (SDA=%d, SCL=%d @ %d Hz)",
             APP_PIN_I2C_SDA, APP_PIN_I2C_SCL, APP_I2C_FREQ_HZ);
    return ESP_OK;
}

static const char *fault_to_short_str(ecoswitch_fault_t fault)
{
    switch (fault) {
        case FAULT_OVERCURRENT:     return "TRIP:SOBRECORR";
        case FAULT_OVERTEMPERATURE: return "TRIP:SOBRETEMP";
        case FAULT_SENSOR_ERROR:    return "ERR:SENSOR 1W";
        default:                    return "OK";
    }
}

esp_err_t ssd1306_render_dashboard(const ecoswitch_state_t *state)
{
    if (state == NULL || s_dev_handle == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    char line[26];
    memset(s_framebuffer, 0x00, sizeof(s_framebuffer));

    /* Linha 0: Cabecalho invertido */
    if (state->active_fault != FAULT_NONE) {
        snprintf(line, sizeof(line), " !! %s !!", fault_to_short_str(state->active_fault));
    } else {
        snprintf(line, sizeof(line), " ECOSWITCH [%s]",
                 state->mqtt_connected ? "MQTT:ON" : (state->wifi_connected ? "WIFI:ON" : "LOCAL"));
    }
    fb_draw_page_text(0, line, true);

    /* Linha 2: Estado do Rele + Modo Eco */
    snprintf(line, sizeof(line), "SAIDA: %-3s | ECO: %s",
             state->relay_on ? "ON" : "OFF",
             state->eco_mode_enabled ? "ON" : "OFF");
    fb_draw_page_text(2, line, false);

    /* Linha 3: Corrente e Limite */
    snprintf(line, sizeof(line), "CORR : %5.2fA /%4.1fA",
             state->current_rms_a, state->max_current_limit_a);
    fb_draw_page_text(3, line, false);

    /* Linha 4: Potencia Ativa */
    snprintf(line, sizeof(line), "POT  : %6.1f W", state->active_power_w);
    fb_draw_page_text(4, line, false);

    /* Linha 5: Energia Acumulada (NVS) */
    snprintf(line, sizeof(line), "ENERG: %6.2f Wh", state->energy_total_wh);
    fb_draw_page_text(5, line, false);

    /* Linha 6: Temperatura do Borne 1-Wire */
    if (state->temp_sensor_ok) {
        snprintf(line, sizeof(line), "TEMP : %5.1f C (1-W)", state->temperature_c);
    } else {
        snprintf(line, sizeof(line), "TEMP : --.- C (ERR)");
    }
    fb_draw_page_text(6, line, false);

    /* Linha 7: Barra inferior (Standby ou Preview do ADC quando desligado) */
    if (state->relay_on && state->eco_mode_enabled && state->standby_seconds > 0) {
        snprintf(line, sizeof(line), "ECO CORTE EM: %2lus",
                 (unsigned long)(APP_ECO_STANDBY_TIMEOUT_S - state->standby_seconds));
    } else if (!state->relay_on) {
        snprintf(line, sizeof(line), "POT SIMUL: %5.2f A", state->sensor_preview_a);
    } else {
        snprintf(line, sizeof(line), "STATUS: OPERACAO OK");
    }
    fb_draw_page_text(7, line, false);

    return ssd1306_flush();
}
