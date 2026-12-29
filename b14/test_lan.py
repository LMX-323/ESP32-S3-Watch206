"""Run the firmware record layer on Windows against the actual desktop client."""
from core import Link, LAN
from lan import address, pairing, LanLink
from pathlib import Path
from unittest.mock import patch
import ctypes as c
import subprocess, unittest

root=Path(__file__).resolve().parents[1]
import os
DEPS = Path(os.getenv("WATCH206_DEPS", root/"local")).resolve()
out=root/'local/B16-Quick/fixture'
out.mkdir(parents=True,exist_ok=True)
lib=DEPS/'esp-idf-v5.5.5/components/mbedtls/mbedtls'
(out/'conf.h').write_text(''.join('#define MBEDTLS_'+s+'\n' for s in
    ['PLATFORM_C','AES_C','GCM_C','CIPHER_C','MD_C','SHA256_C','BIGNUM_C','ECP_C','ECDH_C','ECP_DP_SECP256R1_ENABLED']))
(out/'esp_random.h').write_text('')
(out/'wire.c').write_text(r"""
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <winsock2.h>
typedef int socklen_t;
static int peer;
static bool authenticated;
static unsigned char output[512];
static int used;
static int transmit(int fd,const void *data,int n,int flags){
    memcpy(output,data,n);return used=n;
}
#define send transmit
#define esp_fill_random(a,b) memset(a,1,b)
#include "lan_records.inc"

#define WATCH206_IOS 1
#include "wireless.h"
static wireless_state links;
static bool debug_enabled,lan_quick;
static int listener=-1,has_ip=1,wrist_net=1;
static unsigned fake_tick;
static const char *datagram;
typedef struct {struct {uint32_t addr;} ip,netmask;} esp_netif_ip_info_t;
static esp_netif_ip_info_t sta;
static int receive(char *dst,struct sockaddr_in *src){
    if(!datagram)return -1;
    memcpy(dst,datagram,77);
    src->sin_addr.s_addr=htonl(0xc0a80102);
    return 77;
}
#define esp_netif_get_ip_info(net,ptr) (*(ptr)=sta,0)
#define atomic_load(x) (*(x))
#define ESP_OK 0
#define mono_ms() fake_tick
#define close(fd)
#define socket(a,b,c) 5
#define fcntl(a,b,c) 0
#define bind(a,b,c) 0
#define recvfrom(fd,d,n,f,s,l) receive((char*)d,(struct sockaddr_in*)s)
#define sendto(fd,d,n,f,s,l) transmit(fd,d,n,f)
#define lan_open(ip) true
#include "quick.inc"
__declspec(dllexport) int poll_watch(char *input,unsigned code,int page,unsigned tick,char *dst){
    sta.ip.addr=htonl(0xc0a80105);sta.netmask.addr=htonl(0xffffff00);
    fake_tick=tick;links.wifi=NET_UP;
    wireless_request req={.quick_page=page,.quick_confirm=code};
    datagram=input;used=0;
    quick_poll(&req);
    memcpy(dst,output,used);
    return used;
}

__declspec(dllexport) int derive_keys(unsigned char *req,unsigned char *reply,unsigned char *material){
    return quick_keys(req,reply,material);
}
static void command(bool w,char *line){
    char reply[240];
    unsigned id=0;
    sscanf(line,"@%u",&id);
    int n=snprintf(reply,sizeof reply,"!%u OK%s\n",id,strstr(line," HELLO")?
        " W206/1 9.2.2-B16-MCP2 IMU,TOUCH,AP,RING,TUNE,LAB2,LAN1":"");
    lan_send(reply,n);
}
__declspec(dllexport) void reset(void){
    lan_clear_peer();authenticated=false;
    memset(lan_key,2,16);memset(lan_random,1,16);
}
__declspec(dllexport) int push(char *data,int n,char *dst){
    used=0;
    if(!lan_receive(data,n))return -1;
    memcpy(dst,output,used);return used;
}
__declspec(dllexport) int allowed(uint32_t addr){return lan_private(htonl(addr));}
""")
files='bignum bignum_core bignum_mod bignum_mod_raw ecp ecp_curves ecp_curves_new ecdh aes cipher cipher_wrap constant_time gcm md platform platform_util sha256 block_cipher'.split()
subprocess.run([DEPS/'llvm-mingw-20250613-ucrt-x86_64/bin/clang.exe','-shared',
    '-DMBEDTLS_CONFIG_FILE="conf.h"','-I',out,'-I',root/'idf/main','-I',root/'ui','-I',lib/'include',
    out/'wire.c',*(lib/'library'/(s+'.c') for s in files),'-lws2_32','-o',out/'wire.dll'],check=True)
