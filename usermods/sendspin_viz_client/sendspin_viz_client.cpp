#include "wled.h"
#include "wled_metadata.h"

#include "nvs_flash.h"
#include "nvs.h"

#include "sendspin_undef_display.h"

#define SENDSPIN_ENABLE_VISUALIZER

#include "sendspin/client.h" 
#include "sendspin/visualizer_role.h"

using namespace sendspin;

class SendspinVisualizerClientUsermod : public Usermod {

  private:
    std::unique_ptr<SendspinClient> client;
    static inline bool is_connected = false;

  public:
    SendspinVisualizerClientUsermod() {
      is_connected = false;
    }


  void setup() override {
    SendspinClientConfig config;
    //config.client_id = getDeviceId();
    config.name = serverDescription; // Friendly display name
    config.product_name = WLED_PRODUCT_NAME;
    config.manufacturer = WLED_BRAND;
    config.software_version = versionString;

    client = std::make_unique<SendspinClient>(std::move(config));

    VisualizerSupportObject vis_support;

    VisualizerStreamConfig vis_stream;
    vis_stream.types = {
      VisualizerDataType::BEAT,
      VisualizerDataType::LOUDNESS,
      VisualizerDataType::F_PEAK,
      VisualizerDataType::SPECTRUM,
      VisualizerDataType::PEAK,
    };

    vis_support.buffer_capacity = 4096;

    uint16_t target_frame_rate = 1000 / strip.getFrameTime();
    vis_stream.rate_max = constrain(target_frame_rate, 1, 60);  // Set to the display refresh rate
    vis_stream.spectrum = VisualizerSpectrumConfig{
      .n_disp_bins = 32,
      .scale = VisualizerSpectrumScale::MEL,
      .f_min = 40,
      .f_max = 16000,
    };

    auto& visualizer = client->add_visualizer({.support = vis_support, .stream = vis_stream});

    nvs_flash_init(); // Might make sense to move this to core if more features use NVS in the future
  }

  void connected() override {
    is_connected = true;
  }

  void loop() override {

  }

  struct MyVisualizerListener : VisualizerRoleListener {
    // THREAD SAFETY: Data callbacks fire on a dedicated drain thread at each
    // frame's display timestamp, less VisualizerRoleConfig::display_offset_ms.
    // A frame more than 20 ms past its delivery time is dropped, so copy
    // data quickly and defer heavy processing.
    void on_loudness(int64_t client_timestamp, uint16_t loudness) override {
        //update_vu_meter(loudness);
    }

    void on_f_peak(int64_t client_timestamp, uint16_t frequency_hz, uint16_t amplitude) override {
        //update_peak_display(frequency_hz, amplitude);
    }

    void on_spectrum(int64_t client_timestamp, const std::vector<uint16_t>& bins) override {
        //update_spectrum_bars(bins);
    }

    // Musical beat events; downbeat marks a bar start when the server tracks downbeats.
    void on_beat(int64_t client_timestamp, bool downbeat) override {
        //trigger_beat_animation(downbeat);
    }

    // Energy onset (transient) events, independent of musical timing.
    void on_peak(int64_t client_timestamp, uint8_t strength) override {
        //trigger_flash(strength);
    }

    // Called from the main loop thread.
    void on_visualizer_stream_start(const ServerVisualizerStreamObject& stream) override { }
    void on_visualizer_stream_end() override { }
    void on_visualizer_stream_clear() override { }
  };

  struct MyNetworkProvider : SendspinNetworkProvider {
    bool is_network_ready() override {
      return is_connected;  // Your platform's network check
    }
  };

  class NvsPersistence : public SendspinPersistenceProvider {
    private:
      nvs_handle_t _handle = 0;
      bool _is_open = false;

    public:
      NvsPersistence(const char* namespace_name = "sendspin_viz") { // 15 char max
        esp_err_t err = nvs_open(namespace_name, NVS_READWRITE, &_handle);
        if (err == ESP_OK) {
          _is_open = true;
        }
      }

      ~NvsPersistence() override {
        if (_is_open) {
          nvs_close(_handle);
        }
      }

    std::optional<std::vector<uint8_t>> load_blob(const std::string& key) override {
      if (!_is_open) return std::nullopt;

      // No sendspin NVS blob exceeds 64 bytes, so fixed buffer is sufficient.
      uint8_t buf[64];
      size_t length = sizeof(buf); 

      esp_err_t err = nvs_get_blob(_handle, key.c_str(), buf, &length);

      if (err == ESP_OK) {
        return std::vector<uint8_t>(buf, buf + length);
      } 
      
      // Overflow or other NVS read errors
      return std::nullopt;
    }

    bool save_blob(const std::string& key, const uint8_t* data, size_t len) override {
      if (!_is_open) return false;

      esp_err_t err = nvs_set_blob(_handle, key.c_str(), data, len);
      return err == ESP_OK;
    }

    bool commit() override {
      // Actually write to flash
      if (!_is_open) return false;
      
      esp_err_t err = nvs_commit(_handle);
      return err == ESP_OK;
    }
  };
};

static SendspinVisualizerClientUsermod sendspin_viz_client;
REGISTER_USERMOD(sendspin_viz_client);