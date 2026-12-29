import csv, ctypes as c, math, queue, secrets, socket, threading, time
from pathlib import Path
import serial
from lan import LAN, LanLink
from quick import discover, remember_watch

HERE = Path(__file__).resolve().parent
LOGS = HERE.parent / 'private' / 'B14'
FIELDS = 'seq ms ax ay az gx gy gz steps mark touches x y fps heap battery rev hz threshold filter gap motion'.split()
DEFAULT = (25,140,45,320,300)
LIMITS = ((10,25,50), range(40,801), range(5,101), range(180,1201), range(100,601))
def validate(p):
    if len(p)!=5 or any(type(x)!=int or x not in r for x,r in zip(p,LIMITS)):
        raise ValueError('参数超出允许范围')
    return tuple(p)

evaluate = c.CDLL(str(HERE/'steps.dll')).evaluate
evaluate.argtypes = [c.POINTER(c.c_int),c.POINTER(c.c_int),c.c_uint32,c.c_int,c.c_int,c.c_int]
class Counter:
    def __init__(self):
        self.state=(c.c_int*4)()
    def step(self,p,t,xyz):
        hit=evaluate(self.state,(c.c_int*5)(*p),t,*xyz)
        if hit<0: raise ValueError('参数无效')
        return self.state[2], hit

def compare(rows,p):
    validate(p)
    d=Counter()
    if not rows: raise ValueError('没有数据')
    due=rows[0][1]
    for r in rows:
        if r[17]<p[0]: raise ValueError('录制频率不足，不能向上补采')
        if r[1]+5>=due:
            d.step(p,r[1],r[2:5])
            due=max(due+1000/p[0], r[1]+500/p[0])
    return d.state[2]

def check(row):
    if len(row)!=len(FIELDS) or min(row[0:2]+row[8:11]+row[13:])<0 or row[9]>1 or any(abs(x)>32768 for x in row[2:8]):
        raise ValueError('数据帧格式错误')
    validate(row[-5:])
    return row

def read_csv(path):
    rows=[]
    with open(path,encoding='utf-8-sig',newline='') as f:
        src=csv.reader(f)
        if next(src,None)!=FIELDS: raise ValueError('需要 B14 CSV')
        for line in src:
            r=check(list(map(int,line)))
            if len(rows)>=60000 or (rows and (r[0]<=rows[-1][0] or r[1]<rows[-1][1])):
                raise ValueError('过长或时间序列错误')
            rows.append(r)
    if not rows: raise ValueError('空文件')
    return rows

