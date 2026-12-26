/*
 * ota.c - Implementasi OTA (Pull URL & Push HTTP Server) + mDNS (.local)
 *         untuk ESP-IDF (v5.x dan v6.x).
 */
#include "ota.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"

static const char *TAG = "ota";

#define MDNS_MULTICAST_ADDR  "224.0.0.251"
#define MDNS_PORT            5353
#define OTA_CHUNK_SIZE       4096
#define WEB_LOG_BUF_SIZE     4096

/* ------------------------------------------------------------------------ */
/*  State mDNS (.local)                                                     */
/* ------------------------------------------------------------------------ */

static volatile bool s_mdns_running = false;
static TaskHandle_t s_mdns_task = NULL;
static int s_mdns_sock = -1;
static char s_mdns_host[32] = {0};

/* ------------------------------------------------------------------------ */
/*  State Web Serial Monitor                                                */
/* ------------------------------------------------------------------------ */

static bool s_web_serial_enabled = false;
static vprintf_like_t s_orig_vprintf = NULL;
static char *s_log_buf = NULL;
static uint32_t s_log_seq = 0;
static portMUX_TYPE s_log_mux = portMUX_INITIALIZER_UNLOCKED;

/* ------------------------------------------------------------------------ */
/*  Struct server context                                                   */
/* ------------------------------------------------------------------------ */

struct ota_server_ctx {
    httpd_handle_t httpd;
    bool auto_reboot;
    bool started_domain;
    char domain[32];
    ota_event_cb_t event_cb;
    void *user_data;
};

/* ------------------------------------------------------------------------ */
/*  Helper umum                                                             */
/* ------------------------------------------------------------------------ */

static void emit_ota_event(ota_event_cb_t cb, void *ud, ota_evt_id_t id,
                           size_t written, size_t total, esp_err_t err)
{
    if (cb != NULL) {
        ota_evt_t evt = {
            .id = id,
            .bytes_written = written,
            .total_bytes = total,
            .err = err,
        };
        cb(&evt, ud);
    }
}

static uint32_t get_active_ip_be(void)
{
    esp_netif_ip_info_t info = {0};
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (sta != NULL && esp_netif_get_ip_info(sta, &info) == ESP_OK && info.ip.addr != 0) {
        return info.ip.addr;
    }
    esp_netif_t *ap = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    if (ap != NULL && esp_netif_get_ip_info(ap, &info) == ESP_OK && info.ip.addr != 0) {
        return info.ip.addr;
    }
    return 0;
}

static void reboot_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(600));
    esp_restart();
}

/* ------------------------------------------------------------------------ */
/*  Responder mDNS ringan (A-record untuk <hostname>.local)                 */
/* ------------------------------------------------------------------------ */

static size_t build_mdns_a_response(uint8_t *buf, size_t buf_cap,
                                    const char *host, uint32_t ip_be)
{
    size_t hlen = strlen(host);
    size_t needed = 12 + (1 + hlen + 1 + 5 + 1) + 10 + 4;
    if (needed > buf_cap || hlen == 0 || hlen > 63) {
        return 0;
    }

    memset(buf, 0, needed);
    /* Header DNS: ID=0, Flags=0x8400 (Response + Authoritative), ANCOUNT=1 */
    buf[2] = 0x84;
    buf[3] = 0x00;
    buf[7] = 0x01;

    size_t pos = 12;
    buf[pos++] = (uint8_t)hlen;
    memcpy(&buf[pos], host, hlen);
    pos += hlen;
    buf[pos++] = 5;
    memcpy(&buf[pos], "local", 5);
    pos += 5;
    buf[pos++] = 0x00;

    /* TYPE = A (1), CLASS = IN + cache-flush (0x8001), TTL = 120s, RDLEN = 4 */
    buf[pos++] = 0x00; buf[pos++] = 0x01;
    buf[pos++] = 0x80; buf[pos++] = 0x01;
    buf[pos++] = 0x00; buf[pos++] = 0x00; buf[pos++] = 0x00; buf[pos++] = 0x78;
    buf[pos++] = 0x00; buf[pos++] = 0x04;
    memcpy(&buf[pos], &ip_be, 4);
    pos += 4;
    return pos;
}

