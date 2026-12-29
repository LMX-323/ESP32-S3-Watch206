"""Local panel mailbox. No server, no shell, only SET with five checked integers."""
import json, sys
from core import LOGS, FIELDS, validate, time, secrets

def publish(path,data):
    tmp=path.with_suffix('.tmp')
    tmp.write_text(json.dumps(data,ensure_ascii=False),encoding='utf8')
    tmp.replace(path)

def read(path):
    if path.stat().st_size>8192:raise ValueError('消息过长')
    return json.loads(path.read_text(encoding='utf8'))

class Session:
    def __init__(self,dir=LOGS):
        self.dir=dir
        self.key=secrets.token_hex(12)
        self.tick=0
    def update(self,panel):
        now=time.time()
        if now-self.tick<.4:return
        self.tick=now
        self.dir.mkdir(parents=True,exist_ok=True)
        state=dict(key=self.key,time=now,status=panel.status.cget('text'),rev=panel.rev,
                   params=panel.p,last=dict(zip(FIELDS,panel.rows[-1])) if panel.rows else {})
        publish(self.dir/'live.json',state)
        path=self.dir/(self.key+'.json')
        if path.exists():
            try:
                msg=read(path)
                if abs(now-msg['time'])<3:
                    panel.fill(validate(msg['params']))
                    panel.apply()
            finally:path.unlink(missing_ok=True)

def current(dir=LOGS):
    s=read(dir/'live.json')
    if abs(time.time()-s['time'])>2:raise ValueError('无实时会话')
    return s

def request(p,dir=LOGS):
    s=current(dir)
    p=validate(p)
    publish(dir/(s['key']+'.json'),dict(time=time.time(),params=p))
    for _ in range(40):
        time.sleep(.15)
        after=current(dir)
        if after['key']!=s['key']:break
        if after['rev']>s['rev'] and tuple(after['params'])==p:return after
    raise ValueError('未确认，请查面板生效版本')

if __name__=='__main__':
    try:
        args=sys.argv[1:]
        if not args:s=current()
        elif args[0]=='set':s=request(tuple(map(int,args[1:])))
        else:raise ValueError('session.py [set 25 140 45 320 300]')
        s.pop('key')
        print(json.dumps(s,ensure_ascii=False))
    except (OSError,ValueError,KeyError) as e:sys.exit(str(e))
