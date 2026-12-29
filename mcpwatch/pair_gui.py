"""Interactive setup for the local Watch206. Never log input or pass it on the command line."""
import sys
import threading
import queue
import tkinter as tk
from tkinter import ttk
from pathlib import Path
import serial
from serial.tools.list_ports import comports
sys.path.insert(0,str(Path(__file__).resolve().parent))
import pair

events=queue.Queue()
busy=False
verified_device=None

def connect(credentials):
    global verified_device
    if credentials is None:
        verified_device=None
    try:
        ports=[p for p in comports() if (p.vid,p.pid)==(0x303a,0x1001)]
        if len(ports)!=1 or not ports[0].serial_number or (credentials is not None and ports[0].serial_number!=verified_device):
            events.put(('error','未找到对应手表。请检查 USB 数据线。'))
            return
        p=serial.Serial(None,115200,timeout=.3,write_timeout=1)
        p.dtr=p.rts=False
        p.port=ports[0].device
        with p:
            if credentials is None:
                hello=pair.request(p,'HELLO').split()
                if hello[:2]!=['OK','W206/1'] or len(hello)<3 or hello[2] not in ('9.2.2-B14-MCP2','9.2.2-B15-MCP2','9.2.2-B16-MCP2'):
                    events.put(('error','手表固件未就绪，请稍后重试。'))
                    return
                verified_device=ports[0].serial_number
                edition='无线版' if 'BLE' in hello[-1].split(',') else '语音版'
                events.put(('ready',f'{p.port} 已连接  ·  MCP2 {edition}'))
            else:
                pair.provision(p,False,credentials)
                events.put(('success','已配对，签名验证通过。可关闭窗口。'))
    except serial.SerialException:
        events.put(('error','串口忙或已断开。请关闭串口监视器后重试。'))
    except TimeoutError:
        events.put(('error','等待超时。请检查 USB、网络名称和密码后重试。'))
    except ValueError:
        events.put(('error','配对未完成。请先关闭手表 Wi-Fi 和热点，再重试。'))
    except Exception:
        events.put(('error','连接失败。请确认电脑和手表在同一可信局域网。'))

def start(credentials=None):
    global busy
    busy=True
    button.configure(state='disabled')
    ssid.configure(state='disabled')
    password.configure(state='disabled')
    status.set('正在核对手表…' if credentials is None else '正在连接 Wi-Fi 并验证签名，约需 30 秒…')
    root.title('Watch206 · 正在连接')
    threading.Thread(target=connect,args=(credentials,),daemon=True).start()

def submit(event=None):
    if busy or str(password['state'])=='disabled':return
    a,b=ssid.get().encode(),password.get().encode()
    if not 1<=len(a)<=32 or not 8<=len(b)<=63:
        status.set('请填写 Wi-Fi 名称和 8 至 63 字节的密码。')
        return
    password.delete(0,'end')
    start((a,b))

def poll():
    global busy
    try:state,msg=events.get_nowait()
    except queue.Empty:
        root.after(150,poll)
        return
    busy=False
    status.set(msg)
    button.configure(state='normal')
    root.title('Watch206 · '+{'success':'已配对','error':'请重试','ready':'输入 Wi-Fi'}[state])
    if state=='success':
        button.configure(text='完成',command=root.destroy)
        return
    if state=='error':
        button.configure(text='重新检查手表',command=start)
    else:
        ssid.configure(state='normal')
        password.configure(state='normal')
        button.configure(text='开始配对',command=submit)
        (password if ssid.get() else ssid).focus_set()
    root.after(150,poll)

if __name__=='__main__':
    root=tk.Tk()
    root.resizable(False,False)
    root.option_add('*Font',('Microsoft YaHei UI',10))
    area=ttk.Frame(root,padding=26)
    area.pack(fill='both',expand=True)
    ttk.Label(area,text='Watch206  手表配对',font=('Microsoft YaHei UI',16,'bold')).pack(anchor='w')
    status=tk.StringVar()
    ttk.Label(area,textvariable=status,foreground='#09695e',wraplength=425).pack(anchor='w',pady=(8,18))
    ttk.Label(area,text='2.4 GHz Wi-Fi 名称').pack(anchor='w')
    ssid=ttk.Entry(area,width=44)
    ssid.pack(fill='x',pady=(4,12))
    ttk.Label(area,text='Wi-Fi 密码').pack(anchor='w')
    password=ttk.Entry(area,show='●',exportselection=False)
    password.pack(fill='x',pady=(4,12))
    ttk.Label(area,text='请选择与电脑互通的可信局域网。密码经 USB 发送给手表。\n普通通知和审批内容未加密，录音和语音预览单独加密。\n配对最长 8 小时，手表重启后需要重新配对。',foreground='#526270').pack(anchor='w',pady=(0,18))
    button=ttk.Button(area,text='开始配对',command=submit)
    button.pack(fill='x',ipady=5)
    root.protocol('WM_DELETE_WINDOW',lambda: root.bell() if busy else root.destroy())
    root.bind('<Return>',submit)
    root.attributes('-topmost',True)
    root.after(1600,lambda:root.attributes('-topmost',False))
    start()
    root.after(150,poll)
    root.mainloop()
