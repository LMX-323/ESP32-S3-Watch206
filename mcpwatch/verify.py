"""Offline ESP-IDF request + LVGL tests. No network, real accounts or serial ports."""
import ctypes as c
import base64
import os
import json
from pathlib import Path
import sys
import subprocess
import tempfile
import time
import unittest
from unittest.mock import patch
HERE = Path(__file__).resolve().parent
sys.path.insert(0,str(HERE))
import bridge as b
import pair

ROOT = HERE.parent
LOCAL = ROOT/"local"
import os
DEPS = Path(os.getenv("WATCH206_DEPS", ROOT/"local")).resolve()
EVENT = {"hook_event_name":"PermissionRequest", "cwd":"demo", "tool_name":"Bash",
         "tool_input":{"command":"echo demo"}}


def compile_host():
    dst = LOCAL/"mcp-verify"
    dst.mkdir(exist_ok=True)
    ui = (HERE/"card.inc").read_text(encoding="utf8")
    req = (HERE/"wrist.inc").read_text(encoding="utf8")
    voice = (HERE/"voice.inc").read_text(encoding="utf8")
    (dst/"touch_test.inc").write_text(voice[voice.index("static int voice_state"):voice.index("static size_t voice_capture")],encoding="utf8")
    (dst/"card_test.inc").write_text(ui[ui.index("LV_FONT_DECLARE"):ui.index("static esp_timer_handle_t")]
                                     +ui[ui.index("static void card_close"):], encoding="utf8")
    (dst/"request_test.inc").write_text(req[req.index("static atomic_bool"):req.index("static void wrist_stop")],
                                        encoding="utf8")
    cj = DEPS/"esp-idf-v5.5.5/components/json/cJSON"
    lib = DEPS/"runs/B14-ui/desktop/lvgl/lib/liblvgl.a"
    subprocess.run([DEPS/"llvm-mingw-20250613-ucrt-x86_64/bin/clang.exe","-shared","-DMCPW_HOST_TEST",
                    "-DLV_CONF_INCLUDE_SIMPLE","-I",ROOT/"sim","-I",DEPS/"lvgl-9.5.0","-I",HERE/"upstream",
                    "-I",dst,"-I",cj,HERE/"fixture.c",HERE/"upstream/mcpw_sign.c",cj/"cJSON.c",HERE/"wrist_21.c",
                    lib,"-o",dst/"fixture.dll"],check=True)
    dll=c.CDLL(str(dst/"fixture.dll"))
    dll.serve.restype=dll.sign_value.restype=c.c_char_p
    dll.start()
    return dll


class Transport:
    choice=0
    tamper=False
    def __init__(self,*a,**kw):
        self.sock=self
    def close(self): pass
    def connect(self): pass
    def settimeout(self,t): pass
    def request(self,method,path,body,headers):
        self.result=dll.serve(path.encode(),headers["Authorization"].encode(),body,self.choice)
        self.status=200 if self.result else 403
    def getresponse(self): return self
    def read(self,n): return self.result or b""
    def getheader(self,*a):
        return "bad" if self.tamper else dll.sign_value().decode()