def demo(i,t,p,d,rev):
    a=t*math.pi/250
    raw=[int(1200*math.sin(a)),int(670*math.cos(a)),8192+int(2800*math.sin(a)),
         int(2300*math.cos(a)),int(930*math.sin(2*a)),int(400*math.cos(a/2))]
    total,hit=d.step(p,t,raw[:3])
    return [i,t,*raw,total,hit,t//5000,201,305,32,4100000,86,rev,*p]

class Link:
    def __init__(self,port,token):
        self.lan=port==LAN
        self.wifi=self.lan or port=='Wi-Fi'
        self.id=secrets.randbelow(800000000)
        if self.lan:
            self.io=self.reader=LanLink(*token)
        elif self.wifi:
            self.io=socket.create_connection(('192.168.4.1',20614),timeout=2)
            self.reader=self.io.makefile('rb')
        else:
            self.io=serial.Serial(None,115200,timeout=.25,write_timeout=.5)
            self.io.dtr=self.io.rts=False
            self.io.port=port
            self.io.open()
            self.reader=self.io
        try:
            if self.wifi and not self.lan:self.ask('AUTH '+token)
            hello,_=self.ask('HELLO')
            if len(hello)!=3 or hello[0]!='W206/1' or not (hello[1].endswith('-B14') or (hello[1]=='9.2.2-B16-MCP2' and 'LAB2' in hello[2].split(','))) or not {'IMU','TUNE','RING','AP','TOUCH'}<=set(hello[2].split(',')):
                raise ValueError('固件或协议不兼容')
            if self.lan and 'LAN1' not in hello[2].split(','):raise ValueError('固件不支持同网调试')
            self.version=hello[1]
            self.merged='LAB2' in hello[2].split(',')
            if self.merged and not self.wifi:self.ask('ENABLE')
        except Exception:
            self.close()
            raise
    def close(self):
        if self.reader is not self.io:self.reader.close()
        self.io.close()
    def ask(self,cmd):
        for attempt in range(3):
            try:return self.exchange(cmd)
            except TimeoutError:
                if self.wifi or attempt==2 or cmd.split()[0] not in ('HELLO','GET','IOS','NETSTAT','WEATHER'):raise
                self.io.write(b'\n')

    def exchange(self,cmd):
        self.id+=1
        msg=f'@{self.id} {cmd}\n'.encode()
        if self.wifi:self.io.sendall(msg)
        else:self.io.write(b'\n'+msg)
        until=time.monotonic()+4
        rows=[]
        while time.monotonic()<until:
            line=self.reader.readline(320)
            if not line:
                if self.wifi:raise ConnectionError('连接关闭')
                continue
            pos=line.find(f'!{self.id} '.encode())
            if pos<0:continue
            line=line[pos:]
            tag,*args=line.decode('utf8').split()[1:]
            if tag=='ERR':raise Rejected(' '.join(args))
            if tag=='OK':return args,rows
            if tag!='D' or len(rows)>=24:raise ValueError('异常应答')
            rows.append(check(list(map(int,args))))
        raise TimeoutError('未收到手表应答')
class Rejected(Exception):pass

class Worker(threading.Thread):
    def __init__(self,port,out,token='',directory=LOGS):
        super().__init__(daemon=True)
        self.port,self.out,self.token,self.directory=port,out,token,directory
        self.quit=threading.Event()
        self.commands=queue.Queue()
        self.epoch=self.cursor=0
        self.file=None
    def emit(self,*event):self.out.put(event)
    def pull(self,link):
        args,rows=link.ask(f'GET {self.epoch} {self.cursor}')
        epoch,cursor,end,active,errors,rev,ap,*p=map(int,args)
        validate(p)
        first=cursor-len(rows)
        if first<0 or cursor>end or any(r[0]!=first+i for i,r in enumerate(rows)) or (epoch==self.epoch and first<self.cursor):
            raise ValueError('数据序号异常')
        if epoch!=self.epoch:
            if self.file:self.file.close()
            self.file=None
            self.cursor=0
            self.epoch=epoch
            self.emit('reset')
        if rows:
            if not self.file:
                self.directory.mkdir(parents=True,exist_ok=True)
                path=self.directory/f'{time.time_ns()}-{epoch}.csv'
                self.file=open(path,'x',encoding='utf8',newline='')
                self.writer=csv.writer(self.file)
                self.writer.writerow(FIELDS)
                self.emit('file',path.name)
            try:
                self.writer.writerows(rows)
                self.file.flush()
            except OSError:
                self.file.close()
                self.file=None
                raise
            self.emit('rows',rows)
        self.cursor=cursor
        channel='同网加密' if self.port==LAN else ('热点开' if ap else '热点关')
        self.emit('status',f'{self.port} · {link.version}  '+('采集中' if active else '待机')+f'  缓存待取 {end-cursor}  读错 {errors}  {channel}',rev,tuple(p))
        return cursor<end
    def run(self):
        try:self.loop()
        finally:
            if self.file:self.file.close()
    def loop(self):
        auto=self.port==LAN and self.token is None
        if auto:
            try:self.token=discover(self.quit,self.emit)
            except Exception as e:
                self.emit('quick_error',str(e))
                return
        while not self.quit.is_set():
            link=None
            try:
                link=Link(self.port,self.token)
                if self.port==LAN:remember_watch(self.token[0])
                if auto and not self.quit.is_set():
                    # Never replay RUN after a lost acknowledgement or reconnection.
                    auto=False
                    link.ask('RUN')
                    self.emit('ack','已确认并自动开始采集')
                while not self.quit.is_set():
                    more=self.pull(link)
                    try:cmd=self.commands.get(timeout=.001 if more else .12)
                    except queue.Empty:continue
                    if self.quit.is_set():break
                    try:
                        if cmd=='EXIT' and not link.merged:raise Rejected('旧固件请用停止和关闭热点')
                        link.ask(cmd)
                        if cmd.startswith('PAIR '):self.emit('pair',*cmd.split()[1:])
                        self.emit('ack',cmd.split()[0]+' 已确认')
                        if cmd=='EXIT' or (cmd=='OFF' and link.wifi):
                            self.emit('closed',cmd)
                            return
                    except Rejected as e:self.emit('ack','设备拒绝 '+str(e))
            except Exception as e:
                self.emit('lost',str(e)[:85])
                while not self.commands.empty():self.commands.get_nowait()
                self.quit.wait(2)
            finally:
                if link:link.close()


def reference(rows):
    """Nearest sample on an 80 ms grid. Restart the gait gate across gaps."""
    if not rows or min(r[17] for r in rows)<25:return '需 ≥25 Hz'
    lib=c.CDLL(str(HERE/'steps.dll'))
    lib.reference_reset()
    total=0
    due=rows[0][1]
    prev=rows[0]
    for r in rows:
        if r[1]-prev[1]>160 or r[0]>prev[0]+1:
            lib.reference_reset()
            due=r[1]
        if r[1]>=due:
            nearest=prev if due-prev[1]<r[1]-due else r
            squared=sum(v*v for v in nearest[2:5])
            total+=lib.reference_step(min(squared,2147483647))
            due+=80
        prev=r
    return total
