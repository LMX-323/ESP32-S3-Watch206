#include "quick_keys.inc"
static int quick_fd=-1;
static uint32_t quick_ip,quick_src,quick_mask;
static struct sockaddr_in quick_peer;
static uint64_t quick_expiry,quick_next;
static unsigned char quick_req[77],quick_reply[77],quick_material[32];
static void quick_clear(void){
    if(quick_fd>=0)close(quick_fd);
    quick_fd=-1;quick_expiry=0;
    links.quick_code=0;
    mbedtls_platform_zeroize(quick_material,sizeof quick_material);
}
static void quick_poll(const wireless_request *r){
    esp_netif_ip_info_t ip={0};
    uint64_t now=mono_ms();
    if(!r->quick_page || debug_enabled || listener>=0 || links.wifi!=NET_UP ||
        !wrist_net || !atomic_load(&has_ip) || esp_netif_get_ip_info(wrist_net,&ip)!=ESP_OK ||
        !lan_private(ip.ip.addr) || !ip.netmask.addr){
        quick_clear();
        return;
    }
    if(quick_fd>=0 && (ip.ip.addr!=quick_ip || ip.netmask.addr!=quick_mask ||
                       (quick_expiry && now>=quick_expiry)))quick_clear();
    if(quick_fd<0){
        if(now<quick_next)return;
        quick_next=now+1000;
        quick_fd=socket(AF_INET,SOCK_DGRAM,0);
        struct sockaddr_in bind_addr={.sin_family=AF_INET,.sin_port=htons(20616),.sin_addr.s_addr=INADDR_ANY};
        if(quick_fd<0 || bind(quick_fd,(void*)&bind_addr,sizeof bind_addr) ||
           fcntl(quick_fd,F_SETFL,O_NONBLOCK)<0){quick_clear();return;}
        quick_ip=ip.ip.addr;quick_mask=ip.netmask.addr;
    }
    if(r->quick_confirm && r->quick_confirm==links.quick_code && now<quick_expiry){
        if(lan_open(&ip)){
            memcpy(lan_key,quick_material,16);
            lan_quick=true;
            links.lan_state=3;
            unsigned char ack[16]="Y206";
            memcpy(ack+4,quick_material+16,12);
            for(int i=0;i<3;i++)sendto(quick_fd,ack,sizeof ack,0,(void*)&quick_peer,sizeof quick_peer);
        }else links.lan_state=-1;
        quick_clear();
        return;
    }
    struct sockaddr_in src={0};
    socklen_t n=sizeof src;
    unsigned char packet[78];
    if(recvfrom(quick_fd,packet,sizeof packet,0,(void*)&src,&n)!=77 ||
       memcmp(packet,"P206",4) || !lan_private(src.sin_addr.s_addr) ||
       ((src.sin_addr.s_addr^quick_ip)&quick_mask))return;
    if(!quick_expiry){
        if(now<quick_next)return;
        quick_next=now+1000;
        if(!quick_keys(packet,quick_reply,quick_material))return;
        quick_src=src.sin_addr.s_addr;quick_peer=src;
        memcpy(quick_req,packet,77);
        quick_expiry=now+30000;
        uint32_t code;
        memcpy(&code,quick_material+28,4);
        links.quick_code=1+ntohl(code)%99999999u;
    }
    if(quick_src==src.sin_addr.s_addr && !memcmp(packet,quick_req,77))
        sendto(quick_fd,quick_reply,77,0,(void*)&src,n);
}