static bool match_mdns_query(const uint8_t *pkt, size_t len, const char *host,
                             bool *out_unicast)
{
    if (len < 18) {
        return false;
    }
    /* Harus query (QR=0) dengan minimal 1 question */
    if ((pkt[2] & 0x80) != 0) {
        return false;
    }
    uint16_t qdcount = (uint16_t)((pkt[4] << 8) | pkt[5]);
    if (qdcount == 0) {
        return false;
    }

    size_t pos = 12;
    size_t hlen = strlen(host);

    /* Cocokkan label pertama dengan host */
    if (pos >= len || pkt[pos] != hlen) {
        return false;
    }
    pos++;
    if (pos + hlen >= len) {
        return false;
    }
    for (size_t i = 0; i < hlen; i++) {
        if (tolower((unsigned char)pkt[pos + i]) != tolower((unsigned char)host[i])) {
            return false;
        }
    }
    pos += hlen;

    /* Cocokkan label kedua dengan "local" + null terminator */
    if (pos + 7 > len || pkt[pos] != 5) {
        return false;
    }
    pos++;
    static const char local_lbl[] = "local";
    for (size_t i = 0; i < 5; i++) {
        if (tolower((unsigned char)pkt[pos + i]) != local_lbl[i]) {
            return false;
        }
    }
    pos += 5;
    if (pkt[pos++] != 0x00) {
        return false;
    }

    if (pos + 4 > len) {
        return false;
    }
    uint16_t qtype = (uint16_t)((pkt[pos] << 8) | pkt[pos + 1]);
    uint16_t qclass = (uint16_t)((pkt[pos + 2] << 8) | pkt[pos + 3]);

    if (qtype != 1 && qtype != 255) { /* A atau ANY */
        return false;
    }
    if ((qclass & 0x7FFF) != 1) { /* IN */
        return false;
    }
    if (out_unicast != NULL) {
        *out_unicast = (qclass & 0x8000) != 0;
    }
    return true;
}

static void send_mdns_announce(int sock, const char *host)
{
    uint32_t ip_be = get_active_ip_be();
    if (ip_be == 0) {
        return;
    }
    uint8_t resp[128];
    size_t rlen = build_mdns_a_response(resp, sizeof(resp), host, ip_be);
    if (rlen == 0) {
        return;
    }
    struct sockaddr_in mcast = {
        .sin_family = AF_INET,
        .sin_port = htons(MDNS_PORT),
        .sin_addr.s_addr = inet_addr(MDNS_MULTICAST_ADDR),
    };
    sendto(sock, resp, rlen, 0, (struct sockaddr *)&mcast, sizeof(mcast));
}

static void mdns_task(void *arg)
{
    (void)arg;
    uint8_t rx[512];
    uint8_t tx[128];

    send_mdns_announce(s_mdns_sock, s_mdns_host);

    while (s_mdns_running) {
        struct sockaddr_in src = {0};
        socklen_t srclen = sizeof(src);
        int n = recvfrom(s_mdns_sock, rx, sizeof(rx), 0, (struct sockaddr *)&src, &srclen);
        if (n < 0) {
            if (!s_mdns_running) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        bool unicast = false;
        if (match_mdns_query(rx, (size_t)n, s_mdns_host, &unicast)) {
            uint32_t ip_be = get_active_ip_be();
            if (ip_be != 0) {
                size_t rlen = build_mdns_a_response(tx, sizeof(tx), s_mdns_host, ip_be);
                if (rlen > 0) {
                    if (unicast) {
                        sendto(s_mdns_sock, tx, rlen, 0, (struct sockaddr *)&src, srclen);
                    } else {
                        struct sockaddr_in mcast = {
                            .sin_family = AF_INET,
                            .sin_port = htons(MDNS_PORT),
                            .sin_addr.s_addr = inet_addr(MDNS_MULTICAST_ADDR),
                        };
                        sendto(s_mdns_sock, tx, rlen, 0, (struct sockaddr *)&mcast, sizeof(mcast));
                    }
                }
            }
        }
    }

    vTaskDelete(NULL);
}

esp_err_t ota_start_domain(const char *hostname)
{
    if (hostname == NULL || hostname[0] == '\0' || strlen(hostname) >= sizeof(s_mdns_host)) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_mdns_running) {
        ota_stop_domain();
    }

    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        return ESP_FAIL;
    }

    int reuse = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    struct timeval tv = { .tv_sec = 1, .tv_usec = 0 };
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    struct sockaddr_in bind_addr = {
        .sin_family = AF_INET,
        .sin_port = htons(MDNS_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(sock, (struct sockaddr *)&bind_addr, sizeof(bind_addr)) < 0) {
        close(sock);
        ESP_LOGE(TAG, "Gagal bind mDNS port 5353");
        return ESP_FAIL;
    }

    struct ip_mreq mreq = {
        .imr_multiaddr.s_addr = inet_addr(MDNS_MULTICAST_ADDR),
        .imr_interface.s_addr = htonl(INADDR_ANY),
    };
    if (setsockopt(sock, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) < 0) {
        close(sock);
        ESP_LOGE(TAG, "Gagal gabung multicast mDNS");
        return ESP_FAIL;
    }

    /* Sinkronkan hostname netif STA jika tersedia */
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (sta != NULL) {
        esp_netif_set_hostname(sta, hostname);
    }

    strncpy(s_mdns_host, hostname, sizeof(s_mdns_host) - 1);
    s_mdns_host[sizeof(s_mdns_host) - 1] = '\0';
    s_mdns_sock = sock;
    s_mdns_running = true;

    if (xTaskCreate(mdns_task, "ota_mdns", 3072, NULL, 4, &s_mdns_task) != pdPASS) {
        s_mdns_running = false;
        close(s_mdns_sock);
        s_mdns_sock = -1;
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "Domain aktif: http://%s.local", s_mdns_host);
    return ESP_OK;
}

