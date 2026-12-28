// The Codex application owns prompts. Settings only owns the transport.
enum { MQ_OPEN=170,MQ_SELECT_BLE,MQ_SELECT_WIFI,MQ_FIND,MQ_READ,MQ_REJECT,
       MQ_REPLY_TEXT,MQ_CONFIRM,MQ_PREVIEW,MQ_DETAILS,MQ_PICK=180,MQ_DISABLE=184 };
static bool mq_details,mq_network,mq_confirm;
static unsigned mq_reading;
static lv_obj_t *mq_edit,*mq_hint;
static struct {
    lv_obj_t *status,*value,*meter,*link,*message,*action,*arrow;
} mq_card;

static const char *mq_mode_label(void){
    switch(radios.mq.mode){
    case MQ_BLE:return "iPhone 中转";
    case MQ_WIFI:return "Wi-Fi 直连";
    default:return "已关闭";
    }
}
static const char *mq_status(void){
    switch(radios.mq.phase){
    case MQ_SCAN:return "请用 Bridge 搜索手表";
    case MQ_WAIT:return radios.ble==BLE_LINK?"请在 Bridge 中连接手表":"等待 iPhone 连接";
    case MQ_SUB:return "已连接 iPhone";
    case MQ_NOIP:return "请先连接 Wi-Fi";
    case MQ_CONNECT:return "正在连接服务器";
    case MQ_ONLINE:return "已连接服务器";
    case MQ_NO_CFG:return "未配置服务器";
    case MQ_CLOCK:return "请先校准手表时间";
    case MQ_RETRY:return "正在重新连接";
    default:return "同步已关闭";
    }
}
static void mq_header(const char *s){
    ui_line(root,42,48,326,&wrist_21,WHITE,s,LV_TEXT_ALIGN_CENTER);
}
static void mq_button(int x,int y,int w,const char *text,int action,unsigned hue){
    lv_obj_t *row=ui_surface(root,x,y,w,56,18,PANEL,action,false);
    ui_line(row,6,14,w-12,&wrist_21,hue,text,LV_TEXT_ALIGN_CENTER);
}
static void mq_home_hint(void){
    bool show=watch_current()==HOME && !watch_asleep() && !notice_locked() &&
        !opt.dnd && !alert_active() && radios.mq.prompt.kind && !data.demo;
    if(!show && mq_hint){lv_obj_delete(mq_hint);mq_hint=NULL;}
    if(show && !mq_hint){
        mq_hint=ui_surface(root,64,53,282,54,22,0x152330,MQ_PREVIEW,false);
        glyph(mq_hint,16,9,CODEX,SKY);
        ui_line(mq_hint,56,13,204,&wrist_21,WHITE,"Codex  有新消息",LV_TEXT_ALIGN_LEFT);
    }
}
static void mq_close(void){
    mq_reading=0;mq_confirm=false;mq_edit=NULL;
}
static void mq_key(lv_event_t *e){
    request(lv_event_get_code(e)==LV_EVENT_READY?MQ_REPLY_TEXT:BACK);
}
static void mq_prompt_view(const mq_prompt *q){
    bool edit=q->kind==MQ_TEXT;
    int rows=q->count>2?2:1;
    int bottom=edit?174:rows==2?258:319;
    lv_obj_t *b=box(root,22,91,366,bottom-91,22,0x152330);
    // box() clears CLICKABLE, which is needed to receive pointer drags.
    lv_obj_add_flag(b,LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(b,LV_DIR_VER);
    lv_obj_set_style_pad_all(b,16,0);
    int y=0;
    if(!edit){
        left(b,5,0,315,&wrist_21,SKY,q->kind==MQ_CHOICE?"请选择":q->kind==MQ_NOTIFY?"新消息":"请求确认");
        y=42;
    }
    lv_obj_t *l=left(b,5,y,320,&wrist_21,WHITE,q->message);
    lv_label_set_long_mode(l,LV_LABEL_LONG_WRAP);
    if(edit){
        mq_edit=lv_textarea_create(root);
        lv_obj_set_pos(mq_edit,22,182);lv_obj_set_size(mq_edit,366,55);
        lv_textarea_set_one_line(mq_edit,true);
        lv_textarea_set_max_length(mq_edit,MQ_REPLY);
        lv_obj_set_style_text_font(mq_edit,&wrist_21,0);
        lv_textarea_set_placeholder_text(mq_edit,"输入回复");
        lv_obj_set_style_bg_color(mq_edit,C(PANEL),0);
        lv_obj_set_style_border_width(mq_edit,1,0);
        lv_obj_set_style_border_color(mq_edit,C(SKY),0);
        lv_obj_set_style_radius(mq_edit,16,0);
        lv_obj_set_style_text_color(mq_edit,C(WHITE),0);
        lv_obj_set_style_text_color(mq_edit,C(GRAY),LV_PART_TEXTAREA_PLACEHOLDER);
        lv_obj_set_style_border_color(mq_edit,C(SKY),LV_PART_CURSOR);
        lv_obj_t *kb=lv_keyboard_create(root);
        lv_obj_set_size(kb,404,218);lv_obj_align(kb,LV_ALIGN_BOTTOM_MID,0,-36);
        lv_obj_set_style_bg_color(kb,C(0),0);
        lv_obj_set_style_bg_color(kb,C(PANEL),LV_PART_ITEMS);
        lv_obj_set_style_bg_color(kb,C(UI_TRACK),LV_PART_ITEMS|LV_STATE_CHECKED);
        lv_obj_set_style_bg_color(kb,C(0x234665),LV_PART_ITEMS|LV_STATE_PRESSED);
        lv_obj_set_style_text_color(kb,C(WHITE),LV_PART_ITEMS);
        lv_obj_set_style_text_color(kb,C(SKY),LV_PART_ITEMS|LV_STATE_CHECKED);
        lv_obj_set_style_radius(kb,9,LV_PART_ITEMS);
        lv_obj_set_style_border_width(kb,0,LV_PART_ITEMS);
        lv_keyboard_set_textarea(kb,mq_edit);
        lv_obj_add_event_cb(kb,mq_key,LV_EVENT_READY,NULL);
        lv_obj_add_event_cb(kb,mq_key,LV_EVENT_CANCEL,NULL);
        return;
    }
    for(int i=0;i<q->count;i++){
        bool wide=i==q->count-1 && (q->count%2);
        mq_button(wide?22:22+186*(i%2),bottom+10+63*(i/2),wide?366:180,q->buttons[i],MQ_PICK+i,SKY);
    }
    if(q->kind==MQ_SLEEP)mq_button(22,329,366,mq_confirm?"再点一次确认":"息屏",MQ_CONFIRM,CORAL);
    if(q->kind==MQ_NOTIFY)mq_button(22,329,366,"已读",MQ_CONFIRM,SKY);
    mq_button(68,398,274,q->kind==MQ_CHOICE?"拒绝回答":"拒绝",MQ_REJECT,GRAY);
}

// Live profile has one selected session and no task title or reset timestamp.
// Keep the original three-slot offline simulator in apps.c.
void mq_codex_create(void){
    ui_header("Codex");
    const mq_prompt *q=&radios.mq.prompt;
    if(mq_reading && mq_reading==q->token && !notice_locked()){
        mq_prompt_view(q);return;
    }
    mq_close();
    lv_obj_t *hero=box(root,22,91,366,112,28,0x152330);
    left(hero,24,16,254,UI_META,SKY,"当前任务");
    mq_card.status=left(hero,23,51,255,&metric_31,WHITE,"");
    lv_obj_t *icon=box(hero,283,26,60,60,30,0x203b51);
    glyph(icon,13,13,CODEX,SKY);
    lv_obj_t *quota=box(root,22,214,366,94,25,CARD);
    left(quota,24,21,196,UI_BODY,WHITE,"剩余额度");
    mq_card.value=ui_line(quota,204,15,138,&watch_34,WHITE,"",LV_TEXT_ALIGN_RIGHT);
    mq_card.meter=progress_track(quota,24,63,318,9,UI_TRACK,SKY);
    mq_card.action=ui_surface(root,22,319,366,65,23,PANEL,MQ_READ,false);
    glyph(mq_card.action,16,15,INBOX,SKY);
    mq_card.message=left(mq_card.action,63,18,256,&wrist_21,WHITE,"");
    mq_card.arrow=label(mq_card.action,314,17,36,UI_BODY,SKY,">");
    lv_obj_t *link=ui_surface(root,40,394,330,59,20,DARK,MQ_OPEN,false);
    glyph(link,12,12,SETTINGS,GRAY);
    left(link,53,16,114,&wrist_21,GRAY,"数据同步");
    mq_card.link=ui_line(link,154,16,132,&wrist_21,WHITE,"",LV_TEXT_ALIGN_RIGHT);
    label(link,289,15,32,UI_BODY,GRAY,">");
}
void mq_codex_update(void){
    if(mq_reading)return;
    int code=radios.mq.mode==MQ_OFF?-1:radios.mq.code;
    const char *status=code<0?"暂无数据":bridge_status(false);
    bool large=code>=0 && code!=5;
    const lv_font_t *font=large?&metric_31:&wrist_21;
    if(lv_obj_get_style_text_font(mq_card.status,0)!=font)lv_obj_set_style_text_font(mq_card.status,font,0);
    perf_label(mq_card.status,status);
    lv_obj_set_style_text_color(mq_card.status,C(code==BR_FAILED?CORAL:code==BR_DONE?MINT:WHITE),0);
    int pct=bridge_quota();
    char value[16]="--";
    if(pct>=0)snprintf(value,sizeof value,"%d%%",pct);
    perf_label(mq_card.value,value);
    progress_value(mq_card.meter,pct<0?0:318*pct/100);
    const mq_prompt *q=&radios.mq.prompt;
    bool active=q->kind && !notice_locked();
    const char *msg=notice_locked()?"消息已锁定":!active?"暂无消息":
        q->kind==MQ_NOTIFY?"查看新消息":q->kind==MQ_SLEEP?"查看请求":"有消息待回复";
    perf_label(mq_card.message,msg);
    lv_obj_set_style_text_color(mq_card.message,C(active?WHITE:GRAY),0);
    lv_obj_set_style_bg_color(mq_card.action,C(active?0x1b3548:PANEL),0);
    lv_obj_set_flag(mq_card.action,LV_OBJ_FLAG_CLICKABLE,active);
    lv_obj_set_flag(mq_card.arrow,LV_OBJ_FLAG_HIDDEN,!active);
    perf_label(mq_card.link,mq_mode_label());
}
static void mq_diagnostics(void){
    mq_header("连接详情");
    const mq_view *v=&radios.mq;
    const char *names[]={"已接收","已提交发送","已丢弃","蓝牙传输上限"};
    unsigned values[]={v->received,v->sent,v->dropped,v->mtu>3?(unsigned)v->mtu-3:0};
    lv_obj_t *group=box(root,20,93,370,248,20,PANEL);
    for(int i=0;i<4;i++){
        char value[40];
        if(i==3 && !values[i])strcpy(value,"--");
        else snprintf(value,sizeof value,i==3?"%u 字节":"%u",values[i]);
        left(group,20,17+62*i,181,&wrist_21,WHITE,names[i]);
        ui_line(group,193,17+62*i,155,&wrist_21,SKY,value,LV_TEXT_ALIGN_RIGHT);
        if(i<3)box(group,20,61+62*i,330,1,0,UI_TRACK);
    }
    char line[48];
    if(v->mode==MQ_BLE)snprintf(line,sizeof line,"BLE  /  MTU %d",v->mtu);
    else strcpy(line,v->mode==MQ_WIFI?"MQTT  /  TLS":"MQTT");
    label(root,0,362,W,UI_BODY,GRAY,line);
    label(root,0,405,W,&wrist_21,GRAY,"统计从本次开机开始");
}
static void mq_render(void){
    if(mq_details){mq_diagnostics();return;}
    mq_header("数据同步");
    if(mq_confirm){
        label(root,0,145,W,UI_BODY,WHITE,"断开蓝牙连接？");
        label(root,0,206,W,&wrist_21,GRAY,"通知同步将暂时中断");
        label(root,0,242,W,&wrist_21,GRAY,"手表可被重新搜索 60 秒");
        mq_button(40,318,330,"断开并重新搜索",MQ_FIND,CORAL);
        mq_button(68,387,274,"取消",BACK,WHITE);
        return;
    }
    const mq_view *v=&radios.mq;
    lv_obj_t *group=box(root,20,90,370,184,20,PANEL);
    const char *titles[]={"通过 iPhone 中转","Wi-Fi 直连","关闭同步"};
    int modes[]={MQ_BLE,MQ_WIFI,MQ_OFF},actions[]={MQ_SELECT_BLE,MQ_SELECT_WIFI,MQ_DISABLE};
    int icons[]={RADIO,WIFI,SAVE_POWER};
    for(int i=0;i<3;i++){
        bool chosen=v->mode==modes[i];
        lv_obj_t *row=ui_surface(group,0,62*i,370,60,16,PANEL,actions[i],false);
        glyph(row,13,12,icons[i],i==2?GRAY:SKY);
        left(row,61,16,251,&wrist_21,WHITE,titles[i]);
        if(chosen)glyph(row,313,12,CHECKMARK,accent_color());
        if(i<2)box(group,61,61+62*i,286,1,0,UI_TRACK);
    }
    label(root,0,292,W,&wrist_21,v->phase==MQ_NO_CFG || v->phase==MQ_CLOCK?GOLD:GRAY,mq_status());
    if(v->mode==MQ_BLE)mq_button(20,339,370,"让手机重新搜索手表",MQ_FIND,SKY);
    else if(v->mode==MQ_WIFI && v->phase==MQ_NOIP)mq_button(20,339,370,"打开 Wi-Fi 设置",MQ_SELECT_WIFI,SKY);
    else label(root,0,350,W,&wrist_21,GRAY,v->mode?"使用手表的 Wi-Fi":"同步天气与 Codex 消息");
    lv_obj_t *link=ui_surface(root,64,405,282,54,18,DARK,MQ_DETAILS,false);
    label(link,0,12,282,&wrist_21,GRAY,"连接详情  >");
}
bool mq_back(void){
    if(watch_current()==CODEX && mq_reading){
        if(mq_confirm){mq_confirm=false;watch_show(CODEX);}
        else{mq_close();pop_detail();}
        return true;
    }
    if(watch_current()!=SETTINGS)return false;
    if(section==SET_WIFI && mq_network && !selected_ap[0]){
        mq_network=false;section=MQ_OPEN;pop_detail();return true;
    }
    if(section!=MQ_OPEN)return false;
    if(mq_confirm || mq_details){
        mq_details=mq_confirm=false;pop_detail();return true;
    }
    return false;
}
static bool mq_action(int a){
    if(a<MQ_OPEN || a>MQ_DISABLE)return false;
    const mq_view *v=&radios.mq;
    const mq_prompt *q=&v->prompt;
    mq_command *c=&outgoing.mq;
    watch_page here=watch_current();
    if(watch_asleep() || c->change || c->token || c->scan)return true;
    if(a==MQ_OPEN && ((here==SETTINGS && !section) || (here==CODEX && !mq_reading))){
        origin=here;section=MQ_OPEN;mq_details=mq_confirm=mq_network=false;
        if(here==SETTINGS)push_detail(SETTINGS);else watch_show(SETTINGS);
        return true;
    }
    if(here==SETTINGS && section==MQ_OPEN && !mq_details){
        if(a==MQ_FIND && v->mode==MQ_BLE){
            if(!mq_confirm && radios.ble==BLE_LINK){mq_confirm=true;push_detail(SETTINGS);return true;}
            c->scan=true;
            if(mq_confirm){mq_confirm=false;pop_detail();}
        }else if(!mq_confirm && a==MQ_DETAILS){
            mq_details=true;push_detail(SETTINGS);
        }else if(!mq_confirm && (a==MQ_SELECT_BLE || a==MQ_SELECT_WIFI || a==MQ_DISABLE)){
            int mode=a==MQ_SELECT_BLE?MQ_BLE:a==MQ_SELECT_WIFI?MQ_WIFI:MQ_OFF;
            if(mode==MQ_WIFI && radios.wifi!=NET_UP){
                mq_network=true;section=SET_WIFI;push_detail(SETTINGS);return true;
            }
            if(mode==v->mode)return true;
            if(mode==MQ_BLE && !opt.bt){opt.bt=true;radios.ble=BLE_BOOT;}
            c->change=true;c->mode=mode;
        }
        return true;
    }
    if(data.demo || notice_locked() || !q->kind)return true;
    if((a==MQ_PREVIEW && here==HOME && mq_hint && !opt.dnd) ||
       (a==MQ_READ && here==CODEX && !mq_reading)){
        mq_confirm=false;mq_reading=q->token;
        if(here==CODEX)push_detail(CODEX);else watch_show(CODEX);
        return true;
    }
    if(here!=CODEX || !mq_reading || q->token!=mq_reading)return true;
    if(a==MQ_CONFIRM && q->kind==MQ_SLEEP && !mq_confirm){
        mq_confirm=true;watch_show(CODEX);return true;
    }
    if(a==MQ_REPLY_TEXT && q->kind==MQ_TEXT && mq_edit){
        const char *t=lv_textarea_get_text(mq_edit);
        if(!*t || strlen(t)>MQ_REPLY || strspn(t," ")==strlen(t))return true;
        strcpy(c->text,t);
    }else if(a==MQ_REJECT)c->index=-1;
    else if(a>=MQ_PICK && a<MQ_PICK+q->count)c->index=a-MQ_PICK;
    else if(a!=MQ_CONFIRM || (q->kind!=MQ_NOTIFY && q->kind!=MQ_SLEEP))return true;
    c->token=mq_reading;
    mq_close();pop_detail();return true;
}
