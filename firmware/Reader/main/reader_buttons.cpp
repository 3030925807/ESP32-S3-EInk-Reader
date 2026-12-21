#include "reader_buttons.h"
#include "driver/i2c.h"
#include "esp_timer.h"
#include "esp_sleep.h"
#include <cstdio>

namespace reader {
namespace {
constexpr auto KeyBus=I2C_NUM_0;
constexpr uint8_t KeyAddress=0x20;
constexpr TickType_t Timeout=pdMS_TO_TICKS(30);
}
ButtonAction ReaderButtons::poll() {
    adc_buttons::ButtonEvent edge;
    bool changed=adc_buttons::pollButtonEvent(edge);
    bool idle=!ready && adc_buttons::readButton()==adc_buttons::ReaderButton::NONE;
    return update(esp_timer_get_time(),idle,changed ? &edge : nullptr);
}

void ReaderInput::begin() {
    adc_buttons::initAdcButtons();
    i2c_config_t config={};
    config.mode=I2C_MODE_MASTER;
    config.sda_io_num=GPIO_NUM_39;
    config.scl_io_num=GPIO_NUM_40;
    config.sda_pullup_en=GPIO_PULLUP_DISABLE;
    config.scl_pullup_en=GPIO_PULLUP_DISABLE;
    config.master.clk_speed=100000;
    esp_err_t err=i2c_param_config(KeyBus,&config);
    if (err==ESP_OK) err=i2c_driver_install(KeyBus,I2C_MODE_MASTER,0,0,0);
    if (err==ESP_OK) {
        const uint8_t released=0xff;
        uint8_t port=0;
        err=i2c_master_write_to_device(KeyBus,KeyAddress,&released,1,Timeout);
        if (err==ESP_OK) err=i2c_master_read_from_device(KeyBus,KeyAddress,&port,1,Timeout);
        if (err==ESP_OK) {
            connected=true;
            printf("[READER KEYS] PCF8574 addr=0x20 port=0x%02X ADC=ON\n",port);
            return;
        }
        i2c_driver_delete(KeyBus);
    }
    printf("[READER KEYS] ADC only: %s\n",esp_err_to_name(err));
}

ButtonAction ReaderInput::poll() {
    const auto onboard=adc.poll();
    auto external=ButtonAction::None;
    const int64_t now=esp_timer_get_time();
    if (connected && now>=nextSampleUs) {
        uint8_t port;
        const esp_err_t err=i2c_master_read_from_device(KeyBus,KeyAddress,&port,1,Timeout);
        if (err==ESP_OK) {
            external=keys.sample(port,now);
            nextSampleUs=now+20000;
        } else {
            keys=PcfKeys{};
            if (!readFailed) printf("[READER KEYS] read: %s\n",esp_err_to_name(err));
            nextSampleUs=now+1000000;
        }
        readFailed=err!=ESP_OK;
    }
    if (onboard!=ButtonAction::None) {
        keys=PcfKeys{};
        lastHoldUs=adc.lastHoldUs;
        return external==ButtonAction::None ? onboard : ButtonAction::None;
    }
    if (external!=ButtonAction::None) {
        adc=ReaderButtons{};
        lastHoldUs=0;
    }
    return external;
}

bool ReaderInput::sleepUntilBack() {
    // run() calls this only at a settled display boundary on its foreground task.
    const auto enablePin=GPIO_NUM_46;
    if (gpio_get_level(enablePin)) return false;
    if (!connected || gpio_hold_en(enablePin)!=ESP_OK) {
        puts("[READER SLEEP] entry unavailable");
        return true;
    }
    esp_err_t err=esp_sleep_enable_timer_wakeup(400000);
    if (err==ESP_OK) {
        puts("[READER SLEEP] light sleep; hold P3 to wake");
        for (;;) {
            err=esp_light_sleep_start();
            if (err!=ESP_OK) break;
            uint8_t port;
            err=i2c_master_read_from_device(KeyBus,KeyAddress,&port,1,Timeout);
            if (err!=ESP_OK) break;
            if (port==0xf7) {
                vTaskDelay(pdMS_TO_TICKS(20));
                err=i2c_master_read_from_device(KeyBus,KeyAddress,&port,1,Timeout);
                if (err!=ESP_OK || port==0xf7) break;
            }
            vTaskDelay(1);
        }
        if (esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER)!=ESP_OK) err=ESP_FAIL;
    }
    // Keep the output latch low when releasing the pad. Never continue drawing
    // if we cannot confirm control of the panel's high-voltage enable.
    if (gpio_set_level(enablePin,0)!=ESP_OK || gpio_hold_dis(enablePin)!=ESP_OK ||
        gpio_get_level(enablePin)) return false;
    requireRelease();
    printf("[READER SLEEP] returned %s GPIO46=0\n",esp_err_to_name(err));
    return true;
}
}