esp_err_t ota_stop_domain(void)
{
    if (!s_mdns_running) {
        return ESP_OK;
    }
    s_mdns_running = false;
    if (s_mdns_sock >= 0) {
        close(s_mdns_sock);
        s_mdns_sock = -1;
    }
    vTaskDelay(pdMS_TO_TICKS(100));
    s_mdns_task = NULL;
    return ESP_OK;
}

/* ------------------------------------------------------------------------ */
/*  Mode Pull (Download dari URL)                                           */
/* ------------------------------------------------------------------------ */

esp_err_t ota_pull(const char *url, const ota_pull_cfg_t *cfg)
{
    if (url == NULL || url[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }

    ota_pull_cfg_t def = OTA_PULL_CONFIG_DEFAULT();
    if (cfg == NULL) {
        cfg = &def;
    }

    esp_http_client_config_t http_cfg = {
        .url = url,
        .cert_pem = cfg->cert_pem,
        .timeout_ms = (cfg->timeout_ms > 0) ? (int)cfg->timeout_ms : 10000,
        .keep_alive_enable = true,
        .skip_cert_common_name_check = (cfg->cert_pem == NULL),
    };

    esp_https_ota_config_t ota_cfg = {
        .http_config = &http_cfg,
    };

    esp_https_ota_handle_t handle = NULL;
    esp_err_t err = esp_https_ota_begin(&ota_cfg, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "OTA begin gagal: %s", esp_err_to_name(err));
        emit_ota_event(cfg->event_cb, cfg->user_data, OTA_EVT_FAILED, 0, 0, err);
        return err;
    }

    size_t total = (size_t)esp_https_ota_get_image_size(handle);
    emit_ota_event(cfg->event_cb, cfg->user_data, OTA_EVT_START, 0, total, ESP_OK);

    while (1) {
        err = esp_https_ota_perform(handle);
        if (err != ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
            break;
        }
        size_t written = (size_t)esp_https_ota_get_image_len_read(handle);
        emit_ota_event(cfg->event_cb, cfg->user_data, OTA_EVT_PROGRESS, written, total, ESP_OK);
    }

    if (err != ESP_OK || !esp_https_ota_is_complete_data_received(handle)) {
        esp_https_ota_abort(handle);
        esp_err_t final_err = (err != ESP_OK) ? err : ESP_FAIL;
        ESP_LOGE(TAG, "OTA pull gagal: %s", esp_err_to_name(final_err));
        emit_ota_event(cfg->event_cb, cfg->user_data, OTA_EVT_FAILED, 0, total, final_err);
        return final_err;
    }

    err = esp_https_ota_finish(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "OTA finish gagal: %s", esp_err_to_name(err));
        emit_ota_event(cfg->event_cb, cfg->user_data, OTA_EVT_FAILED, total, total, err);
        return err;
    }

    ESP_LOGI(TAG, "OTA pull sukses!");
    emit_ota_event(cfg->event_cb, cfg->user_data, OTA_EVT_SUCCESS, total, total, ESP_OK);

    if (cfg->auto_reboot) {
        xTaskCreate(reboot_task, "ota_reboot", 2048, NULL, 5, NULL);
    }
    return ESP_OK;
}

