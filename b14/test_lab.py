"""Host fixtures for lab.inc. Only ESP peripherals and transport are substituted."""
from core import *
import json, subprocess, tempfile, unittest, io
from unittest.mock import patch


ROOT=HERE.parent
import os
DEPS = Path(os.getenv("WATCH206_DEPS", ROOT/"local")).resolve()
STUB=r"""
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "steps.h"
#include <stdatomic.h>
static atomic_bool wrist_active;
#define WATCH206_FRAME_TEST 1
#define frame_test(id) ((void)0)
#define xSemaphoreTake(a,b)
#define xSemaphoreGive(a)
#define xTaskNotifyGive(a)
#define lvgl_port_lock(x) 1
#define lvgl_port_unlock()
#define heap_caps_calloc(a,b,c) calloc(a,b)
#define esp_random() 12
#define mono_ms() 0
#define start_imu() true
#define restore_imu() true
static int peer=1,listener=-1,watch_transition_ms;
static bool authenticated;
#define wifi_init (listener>=0)
static char secret[33],out[16384];
static int peer_until;
static struct {char *version;} app={"9.2.2-B14"};
#define esp_app_get_description() (&app)
static void disconnect_peer(void){peer=-1;authenticated=false;}
static void radio_off(void){listener=-1;}
static bool radio_on(char *p,char *t){listener=1;strcpy(secret,t);return true;}
static int capture(char *buf,int n){strncat(out,buf,n);return n;}
#define send(fd,b,n,flags) capture(b,n)
#define usb_serial_jtag_write_bytes(b,n,t) capture(b,n)
"""
TAIL=r"""
__declspec(dllexport) char *testfeed(int w,char *s){
    out[0]=0;
    if(peer<0)peer=1;
    feed(w?&remote_line:&serial_line,w,s,strlen(s));
    return out;
}
__declspec(dllexport) void generate(int n){
    while(n--){
        record_t r={.ms=head*40,.p=cfg,.rev=rev,.battery=90};
        r.raw[2]=8192;
        ring[head++%CAP]=r;
    }
}
__declspec(dllexport) int motion(void){return watch_transition_ms;}
"""
def compile_test(folder):
    s=(ROOT/'idf/main/lab.inc').read_text()
    s=s[:s.index('#ifdef WATCH206_MCP')]+s[s.index('#ifdef WATCH206_IOS\nstatic bool debug_close'):]
    src=STUB+s[s.index('#define CAP'):s.index('static Semaphore')]+s[s.index('static bool running'):s.index('static bool write_reg')]+s[s.index('typedef struct {char buf'):s.index('static void lab_loop')]+TAIL
    path=folder/'stub.c'
    path.write_text(src)
    subprocess.run([DEPS/'llvm-mingw-20250613-ucrt-x86_64/bin/clang.exe','-shared','-I',ROOT/'idf/main',path,'-o',folder/'stub.dll'],check=True)
    dll=c.CDLL(str(folder/'stub.dll'))
    dll.testfeed.restype=c.c_char_p
    return dll

class MockUSB:
    dtr=rts=True
    def open(self):assert not self.dtr and not self.rts
    def write(self,msg):
        self.buf=io.BytesIO(b'boot log\n!0 OK stale\n'+dll.testfeed(0,msg))
    def readline(self,n):return self.buf.readline(n)
    def close(self):pass

