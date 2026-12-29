"""Exercise user launchers in a fresh staging copy, with real TLS and watch C code."""
import datetime as dt
import json
import os
from pathlib import Path
from queue import Queue
import shutil
import socket
import ssl
import subprocess as sp
import sys
import tempfile
import threading
import time
import uuid

ROOT = Path(__file__).resolve().parent
sys.path.insert(0,str(ROOT))
import app
import host
import adapter as a
import paho.mqtt.client as mqtt


def require(ok,label):
    if not ok:
        raise AssertionError(label)
    print("PASS",label,flush=True)


def compile_c(tmp):
    peer = ROOT.parent
    deps = Path(os.getenv("WATCH206_DEPS", ROOT.parent/"local"))
    cj = deps/"esp-idf-v5.5.5/components/json/cJSON"
    source = (peer/"tools/test_mq.c").read_text(encoding="utf8")
    # Keep the real parser, 17-byte fragments, session and response serialization.
    # Adapt only the test clock, single-button choice, and stdio buffering.
    source = '#include <time.h>\n'+source.replace('int ble=!strcmp','utc=time(NULL);int ble=!strcmp')
    source = source.replace('char *body=strchr','utc=time(NULL);char *body=strchr')
    source = source.replace('r.mq.index=1;', 'r.mq.index=s.mq.prompt.count>1?1:0;')
    source = source.replace('puts("snapshot");}', 'puts("snapshot");} fflush(stdout);')
    (tmp/"mock.c").write_text(source,encoding="utf8")
    env = dict(os.environ,TMP=str(tmp),TEMP=str(tmp),TMPDIR=str(tmp))
    sp.run([deps/"llvm-mingw-20250613-ucrt-x86_64/bin/clang.exe","-std=c11","-DMQ_ALLOW_SLEEP=0",
            "-I",peer/"ui","-I",peer/"idf/main","-I",cj,tmp/"mock.c",cj/"cJSON.c",
            "-o",tmp/"mock.exe"],cwd=tmp,env=env,check=True,timeout=40)
    sp.run([tmp/"mock.exe"],check=True,timeout=10)


