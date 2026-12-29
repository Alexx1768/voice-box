#pragma once
#include "esphome.h"
#include "lwip/sockets.h"
#include "lwip/netdb.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static char vb_host[64] = {0};
static int vb_port = 8096;
static int vb_sock = -1;
static esphome::microphone::Microphone *vb_mic = nullptr;
static esphome::speaker::Speaker *vb_spk = nullptr;
static volatile bool vb_recording = false;

static bool vb_send_all(int sock, const void *buf, size_t len) {
  const uint8_t *p = (const uint8_t *)buf;
  size_t sent = 0;
  while (sent < len) {
    int r = ::send(sock, p + sent, len - sent, 0);
    if (r <= 0) return false;
    sent += r;
  }
  return true;
}

static bool vb_recv_all(int sock, void *buf, size_t len) {
  uint8_t *p = (uint8_t *)buf;
  size_t recvd = 0;
  while (recvd < len) {
    int r = ::recv(sock, p + recvd, len - recvd, 0);
    if (r <= 0) return false;
    recvd += r;
  }
  return true;
}

static void vb_net_task(void *param) {
  uint8_t rx_buf[1024];
  while (true) {
    if (vb_sock < 0) {
      struct sockaddr_in dest_addr = {};
      dest_addr.sin_addr.s_addr = inet_addr(vb_host);
      dest_addr.sin_family = AF_INET;
      dest_addr.sin_port = htons(vb_port);

      int s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
      if (s >= 0) {
        if (::connect(s, (struct sockaddr *)&dest_addr, sizeof(dest_addr)) == 0) {
          vb_sock = s;
          ESP_LOGI("voice_bridge", "Подключено к телефону %s:%d!", vb_host, vb_port);
        } else {
          ::close(s);
          vTaskDelay(pdMS_TO_TICKS(3000));
          continue;
        }
      } else {
        vTaskDelay(pdMS_TO_TICKS(3000));
        continue;
      }
    }

    uint8_t hdr[5];
    if (!vb_recv_all(vb_sock, hdr, 5)) {
      ESP_LOGW("voice_bridge", "Разрыв связи с телефоном, переподключаюсь...");
      ::close(vb_sock);
      vb_sock = -1;
      vTaskDelay(pdMS_TO_TICKS(2000));
      continue;
    }

    uint8_t type = hdr[0];
    uint32_t len = (hdr[1] << 24) | (hdr[2] << 16) | (hdr[3] << 8) | hdr[4];

    if (type == 'P' && vb_spk != nullptr) {
      vb_spk->start();
    } else if (type == 'D' && len > 0) {
      size_t left = len;
      while (left > 0) {
        size_t chunk = left > sizeof(rx_buf) ? sizeof(rx_buf) : left;
        if (!vb_recv_all(vb_sock, rx_buf, chunk)) break;
        if (vb_spk != nullptr) {
          while (vb_spk->play(rx_buf, chunk) == 0) {
            vTaskDelay(pdMS_TO_TICKS(5));
          }
        }
        left -= chunk;
      }
    }
  }
}

void voice_bridge_init(const char *host, int port, esphome::microphone::Microphone *mic, esphome::speaker::Speaker *spk) {
  strncpy(vb_host, host, sizeof(vb_host) - 1);
  vb_port = port;
  vb_mic = mic;
  vb_spk = spk;

  if (vb_mic != nullptr) {
    vb_mic->add_data_callback([](const std::vector<uint8_t> &data) {
      if (vb_recording && vb_sock >= 0 && !data.empty()) {
        uint32_t len = data.size();
        uint8_t hdr[5] = {'A', (uint8_t)(len >> 24), (uint8_t)(len >> 16), (uint8_t)(len >> 8), (uint8_t)(len & 0xFF)};
        if (!vb_send_all(vb_sock, hdr, 5) || !vb_send_all(vb_sock, data.data(), len)) {
          vb_recording = false;
        }
      }
    });
  }

  xTaskCreatePinnedToCore(vb_net_task, "vb_net", 16384, nullptr, 5, nullptr, 0);
}

void voice_bridge_start_record() {
  if (vb_sock >= 0) {
    if (vb_mic != nullptr) vb_mic->start();
    uint8_t hdr[5] = {'S', 0, 0, 0, 0};
    if (vb_send_all(vb_sock, hdr, 5)) {
      vb_recording = true;
    }
  } else {
    ESP_LOGW("voice_bridge", "Телефон недоступен, запись отменена");
  }
}

void voice_bridge_stop_record() {
  vb_recording = false;
  if (vb_sock >= 0) {
    uint8_t hdr[5] = {'E', 0, 0, 0, 0};
    vb_send_all(vb_sock, hdr, 5);
  }
}