class Tests(unittest.TestCase):
    def setUp(self):
        Transport.tamper=False
        Transport.choice=0
        b.SESSION.write_text(json.dumps({"ip":"192.168.1.10","key":"a"*64,"expires":time.time()+3600}))

    def test_options(self):
        for choice,want in [(0,"allow"),(1,"deny"),(2,None),(-1,None),(-2,None)]:
            Transport.choice=choice
            out=b.permission(EVENT)
            if want:
                self.assertEqual(out["hookSpecificOutput"]["decision"],{"behavior":want})
            else: self.assertEqual(out,{})

    def test_hold_events(self):
        self.assertEqual(dll.hold_events(),1)

    def test_voice_packet(self):
        key="a"*64
        auth="fixture"
        raw=bytes(16000)
        nonce=os.urandom(12)
        packet=nonce+b.voice_cipher(key).encrypt(nonce,raw,auth.encode())
        self.assertEqual(b.decode_voice(key,auth,packet),raw)
        from cryptography.exceptions import InvalidTag
        with self.assertRaises(InvalidTag): b.decode_voice(key,"other",packet)
        with self.assertRaises(InvalidTag): b.decode_voice(key,auth,packet[:-1]+bytes([packet[-1]^1]))
        with self.assertRaises(ValueError): b.decode_voice(key,auth,packet[:120])

    def test_review(self):
        args={"message":"选择时间","timeout_seconds":45}
        session={"key":"a"*64}
        for status in ("confirmed","retry","cancelled","unavailable"):
            responses=[bytes(16000),{"status":status}, {"status":"cancelled"}]
            with patch.object(b,"exchange",side_effect=responses) as send,patch.object(b,"dictate",return_value="明天"):
                result=b.ask_voice(session,args)
                sealed=base64.b64decode(send.call_args_list[1].args[2]["review"])
                self.assertEqual(b.voice_cipher(session["key"]).decrypt(sealed[:12],sealed[12:],b"review").decode(),"明天")
                self.assertEqual(result.get("text"),"明天" if status=="confirmed" else None)
        with patch.object(b,"exchange",return_value={"status":"confirmed"}):
            self.assertNotIn("text",b.ask_voice(session,args))

    def test_recognition_failure(self):
        with patch.object(b,"exchange",side_effect=[bytes(16000),{"status":"keyboard"},{"status":"answered","text":"typed"}]) as send,patch.object(b,"dictate",side_effect=OSError()):
            out=b.ask_voice({"key":"a"*64},{"message":"test","timeout_seconds":45})
            self.assertEqual(out["text"],"typed")
            self.assertEqual(send.call_args.args[1],"tools/call")

    def test_voice_cannot_approve(self):
        with patch.object(b,"exchange",side_effect=[{"status":"online","voice":True},{"status":"confirmed"}]) as send:
            self.assertEqual(b.permission(EVENT),{})
            self.assertEqual(send.call_args.args[1],"watch206/permission")

    def test_scroll(self):
        event=dict(EVENT,tool_input={"command":"echo demo "*155})
        self.assertEqual(b.permission(event)["hookSpecificOutput"]["decision"],{"behavior":"allow"})
        self.assertEqual(b.permission(dict(EVENT,tool_input={"command":"A"*3000})),{})

    def test_ordinary_tools(self):
        for tool,args,want in [("notify",{"message":"你好"},"shown"),
                              ("ask_text",{"message":"Reply"},"answered"),
                              ("ask_choice",{"message":"请选择","buttons":["确定","返回"]},"answered")]:
            out=b.handle({"id":3,"method":"tools/call","params":{"name":tool,"arguments":args}})
            data=out["result"]["structuredContent"]
            self.assertEqual(data["status"],want)
            if tool=="ask_text":self.assertEqual(data["text"],"ready")
            if tool=="ask_choice":self.assertEqual(data["button"],"确定")

    def test_invalid(self):
        for name,args in [("watch206/permission",{}),("notify",{"message":"x","approval":True}),
                          ("ask_choice",{"message":"x","buttons":[]}),("ask_text",{"message":"\0"})]:
            self.assertIn("error",b.handle({"id":2,"method":"tools/call","params":{"name":name,"arguments":args}}))
        with patch.object(b,"call",return_value={"status":"answered","button":"Allow","index":1}):
            self.assertEqual(b.permission(EVENT),{})
        self.assertEqual(b.permission(dict(EVENT,hook_event_name="Other")),{})

    def test_corrupt_reply(self):
        Transport.tamper=True
        self.assertEqual(b.permission(EVENT),{})

    def test_request_binding(self):
        body=b'{"id":1,"method":"ping"}'
        path,auth=b.wq.watch_auth("a"*64,"/mcp",body)
        send=lambda data:dll.serve(path.encode(),auth.encode(),data,0)
        self.assertIsNone(send(body+b" "))
        self.assertIsNotNone(send(body))
        self.assertIsNone(send(body))
        with patch.object(b.wq,"clock_offset",-120):
            path,auth=b.wq.watch_auth("a"*64,"/mcp",body)
            self.assertIsNone(send(body))

    def test_offline(self):
        with patch.object(b,"exchange",side_effect=TimeoutError()):
            self.assertEqual(b.permission(EVENT),{})
        b.SESSION.write_text('{"expires":0}')
        self.assertEqual(b.permission(EVENT),{})
        b.SESSION.unlink()
        self.assertEqual(b.call("status",{}),{"status":"unpaired"})
        self.assertEqual(b.permission(EVENT),{})

    def test_usb(self):
        with patch.object(pair,"request",return_value="OK W206/1 9.2.2-B14 IMU") as cmd:
            with self.assertRaises(ValueError):pair.provision(None,False)
            cmd.assert_called_once_with(None,"HELLO")
        with patch.object(pair,"request",side_effect=["OK W206/1 9.2.2-B14-MCP1 IMU","OK","OK 192.168.1.10"]), \
             patch.object(pair.secrets,"token_hex",return_value="a"*64),patch("builtins.input",return_value="Lab"), \
             patch.object(pair,"getpass",return_value="fixture1"),patch.object(pair.time,"sleep"):
            pair.provision(None,False)
            self.assertEqual(b.call("status",{}),{"status":"online"})


if __name__=="__main__":
    dll=compile_host()
    with tempfile.TemporaryDirectory() as d,patch.object(b,"SESSION",Path(d)/"session.json"), \
         patch.object(b.http.client,"HTTPConnection",Transport):
        unittest.main(verbosity=2)