typedef struct {
    char *url;
    ota_pull_cfg_t cfg;
} ota_async_arg_t;

static void ota_pull_task(void *arg)
{
    ota_async_arg_t *a = (ota_async_arg_t *)arg;
    ota_pull(a->url, &a->cfg);
    free(a->url);
    free(a);
    vTaskDelete(NULL);
}

esp_err_t ota_pull_async(const char *url, const ota_pull_cfg_t *cfg)
{
    if (url == NULL || url[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    ota_async_arg_t *a = calloc(1, sizeof(ota_async_arg_t));
    if (a == NULL) {
        return ESP_ERR_NO_MEM;
    }
    a->url = strdup(url);
    if (a->url == NULL) {
        free(a);
        return ESP_ERR_NO_MEM;
    }
    if (cfg != NULL) {
        a->cfg = *cfg;
    } else {
        ota_pull_cfg_t def = OTA_PULL_CONFIG_DEFAULT();
        a->cfg = def;
    }

    if (xTaskCreate(ota_pull_task, "ota_pull", 8192, a, 5, NULL) != pdPASS) {
        free(a->url);
        free(a);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

/* ------------------------------------------------------------------------ */
/*  Mode Push (HTTP Server + Web Upload)                                    */
/* ------------------------------------------------------------------------ */

static const char s_index_html[] =
    "<!DOCTYPE html><html lang='id'><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>ESP32 OTA Studio</title>"
    "<style>"
    "*{box-sizing:border-box;margin:0;padding:0}"
    "body{font-family:system-ui,-apple-system,sans-serif;min-height:100vh;"
    "background:linear-gradient(135deg,#0f172a 0%,#311042 45%,#0c2d48 100%);"
    "color:#f8fafc;display:flex;align-items:center;justify-content:center;padding:20px}"
    ".card{width:100%;max-width:460px;background:rgba(15,23,42,.82);"
    "backdrop-filter:blur(14px);border:1px solid rgba(255,255,255,.14);"
    "border-radius:20px;padding:26px;box-shadow:0 20px 50px rgba(0,0,0,.45)}"
    ".hdr{display:flex;align-items:center;justify-content:space-between;margin-bottom:18px}"
    ".title{font-size:21px;font-weight:700;"
    "background:linear-gradient(90deg,#38bdf8,#c084fc,#f472b6);"
    "-webkit-background-clip:text;-webkit-text-fill-color:transparent}"
    ".badge{font-size:11px;font-weight:700;padding:4px 10px;border-radius:99px;"
    "background:rgba(16,185,129,.18);color:#34d399;border:1px solid rgba(52,211,153,.35)}"
    ".grid{display:grid;grid-template-columns:1fr 1fr;gap:10px;margin-bottom:18px}"
    ".chip{background:rgba(255,255,255,.05);border:1px solid rgba(255,255,255,.08);"
    "border-radius:12px;padding:10px 12px}"
    ".lbl{font-size:11px;color:#94a3b8;text-transform:uppercase;letter-spacing:.5px}"
    ".val{font-size:13px;font-weight:600;margin-top:3px;color:#e2e8f0;word-break:break-all}"
    ".c1 .val{color:#38bdf8}.c2 .val{color:#c084fc}.c3 .val{color:#34d399}.c4 .val{color:#fbbf24}"
    ".drop{display:block;width:100%;border:2px dashed rgba(56,189,248,.45);border-radius:14px;"
    "padding:24px 14px;text-align:center;cursor:pointer;transition:.2s;"
    "background:rgba(56,189,248,.05);margin-bottom:16px}"
    ".drop:hover,.drop.drag{border-color:#c084fc;background:rgba(192,132,252,.12)}"
    ".drop input{display:none}"
    ".fname{font-size:13px;color:#cbd5e1;margin-top:6px}"
    ".btn{width:100%;padding:13px;border:0;border-radius:12px;font-size:15px;font-weight:700;"
    "color:#fff;cursor:pointer;background:linear-gradient(90deg,#06b6d4,#6366f1,#ec4899);"
    "box-shadow:0 6px 20px rgba(99,102,241,.4);transition:.2s}"
    ".btn:hover{opacity:.92;transform:translateY(-1px)}"
    ".btn:disabled{opacity:.45;cursor:not-allowed;transform:none}"
    ".bar-wrap{margin-top:16px;background:rgba(255,255,255,.08);border-radius:99px;"
    "height:12px;overflow:hidden;display:none}"
    ".bar{height:100%;width:0%;border-radius:99px;transition:width .15s;"
    "background:linear-gradient(90deg,#22d3ee,#818cf8,#f472b6,#34d399)}"
    ".st{margin-top:12px;font-size:13px;text-align:center;min-height:20px;font-weight:600}"
    ".ok{color:#34d399}.err{color:#fb7185}.ing{color:#38bdf8}"
    ".term-box{margin-top:18px;border-top:1px solid rgba(255,255,255,.12);padding-top:16px;display:none}"
    ".term-hdr{display:flex;justify-content:space-between;align-items:center;margin-bottom:8px}"
    ".term-hdr span{font-size:12px;font-weight:700;color:#38bdf8;text-transform:uppercase}"
    ".tbtn{background:rgba(255,255,255,.08);color:#cbd5e1;border:1px solid rgba(255,255,255,.14);"
    "border-radius:6px;padding:3px 9px;font-size:11px;cursor:pointer;margin-left:6px}"
    ".term{background:#020617;border:1px solid rgba(56,189,248,.25);border-radius:10px;"
    "padding:10px;height:180px;overflow-y:auto;font-family:ui-monospace,monospace;"
    "font-size:11.5px;line-height:1.45;color:#a7f3d0;white-space:pre-wrap;word-break:break-word}"
    "</style></head><body><div class='card'>"
    "<div class='hdr'><div class='title'>ESP32 OTA Update</div>"
    "<span class='badge' id='dom'>ONLINE</span></div>"
    "<div class='grid'>"
    "<div class='chip c1'><div class='lbl'>Project</div><div class='val' id='pj'>-</div></div>"
    "<div class='chip c2'><div class='lbl'>Versi</div><div class='val' id='vr'>-</div></div>"
    "<div class='chip c3'><div class='lbl'>Partisi</div><div class='val' id='pt'>-</div></div>"
    "<div class='chip c4'><div class='lbl'>Build</div><div class='val' id='dt'>-</div></div>"
    "</div>"
    "<label class='drop' id='dz'><input type='file' id='f' accept='.bin'>"
    "<div style='font-size:28px'>&#9729;&#65039;</div>"
    "<div style='font-weight:600;margin-top:4px'>Pilih atau Tarik File .bin ke Sini</div>"
    "<div class='fname' id='fn'>Belum ada file dipilih</div></label>"
    "<button class='btn' id='btn' onclick='up()' disabled>Upload &amp; Flash Firmware</button>"
    "<div class='bar-wrap' id='bw'><div class='bar' id='bar'></div></div>"
    "<div class='st' id='st'></div>"
    "<div class='term-box' id='tb'><div class='term-hdr'><span>Serial Monitor</span>"
    "<div><button class='tbtn' id='pb' onclick='pause=!pause;this.textContent=pause?\"Lanjut\":\"Jeda\"'>Jeda</button>"
    "<button class='tbtn' onclick='$(\"tm\").textContent=\"\"'>Bersihkan</button></div></div>"
    "<div class='term' id='tm'></div></div></div>"
    "<script>"
    "const $=id=>document.getElementById(id);"
    "let sel=null,seq=0,pause=false;"
    "fetch('/info').then(r=>r.json()).then(d=>{"
    "$('pj').textContent=d.project;$('vr').textContent='v'+d.version;"
    "$('pt').textContent=d.partition;$('dt').textContent=d.date+' '+d.time;"
    "if(d.domain)$('dom').textContent=d.domain;});"
    "function pollLog(){fetch('/logs?since='+seq).then(r=>r.json()).then(d=>{"
    "if(!d.enabled)return;$('tb').style.display='block';seq=d.seq;"
    "if(!pause&&d.data){const t=$('tm');t.textContent+=d.data;"
    "if(t.textContent.length>12000)t.textContent=t.textContent.slice(-10000);"
    "t.scrollTop=t.scrollHeight;}}).catch(()=>{});}"
    "pollLog();setInterval(pollLog,500);"
    "function pick(f){if(!f)return;sel=f;$('btn').disabled=false;"
    "$('fn').textContent=f.name+' ('+(f.size/1024).toFixed(1)+' KB)';}"
    "$('f').onchange=e=>pick(e.target.files[0]);"
    "const dz=$('dz');"
    "dz.ondragover=e=>{e.preventDefault();dz.classList.add('drag');};"
    "dz.ondragleave=()=>dz.classList.remove('drag');"
    "dz.ondrop=e=>{e.preventDefault();dz.classList.remove('drag');pick(e.dataTransfer.files[0]);};"
    "function up(){if(!sel)return;$('btn').disabled=true;$('bw').style.display='block';"
    "const x=new XMLHttpRequest();x.open('POST','/ota',true);"
    "x.upload.onprogress=e=>{if(e.lengthComputable){"
    "const p=Math.round(e.loaded*100/e.total);$('bar').style.width=p+'%';"
    "$('st').className='st ing';$('st').textContent='Mengunggah... '+p+'%';}};"
    "x.onload=()=>{if(x.status==200){$('bar').style.width='100%';"
    "$('st').className='st ok';$('st').textContent='Sukses! Perangkat sedang reboot...';"
    "setTimeout(()=>location.reload(),6000);}else{"
    "$('st').className='st err';$('st').textContent='Gagal: '+x.responseText;$('btn').disabled=false;}};"
    "x.onerror=()=>{$('st').className='st err';$('st').textContent='Koneksi terputus';$('btn').disabled=false;};"
    "x.send(sel);}"
    "</script></body></html>";

static int web_log_vprintf(const char *fmt, va_list args)
{
    int ret = 0;
    if (s_orig_vprintf != NULL) {
        va_list copy;
        va_copy(copy, args);
        ret = s_orig_vprintf(fmt, copy);
        va_end(copy);
    }

    if (s_web_serial_enabled && s_log_buf != NULL) {
        char tmp[256];
        int len = vsnprintf(tmp, sizeof(tmp), fmt, args);
        if (len > 0) {
            if (len >= (int)sizeof(tmp)) {
                len = (int)sizeof(tmp) - 1;
            }
            portENTER_CRITICAL(&s_log_mux);
            bool in_ansi = false;
            for (int i = 0; i < len; i++) {
                char c = tmp[i];
                if (c == '\x1b') {
                    in_ansi = true;
                    continue;
                }
                if (in_ansi) {
                    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
                        in_ansi = false;
                    }
                    continue;
                }
                s_log_buf[s_log_seq % WEB_LOG_BUF_SIZE] = c;
                s_log_seq++;
            }
            portEXIT_CRITICAL(&s_log_mux);
        }
    }
    return ret;
}

esp_err_t ota_enable_web_serial(bool enable)
{
    if (enable) {
        if (s_log_buf == NULL) {
            s_log_buf = calloc(1, WEB_LOG_BUF_SIZE);
            if (s_log_buf == NULL) {
                return ESP_ERR_NO_MEM;
            }
        }
        if (!s_web_serial_enabled) {
            s_web_serial_enabled = true;
            s_orig_vprintf = esp_log_set_vprintf(web_log_vprintf);
        }
    } else {
        if (s_web_serial_enabled) {
            s_web_serial_enabled = false;
            if (s_orig_vprintf != NULL) {
                esp_log_set_vprintf(s_orig_vprintf);
                s_orig_vprintf = NULL;
            }
        }
    }
    return ESP_OK;
}

static esp_err_t http_get_logs_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    if (!s_web_serial_enabled || s_log_buf == NULL) {
        return httpd_resp_sendstr(req, "{\"enabled\":false}");
    }

    uint32_t since = 0;
    char q[32];
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        char val[16];
        if (httpd_query_key_value(q, "since", val, sizeof(val)) == ESP_OK) {
            since = (uint32_t)strtoul(val, NULL, 10);
        }
    }

    /* Salin chunk log terbaru secara aman */
    char *raw = malloc(1024);
    if (raw == NULL) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OOM");
    }

    portENTER_CRITICAL(&s_log_mux);
    uint32_t cur_seq = s_log_seq;
    if (since > cur_seq || (cur_seq - since) > WEB_LOG_BUF_SIZE) {
        since = (cur_seq > WEB_LOG_BUF_SIZE) ? (cur_seq - WEB_LOG_BUF_SIZE) : 0;
    }
    uint32_t avail = cur_seq - since;
    if (avail > 1024) {
        avail = 1024;
    }
    for (uint32_t i = 0; i < avail; i++) {
        raw[i] = s_log_buf[(since + i) % WEB_LOG_BUF_SIZE];
    }
    uint32_t next_seq = since + avail;
    portEXIT_CRITICAL(&s_log_mux);

    /* Escape JSON */
    char *json = malloc(avail * 2 + 64);
    if (json == NULL) {
        free(raw);
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OOM");
    }
    int pos = sprintf(json, "{\"enabled\":true,\"seq\":%lu,\"data\":\"", (unsigned long)next_seq);
    for (uint32_t i = 0; i < avail; i++) {
        unsigned char c = (unsigned char)raw[i];
        if (c == '"' || c == '\\') {
            json[pos++] = '\\';
            json[pos++] = (char)c;
        } else if (c == '\n') {
            json[pos++] = '\\';
            json[pos++] = 'n';
        } else if (c == '\r') {
            /* skip */
        } else if (c == '\t') {
            json[pos++] = '\\';
            json[pos++] = 't';
        } else if (c >= 0x20) {
            json[pos++] = (char)c;
        }
    }
    strcpy(&json[pos], "\"}");
    pos += 2;

    free(raw);
    esp_err_t err = httpd_resp_send(req, json, pos);
    free(json);
    return err;
}

