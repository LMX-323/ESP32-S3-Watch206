// All browser subpages share a single bounded list. Their local drafts are
// independent of the worker's playback order until a disk commit succeeds.
enum pane { LIBRARY, QUEUE_VIEW, BOOKS, SONGS, EDITING, PICK_TRACKS, NAMING, TYPING, VERIFY };
static enum pane page;
static lv_obj_t *panel,*caption,*field,*prompt_box,*hint;
static unsigned book_id,waiting;
static char original_name[MUSIC_NAME];
static bool remove_hit;
static music_sheet draft,shown,added;
static int scroll_pos[9],height,held_row=-1;
static bool deleting,renaming;
static uint32_t note_time;
static int finger_y;
static const char *presets[]={"我的收藏","跑步音乐","睡前音乐","学习音乐","纯音乐","旅行"};
static void draw_page(void);
static void bind_rows(bool force);
static void store_y(void){
    if(list)scroll_pos[page]=LV_MAX(0,lv_obj_get_scroll_y(list));
}
static void browser_dispose(void){
    store_y();
    if(list)lv_obj_stop_scroll_anim(list);
    panel=list=field=prompt_box=NULL;held_row=-1;
}
static void reset_browser(music_info s){
    page=LIBRARY;book_id=MUSIC_ALL;waiting=0;
    memset(scroll_pos,0,sizeof scroll_pos);
    scroll_pos[LIBRARY]=LV_MAX(0,(int)s.index-2)*ROW_H;
}
static void show_queue(void){
    page=QUEUE_VIEW;
    scroll_pos[page]=LV_MAX(0,(int)last.cursor-2)*ROW_H;
}
static void go(enum pane to){
    store_y();page=to;draw_page();
}
static void notify(const char *msg){
    if(!panel)return;
    if(!prompt_box){
        prompt_box=box(panel,42,310,326,55,26,0x29433e);
        line(prompt_box,0,14,326,WHITE,msg);
    }else lv_label_set_text(lv_obj_get_child(prompt_box,0),msg);
    lv_obj_remove_flag(prompt_box,LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(prompt_box);note_time=lv_tick_get();
}
static unsigned row_count(void){
    switch(page){
        case BOOKS:return last.lists;
        case EDITING:return draft.count;
        case SONGS:return shown.count;
        case QUEUE_VIEW:if(last.source<MUSIC_ALL)return shown.count;break;
        default:break;
    }
    return last.count;
}
static unsigned entry(unsigned row){
    if(page==EDITING)return draft.ids[row];
    if(page==SONGS || (page==QUEUE_VIEW && last.source<MUSIC_ALL))return shown.ids[row];
    return row;
}
static int find_id(const music_sheet *s,unsigned index){
    for(unsigned i=0;i<s->count;i++)if(s->ids[i]==index)return (int)i;
    return -1;
}
static void move_id(music_sheet *s,unsigned a,unsigned b){
    uint8_t id=s->ids[a];
    if(a<b)memmove(s->ids+a,s->ids+a+1,b-a);
    else if(b<a)memmove(s->ids+b+1,s->ids+b,a-b);
    s->ids[b]=id;
}
static void drag_to(int y){
    if(held_row<0 || !list || !draft.count)return;
    int delta=y<142?-12:y>63+height?12:0;
    int limit=LV_MAX(0,(int)draft.count*ROW_H-height);
    if(delta)lv_obj_scroll_to_y(list,LV_CLAMP(0,lv_obj_get_scroll_y(list)+delta,limit),LV_ANIM_OFF);
    int dest=LV_CLAMP(0,(lv_obj_get_scroll_y(list)+y-103)/ROW_H,(int)draft.count-1);
    if(dest!=held_row){
        move_id(&draft,held_row,dest);held_row=dest;
        bind_rows(true);
    }
}
static void edit_drag(lv_event_t *e){
    if(page!=EDITING || !list || waiting || !lv_indev_active())return;
    lv_event_code_t code=lv_event_get_code(e);
    lv_point_t p;lv_indev_get_point(lv_indev_active(),&p);
    if(code==LV_EVENT_PRESSED){remove_hit=p.x>=307;return;}
    if(code==LV_EVENT_LONG_PRESSED && !gesture_cancelled()){
        unsigned index=first+(uintptr_t)lv_event_get_user_data(e);
        if(index>=draft.count)return;
        gesture_block();lv_obj_stop_scroll_anim(list);
        lv_obj_remove_flag(list,LV_OBJ_FLAG_SCROLLABLE);
        held_row=index;finger_y=p.y;bind_rows(true);
    }else if(held_row>=0 && code==LV_EVENT_PRESSING){
        finger_y=p.y;drag_to(p.y);
    }else if(held_row>=0 && (code==LV_EVENT_RELEASED || code==LV_EVENT_PRESS_LOST)){
        held_row=-1;lv_obj_add_flag(list,LV_OBJ_FLAG_SCROLLABLE);bind_rows(true);
    }
}
static void bind_rows(bool force){
    unsigned count=row_count();
    int y=LV_MAX(0,lv_obj_get_scroll_y(list));
    int limit=LV_MAX(0,(int)count*ROW_H-height);
    lv_obj_set_flag(thumb,LV_OBJ_FLAG_HIDDEN,limit==0);
    if(limit){
        int size=LV_MAX(26,height*height/(limit+height));
        lv_obj_set_height(thumb,size);
        lv_obj_set_y(thumb,56+LV_MIN(limit,y)*(height-size)/limit);
    }
    unsigned start=LV_MIN(y/ROW_H,LV_MAX(0,(int)count-MUSIC_ROWS));
    if(!force && start==first)return;
    first=start;
    for(unsigned i=0;i<MUSIC_ROWS;i++){
        unsigned j=first+i;
        lv_obj_set_flag(rows[i],LV_OBJ_FLAG_HIDDEN,j>=count);
        if(j>=count)continue;
        lv_obj_set_y(rows[i],j*ROW_H);
        unsigned index=entry(j);
        bool selected=index==last.index && last.state!=MUSIC_READY;
        if(page==QUEUE_VIEW)selected=selected && last.cursor==j;
        if(page==BOOKS){
            music_sheet item;
            if(!music_sheet_get(last,j,&item))continue;
            lv_label_set_text(names[i],item.name);
            lv_label_set_text_fmt(formats[i],"%u",item.count);
            selected=last.source==j;
        }else{
            if(index>=last.count){
                char missing[MUSIC_PATH];
                unsigned id=page==QUEUE_VIEW?last.source:book_id;
                const char *name="文件缺失";
                if(music_missing_path(last,id,index,missing)){
                    char *base=strrchr(missing,'/');name=base?base+1:missing;
                }
                lv_label_set_text(names[i],name);lv_label_set_text(formats[i],"缺失");
            }else track_name(index,names[i],formats[i]);
            if(page==EDITING){
                selected=(int)j==held_row;lv_label_set_text(formats[i],"移除");
            }
            if(page==PICK_TRACKS){
                int at=find_id(&added,index);
                bool exists=find_id(&draft,index)>=0;
                selected=at>=0 || exists;
                if(exists)lv_label_set_text(formats[i],"已有");
                else if(at>=0)lv_label_set_text_fmt(formats[i],"%d",at+1);
                else lv_label_set_text(formats[i],"+");
            }
        }
        lv_obj_set_style_bg_color(rows[i],C(selected?0x103c36:0x171b1e),0);
        lv_obj_set_style_text_color(names[i],C(selected?TEAL:WHITE),0);
        lv_obj_set_style_text_color(notes[i],C(selected?TEAL:0x89969f),0);
        lv_obj_set_style_text_color(formats[i],C(page==EDITING || (index>=last.count && page!=BOOKS)?CORAL:selected?TEAL:GRAY),0);
    }
}
static void scrolled(lv_event_t *e){
    if(list && lv_event_get_target_obj(e)==list)bind_rows(false);
}
static void editor_header(const char *text,const char *right,int action){
    key(panel,22,2,78,47,"返回",MUSIC_RETURN,false);
    caption=line(panel,104,12,200,WHITE,text);
    if(right)key(panel,310,2,78,47,right,action,true);
}
static void keyboard_action(lv_event_t *e){
    request(lv_event_get_code(e)==LV_EVENT_READY?MUSIC_DONE:MUSIC_RETURN);
}
static void names_page(void){
    if(page==TYPING){
        editor_header("英文和数字","完成",MUSIC_DONE);
        field=lv_textarea_create(panel);lv_obj_set_pos(field,30,77);lv_obj_set_size(field,350,64);
        lv_textarea_set_one_line(field,true);lv_textarea_set_max_length(field,24);
        lv_textarea_set_accepted_chars(field,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_");
        lv_obj_set_style_text_font(field,&watch_22,0);
        lv_obj_t *kb=lv_keyboard_create(panel);
        lv_obj_set_size(kb,404,228);lv_obj_align(kb,LV_ALIGN_BOTTOM_MID,0,-14);
        lv_obj_set_style_bg_color(kb,C(0),0);
        lv_obj_set_style_bg_color(kb,C(PANEL),LV_PART_ITEMS);
        lv_obj_set_style_text_color(kb,C(WHITE),LV_PART_ITEMS);
        lv_obj_set_style_border_width(kb,0,LV_PART_ITEMS);
        lv_obj_set_style_bg_color(field,C(PANEL),0);
        lv_obj_set_style_text_color(field,C(WHITE),0);
        lv_obj_set_style_border_color(field,C(TEAL),0);
        lv_keyboard_set_textarea(kb,field);
        lv_obj_add_event_cb(kb,keyboard_action,LV_EVENT_READY,NULL);
        lv_obj_add_event_cb(kb,keyboard_action,LV_EVENT_CANCEL,NULL);
    }else{
        editor_header(renaming?"歌单改名":"新建歌单","确定",MUSIC_DONE);
        key(panel,26,75,358,58,draft.name,MUSIC_TYPE,true);
        for(int i=0;i<6;i++)key(panel,26+i%2*183,151+i/2*69,175,58,presets[i],MUSIC_PRESET+i,false);
        key(panel,26,365,175,52,"自动编号",MUSIC_DEFAULT_NAME,false);
        key(panel,209,365,175,52,"键盘输入",MUSIC_TYPE,false);
    }
}
static void draw_page(void){
    if(list)lv_obj_stop_scroll_anim(list);
    list=field=prompt_box=NULL;held_row=-1;
    if(panel)lv_obj_delete(panel);
    panel=box(root,0,47,W,435,0,0);
    lv_obj_add_flag(panel,LV_OBJ_FLAG_EVENT_BUBBLE);
    if(page==NAMING || page==TYPING){names_page();return;}
    if(page==VERIFY){
        line(panel,20,115,370,WHITE,deleting?"删除这个歌单？":"清空歌单中的歌曲？");
        line(panel,20,164,370,GRAY,"音乐文件会保留");
        key(panel,38,238,158,58,"取消",MUSIC_RETURN,false);
        key(panel,214,238,158,58,"确定",MUSIC_CONFIRM,true);return;
    }
    if(page==SONGS || page==QUEUE_VIEW){
        memset(&shown,0,sizeof shown);
        music_sheet_get(last,page==SONGS?book_id:last.source,&shown);
    }
    height=LIST_H;
    if(page==LIBRARY || page==QUEUE_VIEW || page==BOOKS){
        const char *labels[]={"全部","队列","歌单"};
        for(int i=0;i<3;i++)key(panel,22+i*91,2,84,46,labels[i],MUSIC_ALL_TAB+i,page==(enum pane)i);
        if(page==BOOKS)key(panel,298,2,90,46,"新建",MUSIC_NEW,false);
        else if(page==LIBRARY)key(panel,298,2,90,46,"重扫",MUSIC_RESCAN,false);
        else{
            char n[24];snprintf(n,sizeof n,"%u 首",row_count());
            line(panel,295,13,95,GRAY,n);
        }
        if(!last.count && page!=BOOKS){
            empty=disc_panel(panel,161,89);
            hint=line(panel,17,201,376,WHITE,state_name(last.state));
            line(panel,18,247,374,GRAY,last.state==MUSIC_EMPTY?"请将文件放入 Music 目录":
                 last.state==MUSIC_NO_CARD || last.state==MUSIC_REMOVED?"插入 FAT32 卡后点重扫":"");
            if(last.state!=MUSIC_SCAN && last.state!=MUSIC_IDLE)
                key(panel,153,314,104,46,"重扫",MUSIC_RESCAN,true);
            return;
        }
    }else if(page==SONGS)editor_header(shown.name,"编辑",MUSIC_EDIT);
    else if(page==PICK_TRACKS)editor_header("选择歌曲","完成",MUSIC_DONE);
    else if(page==EDITING){
        editor_header(draft.name,"保存",MUSIC_DONE);height=310;
        const char *keys[]={"添加","改名","清空","删除"};
        for(int i=0;i<4;i++)key(panel,21+i*94,374,86,50,keys[i],MUSIC_ADD+i,i==0);
    }
    unsigned n=row_count();
    if(!n){
        line(panel,15,164,380,GRAY,page==BOOKS?"还没有歌单":"歌单里还没有歌曲");
        key(panel,113,216,184,57,page==BOOKS?"新建歌单":"添加歌曲",page==BOOKS?MUSIC_NEW:MUSIC_ADD,true);
        return;
    }
    thumb=box(panel,395,56,4,26,2,0x566168);
    list=box(panel,22,56,366,height,0,0);
    lv_obj_add_flag(list,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_remove_flag(list,LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_set_scroll_dir(list,LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list,LV_SCROLLBAR_MODE_OFF);
    extent=box(list,0,0,1,n*ROW_H,0,0);
    for(int i=0;i<MUSIC_ROWS;i++){
        rows[i]=ui_surface(list,0,i*ROW_H,366,57,17,0x171b1e,MUSIC_ROW+i,false);
        glyph(rows[i],12,11,page==EDITING?MANAGE:MUSIC,0x89969f);
        notes[i]=lv_obj_get_child(rows[i],-1);
        names[i]=ui_line(rows[i],55,15,239,&music_21,WHITE,"",LV_TEXT_ALIGN_LEFT);
        formats[i]=label(rows[i],295,15,65,&music_21,GRAY,"");
        if(page==EDITING){
            lv_event_code_t events[]={LV_EVENT_PRESSED,LV_EVENT_LONG_PRESSED,LV_EVENT_PRESSING,LV_EVENT_RELEASED,LV_EVENT_PRESS_LOST};
            for(unsigned j=0;j<5;j++)lv_obj_add_event_cb(rows[i],edit_drag,events[j],(void*)(uintptr_t)i);
        }
    }
    bind_rows(true);
    lv_obj_add_event_cb(list,scrolled,LV_EVENT_SCROLL,NULL);
    lv_obj_update_layout(list);
    lv_obj_scroll_to_y(list,LV_MIN(scroll_pos[page],LV_MAX(0,(int)n*ROW_H-height)),LV_ANIM_OFF);
}
static void browser_sync(music_info before,bool force){
    if(force || before.generation!=last.generation || before.count!=last.count ||
       (last.count==0 && before.state!=last.state)){
        if(!force && (last.generation!=before.generation || !last.count))reset_browser(last);
        draw_page();
    }else if(waiting && last.receipt==waiting){
        waiting=0;
        if(last.result==1){
            if(book_id==MUSIC_ALL)book_id=last.lists-1;
            go(deleting?BOOKS:SONGS);notify(deleting?"歌单已删除":"歌单已保存");
        }else notify(last.result==-2?"歌单名称已存在":last.result==-3?"歌单内容超出支持范围":"保存失败，请检查 TF 卡");
    }else if(before.revision!=last.revision || before.source!=last.source){
        if(page==BOOKS || page==QUEUE_VIEW || page==SONGS)draw_page();
    }else if(list && (before.state!=last.state || before.index!=last.index || before.cursor!=last.cursor))bind_rows(true);
    if(prompt_box && lv_tick_elaps(note_time)>1350)lv_obj_add_flag(prompt_box,LV_OBJ_FLAG_HIDDEN);
    if(held_row>=0)drag_to(finger_y);
}
static bool browser_back(void){
    if(waiting){notify("正在保存");return true;}
    switch(page){
        case LIBRARY:return false;
        case QUEUE_VIEW:case BOOKS:go(LIBRARY);break;
        case SONGS:go(BOOKS);break;
        case EDITING:go(book_id==MUSIC_ALL?BOOKS:SONGS);break;
        case NAMING:
            if(renaming)strcpy(draft.name,original_name);
            go(renaming?EDITING:BOOKS);break;
        case TYPING:go(NAMING);break;
        case PICK_TRACKS:case VERIFY:go(EDITING);break;
    }
    return true;
}
static void auto_name(void){
    for(unsigned i=1;i<=MUSIC_LISTS+1;i++){
        snprintf(draft.name,sizeof draft.name,"歌单 %u",i);
        unsigned j=0;
        for(;j<last.lists;j++){
            music_sheet s;
            if(music_sheet_get(last,j,&s) && !strcmp(draft.name,s.name))break;
        }
        if(j==last.lists)break;
    }
}
static void save_edit(bool remove){
    deleting=remove;
    waiting=music_save(last,book_id,&draft,remove);
    if(!waiting)notify("暂时无法保存");
    else notify("正在保存");
}
static bool browser_action(int action){
    if(waiting)return false;
    if(action==MUSIC_RETURN){browser_back();return false;}
    if(action>=MUSIC_ALL_TAB && action<=MUSIC_BOOKS_TAB){
        if(!last.count && last.state!=MUSIC_EMPTY){notify("请先载入 TF 卡");return false;}
        go((enum pane)(action-MUSIC_ALL_TAB));return false;
    }
    if(action==MUSIC_NEW){
        if(last.lists>=MUSIC_LISTS){notify("最多 32 个歌单");return false;}
        book_id=MUSIC_ALL;draft=(music_sheet){0};auto_name();renaming=false;
        scroll_pos[EDITING]=scroll_pos[SONGS]=0;go(NAMING);
    }else if(action==MUSIC_EDIT || action==MUSIC_ADD){
        if(page==SONGS){
            draft=shown;scroll_pos[EDITING]=0;
            if(draft.readonly){notify("请在电脑检查歌单");return false;}
        }
        if(action==MUSIC_EDIT)go(EDITING);
        else{added=(music_sheet){0};scroll_pos[PICK_TRACKS]=0;go(PICK_TRACKS);}
    }else if(action==MUSIC_RENAME){
        strcpy(original_name,draft.name);renaming=true;go(NAMING);
    }else if(action==MUSIC_TYPE)go(TYPING);
    else if(action==MUSIC_DEFAULT_NAME){auto_name();draw_page();}
    else if(action>=MUSIC_PRESET && action<MUSIC_PRESET+6){
        strcpy(draft.name,presets[action-MUSIC_PRESET]);draw_page();
    }else if(action==MUSIC_DELETE || action==MUSIC_CLEAR){
        deleting=action==MUSIC_DELETE;go(VERIFY);
    }else if(action==MUSIC_CONFIRM){
        if(deleting && book_id!=MUSIC_ALL)save_edit(true);
        else if(deleting)go(BOOKS);
        else{draft.count=0;go(EDITING);}
    }else if(action==MUSIC_DONE){
        if(page==NAMING){
            if(renaming)go(EDITING);
            else{added=(music_sheet){0};scroll_pos[PICK_TRACKS]=0;go(PICK_TRACKS);}
        }else if(page==TYPING){
            const char *s=lv_textarea_get_text(field);
            if(!*s || *s==' ' || s[strlen(s)-1]==' '){notify("请输入歌单名");return false;}
            snprintf(draft.name,sizeof draft.name,"%s",s);go(NAMING);
        }else if(page==EDITING)save_edit(false);
        else if(page==PICK_TRACKS){
            memcpy(draft.ids+draft.count,added.ids,added.count);draft.count+=added.count;
            go(EDITING);if(draft.count>1)notify("长按拖动排序 · 点右侧移除");
        }
    }else if(action>=MUSIC_ROW && list){
        unsigned j=first+action-MUSIC_ROW;
        if(j>=row_count() || last.generation!=music_snapshot().generation)return false;
        if(page==BOOKS){
            book_id=j;scroll_pos[SONGS]=0;go(SONGS);
        }else if(page==PICK_TRACKS){
            if(find_id(&draft,j)>=0)return false;
            int at=find_id(&added,j);
            if(at>=0){move_id(&added,at,added.count-1);added.count--;}
            else if(draft.count+added.count<MUSIC_CAP)added.ids[added.count++]=j;
            else notify("歌单已满");
            bind_rows(true);
            lv_label_set_text_fmt(caption,"已选 %u 首",added.count);
        }else if(page==EDITING){
            if(!remove_hit){notify("长按拖动排序 · 点右侧移除");return false;}
            move_id(&draft,j,draft.count-1);draft.count--;store_y();draw_page();
        }else{
            unsigned source=page==SONGS?book_id:page==QUEUE_VIEW?last.source:MUSIC_ALL;
            if(entry(j)>=last.count){notify("文件缺失，请重扫");return false;}
            if(!music_choose(last,source,j)){notify("请稍后再试");return false;}
            return true;
        }
    }
    return false;
}
