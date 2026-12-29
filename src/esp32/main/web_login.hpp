#pragma once

#include "web_layout.hpp"
#include "web_access.hpp"

namespace openosc::companion::web {
inline constexpr char ClearSessionCookie[] = "openosc_session=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0";

inline const char *loginDestination(char target) {
    switch (target) {
#if OPENOSC_PANEL_BUNDLE
    case 'p': return "/panel/";
    case 'd': return "/panel/download";
#endif
    case 'n': return "/#network";
    case 's': return "/#services";
    case 'u': return "/#firmware";
    case 'f': return "/#files";
    default: return "/";
    }
}

inline esp_err_t redirectTo(httpd_req_t *req, const char *destination) {
    httpd_resp_set_status(req, "303 See Other");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Location", destination);
    return httpd_resp_send(req, nullptr, 0);
}

inline esp_err_t signInPage(httpd_req_t *req, char target, const char *status, const char *message = nullptr) {
    // The sign-in response includes no settings data or Panel assets.
    httpd_resp_set_status(req, status);
    if (begin(req) != ESP_OK || httpd_resp_sendstr_chunk(req, R"html(
<main><form class="panel login" method="post" action="/login">
<h2>Sign in</h2>
<div class="fields">
<label>Web UI password <input name="password" type="password" autocomplete="current-password" required autofocus></label>
</div>
<label class="check"><input type="checkbox" name="persistent" value="1" checked> <span>Stay logged in</span></label>
)html") != ESP_OK) return ESP_FAIL;
    char field[] = "<input type=\"hidden\" name=\"target\" value=\"a\">";
    field[sizeof field - 4] = target;
    if (httpd_resp_sendstr_chunk(req, field) != ESP_OK ||
        (message && (httpd_resp_sendstr_chunk(req, "<p role=\"alert\">") != ESP_OK ||
                     httpd_resp_sendstr_chunk(req, message) != ESP_OK ||
                     httpd_resp_sendstr_chunk(req, "</p>") != ESP_OK)) ||
        httpd_resp_sendstr_chunk(req, "<button>Sign in</button></form></main>") != ESP_OK) return ESP_FAIL;
    if (httpd_resp_sendstr_chunk(req, R"html(
<script>
(() => {
  const target = document.querySelector('form[action="/login"] input[name="target"]');
  const section = {'#network':'n', '#services':'s', '#firmware':'u', '#files':'f'};
  if (target.value === 'a' && Object.hasOwn(section, location.hash)) target.value = section[location.hash];
})();
</script>
)html") != ESP_OK) return ESP_FAIL;
    return end(req);
}

inline esp_err_t sessionRequired(httpd_req_t *req, bool updateStatus) {
    httpd_resp_set_status(req, "401 Unauthorized");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    if (updateStatus) httpd_resp_set_hdr(req, "X-OpenOSC-Stage", "application");
    httpd_resp_sendstr(req, R"json({"error":"sign_in_required"})json");
    return req->method == HTTP_POST ? ESP_FAIL : ESP_OK;
}

inline constexpr char SessionScript[] = R"html(
<script>
(() => {
  let signingIn = false;
  window.openoscSessionRequired = status => {
    if (status !== 401) return false;
    if (!signingIn) {
      signingIn = true;
      location.reload();
    }
    return true;
  };
})();
</script>
)html";

inline esp_err_t passwordSettings(httpd_req_t *req, const WebAccess &access) {
    return httpd_resp_sendstr_chunk(req, R"html(
<div class="row">
<div><h3>Web UI password</h3><p class="hint">)html") == ESP_OK &&
        httpd_resp_sendstr_chunk(req, access.enabled() ? "A web password is set." : "A web password is not set.") == ESP_OK &&
        httpd_resp_sendstr_chunk(req, R"html(</p></div>
<div class="fields">
<label>Password <input name="password" type="password" form="set-web-password" autocomplete="new-password" minlength="8" maxlength="128" required></label>
</div>
<div class="password-actions">
<form id="set-web-password" method="post" action="/web-password"><button>Save</button></form>
<form id="clear-web-password" method="post" action="/web-password/clear"><button>Clear</button></form>
</div>
</div>
)html") == ESP_OK ? ESP_OK : ESP_FAIL;
}

inline esp_err_t scpiAllowlistSettings(httpd_req_t *req, const WebAccess &access) {
    WebAccess::PrefixText prefixes;
    access.prefixText(prefixes);
    // The stored list is canonical numeric addresses and prefix lengths.
    return httpd_resp_sendstr_chunk(req, R"html(
<form class="row" method="post" action="/scpi-prefixes">
<div><h3>Wi-Fi SCPI and SWD client IPs</h3>
<p class="hint">)html") == ESP_OK &&
           httpd_resp_sendstr_chunk(req, "Enter one IP address or network per line to allow unauthenticated SCPI and SWD over Wi-Fi when a web password is set.") == ESP_OK &&
           httpd_resp_sendstr_chunk(req, R"html(</p></div>
<div class="fields">
<label>IP addresses and networks <textarea name="prefixes" rows="4" maxlength="1023" spellcheck="false">)html") == ESP_OK &&
           httpd_resp_sendstr_chunk(req, prefixes[0] ? prefixes : "\n") == ESP_OK &&
           httpd_resp_sendstr_chunk(req, R"html(</textarea></label>
</div><button>Save IP allowlist</button>
</form>
)html") == ESP_OK ? ESP_OK : ESP_FAIL;
}
}
