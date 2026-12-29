import sys,json,time,ssl,subprocess,threading,queue
from pathlib import Path
root=Path(__file__).resolve().parent
sys.path.insert(0,str(root))
import app,host
import paho.mqtt.client as mqtt
cfg=host.load(host.PROFILE)
assert cfg["ip"] != host.LOOP
ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
ctx.load_verify_locations(cafile=str(root/"Watch206-LAN.pem"))
base='watch206/v1/demo01/'
conn=queue.Queue()
incoming=queue.Queue()
pub=queue.Queue()
sub=queue.Queue()
def open_client(auth=True):
    c=mqtt.Client(mqtt.CallbackAPIVersion.VERSION2,protocol=mqtt.MQTTv5,reconnect_on_failure=False)
    c.tls_set_context(ctx)
    if auth: c.username_pw_set("watch",cfg["password"])
    c.on_connect=lambda c,u,f,r,p:conn.put(r)
    c.on_message=lambda c,u,m:incoming.put(m)
    c.on_publish=lambda c,u,i,r,p:pub.put(r)
    c.on_subscribe=lambda c,u,i,r,p:sub.put(r)
    c.connect(cfg["ip"],8883,keepalive=30)
    c.loop_start()
    return c
c=open_client(False)
assert conn.get(timeout=4).is_failure
c.disconnect()
c.loop_stop()
print('PASS anonymous login rejected')
c=open_client()
try:
    assert not conn.get(timeout=4).is_failure
    print('PASS authenticated and certificate verified',c.socket().version())
    c.subscribe([(base+'down/'+k,1) for k in ['weather','codex','message']])
    assert [r.value for r in sub.get(timeout=5)]==[1,1,1]
    m=incoming.get(timeout=5)
    assert m.topic==base+'down/weather' and m.retain and 'celsius' in json.loads(m.payload)
    print('PASS subscribed and received retained weather')
    c.publish(base+'down/message',b'{}',qos=1)
    assert pub.get(timeout=4).value==135
    print('PASS phone denied publishing down/message')
    req={'name':'ask_choice','arguments':{'message':'Local test','buttons':['A','B'],'timeout_seconds':15}}
    child=subprocess.Popen([sys.executable,'-I','-B','-X','utf8',str(root/'app.py'),'send'],cwd=root,stdin=subprocess.PIPE,stdout=subprocess.PIPE)
    child.stdin.write(json.dumps(req).encode()+b'\n')
    child.stdin.close()
    m=incoming.get(timeout=5)
    data=json.loads(m.payload)
    assert m.topic==base+'down/message' and data['arguments']['message']=='Local test'
    obj=dict(id=data['id'],v=1,ts=int(time.time()),ttl=15,status='answered',index=0,button='A')
    c.publish(base+'up/reply',json.dumps(obj,separators=(',',':')),qos=1)
    assert not pub.get(timeout=4).is_failure
    assert child.wait(timeout=10)==0
    assert json.loads(child.stdout.read())['button']=='A'
    print('PASS synthetic round trip via PC app, phone credentials and TLS broker')
finally:
    c.disconnect()
    c.loop_stop()
