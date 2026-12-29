"""Windows controller and entirely local rehearsal."""
from pathlib import Path
from queue import Empty, Queue
import sys
from threading import Event, Thread
import tkinter as tk
from tkinter import messagebox, ttk

sys.path.insert(0, str(Path(__file__).resolve().parent))
import relay

MODES = ("电脑演练", "手表演练", "微信只读", "微信回复")
INK, GREEN, PALE = "#192c38", "#087058", "#eef4f4"


class Panel:
    def __init__(self, root):
        self.root = root
        root.title("Watch206   /   微信中转")
        root.configure(bg=PALE)
        root.resizable(False, False)
        root.option_add("*Font", ("Microsoft YaHei UI", 10))
        self.events = Queue()
        self.stop = Event()
        self.running = False
        self.mode = tk.IntVar()
        self.wait = tk.BooleanVar()
        self.title = tk.StringVar()
        self.state = tk.StringVar(value="电脑演练只使用虚构消息，无需连接微信或手表。")
        top = tk.Frame(root, bg=INK, padx=24, pady=16)
        top.pack(fill="x")
        self.label(top,"WATCH  206     /     微信中转",16,"white").pack(side="left")
        self.label(top,"MCP2    ·    单次会话",9,"#a5daca").pack(side="right")
        main = tk.Frame(root,bg=PALE,padx=24,pady=18)
        main.pack()
        self.radios = []
        for i, name in enumerate(MODES):
            r = tk.Radiobutton(main,text=name,variable=self.mode,value=i,command=self.reset,
                indicatoron=False,width=13,pady=7,bd=0,fg=INK,bg="white",selectcolor="#a4e6d1")
            r.grid(row=0,column=i,sticky="ew",padx=2)
            self.radios.append(r)
        line = tk.Frame(main,bg=PALE)
        line.grid(row=1,columnspan=4,sticky="ew",pady=(15,5))
        self.label(line,"独立窗口标题").pack(side="left")
        self.entry = ttk.Entry(line,textvariable=self.title,width=22)
        self.entry.pack(side="left",padx=9)
        self.later = ttk.Checkbutton(line,text="等待下一条文字",variable=self.wait)
        self.later.pack(side="right")
        self.note = self.label(main,"",9,"#476171")
        self.note.grid(row=2,columnspan=4,sticky="w",pady=(0,12))
        self.card = tk.Frame(main,bg="white",height=225)
        self.card.grid(row=3,columnspan=4,sticky="ew")
        self.card.pack_propagate(False)
        self.label(main,"",10,GREEN,textvariable=self.state,wraplength=455,height=3).grid(
            row=4,columnspan=4,sticky="w")
        self.start = self.button(main,"开始演练",self.launch)
        self.start.grid(row=5,columnspan=3,sticky="ew",padx=(0,7))
        self.cancel = self.button(main,"停止",self.halt,False)
        self.cancel.grid(row=5,column=3,sticky="ew")
        self.reset()
        self.drain()

    def label(self, parent, text, size=10, color=INK, **options):
        return tk.Label(parent,text=text,font=("Microsoft YaHei UI",size),fg=color,
                        bg=parent["bg"],justify="left",anchor="w",**options)

    def button(self, parent, text, action, primary=True):
        return tk.Button(parent,text=text,command=action,bd=0,pady=8,cursor="hand2",
                         bg=GREEN if primary else "#dce9e8",fg="white" if primary else INK)

    def clear(self):
        for w in self.card.winfo_children():
            w.destroy()

    def reset(self):
        i = self.mode.get()
        self.clear()
        self.note.config(text=("模拟手表操作，所有内容仅在本机显示。" if not i else
            "仅用于可信局域网。手表卡片的文字通过明文 HTTP 传输。"))
        self.state.set(("使用虚构消息，不连接微信或手表。","只向已配对手表发送虚构消息。",
            "只查看和预览，不操作微信输入框。","仅处理一次，手表最终确认后尝试发送。")[i])
        self.label(self.card,MODES[i],14,GREEN).pack(anchor="w",padx=20,pady=(22,12))
        guide = ("点击下方按钮体验一条模拟消息。\n选择快捷回复，或输入自定义内容，再核对回复。"
                 if not i else "配对后点击下方按钮，在手表上选择并核对回复。\n演练不会打开微信。"
                 if i==1 else "双击微信聊天，打开独立窗口并停留在底部。\n输入完整窗口标题。默认读取末条文字，也可能是自己发的。\n请勿同时编辑草稿、引用消息或切换账号。")
        self.label(self.card,guide,10,wraplength=422).pack(anchor="w",padx=20)
        if i >= 2:
            self.probe = self.button(self.card,"  只在电脑检测微信窗口  ",self.diagnose,False)
            self.probe.pack(anchor="w",padx=20,pady=10)
        self.start.config(text=("开始演练","发送测试卡片","只读预览一次","发起一次回复")[i])
        self.controls(False)

    def controls(self, busy):
        self.running = busy
        for w in self.radios + [self.start]:
            w.config(state="disabled" if busy else "normal")
        for w in [self.entry, self.later]:
            w.config(state="normal" if not busy and self.mode.get() >= 2 else "disabled")
        self.cancel.config(state="normal" if busy else "disabled")
        if self.mode.get() >= 2:
            self.probe.config(state="disabled" if busy else "normal")

    def diagnose(self):
        name = self.title.get()
        self.controls(True)
        self.cancel.config(state="disabled")
        self.state.set("正在检查微信窗口，消息不会传到手表…")
        def worker():
            try:
                result = relay.diagnose(name)
            except relay.Blocked as err:
                result = str(err)
            except Exception:
                result = "检测失败。"
            self.events.put(("done",result))
        Thread(target=worker,daemon=True).start()

    def launch(self):
        if self.running:
            return
        i = self.mode.get()
        name = self.title.get() if i >= 2 else "小林"
        later = self.wait.get()
        if i >= 2:
            if not relay.readable(name,32):
                self.state.set(relay.ERRORS["title"])
                return
            notice = f"将「{name}」的末条文字预览通过局域网明文传到手表。"
            if i == 3:
                notice += "\n\n手表点“发送微信”将尝试向该窗口真实发送一条消息。请核对对象并确保输入框没有草稿或附件。"
            if not messagebox.askokcancel(MODES[i],notice,default="cancel",parent=self.root):
                return
        self.stop = Event()
        self.controls(True)
        self.state.set("正在连接…" if i else "准备演练…")
        def worker():
            try:
                result = relay.run(name,self.stop,lambda s:self.events.put(("state",s)),
                    demo=i<2, live=i==3, wait=later, ask=self.simulate if i==0 else relay.watch)
            except relay.Blocked as err:
                result = str(err)
            except Exception:
                result = "操作异常，已停止。请核对微信窗口，程序不会重试。"
            self.events.put(("done",result))
        Thread(target=worker,daemon=True).start()

    def halt(self):
        self.stop.set()
        self.cancel.config(state="disabled")
        self.state.set("正在停止，已发出的手表卡片会在超时后关闭。已提交的操作无法撤回。")

    def simulate(self, name, args):
        answers = Queue()
        self.events.put(("card",(args,answers)))
        for _ in range(450):
            if self.stop.is_set():
                break
            try:
                return answers.get(timeout=.1)
            except Empty:
                pass
        return {"status":"timeout"}

    def show(self,args,answers):
        self.clear()
        self.label(self.card,args["message"],11,wraplength=425).pack(anchor="w",padx=18,pady=12)
        bar = tk.Frame(self.card,bg="white")
        bar.pack(side="bottom",fill="x",padx=12,pady=14)
        def answer(**values):
            self.clear()
            answers.put({"status":"answered",**values})
        if "buttons" in args:
            for idx, btn in enumerate(args["buttons"]):
                self.button(bar,btn,lambda i=idx,b=btn:answer(index=i,button=b),btn not in ("忽略","取消")).pack(
                    side="left",expand=True,fill="x",padx=4)
        else:
            box = ttk.Entry(self.card,width=42)
            box.pack(pady=6)
            box.focus_set()
            self.button(bar,"核对文字",lambda:answer(text=box.get())).pack(fill="x")

    def drain(self):
        while not self.events.empty():
            op, value = self.events.get()
            if op == "card":
                self.show(*value)
            elif op == "done":
                self.reset()
                self.state.set(value)
            else:
                self.state.set(value)
        self.root.after(50,self.drain)


if __name__=="__main__":
    root = tk.Tk()
    Panel(root)
    root.mainloop()
