"""One local voice test after a fresh pairing. No saved recordings or transcripts."""
import sys
import time
import re
import threading
import queue
from pathlib import Path
import tkinter as tk
from tkinter import ttk

sys.path.insert(0,str(Path.home()/".codex/watch206-mcp"))
import bridge

events=queue.Queue()
target="今天心情不错"


def test():
    end=time.monotonic()+900
    previous=int(sys.argv[1])
    while time.monotonic()<end:
        if bridge.SESSION.exists() and int(bridge.SESSION.stat().st_mtime)>previous:
            try:
                if bridge.call("status",{}).get("voice") is True:
                    break
            except Exception:
                pass
        time.sleep(2)
    else:
        events.put(("expired","未配对，测试等待已结束。"))
        return
    events.put(("ready","手表已连接。请按住手表上的说话键，看到录音中后说出测试句。"))
    bridge.warmup()
    bridge._asr_loaded.result(timeout=30)
    decoded=[]
    review_confirmed=False
    exchange=bridge.exchange
    def observe(session,method,params=None,timeout=2):
        nonlocal review_confirmed
        reply=exchange(session,method,params,timeout)
        if method=="watch206/voice" and "review" in (params or {}) and isinstance(reply,dict):
            review_confirmed=reply.get("status")=="confirmed"
        return reply
    bridge.exchange=observe
    original=bridge.dictate
    def measure(pcm,timeout):
        started=time.monotonic()
        value=original(pcm,timeout)
        decoded.append((len(pcm)/32000,time.monotonic()-started))
        return value
    bridge.dictate=measure
    response=bridge.handle({"id":1,"jsonrpc":"2.0","method":"tools/call",
        "params":{"name":"ask_text","arguments":{"timeout_seconds":50,
        "message":"Paraformer 测试\n请按住说话，看到录音中后说：今天心情不错。停半秒松开，核对后点确认发送。"}}})
    out=response["result"]["structuredContent"]
    if out.get("status")!="answered" or not decoded or not review_confirmed:
        events.put(("incomplete","未收到确认的语音，可能已取消、超时或设备离线。"))
        return
    text=out.get("text","")
    matched=re.sub(r"[，。！？、,.!?\s]","",text)==target
    seconds,cost=decoded[-1]
    events.put(("matched" if matched else "different",
        f"已确认回复  {text}\n录音 {seconds:.2f} 秒，识别 {cost:.2f} 秒"))


def worker():
    try:test()
    except Exception:events.put(("error","无法完成测试，请检查手表是否仍在线。"))


def poll():
    while not events.empty():
        state,msg=events.get()
        root.title("Watch206 · "+{"matched":"语音匹配","different":"语音有差异","ready":"请在手表回复",
                               "expired":"等待已结束","incomplete":"未完成","error":"测试中断"}[state])
        status.set(msg)
        if state!="ready":
            button.configure(text="关闭")
    root.after(250,poll)


if __name__=="__main__":
    root=tk.Tk()
    root.title("Watch206 · 等待配对")
    root.geometry("+40+60")
    frame=ttk.Frame(root,padding=22)
    frame.pack()
    ttk.Label(frame,text="Paraformer 语音测试",font=("Microsoft YaHei UI",14,"bold")).pack(anchor="w")
    ttk.Label(frame,text=target,font=("Microsoft YaHei UI",19,"bold"),foreground="#09695e").pack(anchor="w",pady=9)
    status=tk.StringVar(value="请先在配对窗口连接 Wi-Fi。15 分钟内配对成功后，手表会收到一次测试问题。")
    ttk.Label(frame,textvariable=status,wraplength=360,font=("Microsoft YaHei UI",10)).pack(anchor="w")
    button=ttk.Button(frame,text="取消测试",command=root.destroy)
    button.pack(pady=(16,0))
    threading.Thread(target=worker,daemon=True).start()
    root.after(100,poll)
    root.mainloop()
