#pragma once
#include "esphome.h"
#include "esp_websocket_client.h"

static esp_websocket_client_handle_t vb_client = nullptr;
static esphome::microphone::Microphone *vb_mic = nullptr;
static esphome::speaker::Speaker *vb_spk = nullptr;
static volatile bool vb_recording = false;
static volatile bool vb_playing = false;

static void vb_ws_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data) {
  esp_websocket_event_data_t *data = (esp_websocket_event_data_t *)event_data;
  if (event_id == WEBSOCKET_EVENT_CONNECTED) {
    ESP_LOGI("voice_bridge", "Подключено к серверу на телефоне!");
  } else if (event_id == WEBSOCKET_EVENT_DISCONNECTED) {
    ESP_LOGW("voice_bridge", "Нет связи с сервером на телефоне");
  } else if (event_id == WEBSOCKET_EVENT_DATA) {
    if (data->op_code == 1 && data->data_len > 0) {
      if (strncmp((const char *)data->data_ptr, "PLAY", 4) == 0) {
        vb_playing = true;
        if (vb_spk != nullptr) vb_spk->start();
      } else if (strncmp((const char *)data->data_ptr, "DONE", 4) == 0) {
        vb_playing = false;
      }
    } else if (data->op_code == 2 && data->data_len > 0 && vb_playing && vb_spk != nullptr) {
      vb_spk->play((const uint8_t *)data->data_ptr, data->data_len);
    }
  }
}

void voice_bridge_init(const char *uri, esphome::microphone::Microphone *mic, esphome::speaker::Speaker *spk) {
  vb_mic = mic;
  vb_spk = spk;

  if (vb_mic != nullptr) {
    vb_mic->add_data_callback([](const std::vector<uint8_t> &data) {
      if (vb_recording && vb_client != nullptr && esp_websocket_client_is_connected(vb_client)) {
        esp_websocket_client_send_bin(vb_client, (const char *)data.data(), data.size(), pdMS_TO_TICKS(50));
      }
    });
  }

  esp_websocket_client_config_t ws_cfg = {};
  ws_cfg.uri = uri;
  ws_cfg.reconnect_timeout_ms = 3000;
  vb_client = esp_websocket_client_init(&ws_cfg);
  esp_websocket_register_events(vb_client, WEBSOCKET_EVENT_ANY, vb_ws_event_handler, nullptr);
  esp_websocket_client_start(vb_client);
}

void voice_bridge_start_record() {
  if (vb_client != nullptr && esp_websocket_client_is_connected(vb_client)) {
    esp_websocket_client_send_text(vb_client, "START", 5, pdMS_TO_TICKS(100));
    vb_recording = true;
  } else {
    ESP_LOGW("voice_bridge", "Сервер недоступен, запись отменена");
  }
}

void voice_bridge_stop_record() {
  vb_recording = false;
  if (vb_client != nullptr && esp_websocket_client_is_connected(vb_client)) {
    esp_websocket_client_send_text(vb_client, "STOP", 4, pdMS_TO_TICKS(100));
  }
}