dll=c.CDLL(str(out/'wire.dll'))
class Fixture:
    def __init__(self):
        dll.reset()
        self.buffer=bytes([1])*16
    def recv(self,n):
        n=min(3,n)
        block,self.buffer=self.buffer[:n],self.buffer[n:]
        return block
    def sendall(self,data):
        outbuf=c.create_string_buffer(512)
        for i in range(0,len(data),5):
            part=data[i:i+5]
            n=dll.push(part,len(part),outbuf)
            if n<0:raise ConnectionError('rejected')
            self.buffer+=outbuf.raw[:n]
    def close(self):pass

class LanTests(unittest.TestCase):
    def test_discovery(self):
        from quick import make_request,derive
        for _ in range(5):
            priv,packet=make_request()
            raw=c.create_string_buffer(32)
            reply=c.create_string_buffer(77)
            self.assertEqual(dll.derive_keys(packet,reply,raw),1)
            key,code,ack=derive(priv,packet,reply.raw)
            self.assertEqual(key,raw.raw[:16])
            self.assertEqual(ack,b'Y206'+raw.raw[16:28])
            self.assertEqual(int(code),int.from_bytes(raw.raw[28:],'big')%99999999+1)
    def test_confirm_only(self):
        from quick import make_request,derive
        priv,packet=make_request()
        dst=c.create_string_buffer(512)
        def poll(inp,code,page,tick):
            n=dll.poll_watch(inp,code,page,tick,dst)
            return dst.raw[:n]
        self.assertFalse(poll(packet,0,0,10))
        poll(None,0,1,20)
        response=poll(packet,0,1,1500)
        _,code,ack=derive(priv,packet,response)
        self.assertFalse(poll(None,int(code)+1,1,1600))
        self.assertEqual(poll(None,int(code),1,1800),ack)
        self.assertFalse(poll(None,int(code),1,1900))
        poll(None,0,1,3000)
        response=poll(packet,0,1,4200)
        _,code,ack=derive(priv,packet,response)
        self.assertFalse(poll(None,int(code),1,35000))
    def test_pair_flow(self):
        import quick,threading
        dst=c.create_string_buffer(512)
        dll.poll_watch(None,0,0,40000,dst)
        dll.poll_watch(None,0,1,42000,dst)
        class Datagram:
            targets=[]
            def __enter__(self):return self
            def __exit__(self,*args):pass
            def setsockopt(self,*args):pass
            def settimeout(self,*args):pass
            def bind(self,*args):pass
            def sendto(self,data,target):
                self.targets.append(target)
                if target[0]!='255.255.255.255':return
                n=dll.poll_watch(data,0,1,44000,dst)
                self.response=dst.raw[:n]
            def recvfrom(self,n):
                if not hasattr(self,'response'):
                    if len(self.targets)==1:raise ConnectionResetError
                    raise quick.socket.timeout
                return self.response,('192.168.1.5',20616)
        dev=Datagram()
        def notify(tag,code):
            if tag=='route':return
            self.assertEqual(tag,'confirm')
            n=dll.poll_watch(None,int(code),1,44100,dst)
            self.assertEqual(n,16)
            dev.response=dst.raw[:n]
        with patch('socket.socket',return_value=dev), patch('quick.last_watch',return_value='192.168.1.4'), patch('quick.time.monotonic',side_effect=range(100)):
            host,key=quick.discover(threading.Event(),notify)
            self.assertEqual(dev.targets,[('192.168.1.4',20616)]*2+[('255.255.255.255',20616)])
            self.assertEqual(host,'192.168.1.5')
            self.assertEqual(len(key),16)
    def test_protocol(self):
        for i in range(2):
            with patch('socket.create_connection',return_value=Fixture()):
                link=Link(LAN,('192.168.1.5',bytes([2])*16))
                for _ in range(100):self.assertEqual(link.ask('STOP'),([],[]))
                link.close()
    def test_bad_key(self):
        with patch('socket.create_connection',return_value=Fixture()):
            with self.assertRaises(ConnectionError):Link(LAN,('10.0.0.9',bytes(16)))
    def test_inputs(self):
        for ip in ['1.1.1.1','127.0.0.1','::1','172.32.0.1','localhost']:
            with self.assertRaises(ValueError):address(ip)
        self.assertEqual(pairing('02 02 '*8),bytes([2])*16)
        with self.assertRaises(ValueError):pairing('123')
        for x,ok in [(0x0a000001,1),(0xc0a80103,1),(0xac100001,1),(0x08080808,0)]:
            self.assertEqual(dll.allowed(c.c_uint32(x)),ok)
if __name__=='__main__':unittest.main(verbosity=2)
