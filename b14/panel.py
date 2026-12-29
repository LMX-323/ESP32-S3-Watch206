import json
import tkinter as tk
from tkinter import ttk, filedialog, messagebox
from serial.tools import list_ports
from core import *
from session import Session
from lan import address, pairing
from quick import last_watch
from tkinter import simpledialog

BG='#0e1724'
CARD='#19283a'
FG='#e6eff9'
MUTED='#9fb7cd'
MINT='#69e5bd'
GOLD='#ffcb75'
COLORS=('#65e8c1','#6eb8ff','#ffa776')
FONT='Microsoft YaHei UI'

class Panel:
    def __init__(self,w):
        self.w=w
        w.title('Watch206   /   B14  运动调试台')
        w.geometry('1150x770')
        w.minsize(1080,700)
        w.configure(bg=BG)
        self.mode='离线模拟'
        self.worker=None
        self.resume=None
        self.token=''
        self.passwd=''
        self.rev=0
        self.p=DEFAULT
        self.connected=False
        self.playing=True
        self.history=[DEFAULT]
        self.reset()
        self.presets=[DEFAULT]
        try:
            for p in json.loads((LOGS/'presets.json').read_text()):self.presets.append(validate(p))
        except (OSError,ValueError,TypeError):pass
        def frame(parent,side='top',color=BG,**kwargs):
            f=tk.Frame(parent,bg=color)
            f.pack(side=side,**kwargs)
            return f
        def label(parent,s,size=10,color=FG,**kwargs):
            l=tk.Label(parent,text=s,bg=parent['bg'],fg=color,font=(FONT,size),anchor='w')
            l.pack(**kwargs)
            return l
        def button(parent,s,fn,accent=False):
            tk.Button(parent,text=s,command=lambda:self.safe(fn),relief='flat',bd=0,padx=9,pady=5,
                font=(FONT,10),cursor='hand2',bg=MINT if accent else '#294057',fg=BG if accent else FG).pack(side='left',padx=3)
        top=frame(w,fill='x',padx=18,pady=11)
        button(top,'一键测量',lambda:self.connect(True),True)
        self.port=ttk.Combobox(top,width=11,state='readonly',postcommand=self.ports)
        self.port.pack(side='left',padx=4)
        self.port.set('选择端口')
        button(top,'开启调试',self.connect,True)
        button(top,'退出调试',lambda:self.send('EXIT'))
        button(top,'断开',self.disconnect)
        button(top,'手动同网',self.lan_connect)
        button(top,'USB 配对',self.pair)
        button(top,'关闭热点',lambda:self.send('OFF'))
        button(top,'离线模拟',self.simulate)
        button(top,'回放 CSV',self.replay)
        button(top,'导出',self.export)
        self.status=label(w,'离线模拟   •   合成数据，未连接手表',11,GOLD,fill='x',padx=20)
        self.note=label(w,'按开始重新计数。实走填 0 可检查静坐误计。',10,MUTED,fill='x',padx=20,pady=(2,8))
        self.side=side=frame(w,'right',CARD,fill='y',padx=(4,16),pady=(0,14))
        label(side,'采集与标注',13,MINT,anchor='w',padx=14,pady=(10,4))
        f=frame(side,color=CARD,padx=10,pady=4)
        button(f,'开始 / 续播',self.start,True)
        button(f,'停止 / 暂停',self.stop)
        f=frame(side,color=CARD,pady=4)
        label(f,'实走步数',side='left')
        self.truth=tk.StringVar()
        tk.Entry(f,textvariable=self.truth,width=8,font=(FONT,11)).pack(side='left',padx=8)
        self.diff=label(side,'',11,GOLD,anchor='w',padx=14)
        label(side,'参数  /  整组应用',13,MINT,anchor='w',padx=14,pady=(10,2))
        self.values=[]
        for title in ['读取 Hz   10 / 25 / 50','阈值 mg   40–800','新值权重 %   5–100','步间隔 ms   180–1200','入场 ms   100–600']:
            f=frame(side,color=CARD,fill='x',padx=14,pady=3)
            label(f,title,side='left')
            var=tk.StringVar()
            tk.Entry(f,textvariable=var,width=6,font=('Consolas',12)).pack(side='right')
            self.values.append(var)
        self.fill(DEFAULT)
        self.current=label(side,'',9,MUTED,anchor='w',padx=12,pady=4)
        f=frame(side,color=CARD,pady=3)
        button(f,'应用',self.apply,True)
        button(f,'回滚',self.undo)
        button(f,'存预设',self.save)
        self.choice=ttk.Combobox(side,width=28,state='readonly')
        self.choice.pack(pady=6,padx=12)
        self.choice.bind('<<ComboboxSelected>>',lambda _:self.fill(self.presets[self.choice.current()]))
        self.choices()
        f=frame(side,color=CARD,pady=3)
        button(f,'对比本段 · 当前 / 输入',self.compare_now)
        self.result=label(side,'',10,GOLD,padx=12,pady=2)
        self.share=tk.BooleanVar()
        self.session=None
        tk.Checkbutton(side,text='允许本机会话查看和调参',variable=self.share,bg=CARD,fg=FG,
                       selectcolor=BG,font=(FONT,10)).pack()
        self.file=label(side,'',9,MUTED,padx=6)
        self.file.configure(wraplength=232)
        self.metric=label(w,'',13,FG,fill='x',padx=18,pady=4)
        self.stats=label(w,'',10,MUTED,fill='x',padx=18,pady=4)
        self.graph=tk.Canvas(w,bg=CARD,highlightthickness=0)
        self.graph.pack(fill='both',expand=True,padx=(18,10),pady=(5,14))
        w.protocol('WM_DELETE_WINDOW',self.close)
        self.tick()

    def safe(self,fn):
        try:fn()
        except Exception as e:self.note.config(text=str(e))
    def reset(self):
        self.rows=[]
        self.d=Counter()
        self.pos=0
        self.marktime=time.monotonic()
        self.offset=0
        if hasattr(self,'file'):
            self.file.config(text='')
            self.result.config(text='')
    def ports(self):
        self.port['values']=[x.device for x in list_ports.comports()]+['Wi-Fi']
    def disconnect(self):
        self.share.set(False)
        self.session=None
        if self.worker:
            self.worker.quit.set()
            self.worker.join(.6)
            if not self.worker.is_alive() and self.worker.epoch and self.rows and self.rows[-1][0]+1==self.worker.cursor:
                self.resume=(self.worker.epoch,self.worker.cursor,self.rows)
            self.worker=None
        self.connected=False
        self.playing=False
        self.mode='已断开'
        self.status.config(text='已断开  ·  手表可能仍在记录，停止采集和关闭热点需单独操作',fg=GOLD)
    def lan_connect(self):
        host=simpledialog.askstring('同网调试 · 1/2','手表和电脑连接同一 Wi-Fi。\n在手表 设置 → Wi-Fi 点 LAN / 开启。\n请输入手表显示的 IPv4 地址。',parent=self.w)
        if not host:return
        host=address(host)
        code=simpledialog.askstring('同网调试 · 2/2','依次输入手表显示的两行配对码。\n共 8 组，每组 4 位，可省略空格。',parent=self.w)
        if not code:return
        self.connect((host,pairing(code)))
    def connect(self,lan=None):
        if lan is True and self.connected:
            raise ValueError('已有调试连接，直接点开始即可。重新配对前请先退出调试。')
        port=LAN if lan else self.port.get()
        if port=='选择端口':raise ValueError('请先选择端口')
        if port=='Wi-Fi' and not self.token:raise ValueError('先用 USB 配对')
        self.disconnect()
        self.reset()
        self.mode=port
        self.status.config(text=port+'  正在握手…')
        self.events=queue.Queue()
        auto=lan is True
        if auto:
            self.resume=None
            self.status.config(text=f'正在寻找手表  {last_watch() or "局域网广播"}  ·  保持 Wi-Fi 页亮屏，显示「LAN / 开启」即可，不要点它',fg=GOLD)
            self.note.config(text='若手表显示两行码，先点 LAN / 关闭。两端数字一致后点表上的 PC 按钮。')
        self.worker=Worker(port,self.events,None if auto else lan or self.token)
        if self.resume:
            self.worker.epoch,self.worker.cursor,self.rows=self.resume
            self.resume=None
        self.worker.start()
    def send(self,cmd):
        if not self.connected:raise ValueError('请先连接真机')
        if self.mode==LAN and cmd=='OFF':raise ValueError('同网模式请点退出调试，日常 Wi-Fi 保持连接')
        self.worker.commands.put(cmd)
        self.note.config(text=cmd.split()[0]+' 等待设备确认')
    def pair(self):
        if self.mode in ('Wi-Fi',LAN):raise ValueError('仅 USB 可配对')
        self.send('PAIR '+secrets.token_hex(12)+' '+secrets.token_hex(16))
    def simulate(self):
        self.disconnect()
        self.resume=None
        self.mode='离线模拟'
        self.history=[self.p]
        self.status.config(text='离线模拟   •   合成数据，未连接手表',fg=GOLD)
        self.start()
    def replay(self):
        path=filedialog.askopenfilename(filetypes=[('B14 CSV','*.csv')])
        if not path:return
        source=read_csv(path)
        self.disconnect()
        self.resume=None
        self.mode='离线回放'
        self.source=source
        self.status.config(text='离线回放   •   原始记录   '+Path(path).name,fg=GOLD)
        self.reset()
        self.playing=True
    def start(self):
        if self.mode=='离线模拟':self.reset()
        elif self.mode=='离线回放':
            if self.pos==len(self.source):self.reset()
            if not self.playing:self.marktime=time.monotonic()
        else:return self.send('RUN')
        self.playing=True
    def stop(self):
        if self.mode.startswith('离线'):
            if self.playing:self.offset+=time.monotonic()-self.marktime
            self.playing=False
        else:self.send('STOP')
    def export(self):
        if not self.rows:raise ValueError('暂无记录')
        path=filedialog.asksaveasfilename(initialfile=self.mode+'-B14.csv',defaultextension='.csv')
        if path:
            with open(path,'w',newline='') as f:
                out=csv.writer(f)
                out.writerow(FIELDS)
                out.writerows(self.rows)
            self.note.config(text=f'已导出 {len(self.rows)} 帧')
    def fill(self,p):
        for x,v in zip(self.values,p):x.set(str(v))
    def params(self):
        return validate(tuple(int(x.get()) for x in self.values))
    def commit(self,p,rev):
        if not self.history or self.p!=p:self.history.append(p)
        self.p=p
        self.rev=rev
    def apply(self):
        p=self.params()
        if self.mode.startswith('离线'):
            self.commit(p,self.rev+1)
            self.note.config(text='离线参数已更新。回放保留原始步数，点击对比可重新计算。')
        else:self.send('SET '+' '.join(map(str,p)))
    def undo(self):
        if len(self.history)<2:raise ValueError('没有上一版')
        self.fill(self.history[-2])
        self.apply()
    def choices(self):
        self.choice['values']=[f'V{i}  '+ ' / '.join(map(str,p)) for i,p in enumerate(self.presets)]
        self.choice.current(len(self.presets)-1 if self.presets[-1]==self.params() else 0)
    def save(self):
        p=self.params()
        LOGS.mkdir(parents=True,exist_ok=True)
        temp=LOGS/'presets.tmp'
        temp.write_text(json.dumps(self.presets[1:]+[p]))
        temp.replace(LOGS/'presets.json')
        self.presets.append(p)
        self.choices()
    def compare_now(self):
        a,b=[compare(self.rows,p) for p in (self.p,self.params())]
        self.result.config(text=f'A {a} 步   B {b} 步\nBangle.js   {reference(self.rows)}')
    def handle(self,tag,*a):
        if tag=='route':self.status.config(text=a[0],fg=GOLD)
        elif tag=='confirm':
            self.status.config(text=f'PC   {a[0][:4]}   {a[0][4:]}    数字相同请点手表上的 PC 按钮，确认后自动测量',fg=GOLD)
        elif tag=='quick_error':
            self.disconnect()
            self.status.config(text=a[0],fg=GOLD)
        elif tag=='status':
            if not self.connected and not hasattr(self.worker,"seen"):
                self.worker.seen=True
                self.history=[]
                self.fill(a[2])
            self.connected=True
            self.status.config(text=a[0],fg=MINT)
            self.commit(a[2],a[1])
        elif tag=='lost':
            self.connected=False
            self.session=None
            self.share.set(False)
            self.status.config(text='掉线，2 秒后重连  '+a[0],fg=GOLD)
        elif tag=='reset':self.reset()
        elif tag=='rows':self.rows.extend(a[0])
        elif tag=='ack':
            self.note.config(text=a[0])
            if a[0].startswith('OFF '):self.passwd=self.token=''
        elif tag=='file':self.file.config(text='自动记录 · '+a[0])
        elif tag=='closed':
            self.disconnect()
            if a[0]=='EXIT':
                self.resume=None
                self.passwd=self.token=''
                self.status.config(text='已退出调试 · 手表已恢复日常模式，缓存已清空',fg=MINT)
        elif tag=='pair':
            self.passwd,self.token=a
            messagebox.showinfo('临时配对 · 15 分钟','电脑连接 Watch206-B14 后，选择 Wi-Fi 连接。\n热点密码  '+self.passwd+'\n关闭面板会丢失配对。')
    def tick(self):
        try:
            if self.worker:
                while self.worker and not self.events.empty():self.handle(*self.events.get())
            if self.playing:
                t=int((time.monotonic()-self.marktime+self.offset)*1000)
                if self.mode=='离线模拟':
                    while self.pos<=t and len(self.rows)<45000:
                        self.rows.append(demo(len(self.rows),self.pos,self.p,self.d,self.rev))
                        self.pos+=1000//self.p[0]
                    if len(self.rows)>=45000:self.playing=False
                else:
                    while self.pos<len(self.source) and self.source[self.pos][1]-self.source[0][1]<=t:
                        self.rows.append(self.source[self.pos])
                        self.pos+=1
                    if self.pos==len(self.source):self.playing=False
            if self.share.get() and self.connected:
                if not self.session:self.session=Session()
                self.safe(lambda:self.session.update(self))
            else:
                self.session=None
                if not self.connected:self.share.set(False)
            self.draw()
        finally:self.w.after(100,self.tick)
    def close(self):
        self.disconnect()
        self.w.destroy()
    def draw(self):
        g=self.graph
        g.delete('all')
        W,H=g.winfo_width(),g.winfo_height()
        self.current.config(text=f'生效 R{self.rev}   '+' / '.join(map(str,self.p)))
        if not self.rows:
            self.metric.config(text='等待数据')
            self.diff.config(text='—')
            self.stats.config(text='')
            return
        r=self.rows[-1]
        missing=r[0]+1-len(self.rows)
        truth=self.truth.get()
        self.diff.config(text=f'相差 {r[8]-int(truth):+d} 步' if truth.isdecimal() and len(truth)<8 else '实走待标注')
        state=('播放中' if self.playing else '已暂停') if self.mode.startswith('离线') else self.mode
        self.metric.config(text=f'{r[8]} 步      {r[1]/1000:.3f} s      {len(self.rows)} 帧     缺 {missing} 帧      {state}')
        battery=f'{r[15]}%' if r[15]<=100 else '未知'
        self.stats.config(text=f'触摸 {r[10]} 次  ({r[11]}, {r[12]})      {r[13]} FPS      可用堆 {r[14]//1024} KiB      电量 {battery}      记录 R{r[16]} · {r[17]} Hz')
        if W<200 or H<200:return
        lo=max(0,r[1]-8000)
        data=[a for a in self.rows[-420:] if a[1]>=lo]
        def x(a):return 65+(a[1]-lo)*(W-85)/8000
        def txt(i,j,s,color=MUTED,font=('Consolas',10)):
            g.create_text(i,j,text=s,fill=color,font=font,anchor='w')
        for k,title in enumerate(('加速度  /  RAW','角速度  /  RAW')):
            base=k*H/2
            mid=base+H/4+9
            amp=H/4-43
            scale=max(1000,max(abs(v) for a in data for v in a[2+k*3:5+k*3]))
            scale=math.ceil(scale/1000)*1000
            txt(16,base+22,title,FG,(FONT,11))
            for j in [-1,0,1]:
                y=mid-j*amp
                txt(8,y,str(j*scale))
                g.create_line(65,y,W-20,y,fill='#324960')
            for j in range(9):
                u=65+j*(W-85)/8
                g.create_line(u,mid-amp,u,mid+amp,fill='#263d53')
                if j%2==0:txt(u-19,mid+amp+17,f'{lo/1000+j:.1f}s')
            for idx,a in enumerate(data):
                if a[9]:g.create_line(x(a),mid-amp,x(a),mid+amp,fill=GOLD,dash=(3,4))
                if idx and a[10]!=data[idx-1][10]:txt(x(a),mid-amp,'T','#f395cb')
            for j,col in enumerate(COLORS):
                ch=2+k*3+j
                txt(W-315+j*100,base+22,f'{"XYZ"[j]} {r[ch]:6d}',col)
                pts=[]
                for a in data:
                    if pts and a[0]!=prev+1:
                        if len(pts)>2:g.create_line(*pts,fill=col,width=2)
                        pts=[]
                    pts.extend((x(a),mid-a[ch]*amp/scale))
                    prev=a[0]
                if len(pts)>2:g.create_line(*pts,fill=col,width=2)

if __name__=='__main__':
    root=tk.Tk()
    Panel(root)
    root.mainloop()
