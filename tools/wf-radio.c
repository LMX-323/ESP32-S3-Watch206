// Deterministic radio and power fixtures for the actual transfer/radio.inc state machine.
#include <assert.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "transfer.h"
#define ESP_OK 0
#define WIFI_INIT_CONFIG_DEFAULT() {0}
#define WIFI_STORAGE_RAM 0
#define WIFI_MODE_STA 1
#define WIFI_MODE_AP 2
#define WIFI_AUTH_WPA2_PSK 3
#define WIFI_IF_AP 0
#define ESP_PM_NO_LIGHT_SLEEP 0
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(m)
#define portEXIT_CRITICAL(m)
#define IPSTR "%d.%d.%d.%d"
#define IP2STR(p) 192,168,4,1
enum {NET_NONE,NET_OFF,NET_SCAN,NET_JOIN,NET_UP,NET_AP,NET_STOP,NET_LIST};
typedef int portMUX_TYPE,wifi_ps_type_t;
typedef void *esp_pm_lock_handle_t;
typedef struct {bool nvs_enable;} wifi_init_config_t;
typedef struct {struct {char ssid[33],password[64];int channel,authmode,max_connection;} ap;} wifi_config_t;
typedef struct {struct {uint32_t addr;} ip,netmask;} esp_netif_ip_info_t;
typedef struct {int op;bool lan_toggle;} wireless_request;
static struct {int wifi;bool remembered;char ip[16];} links;
static bool lan_active,wifi_init,standalone,auto_join;
static atomic_bool wrist_active,has_ip;
static int listener=-1;
static void *net,*wrist_net=(void*)2;
static int card,radio,ps=1,serving,pm,failed_stop,mode;
static bool missing,release,expired,failed_start;
static uint64_t now;
static uint64_t mono_ms(void){return now;}
static bool wireless_net(void){return true;}
static void *esp_netif_create_default_wifi_ap(void){return (void*)1;}
static int esp_wifi_init(wifi_init_config_t *c){assert(!radio&&!standalone&&!c->nvs_enable);radio=1;return 0;}
static int esp_wifi_set_storage(int v){return v;}
static int esp_wifi_set_mode(int v){mode=v;return 0;}
static int esp_wifi_start(void){return 0;}
static int esp_wifi_stop(void){assert(radio);return 0;}
static int esp_wifi_deinit(void){assert(!serving);radio=0;return 0;}
static unsigned esp_random(void){static unsigned seed=111111;return ++seed;}
static int esp_wifi_set_config(int i,wifi_config_t *c){
    assert(mode==WIFI_MODE_AP && c->ap.authmode==WIFI_AUTH_WPA2_PSK && strlen(c->ap.password)==12 && c->ap.max_connection==1);
    return i;
}
static int esp_netif_get_ip_info(void *n,esp_netif_ip_info_t *a){a->ip.addr=1;a->netmask.addr=2;return !n;}
static bool lan_private(unsigned ip){return ip==1;}
static bool music_release_card(void){return release;}
static int esp_pm_lock_create(int t,int n,const char *s,void **l){*l=&pm;return 0;}
static int esp_pm_lock_acquire(void *l){assert(!pm);pm=1;return 0;}
static void esp_pm_lock_release(void *l){assert(!serving && !card && pm);pm=0;}
static void esp_pm_lock_delete(void *l){}
static int bsp_sdcard_mount(void){assert(release&&!card&&pm);card=!missing;return missing;}
static void bsp_sdcard_unmount(void){assert(!serving && card);card=0;}
#define WIFI_PS_NONE 0
static int esp_wifi_get_ps(int *v){*v=ps;return 0;}
static int esp_wifi_set_ps(int v){ps=v;return 0;}
static void wireless_stop(int next){standalone=false;links.wifi=next;}
static bool wireless_search(void){standalone=true;links.wifi=NET_SCAN;return true;}
bool wf_listen(const wf_state *s,uint32_t a,uint32_t b){
    assert(!serving && card && pm && strlen(s->pin)==8 && a==1 && b==2);
    serving=!failed_start;return serving;
}
void wf_progress(wf_state *s){}
bool wf_expired(void){return expired;}
bool wf_shutdown(void){if(failed_stop){failed_stop--;return false;}serving=0;return true;}
#include "radio-test.inc"
static void poll(int cmd){
    if(cmd)wf_request_mode(cmd);
    wireless_request r={0};wf_poll(&r);
}
static void stopped(wf_phase phase){
    assert(!transfer_active() && wf_status().phase==phase);
    assert(!card&&!radio&&!pm&&!serving&&ps==1);
}
int main(void){
    links.wifi=NET_OFF;poll(WF_LAN);stopped(WF_NEED_WIFI);
    poll(WF_AP);assert(!card&&wf_status().phase==WF_START);
    release=true;poll(0);assert(serving && radio && wf_status().ap);
    failed_stop=1;poll(WF_STOP);assert(serving && card && transfer_active());
    poll(0);stopped(WF_OFF);
    missing=true;poll(WF_AP);stopped(WF_NO_CARD);missing=false;
    failed_start=true;poll(WF_AP);stopped(WF_ERROR);failed_start=false;
    listener=3;poll(WF_AP);stopped(WF_BUSY);listener=-1;
    links.remembered=true;poll(WF_LAN);assert(auto_join&&standalone&&!serving);
    links.wifi=NET_UP;has_ip=true;poll(0);assert(serving&&!ps&&!radio);
    expired=true;poll(0);stopped(WF_EXPIRED);assert(!standalone);
    expired=false;standalone=true;links.wifi=NET_UP;
    poll(WF_AP);stopped(WF_BUSY);assert(standalone);
    poll(WF_LAN);assert(serving);has_ip=false;poll(0);stopped(WF_NEED_WIFI);assert(standalone);
    has_ip=true;
    for(unsigned i=0;i<100;i++){poll(WF_LAN);assert(serving);poll(WF_STOP);stopped(WF_OFF);}
    puts("PASS radio fixtures LAN/AP, wait for music, WPA2, missing card, start failure, retry stop, expiry, drop, saved network, 100 cycles");
}
