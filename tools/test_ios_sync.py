from pathlib import Path
import subprocess
import os, tempfile
os.chdir(Path(__file__).resolve().parents[1])
DEPS = Path(os.getenv("WATCH206_DEPS", Path.cwd()/"local")).resolve()
Path('local').mkdir(exist_ok=True)
CC = os.getenv("WATCH206_TEST_CC", str(DEPS/'llvm-mingw-20250613-ucrt-x86_64/bin/clang.exe'))
tmp=tempfile.TemporaryDirectory(dir='local')
root=Path(tmp.name)
src=Path('ui/notices.c').read_text(encoding='utf8')
ui=Path('ui/inbox.inc').read_text(encoding='utf8')
code=r"""
#include "ios_packet.h"
#include "notices.h"
#include <assert.h>
#include <stdio.h>
typedef struct _lv_obj_t lv_obj_t;
#define WATCH206_IOS 1
struct {unsigned hour,minute;} data;
struct {bool bt;} opt={true};
unsigned sent;
void ios_dismiss(uint32_t t){sent=t;}
void shell_notices_changed(bool a){}
size_t svc_read(unsigned key, void *dst,size_t cap){return 0;}
bool svc_write(unsigned key,const void *src,size_t n){return true;}
void copy_text(char*d,size_t n,const char*s,bool b){}
"""+src[src.index('enum { STORE_NOTIFICATION_POLICY'):src.index('// Decode bounded')]+src[src.index('bool phone_receive'):]+ui[ui.index('static void user_delete'):ui.index('static unsigned expanded')]+r"""
int main(void){
 ios_stream s; ios_event e; uint8_t cmd[13],raw[]={0,16,4,1,1,2,3,4};
 assert(ios_decode(raw,8,&e)&&ios_request(&s,e,cmd)==13&&cmd[12]==7);
 uint8_t pkt[]={0,1,2,3,4,0,0,0,1,0,0,3,0,0,7,7,0,'D','i','s','m','i','s','s'};
 for(int i=0;i<sizeof pkt;i++)assert(ios_fragment(&s,pkt+i,1)==(i==sizeof pkt-1));
 assert(s.msg.dismiss);
 assert(!ios_clear_label((uint8_t*)"Decline",7));
 assert(ios_clear_label((uint8_t*)"清除",6));
 for(int i=1;i<=3;i++){e.category=i;assert(ios_request(&s,e,cmd)==12);}
 notices_connect(true);
 phone_event m={.session=phone_session(),.uid=2,.category=4,.sequence=1,.dismiss_token=42};
 assert(phone_receive(&m)&&system_count()==1);
 m.action=PHONE_REMOVE;m.sequence++;
 assert(phone_receive(&m)&&!system_count()&&!sent);
 m.action=PHONE_ADD;m.sequence++;m.uid++;
 assert(phone_receive(&m));user_delete(notice_at(0)->id);
 assert(sent==42&&!system_count());sent=0;
 m.sequence++;m.uid++;m.dismiss_token=0;
 assert(phone_receive(&m));user_delete(notice_at(0)->id);
 assert(!sent&&!system_count());
 puts("PASS parser, labels, calls, inbound removal, outbound request, local fallback");
}
"""
(root/'test.c').write_text(code,encoding='utf8')
subprocess.run([CC,'-Iui','-Iidf/main',str(root/'test.c'),'-o',str(root/'test.exe')],check=True)
subprocess.run([str(root/'test.exe')],check=True)
client=Path('idf/main/ios_client.inc').read_text(encoding='utf8')
code2=r"""
#include <assert.h>
#include <stdio.h>
#include <stdatomic.h>
#include "ios_packet.h"
#include "notices.h"
static unsigned ios_cookie,ios_actions,writes,queued;
static atomic_uint ios_failed,ios_matched,ios_drops;
#define pdTRUE 1
#define xQueueReceive(q,t,w) (queued?(*(t)=queued,queued=0,1):0)
#define mono_ms() 100
#define ios_written 0
static void ios_retry(void){assert(0);}
static void ios_emit(ios_message*m){assert(m->e.action==PHONE_REMOVE);}
int ble_gattc_write_flat(int conn,int cp,uint8_t *p,size_t n,int cb,void *ctx){
 uint8_t expected[]={2,0x78,0x56,0x34,0x12,1};
 assert(n==6&&!memcmp(expected,p,n));writes++;return 0;
}
"""+client[client.index('typedef struct {uint16_t lo'):client.index('static void ios_phase_set')]+client[client.index('static void ios_next(void){'):client.index('static void ios_packet')]+r"""
int main(void){
 ios.secure=true;ios.op=LISTEN;
 ios.grants[0].uid=0x12345678;ios.grants[0].token=123;
 queued=123;ios_next();assert(writes==1&&ios.op==DISMISS);
 ios_event e={.action=PHONE_REMOVE,.uid=0x12345678};
 ios_source(e);assert(ios_matched==1&&!ios.grants[0].token);
 ios.op=LISTEN;queued=123;ios_next();assert(writes==1&&ios_failed==1);
 ios.grants[1].token=234;ios.grants[1].uid=e.uid;
 ios_source(e);queued=234;ios_next();assert(writes==1&&ios_failed==2);
 puts("PASS ANCS bytes, matched removal, duplicate and stale rejection");
}
"""
(root/'host.c').write_text(code2,encoding='utf8')
subprocess.run([CC,'-Iui','-Iidf/main',str(root/'host.c'),'-o',str(root/'host.exe')],check=True)
subprocess.run([str(root/'host.exe')],check=True)
