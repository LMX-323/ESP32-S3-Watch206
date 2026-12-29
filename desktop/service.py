"""One process owns the broker and all pending interactions. No incoming control topics."""
import json
import queue
import secrets
import socket
import ssl
import tempfile
import threading
import time
from pathlib import Path

import adapter as a
import host as h
import sources
import paho.mqtt.client as mqtt
from bridge import validate


def read_line(conn):
    with conn.makefile("rb") as stream:
        line = stream.readline(4097)
    if len(line)>4096 or not line.endswith(b"\n"):
        raise ValueError("invalid frame")
    return json.loads(line)


def local_request(op, **params):
    access = h.load(h.CONTROL)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    ctx.load_verify_locations(cadata=access["cert"])
    with socket.create_connection((h.LOOP,access["ipc"]),timeout=4) as raw, \
         ctx.wrap_socket(raw,server_hostname=h.LOOP) as conn:
        payload = json.dumps(dict(op=op,auth=access["auth"],**params),ensure_ascii=False).encode()
        if len(payload)>=4096:
            raise ValueError("too long")
        conn.settimeout(65 if op=="send" else 4)
        conn.sendall(payload+b"\n")
        return read_line(conn)


class App:
    def __init__(self):
        self.end = threading.Event()
        self.lock = threading.RLock()
        self.ready = threading.Event()
        self.codec = a.Adapter(h.DEVICE,validate)
        self.waiting = {}
        self.last_ack = {}
        self.weather = None
        self.weather_error = False
        self.selected = None
        self.reader = None
        self.state = None
        self.last_state = 0
        self.client = None
        self.republish = False

    def send(self,kind,body,observed=None):
        if not self.ready.is_set() or self.end.is_set():
            raise ConnectionError("offline")
        path,raw,retain = self.codec.prepare(kind,body,observed=observed)
        ident = json.loads(raw)["id"]
        if self.client.publish(path,raw,qos=1,retain=retain).rc != mqtt.MQTT_ERR_SUCCESS:
            self.codec.pending.pop(ident,None)
            raise ConnectionError("publish failed")
        return ident

    def received(self,client,userdata,msg):
        with self.lock:
            if client != self.client or msg.qos!=1:
                return
            result = self.codec.accept(msg.topic,msg.payload,msg.retain)
            if not result:
                return
            ident,body = result
            self.last_ack["watch"] = int(time.time())
            if ident in self.waiting:
                self.waiting[ident].put_nowait(body)

    def cancel(self):
        with self.lock:
            self.ready.clear()
            for pending in self.waiting.values():
                if pending.empty():
                    pending.put_nowait({"status":"offline"})
            self.codec.pending.clear()

    def exchange(self,name,args):
        if name not in ("notify","ask_text","ask_choice"):
            return {"status":"rejected"}
        with self.lock:
            if self.waiting:
                return {"status":"busy"}
            ident = self.send(a.MESSAGE,dict(name=name,arguments=args))
            packet = self.codec.pending[ident][1]
            answer = self.waiting[ident] = queue.Queue(1)
        try:
            return answer.get(timeout=max(0,packet["ts"]+packet["ttl"]-time.time()))
        except queue.Empty:
            return {"status":"timeout"}
        finally:
            with self.lock:
                self.waiting.pop(ident,None)
                self.codec.pending.pop(ident,None)

    def status(self):
        with self.lock:
            now = int(time.time())
            stamp = self.last_ack.get("watch")
            fresh = self.weather and now < self.weather[0]+3600
            return dict(status="ready" if self.ready.is_set() else "offline",
                        mode=self.mode,port=self.port,weather=self.weather[1] if fresh else None,
                        weatherFetch="retry" if self.weather_error else "ok" if fresh else "pending",
                        selected=bool(self.selected),state=self.state or "unknown",
                        watchAckAge=now-stamp if stamp else None,busy=bool(self.waiting))

    def bind(self,value):
        ident = sources.select(value) if value else None
        reader = sources.Rollout(sources.locate(ident)) if ident else None
        with self.lock:
            if ident:
                h.save(h.BIND,ident)
            else:
                h.BIND.unlink(missing_ok=True)
            self.reader,self.selected = reader,ident
            self.state = None
            self.last_state = 0
            if self.ready.is_set():
                self.client.publish(a.topic(h.DEVICE,a.CODEX),b"",qos=1,retain=True)
        return {"status":"bound" if ident else "unbound"}

    def respond(self,conn):
        with conn:
            try:
                req = read_line(conn)
                if not secrets.compare_digest(req.pop("auth",""),self.auth):
                    return
                op = req["op"]
                if op=="stop":
                    result = {"status":"stopping"}
                elif op=="status":
                    result = self.status()
                elif op=="send":
                    result = self.exchange(req["name"],req["arguments"])
                elif op=="bind":
                    result = self.bind(req["value"])
                else:
                    result = {"status":"rejected"}
            except (BrokenPipeError, EOFError):
                return
            except ConnectionError:
                result = {"status":"offline"}
            except Exception:
                result = {"status":"rejected"}
            try:
                conn.sendall(json.dumps(result,ensure_ascii=False).encode()+b"\n")
            except OSError:
                pass
            if result["status"]=="stopping":
                self.end.set()

    def handle(self,raw):
        with raw:
            try:
                raw.settimeout(4)
                self.respond(self.context.wrap_socket(raw,server_side=True))
            except OSError:
                pass
            finally:
                self.slots.release()

    def listen(self,listener):
        self.slots = threading.BoundedSemaphore(12)
        while not self.end.is_set():
            try:
                conn,_ = listener.accept()
            except TimeoutError:
                continue
            except OSError:
                return
            if self.slots.acquire(False):
                threading.Thread(target=self.handle,args=(conn,),daemon=True).start()
            else:
                conn.close()

    def fetch(self):
        while not self.end.is_set():
            try:
                value = sources.live_weather()
                with self.lock:
                    self.weather = (int(time.time()),value)
                    self.weather_error = False
                    self.republish = True
                self.end.wait(1800)
            except Exception:
                self.weather_error = True
                self.end.wait(300)

    def tick(self):
        with self.lock:
            reader,selected = self.reader,self.selected
        state = "unknown"
        if selected:
            try:
                reader = reader or sources.Rollout(sources.locate(selected))
                state = reader.read()
            except (OSError,ValueError):
                reader = None
        with self.lock:
            if selected != self.selected or not self.ready.is_set():
                return
            self.reader = reader
            now = int(time.time())
            self.codec.purge(now)
            if selected and (state!=self.state or now-self.last_state>=45):
                if now>self.codec.latest.get(a.CODEX,0):
                    self.send(a.CODEX,a.codex({"state":state}))
                    self.state,self.last_state = state,now
            if self.republish and self.weather:
                stamp,values = self.weather
                if now < stamp+3600:
                    # Preserve original receipt time, including after reconnect.
                    if stamp > self.codec.latest.get(a.WEATHER,0):
                        self.send(a.WEATHER,values,stamp)
                self.republish = False

    def connect(self,root,ip,password):
        client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2,clean_session=True,
            client_id="pc-"+secrets.token_hex(6),protocol=mqtt.MQTTv311,reconnect_on_failure=False)
        client.username_pw_set("pc",password)
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        ctx.load_verify_locations(cafile=str(root/"trust.pem"))
        client.tls_set_context(ctx)
        def connected(c,u,flags,reason,props):
            if not reason.is_failure:
                c.subscribe([(a.topic(h.DEVICE,k),1) for k in (a.ACK,a.REPLY)])
        def subscribed(c,u,mid,codes,props):
            if len(codes)==2 and all(x.value==1 for x in codes):
                self.ready.set()
        client.on_connect = connected
        client.on_subscribe = subscribed
        client.on_message = self.received
        client.on_disconnect = lambda *args:self.cancel()
        self.client = client
        client.connect(ip,self.port,keepalive=30)
        client.loop_start()
        if not self.ready.wait(3):
            raise ConnectionError("subscription")
        self.last_state = 0
        self.republish = True

    def close_client(self):
        self.cancel()
        if self.client:
            self.client.disconnect()
            self.client.loop_stop()
            self.client = None

    def run(self,lan=False):
        h.private_dir()
        with h.lock(), tempfile.TemporaryDirectory(dir=h.DATA,prefix="run-") as folder:
            h.job()
            h.CONTROL.unlink(missing_ok=True)
            root = Path(folder)
            self.mode = "lan" if lan else "local"
            cfg = h.load(h.PROFILE) if lan else h.credentials(h.LOOP)
            self.port = 8883
            with socket.socket() as test:
                test.bind((cfg["ip"],self.port if lan else 0))
                self.port = test.getsockname()[1]
            if h.BIND.exists():
                self.selected = sources.select(h.load(h.BIND))
            secret = secrets.token_urlsafe(32)
            proc = h.broker_config(root,cfg,self.port,secret)
            try:
                deadline = time.monotonic()+6
                while proc.poll() is None:
                    try:
                        self.connect(root,cfg["ip"],secret)
                        break
                    except OSError:
                        self.close_client()
                        if time.monotonic()>=deadline:
                            raise
                        time.sleep(.12)
                if proc.poll() is not None:
                    raise RuntimeError("broker stopped")
                self.auth = secrets.token_hex(32)
                access = dict(cert=cfg["ca"],auth=self.auth)
                self.context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
                self.context.load_cert_chain(root/"cert.pem",root/"key.pem")
                (root/"key.pem").unlink()
                (root/"pw").unlink()
                if not lan:
                    access.update(password=cfg["password"],port=self.port)
                with socket.socket() as listener:
                    listener.bind((h.LOOP,0))
                    listener.settimeout(1)
                    listener.listen(8)
                    access["ipc"] = listener.getsockname()[1]
                    threading.Thread(target=self.listen,args=(listener,),daemon=True).start()
                    threading.Thread(target=self.fetch,daemon=True).start()
                    h.save(h.CONTROL,access)
                    delay = 1
                    while not self.end.wait(.6):
                        if proc.poll() is not None:
                            raise RuntimeError("broker stopped")
                        if not self.ready.is_set():
                            self.close_client()
                            if self.end.wait(delay):
                                break
                            try:
                                self.connect(root,cfg["ip"],secret)
                                delay = 1
                            except OSError:
                                delay = min(delay*2,30)
                                continue
                        try:
                            self.tick()
                        except ConnectionError:
                            self.cancel()
            finally:
                self.end.set()
                h.CONTROL.unlink(missing_ok=True)
                self.close_client()
                if proc.poll() is None:
                    proc.terminate()
                proc.wait(timeout=4)