static esp_err_t http_get_index_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, s_index_html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t http_get_info_handler(httpd_req_t *req)
{
    struct ota_server_ctx *ctx = (struct ota_server_ctx *)req->user_ctx;
    ota_app_info_t info;
    ota_get_running_info(&info);

    char resp[256];
    snprintf(resp, sizeof(resp),
             "{\"project\":\"%s\",\"version\":\"%s\",\"date\":\"%s\","
             "\"time\":\"%s\",\"partition\":\"%s\",\"domain\":\"%s\"}",
             info.project_name, info.version, info.compile_date,
             info.compile_time, info.partition_label,
             ctx->domain[0] ? ctx->domain : "");

    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t http_post_ota_handler(httpd_req_t *req)
{
    struct ota_server_ctx *ctx = (struct ota_server_ctx *)req->user_ctx;
    size_t total = (size_t)req->content_len;
    if (total == 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Body kosong");
        return ESP_FAIL;
    }

    const esp_partition_t *update_part = esp_ota_get_next_update_partition(NULL);
    if (update_part == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Partisi OTA tidak ditemukan");
        return ESP_FAIL;
    }

    char *buf = malloc(OTA_CHUNK_SIZE);
    if (buf == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
        return ESP_ERR_NO_MEM;
    }

    esp_ota_handle_t ota_handle = 0;
    esp_err_t err = esp_ota_begin(update_part, OTA_WITH_SEQUENTIAL_WRITES, &ota_handle);
    if (err != ESP_OK) {
        free(buf);
        emit_ota_event(ctx->event_cb, ctx->user_data, OTA_EVT_FAILED, 0, total, err);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "esp_ota_begin gagal");
        return err;
    }

    ESP_LOGI(TAG, "Menerima OTA (%u byte) ke partisi %s", (unsigned)total, update_part->label);
    emit_ota_event(ctx->event_cb, ctx->user_data, OTA_EVT_START, 0, total, ESP_OK);

    size_t remaining = total;
    size_t written = 0;
    while (remaining > 0) {
        size_t to_read = (remaining < OTA_CHUNK_SIZE) ? remaining : OTA_CHUNK_SIZE;
        int r = httpd_req_recv(req, buf, to_read);
        if (r <= 0) {
            if (r == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            err = ESP_FAIL;
            break;
        }
        err = esp_ota_write(ota_handle, buf, (size_t)r);
        if (err != ESP_OK) {
            break;
        }
        remaining -= (size_t)r;
        written += (size_t)r;
        emit_ota_event(ctx->event_cb, ctx->user_data, OTA_EVT_PROGRESS, written, total, ESP_OK);
    }

    free(buf);

    if (err != ESP_OK) {
        esp_ota_abort(ota_handle);
        emit_ota_event(ctx->event_cb, ctx->user_data, OTA_EVT_FAILED, written, total, err);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Gagal menulis firmware");
        return err;
    }

    err = esp_ota_end(ota_handle);
    if (err == ESP_OK) {
        err = esp_ota_set_boot_partition(update_part);
    }
    if (err != ESP_OK) {
        emit_ota_event(ctx->event_cb, ctx->user_data, OTA_EVT_FAILED, written, total, err);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Firmware tidak valid");
        return err;
    }

    ESP_LOGI(TAG, "OTA push sukses (%u byte)!", (unsigned)written);
    emit_ota_event(ctx->event_cb, ctx->user_data, OTA_EVT_SUCCESS, written, total, ESP_OK);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");

    if (ctx->auto_reboot) {
        xTaskCreate(reboot_task, "ota_reboot", 2048, NULL, 5, NULL);
    }
    return ESP_OK;
}

esp_err_t ota_server_start(const ota_server_cfg_t *cfg, ota_handle_t *out_srv)
{
    ota_server_cfg_t def = OTA_SERVER_CONFIG_DEFAULT(NULL);
    if (cfg == NULL) {
        cfg = &def;
    }

    struct ota_server_ctx *ctx = calloc(1, sizeof(struct ota_server_ctx));
    if (ctx == NULL) {
        return ESP_ERR_NO_MEM;
    }
    ctx->auto_reboot = cfg->auto_reboot;
    ctx->event_cb = cfg->event_cb;
    ctx->user_data = cfg->user_data;

    httpd_config_t hcfg = HTTPD_DEFAULT_CONFIG();
    hcfg.server_port = (cfg->port > 0) ? cfg->port : OTA_DEFAULT_PORT;
    hcfg.stack_size = 6144;
    hcfg.recv_wait_timeout = 30;
    hcfg.send_wait_timeout = 30;

    esp_err_t err = httpd_start(&ctx->httpd, &hcfg);
    if (err != ESP_OK) {
        free(ctx);
        return err;
    }

    httpd_uri_t uri_index = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = http_get_index_handler,
        .user_ctx = ctx,
    };
    httpd_uri_t uri_info = {
        .uri = "/info",
        .method = HTTP_GET,
        .handler = http_get_info_handler,
        .user_ctx = ctx,
    };
    httpd_uri_t uri_ota = {
        .uri = "/ota",
        .method = HTTP_POST,
        .handler = http_post_ota_handler,
        .user_ctx = ctx,
    };
    httpd_uri_t uri_logs = {
        .uri = "/logs",
        .method = HTTP_GET,
        .handler = http_get_logs_handler,
        .user_ctx = ctx,
    };

    httpd_register_uri_handler(ctx->httpd, &uri_index);
    httpd_register_uri_handler(ctx->httpd, &uri_info);
    httpd_register_uri_handler(ctx->httpd, &uri_ota);
    httpd_register_uri_handler(ctx->httpd, &uri_logs);

    if (cfg->domain != NULL && cfg->domain[0] != '\0') {
        if (ota_start_domain(cfg->domain) == ESP_OK) {
            ctx->started_domain = true;
            snprintf(ctx->domain, sizeof(ctx->domain), "%s.local", cfg->domain);
        }
    }

    if (out_srv != NULL) {
        *out_srv = ctx;
    }
    ESP_LOGI(TAG, "OTA HTTP Server berjalan di port %u", hcfg.server_port);
    return ESP_OK;
}

