import json
import os
from pathlib import Path
from queue import Queue
import subprocess
import sys
import tempfile
from threading import Event, Thread
import time
import unittest
from unittest.mock import Mock, patch

HERE = Path(__file__).resolve().parent
sys.path.insert(0,str(HERE))
import relay as r
import verify as fw
import app

MSG = dict(title="小林", window="1", item="5", body="下午三点见")
DST = HERE.parent/"local/wechat-tests"


def choices(*answers):
    it = iter(answers)
    def respond(name, args):
        a = next(it)
        if isinstance(a,dict):
            return a
        if name=="ask_text":
            return dict(status="answered",text=a)
        return dict(status="answered",index=a,button=args["buttons"][a])
    return respond


class Relay(unittest.TestCase):
    def trial(self,*answers,**kwargs):
        pc = kwargs.pop("pc", Mock(return_value=MSG))
        return r.run("小林", Event(), lambda x:None, pc=pc, ask=choices(*answers), **kwargs)

    def test_send_once(self):
        pc = Mock(side_effect=[MSG, MSG, {"status":"invoked"}])
        self.assertIn("已调用",self.trial(2,"稍等",1,live=True,pc=pc))
        self.assertEqual(pc.call_count,3)
        self.assertEqual(pc.call_args.args[0],dict(MSG,reply="稍等"))

    def test_no_retry(self):
        pc = Mock(side_effect=[MSG,MSG,r.Blocked("uia")])
        self.assertIn("不会重试",self.trial(0,1,live=True,pc=pc))
        self.assertEqual(pc.call_count,3)

    def test_dry_ignore_cancel(self):
        for args,live in [((0,1),False),((1,0),True),((3,),True)]:
            pc = Mock(return_value=MSG)
            self.trial(*args,pc=pc,live=live)
            pc.assert_called_once_with({"title":"小林"})
        pc = Mock()
        self.trial(0,1,demo=True,pc=pc)
        pc.assert_not_called()

    def test_block(self):
        for args in [({"status":"timeout"},), (0,dict(status="answered",index=1,button="取消")),
                     (2,"😁"),(2,"x"*65),(2,"\n"),(2,""),(1,dict(status="busy"))]:
            pc=Mock(return_value=MSG)
            with self.assertRaises(r.Blocked):
                self.trial(*args,pc=pc,live=True)
            self.assertEqual(pc.call_count,1)

    def test_stale(self):
        for key in MSG:
            pc=Mock(side_effect=[MSG,dict(MSG,**{key:"其他"})])
            with self.assertRaises(r.Blocked):
                self.trial(0,1,pc=pc,live=True)
            self.assertEqual(pc.call_count,2)

    def test_next(self):
        pc=Mock(side_effect=[MSG,MSG,dict(MSG,item="6")])
        with patch.object(Event,"wait",return_value=False):
            self.assertIn("稍等一下",self.trial(1,1,pc=pc,wait=True))

    def test_stop(self):
        ev=Event()
        def cancel(name,args):
            ev.set()
            return choices(0)(name,args)
        pc=Mock(return_value=MSG)
        with self.assertRaises(r.Blocked):
            r.run("小林",ev,lambda m:None,live=True,pc=pc,ask=cancel)
        self.assertEqual(pc.call_count,1)

    def test_font(self):
        self.assertEqual(len(r.glyphs()),3875)
        self.assertTrue(r.readable("收到了，稍等。",64))
        self.assertFalse(r.readable("小林😀",32))
        self.assertEqual(r.preview("一\r\n二😀"),"一 二?")

    def test_panel(self):
        root=app.tk.Tk()
        root.withdraw()
        panel=app.Panel(root)
        def advance(until):
            end=time.monotonic()+3
            while not until():
                root.update()
                time.sleep(.01)
                self.assertLess(time.monotonic(),end)
        def buttons():
            return {b["text"]:b for w in panel.card.winfo_children()
                    for b in w.winfo_children() if isinstance(b,app.tk.Button)}
        try:
            with patch.object(r,"desktop",side_effect=AssertionError()),patch.object(r.bridge,"call",side_effect=AssertionError()):
                panel.launch()
                for label in ("收到","确认预览"):
                    advance(lambda:label in buttons())
                    buttons()[label].invoke()
                advance(lambda:not panel.running)
                self.assertIn("「收到」",panel.state.get())
                panel.radios[2].invoke()
                panel.title.set("测试")
                with patch.object(r,"desktop",return_value={"text":True,"issue":""}) as probe:
                    panel.probe.invoke()
                    advance(lambda:not panel.running)
                    probe.assert_called_once_with({"title":"测试","probe":True})
                    self.assertIn("可读取",panel.state.get())
        finally:
            root.destroy()


class Firmware(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        fw.dll=fw.compile_host()

    def test_signed_cards(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(r.bridge,"SESSION",Path(tmp)/"session.json"):
            r.bridge.SESSION.write_text(json.dumps(dict(ip="192.168.1.8",key="a"*64,expires=time.time()+300)))
            for sequence,want in [([0,1],"收到"),([2,0,1],"ready"),([3],"忽略"),([1,0],"取消"),([-1],None)]:
                it=iter(sequence)
                class Transport(fw.Transport):
                    def request(self,method,path,body,headers):
                        if json.loads(body)["method"]=="tools/call":
                            self.choice=next(it)
                        super().request(method,path,body,headers)
                with patch.object(r.bridge.http.client,"HTTPConnection",Transport):
                    if want:
                        self.assertIn(want,r.run("小林",Event(),lambda m:None,demo=True))
                    else:
                        with self.assertRaisesRegex(r.Blocked,"超时"):
                            r.run("小林",Event(),lambda m:None,demo=True)


class Windows(unittest.TestCase):
    def test_uia_fixture(self):
        process = subprocess.Popen([str(DST/"MockChat.exe")],stdin=subprocess.PIPE,stdout=subprocess.PIPE,
            creationflags=subprocess.CREATE_NO_WINDOW)
        events = Queue()
        def listen():
            for line in process.stdout:
                events.put(line.decode("utf8").strip())
        Thread(target=listen,daemon=True).start()
        def pc(req):
            p=subprocess.run([str(DST/"TestUI.exe")],input=(json.dumps(req)+"\n").encode(),
                capture_output=True,timeout=8,check=True,creationflags=subprocess.CREATE_NO_WINDOW,
                env=dict(os.environ,TEST_WINDOW_PID=str(process.pid)))
            return json.loads(p.stdout)
        try:
            self.assertEqual(events.get(timeout=8),"ready")
            name = "Watch206Test"
            self.assertEqual(pc(dict(title=name,probe=True)),dict(text=True,issue=""))
            snap=pc(dict(title=name))
            self.assertEqual(snap.get("body"),"明天见",snap)
            self.assertEqual(pc(dict(title="wrong")),dict(error="window"))
            self.assertEqual(pc(dict(snap,item="other",reply="test")),dict(error="changed"))
            for line in (b"draft\n", b"\n"):
                process.stdin.write(line)
                process.stdin.flush()
                self.assertEqual(events.get(timeout=4),"draft")
                if line.strip():
                    self.assertEqual(pc(dict(snap,reply="test")),dict(error="draft"))
            result=r.run(name,Event(),lambda m:None,live=True,ask=choices(0,1),pc=pc)
            self.assertIn("已调用",result)
            self.assertEqual(events.get(timeout=4),"click:收到")
        finally:
            process.stdin.close()
            try:
                process.wait(timeout=3)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
            process.stdout.close()


if __name__=="__main__":
    unittest.main(verbosity=2)
