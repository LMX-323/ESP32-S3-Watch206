"""Use the sibling PC adapter and existing validator. No socket or accounts."""
from pathlib import Path
import subprocess, sys
root=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(Path(sys.argv[1]).resolve()),str(root/'mcpwatch')]
import adapter as a
from bridge import validate
cases=[(a.WEATHER,dict(celsius=-5,sky=3)),(a.CODEX,dict(state="waiting",remainingPct=None)),
       (a.MESSAGE,dict(name="ask_choice",arguments=dict(message='继续阅读？',buttons=['是','否']))),
       (a.MESSAGE,dict(name="ask_text",arguments=dict(message='Reply to "A { ]" ?'))),
       (a.MESSAGE,dict(name="notify",arguments=dict(message="通知",seconds=30,quiet=True)))]
for path in ("ble","wifi"):
    clients=[];raw=b''
    for kind,p in cases:
        pc=a.Adapter("demo01",validate,lambda:1800000000)
        topic,body,retain=pc.prepare(kind,p)
        assert retain==(kind!=a.MESSAGE)
        clients.append(pc)
        raw+=topic.encode()+b' '+body+b'\n'
    replies=subprocess.run([root/'local/mq-test.exe',path],input=raw,stdout=subprocess.PIPE,check=True).stdout.splitlines()
    assert len(replies)==len(cases)
    for i,(pc,line) in enumerate(zip(clients,replies)):
        if path=='ble' and i<2:
            assert line==b'snapshot'
            continue
        suffix,payload=line.split(b' ',1)
        topic='watch206/v1/demo01/up/'+suffix.decode()
        event=pc.accept(topic,payload)
        assert event and event[1]['status']==['ok','ok','answered','answered','shown'][i],line
        assert pc.accept(topic,payload) is None
    print('PASS PC adapter ->',path,'17-byte segments -> firmware session -> PC adapter, 5 cases')