esp_err_t ota_server_stop(ota_handle_t srv)
{
    if (srv == NULL) {
        return ESP_OK;
    }
    if (srv->started_domain) {
        ota_stop_domain();
    }
    if (srv->httpd != NULL) {
        httpd_stop(srv->httpd);
    }
    free(srv);
    return ESP_OK;
}

/* ------------------------------------------------------------------------ */
/*  Rollback & Informasi Partisi                                            */
/* ------------------------------------------------------------------------ */

esp_err_t ota_mark_valid(void)
{
    return esp_ota_mark_app_valid_cancel_rollback();
}

esp_err_t ota_rollback(void)
{
    return esp_ota_mark_app_invalid_rollback_and_reboot();
}

esp_err_t ota_get_running_info(ota_app_info_t *info)
{
    if (info == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(info, 0, sizeof(*info));

    const esp_app_desc_t *desc = esp_app_get_description();
    if (desc != NULL) {
        snprintf(info->project_name, sizeof(info->project_name), "%s", desc->project_name);
        snprintf(info->version, sizeof(info->version), "%s", desc->version);
        snprintf(info->compile_date, sizeof(info->compile_date), "%s", desc->date);
        snprintf(info->compile_time, sizeof(info->compile_time), "%s", desc->time);
    }

    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running != NULL) {
        snprintf(info->partition_label, sizeof(info->partition_label), "%s", running->label);
        esp_ota_img_states_t state;
        if (esp_ota_get_state_partition(running, &state) == ESP_OK) {
            info->pending_verify = (state == ESP_OTA_IMG_PENDING_VERIFY);
        }
    }
    return ESP_OK;
}