def test(tmp):
    compile_c(tmp)
    home = tmp/"fixture"
    logs = home/"sessions/2026/01/01"
    logs.mkdir(parents=True)
    ident = str(uuid.uuid4())
    selected = logs/f"rollout-local-{ident}.jsonl"
    other = logs/f"rollout-local-{uuid.uuid4()}.jsonl"
    def emit(file,kind):
        d = dict(timestamp=dt.datetime.now(dt.timezone.utc).isoformat(),type="event_msg",
                 payload=dict(type=kind,text="NEVER_FORWARD"))
        with file.open("a",encoding="utf8") as log:
            log.write(json.dumps(d,separators=(",",":"))+"\n")
    emit(selected,"task_started")
    emit(other,"turn_aborted")
    preview = app.sources.Rollout(selected)
    require(preview.read()=="running" and preview.read(time.time()+121)=="unknown",
            "stale active event expires")
    with selected.open("a",encoding="utf8") as f:
        f.write('{"type":"response_item","payload":{"type":"task_complete"}}\n')
    require(preview.read()=="running","ignore non-event content")
    for f in ROOT.iterdir():
        if f.suffix in (".py",".cmd"):
            shutil.copyfile(f,tmp/f.name)
    if "--live-weather" not in sys.argv:
        # Stub only the disposable test copy. Never query a provider by default.
        with (tmp/"sources.py").open("a",encoding="utf8") as f:
            f.write('\ndef live_weather():\n    return adapter.weather({"current_condition":[{"temp_C":"12","weatherCode":"113"}]})\n')
    env = dict(os.environ,WATCH206_BATCH="1",CODEX_HOME=str(home))
    def run(name,body="",args="",wait=True):
        command = [os.environ["COMSPEC"],"/d","/c",name+".cmd",*args.split()]
        p = sp.Popen(command,cwd=tmp,env=env,stdin=sp.PIPE,stdout=sp.PIPE,stderr=sp.PIPE)
        if not wait:
            p.stdin.write(body.encode())
            p.stdin.close()
            p.stdin=None
            return p
        output,err = p.communicate(body.encode(),timeout=75)
        if p.returncode:
            raise RuntimeError((name,p.returncode,output[-170:],err[-150:]))
        return output.decode("utf8").strip()
    def summary():
        return json.loads(run("03-状态"))
    require("bound" in run("04-绑定会话",f"codex://threads/{ident}\n"),"bind exact local session via launcher (synthetic)")
    require(ident.encode() not in (tmp/"private/thread.bin").read_bytes(),"selection stored via DPAPI")
    proc = peer = None
    try:
        first = json.loads(run("01-启动"))
        again = json.loads(run("01-启动"))
        require(first["status"]=="ready" and again["port"]==first["port"] and first["mode"]=="local",
                "start and repeated start use one loopback broker")
        access = host.load(tmp/"private/control.bin")
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        ctx.load_verify_locations(cadata=access["cert"])
        with socket.create_connection((host.LOOP,access["ipc"]),timeout=3) as s,ctx.wrap_socket(s,server_hostname=host.LOOP) as ctrl:
            ctrl.sendall(b'{"op":"stop","auth":"wrong"}\n')
            require(not ctrl.recv(100) and summary()["status"]=="ready","reject unauthorized local stop")
        proc = sp.Popen([tmp/"mock.exe","wifi"],stdin=sp.PIPE,stdout=sp.PIPE,cwd=tmp)
        inbox = Queue()
        peer = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2,client_id="watch206-demo01",protocol=mqtt.MQTTv311)
        peer.username_pw_set("watch",access["password"])
        peer.tls_set_context(ctx)
        peer.on_connect = lambda c,u,f,r,p:c.subscribe([(a.topic(host.DEVICE,k),1) for k in (a.WEATHER,a.CODEX,a.MESSAGE)])
        peer.on_message = lambda c,u,msg:inbox.put(msg)
        peer.connect(host.LOOP,first["port"])
        peer.loop_start()
        def next_packet(expected,seconds=22):
            end = time.monotonic()+seconds
            while True:
                msg = inbox.get(timeout=max(.1,end-time.monotonic()))
                assert msg.qos==1 and b"NEVER_FORWARD" not in msg.payload and ident.encode() not in msg.payload
                if not msg.payload:
                    continue
                packet = json.loads(msg.payload)
                if msg.topic.endswith(a.MESSAGE):
                    assert not msg.retain
                proc.stdin.write(msg.topic.encode()+b" "+msg.payload+b"\n")
                proc.stdin.flush()
                line = proc.stdout.readline().strip()
                suffix,reply = line.split(b" ",1)
                assert json.loads(reply)["id"]==packet["id"]
                for _ in range(2):
                    peer.publish(a.topic(host.DEVICE,"up/"+suffix.decode()),reply,qos=1).wait_for_publish(3)
                if msg.topic==a.topic(host.DEVICE,expected):
                    return packet
                if msg.topic.endswith(a.WEATHER):
                    weather.append(packet)
        weather = []
        snap = next_packet(a.CODEX)
        require(snap["state"]=="running" and set(snap)==a.COMMON|{"state","remainingPct"},"only chosen session running, no content or id")
        emit(other,"task_complete")
        time.sleep(.85)
        require(summary()["state"]=="running","another thread cannot change selected state")
        emit(selected,"task_complete")
        require(next_packet(a.CODEX)["state"]=="done","session update to done via C receiver")
        if not weather:
            weather.append(next_packet(a.WEATHER))
        info = summary()
        require(info["weatherFetch"]=="ok" and info["weather"]=={k:weather[0][k] for k in ("celsius","sky")}
                and info["watchAckAge"] is not None,"weather -> TLS -> C weather snapshot and ack")
        print("weather",info["weather"],flush=True)
        for choice,body,expected in (("1","演示\n","shown"),("2","颜色\n蓝|绿\n","绿"),("3","回复\n","收到 OK")):
            sender = run("05-发消息",choice+"\n"+body,wait=False)
            next_packet(a.MESSAGE)
            out,err = sender.communicate(timeout=10)
            require(sender.returncode==0 and expected in out.decode("utf8"),"interactive message "+choice+" with duplicate C replies")
        request = dict(jsonrpc="2.0",id=1,method="tools/call",params={"name":"ask_text","arguments":{"message":"MCP"}})
        sender=run("Watch206",json.dumps(request)+"\n","mcp",False)
        next_packet(a.MESSAGE)
        out,err=sender.communicate(timeout=10)
        require(json.loads(out)["result"]["structuredContent"]["text"]=="收到 OK","MCP stdio through active broker")
        require("unbound" in run("04-绑定会话","-\n") and not summary()["selected"],"unbind active session")
        clear = inbox.get(timeout=5)
        assert clear.topic.endswith(a.CODEX) and not clear.payload
        pending = run("05-发消息","3\n测试\n",wait=False)
        assert inbox.get(timeout=8).topic.endswith(a.MESSAGE)
        require("busy" in run("05-发消息","1\n演示\n"),"one active interaction")
        require("stopped" in run("02-停止"),"stop during pending request")
        out,err=pending.communicate(timeout=8)
        require(b"offline" in out,"pending request cancelled on stop")
        require("stopped" in run("02-停止") and not (tmp/"private/control.bin").exists(),
                "idempotent stop, no control key left")
        for port in [first["port"],access["ipc"]]:
            with socket.socket() as probe:
                probe.settimeout(1)
                assert probe.connect_ex((host.LOOP,port))!=0
        require(not list((tmp/"private").glob("run-*")),"both ports closed and temporary files cleaned")
        require("prepared" in run("06-局域网配对准备","192.168.10.20\n"),"create throwaway LAN profile without listening")
        require("exported" in run("Watch206",args="export-profile"),"explicit firmware profile export")
        profile = (tmp/"private/private_profile.h").read_text()
        require("PRIVATE KEY" not in profile and "MQ_CA_PEM" in profile,"watch header excludes broker key")
        (tmp/"profile.c").write_text('#define WATCH206_PRIVATE_MQTT 1\n#include "config.h"\n'
           '_Static_assert(MQ_PORT==8883,"port");\n'
           'int main(void){const char *items[]={MQ_HOST,MQ_USERNAME,MQ_PASSWORD,MQ_CA_PEM};'
           'for(int i=0;i<4;i++)if(!items[i][0])return 1;return 0;}\n')
        deps=Path(os.getenv("WATCH206_DEPS", ROOT.parent/"local"))
        shutil.copyfile(ROOT.parent/"idf/main/mq/config.h",tmp/"config.h")
        sp.run([deps/"llvm-mingw-20250613-ucrt-x86_64/bin/clang.exe","-I",tmp/"private",tmp/"profile.c",
                "-o",tmp/"profile.exe"],cwd=tmp,check=True,env=dict(env,TMP=str(tmp),TEMP=str(tmp)))
        sp.run([tmp/"profile.exe"],check=True)
        print("PASS watch config.h consumes LAN profile (host build only)",flush=True)
    finally:
        if peer:
            peer.disconnect()
            peer.loop_stop()
        if proc and proc.poll() is None:
            proc.terminate()
            proc.wait(timeout=5)
        if (tmp/"private/control.bin").exists():
            run("02-停止")


if __name__=="__main__":
    with tempfile.TemporaryDirectory(dir=ROOT.parent,prefix="check-") as d:
        test(Path(d))
