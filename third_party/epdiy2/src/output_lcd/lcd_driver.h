#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <driver/gpio.h>


/**
 * LCD bus configuration parameters.
 */
typedef struct {
  // GPIO numbers of the parallel bus pins.
  gpio_num_t data_0;
  gpio_num_t data_1;
  gpio_num_t data_2;
  gpio_num_t data_3;
  gpio_num_t data_4;
  gpio_num_t data_5;
  gpio_num_t data_6;
  gpio_num_t data_7;


  gpio_num_t data_8;
  gpio_num_t data_9;
  gpio_num_t data_10;
  gpio_num_t data_11;
  gpio_num_t data_12;
  gpio_num_t data_13;
  gpio_num_t data_14;
  gpio_num_t data_15;

  // horizontal clock pin.
  gpio_num_t clock;
  // vertical clock pin
  gpio_num_t ckv;

  // horizontal "Start Pulse", enabling data input on the line shift register
  gpio_num_t start_pulse;
  // latch enable
  gpio_num_t leh;
  // vertical start pulse, resetting the vertical line shift register.
  gpio_num_t stv;
} lcd_bus_config_t;

/// Configuration structure for the LCD-based Epd driver.
typedef struct {
    // high time for CKV in 1/10us.
    size_t pixel_clock; // = 12000000
    int ckv_high_time; // = 70
    int line_front_porch; // = 4
    int le_high_time; // = 4
    int bus_width; // = 16
    lcd_bus_config_t bus;
} LcdEpdConfig_t;

typedef bool(*line_cb_func_t)(void*, uint8_t*);
typedef void(*frame_done_func_t)(void*);

void epd_lcd_init(const LcdEpdConfig_t* config, int display_width, int display_height);
void epd_lcd_frame_done_cb(frame_done_func_t, void* payload);
void epd_lcd_line_source_cb(line_cb_func_t, void* payload);
void epd_lcd_start_frame();
/**
 * Set the LCD pixel clock frequency in MHz.
 */
void epd_lcd_set_pixel_clock_MHz(int frequency);

// Read-only diagnostic accessors. These do not reconfigure the LCD driver.
uint32_t epd_lcd_descriptor_pixel_clock_hz(void);
uint32_t epd_lcd_configured_pixel_clock_hz(void);
uint32_t epd_lcd_effective_pixel_clock_hz(void);
uint32_t epd_lcd_cache_line_size_bytes(void);
uint32_t epd_lcd_dma_buffer_size_bytes(void);
uint32_t epd_lcd_dma_buffer_count(void);
uint32_t epd_lcd_dma_alignment_bytes(void);
uint32_t epd_lcd_psram_transfer_alignment_bytes(void);
bool epd_lcd_initial_reduction_triggered(void);
void epd_lcd_reset_runtime_diagnostics(void);
void epd_lcd_get_runtime_diagnostics(uint32_t* frame_start_count,
                                     uint32_t* dma_eof_callback_count,
                                     uint32_t* vsync_count,
                                     bool* lcd_busy);
