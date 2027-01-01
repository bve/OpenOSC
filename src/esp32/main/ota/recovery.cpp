#include "boot.hpp"
#include "http_origin.hpp"
#include "local_name.hpp"
#include "network_identity.hpp"
#include "partition_migration.hpp"
#include "upload.hpp"
#include "watchdog.hpp"
#include "web_network.hpp"
#include "web_page.hpp"
#include "web_layout.hpp"
#include "web_access_storage.hpp"
#include "wifi_settings.hpp"
#include "target.hpp"
#include "driver/gpio.h"
#include "esp_system.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace openosc::companion {
namespace {
constexpr char Page[] = R"html(
<main>
<form class="panel mode" method="post" action="/boot">
<div><h3>)html" OPENOSC_COMPANION_CHIP R"html( Recovery</h3><p class="hint">Start the module application or install an application image.</p></div>
<button>Start module application</button>
</form>
<section aria-labelledby="firmware-heading">
<h2 id="firmware-heading">)html" OPENOSC_COMPANION_CHIP R"html( Update</h2>
<p class="hint">After an interrupted update, reconnect to the same Wi-Fi network and upload the module application again from this page.</p>
)html";
esp_err_t recoveryPage(httpd_req_t *req, bool unsafeTable, bool forced) {
    if (unsafeTable)
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "Partition table verification failed. Follow the Wireless Module USB installation instructions.");
    if (web::begin(req) != ESP_OK || httpd_resp_sendstr_chunk(req, Page) != ESP_OK ||
        ota::updateControls(req, false) != ESP_OK ||
        httpd_resp_sendstr_chunk(req, "</section>") != ESP_OK ||
        (forced && httpd_resp_sendstr_chunk(req, R"html(
<form class="panel row" method="post" action="/reset-web-password">
<div><h3>Web UI password</h3><p class="hint">Clear the application password and sign out all browsers.</p></div>
<button>Clear web password</button>
</form>
)html") != ESP_OK) || httpd_resp_sendstr_chunk(req, "</main>") != ESP_OK)
        return ESP_FAIL;
    return web::end(req);
}
constexpr auto WebTimeout = pdMS_TO_TICKS(120000);

bool forcedRecovery() {
    constexpr auto pin = gpio_num_t(CONFIG_BOOTLOADER_NUM_PIN_FACTORY_RESET);
    gpio_set_direction(pin, GPIO_MODE_INPUT);
    gpio_set_pull_mode(pin, GPIO_PULLUP_ONLY);
    return !gpio_get_level(pin);
}

class Recovery {
public:
    bool start(bool settingsReady) {
        if (!ota::recoveryAvailable()) return false;
        handoff_ = settingsReady ? ota::loadWebNetwork() : ota::WebNetwork{};
        forcedRecovery_ = forcedRecovery();
        if (forcedRecovery_) {
            ota::clearWebNetwork();
            handoff_ = {};
            // The GPIO7 bootloader path clears the OTA selection. Restore a valid
            // application for the next reset, while continuing to run Recovery now.
            ota::selectApplication();
        }
        if (handoff_.mode != Mode::Off) {
            const auto layout = ota::expandLegacyPartition();
            if (layout == ota::PartitionMigration::Expanded) esp_restart(); // Reload IDF's partition cache.
            unsafeTable_ = layout == ota::PartitionMigration::CannotBoot;
        }
        nvs_handle_t nvs = 0;
        if (settingsReady) nvs_open(SettingsNamespace, NVS_READWRITE, &nvs);
        char ssid[SsidBytes + 1]{}, password[PasswordBytes + 1]{};
        const bool station = handoff_.mode == Mode::Station && nvs && savedStation(nvs, ssid, password);
        loadApPassword(forcedRecovery_ ? 0 : nvs, apPassword_);
        if (!forcedRecovery_) wifiPower_ = savedWifiPower(nvs);
        // The page a browser left for the update is found again under the saved name. A forced
        // Recovery answers at the default one, as the installation guide says.
        loadHostname(forcedRecovery_ ? 0 : nvs, host_);
        if (nvs) nvs_close(nvs);
        if (!networkName(name_) || esp_netif_init() != ESP_OK || esp_event_loop_create_default() != ESP_OK) return false;
        if (!station && handoff_.mode == Mode::Station) handoff_ = {};
        mode_ = station ? Mode::Station : Mode::AccessPoint;
        if (!startWifi(ssid, password)) return false;
        httpd_config_t config = HTTPD_DEFAULT_CONFIG();
        config.lru_purge_enable = true;
        config.recv_wait_timeout = 4;
        config.stack_size = 6144;
        if (httpd_start(&server_, &config) != ESP_OK) return false;
        return route("/", HTTP_GET) && route("/update/status", HTTP_GET) &&
               route("/firmware", HTTP_POST) && route("/boot", HTTP_POST) &&
               (!forcedRecovery_ || route("/reset-web-password", HTTP_POST));
    }
    void recoverFromStartupFailure() {
        if (unsafeTable_) return;
        if (handoff_.mode != Mode::Off) ota::selectApplication();
        esp_restart();
    }
    [[noreturn]] void run() {
        const auto started = xTaskGetTickCount();
        bool waiting = !unsafeTable_ && handoff_.mode != Mode::Off;
        for (;;) {
            Watchdog::feed();
            if (waiting && xTaskGetTickCount() - started >= WebTimeout && !busy_.exchange(true)) {
                // A client that could not reconnect must not leave a working application stranded.
                waiting = false;
                if (ota::selectApplication()) ota::restartOnNetwork();
                if (pinnedStation_) esp_netif_dhcpc_start(pinnedStation_);
                busy_.store(false);
            }
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
private:
    static void stationDisconnected(void *, esp_event_base_t, int32_t, void *) { esp_wifi_connect(); }
    static void createLinkLocal(void *iface, esp_event_base_t, int32_t, void *) {
        esp_netif_create_ip6_linklocal(static_cast<esp_netif_t *>(iface));
    }
    bool startWifi(const char *ssid, const char *password) {
        const bool sta = mode_ == Mode::Station;
        auto *iface = sta ? esp_netif_create_default_wifi_sta() : esp_netif_create_default_wifi_ap();
        if (!iface) return false;
        // The default handler brings the interface up before we give it a link-local address.
        const auto linkUp = sta ? WIFI_EVENT_STA_CONNECTED : WIFI_EVENT_AP_START;
        if (esp_event_handler_register(WIFI_EVENT, linkUp, createLinkLocal, iface) != ESP_OK) return false;
        wifi_init_config_t defaults = WIFI_INIT_CONFIG_DEFAULT();
        wifi_config_t wifi{};
        if (sta) {
            // Keep the browser's address during the web handoff. After power loss, obtain a fresh lease.
            if (esp_reset_reason() == ESP_RST_SW) {
                const auto stopped = esp_netif_dhcpc_stop(iface);
                if ((stopped != ESP_OK && stopped != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) ||
                    esp_netif_set_ip_info(iface, &handoff_.address) != ESP_OK) return false;
                pinnedStation_ = iface;
            }
            if (esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, stationDisconnected, nullptr) != ESP_OK) return false;
            stationSettings(wifi, ssid, password);
        } else accessPointSettings(wifi, name_, apPassword_);
        if (sta) esp_netif_set_hostname(iface, host_); // The DHCP client name, for a lease taken afresh.
        localName_.advertise(host_);
        if (esp_wifi_init(&defaults) != ESP_OK || esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK ||
            esp_wifi_set_mode(sta ? WIFI_MODE_STA : WIFI_MODE_AP) != ESP_OK ||
            esp_wifi_set_config(sta ? WIFI_IF_STA : WIFI_IF_AP, &wifi) != ESP_OK ||
            esp_wifi_start() != ESP_OK || esp_wifi_set_max_tx_power(wifiPower_) != ESP_OK ||
            (sta && esp_wifi_connect() != ESP_OK)) {
            localName_.stop();
            return false;
        }
        if (!sta) std::printf("Recovery Wi-Fi: %s\nWi-Fi password: %s\nOpen http://%s.local/ or http://192.168.4.1/\n",
                             name_, apPassword_, host_);
        return true;
    }
    static esp_err_t dispatch(httpd_req_t *req) { return static_cast<Recovery *>(req->user_ctx)->handle(req); }
    bool route(const char *uri, httpd_method_t method) {
        httpd_uri_t value{};
        value.uri = uri; value.method = method; value.handler = dispatch; value.user_ctx = this;
        return httpd_register_uri_handler(server_, &value) == ESP_OK;
    }
    esp_err_t finish(httpd_req_t *req, const char *message) {
        if (handoff_.mode == Mode::Off) {
            ota::WebNetwork active;
            active.mode = mode_;
            if (!ota::saveWebNetwork(active))
                return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Could not preserve the current network.");
        }
        if (!ota::selectApplication())
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "No valid companion firmware. Upload the companion .bin.");
        httpd_resp_sendstr(req, message);
        ota::restartOnNetwork();
    }
    esp_err_t handle(httpd_req_t *req) {
        const std::string_view uri(req->uri);
        const auto path = uri.substr(0, uri.find('?'));
        if (req->method == HTTP_GET)
            return path != "/" ? ota::updateStatus(req, "recovery") : recoveryPage(req, unsafeTable_, forcedRecovery_);
        if (!httpSameOrigin(req)) {
            httpd_resp_set_status(req, "403 Forbidden");
            httpd_resp_sendstr(req, "A matching Origin header is required.");
            return ESP_FAIL; // Close the connection without consuming the POST body.
        }
        if (unsafeTable_) return recoveryPage(req, true, forcedRecovery_);
        if (path == "/reset-web-password" && forcedRecovery_) {
            if (req->content_len) {
                httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Unexpected request body.");
                return ESP_FAIL;
            }
            nvs_handle_t nvs;
            if (nvs_open(SettingsNamespace, NVS_READWRITE, &nvs) != ESP_OK)
                return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Could not open settings.");
            const bool cleared = clearWebCredentials(nvs);
            nvs_close(nvs);
            if (!cleared)
                return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Could not clear the web password.");
            httpd_resp_set_status(req, "303 See Other");
            httpd_resp_set_hdr(req, "Location", "/");
            return httpd_resp_send(req, nullptr, 0);
        }
        if (busy_.exchange(true)) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Update already in progress.");
        const bool upload = path == "/firmware";
        const auto result = upload && ota::uploadApplication(req) != ESP_OK ? ESP_FAIL :
            finish(req, upload ? "Firmware verified and installed. Restarting the companion." : "Starting the installed companion firmware.");
        busy_.store(false);
        return result;
    }
    ota::WebNetwork handoff_{};
    Mode mode_ = Mode::Off;
    uint8_t wifiPower_ = DefaultWifiPower;
    char name_[ApNameBytes + 1]{}, apPassword_[PasswordBytes + 1]{};
    httpd_handle_t server_ = nullptr;
    esp_netif_t *pinnedStation_ = nullptr;
    Hostname::Text host_{};
    LocalName localName_;
    std::atomic<bool> busy_{false};
    bool unsafeTable_ = false;
    bool forcedRecovery_ = false;
};
}
}

extern "C" void app_main() {
    using namespace openosc::companion;
    Watchdog watchdog;
    if (!watchdog.registered()) esp_restart();
    const bool settingsReady = nvs_flash_init() == ESP_OK;
    static Recovery recovery;
    if (!recovery.start(settingsReady)) recovery.recoverFromStartupFailure();
    recovery.run();
}
