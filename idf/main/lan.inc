// Runs only in lab_loop. The station and its credentials remain owned by B16.
static bool lan_open(const esp_netif_ip_info_t *info){
    if(!guard || listener>=0 || wifi_init || !lan_private(info->ip.addr) ||
       !info->netmask.addr)return false;
    int fd=socket(AF_INET,SOCK_STREAM,0);
    if(fd<0)return false;
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(20615),
        .sin_addr.s_addr=info->ip.addr};
    int one=1;
    setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,&one,sizeof one);
    if(bind(fd,(void*)&addr,sizeof addr) || listen(fd,1) ||
       fcntl(fd,F_SETFL,O_NONBLOCK)<0 || !lvgl_port_lock(100)){
        close(fd);
        return false;
    }
    if(!debug_enabled)saved_motion=watch_transition_ms;
    lvgl_port_unlock();
    esp_fill_random(lan_key,sizeof lan_key);
    lan_ip=info->ip.addr;lan_mask=info->netmask.addr;
    debug_enabled=lan_active=true;
    listener=fd;
    ap_until=debug_until=mono_ms()+900000;
    return true;
}
static void lan_poll(bool toggle){
    esp_netif_ip_info_t info={0};
    bool up=links.wifi==NET_UP && wrist_net && atomic_load(&has_ip) &&
        esp_netif_get_ip_info(wrist_net,&info)==ESP_OK;
    if(lan_active && (toggle || !up || info.ip.addr!=lan_ip || info.netmask.addr!=lan_mask)){
        debug_close();
        radio_off();
    }else if(toggle && !lan_active){
        links.lan_state=up && lan_open(&info)?1:-1;
    }
    memset(links.lan_code,0,sizeof links.lan_code);
    if(lan_active){
        links.lan_state=authenticated?2:(lan_quick?3:1);
        if(!authenticated && !lan_quick){
            for(unsigned i=0;i<sizeof lan_key;i++)
                snprintf(links.lan_code+i*2,3,"%02X",(unsigned)lan_key[i]);
        }
    }else if(!up || links.lan_state>0)links.lan_state=0;
}