class Tests(unittest.TestCase):
    def test_protocol(self):
        def send(msg,w=0):return dll.testfeed(w,msg.encode())
        self.assertEqual(send('@1 HEL'),b'')
        self.assertIn(b'W206/1',send('LO\n'))
        self.assertEqual(send('@1 '+'x'*600+'\n'),b'')
        self.assertIn(b'ERR COMMAND',send('@1 reboot\n'))
        self.assertIn(b'ERR RANGE',send('@1 SET 50 801 40 300 200\n'))
        self.assertIn(b'ERR RANGE',send('@1 SET 50 -4 40 300 200\n'))
        self.assertIn(b'OK',send('@1 PAIR '+'a'*24+' '+'b'*32+'\n'))
        self.assertFalse(send('@1 GET 0 0\n',1))
        self.assertFalse(send('@1 AUTH '+'c'*32+'\n',1))
        class MockTCP:
            def makefile(self,_):return self
            def sendall(self,msg):self.buf=io.BytesIO(send(msg.decode(),1))
            def readline(self,n):return self.buf.readline(n)
            def close(self):pass
        with patch.object(socket,'create_connection',return_value=MockTCP()):
            radio=Link('Wi-Fi','b'*32)
            self.assertEqual(radio.version,'9.2.2-B14')
            radio.close()
        self.assertIn(b'ERR COMMAND',send('@1 PAIR a b\n',1))
        self.assertIn(b'OK',send('@1 SET 25 140 45 320 410\n',1))
        self.assertEqual(dll.motion(),410)
        with patch.object(serial,'Serial',return_value=MockUSB()):
            link=Link('COM-test','')
            link.ask('RUN')
            with self.assertRaises(Rejected):link.ask('RUN')
            dll.generate(8200)
            with tempfile.TemporaryDirectory() as tmp:
                q=queue.Queue()
                worker=Worker('COM-test',q,directory=Path(tmp))
                self.assertTrue(worker.pull(link))
                self.assertEqual(worker.cursor,32)
                link.close()
                link=Link('COM-test','')
                while worker.pull(link):pass
                worker.file.close()
                rows=read_csv(next(Path(tmp).glob('*.csv')))
                self.assertEqual((len(rows),rows[0][0],rows[-1][0]),(8192,8,8199))
                self.assertEqual(rows[-1][-1],410)
                self.assertEqual(compare(rows,DEFAULT),0)
            link.ask('STOP')
            link.ask('OFF')
            link.close()
    def test_walk(self):
        d=Counter()
        rows=[demo(i,i*40,DEFAULT,d,0) for i in range(500)]
        self.assertEqual(rows[-1][8],40)
        self.assertEqual(compare(rows,DEFAULT),40)
        self.assertEqual(compare(rows,(25,500,45,320,300)),0)
        with self.assertRaises(ValueError):compare(rows,(50,140,45,320,300))
        with self.assertRaises(ValueError):validate([25,0,45,320,300])
        self.assertEqual(compare(rows,(10,140,45,320,300)),20)
        self.assertEqual(reference(rows),40)
        self.assertEqual(reference(rows),40)
        self.assertEqual(reference(rows[:40]),0)
        self.assertEqual(compare(rows[:40],DEFAULT),3)
    def test_quick_start(self):
        commands=[]
        u=Worker(LAN,queue.Queue(),None)
        class Device:
            version='9.2.2-B16-MCP2'
            def __init__(self,*_):pass
            def ask(self,cmd):
                commands.append(cmd)
                if cmd=='RUN':raise TimeoutError('lost ACK')
                u.quit.set()
                return [17,0,0,1,0,0,0,*DEFAULT],[]
            def close(self):pass
        with patch('core.remember_watch'),patch('core.discover',return_value=('192.168.1.5',bytes(16))),patch('core.Link',Device):
            u.start()
            u.join(6)
        self.assertEqual(commands,['RUN','GET 0 0'])
        self.assertFalse(u.is_alive())
    def test_reconnect(self):
        attempts=[]
        with tempfile.TemporaryDirectory() as tmp:
            q=queue.Queue()
            u=Worker('COM-test',q,directory=Path(tmp))
            class Flaky:
                version="9.2.2-B14"
                def __init__(self,*_):attempts.append(1)
                def close(self):pass
                def ask(self,cmd):
                    if len(attempts)==1 and u.cursor:raise TimeoutError('offline')
                    if len(attempts)==2:u.quit.set()
                    i=u.cursor
                    return [17,i+1,i+1,1,0,0,0,*DEFAULT],[demo(i,i*40,DEFAULT,Counter(),0)]
            with patch('core.Link',Flaky):
                u.start()
                u.join(5)
            self.assertFalse(u.is_alive())
            self.assertEqual(len(attempts),2)
            paths=list(Path(tmp).glob('*.csv'))
            self.assertEqual(len(paths),1)
            self.assertEqual([r[0] for r in read_csv(paths[0])],[0,1])
    def test_session(self):
        from session import Session, current, request
        from unittest.mock import Mock
        with tempfile.TemporaryDirectory() as d:
            folder=Path(d)
            panel=Mock(rows=[],p=DEFAULT,rev=1)
            panel.status.cget.return_value='USB'
            def applied():panel.rev+=1
            panel.apply.side_effect=applied
            session=Session(folder)
            session.update(panel)
            timer=threading.Timer(.5,session.update,args=(panel,))
            timer.start()
            timer.join()
            def pump():
                for _ in range(3):
                    time.sleep(.48)
                    session.update(panel)
            runner=threading.Thread(target=pump)
            runner.start()
            self.assertEqual(request(DEFAULT,folder)['rev'],2)
            runner.join()
            panel.fill.assert_called_once_with(DEFAULT)
            with self.assertRaises(ValueError):request([50,999,45,320,300],folder)

    def test_panel(self):
        import panel
        w=panel.tk.Tk()
        w.withdraw()
        errors=[]
        w.report_callback_exception=lambda *ex:errors.append(ex)
        a=panel.Panel(w)
        a.graph.winfo_width=lambda:760
        a.graph.winfo_height=lambda:535
        a.marktime-=8
        w.after(450,w.quit)
        w.mainloop()
        self.assertFalse(errors,errors)
        self.assertGreater(len(a.graph.find_all()),40)
        self.assertGreater(len(a.rows),200)
        a.stop()
        a.fill((25,500,45,320,410))
        a.apply()
        a.undo()
        self.assertEqual(a.p,DEFAULT)
        a.compare_now()
        self.assertIn('Bangle.js',a.result.cget('text'))
        with tempfile.TemporaryDirectory() as tmp, patch.object(panel,'LOGS',Path(tmp)):
            a.save()
            self.assertEqual(json.loads((Path(tmp)/'presets.json').read_text()),[list(DEFAULT)])
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/'test.csv'
            with patch.object(panel.filedialog,'asksaveasfilename',return_value=path):a.export()
            data=a.rows
            with patch.object(panel.filedialog,'askopenfilename',return_value=path):a.replay()
            a.marktime-=20
            w.after(250,w.quit)
            w.mainloop()
            self.assertEqual(a.rows,data)
            path.write_text('invalid')
            with self.assertRaises(ValueError):read_csv(path)
        self.assertFalse(errors,errors)
        a.close()
if __name__=='__main__':
    folder=ROOT/'local/B14-tests'
    folder.mkdir(exist_ok=True)
    dll=compile_test(folder)
    unittest.main(verbosity=2)
