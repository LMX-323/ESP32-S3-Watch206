"""Windows user launcher and stdio bridge. Only serve holds the broker job."""
import hashlib
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import time

ROOT = Path(__file__).resolve().parent
WHEEL = ROOT.parent/"lab/paho.whl"
if hashlib.sha256(WHEEL.read_bytes()).hexdigest() != "6db9ba9b34ed5bc6b6e3812718c7e06e2fd7444540df2455d2c51bd58808feee":
    raise RuntimeError("Paho wheel mismatch")
sys.path[:0] = [str(ROOT),str(WHEEL),str(ROOT.parent/"mcpwatch")]
import host as h
import sources
import bridge
from service import App,local_request


def status():
    if not h.running():
        return {"status":"stopped"}
    try:
        return local_request("status")
    except (OSError,EOFError):
        return {"status":"starting"}


def start(lan):
    h.private_dir()
    if h.running():
        current = status()
        if current.get("mode") and (current["mode"]=="lan") != lan:
            return {"status":"different_mode"}
        return current
    if lan and not h.PROFILE.exists():
        return {"status":"no_lan_profile"}
    cmd = [sys.executable,"-I","-B","-X","utf8",str(Path(__file__).resolve()),"serve"]
    if lan:
        cmd.append("lan")
    proc = sp.Popen(cmd,cwd=ROOT,stdin=sp.DEVNULL,stdout=sp.DEVNULL,stderr=sp.DEVNULL,
                    creationflags=sp.CREATE_NO_WINDOW)
    for _ in range(100):
        if proc.poll() is not None and not h.running():
            break
        current = status()
        if current["status"]=="ready":
            return current
        time.sleep(.15)
    return {"status":"start_failed"}


def stop():
    for _ in range(80):
        if not h.running():
            return {"status":"stopped"}
        try:
            local_request("stop")
            break
        except (OSError,EOFError):
            time.sleep(.1)
    for _ in range(80):
        if not h.running():
            return {"status":"stopped"}
        time.sleep(.1)
    return {"status":"stop_failed"}


def bind(value):
    value = "" if value.strip()=="-" else sources.select(value)
    if h.running():
        return local_request("bind",value=value)
    h.private_dir()
    with h.lock():
        return App().bind(value)


def message(name,args):
    if name not in ("notify","ask_text","ask_choice"):
        return {"status":"rejected"}
    if not h.running():
        return {"status":"offline"}
    try:
        return local_request("send",name=name,arguments=args)
    except (EOFError,OSError):
        return {"status":"offline"}


def stdio():
    # Distinct server, no status/ping overload and no permission handler.
    bridge.TOOLS = [t for t in bridge.TOOLS if t["name"] in ("notify","ask_text","ask_choice")]
    bridge.call = message
    for line in sys.stdin.buffer:
        try:
            if len(line)>8192:
                raise ValueError()
            req = json.loads(line)
            response = bridge.handle(req)
            if req.get("method")=="initialize" and response:
                response["result"]["serverInfo"]["name"]="watch206-mqtt"
        except Exception:
            response = {"jsonrpc":"2.0","id":None,"error":{"code":-32600,"message":"Invalid request"}}
        if response is not None:
            print(json.dumps(response),flush=True)


def interactive():
    kind = {"1":"notify","2":"ask_choice","3":"ask_text"}[input("1 通知   2 选择题   3 短文本回复\n请选择 > ").strip()]
    args = {"message":input("发给手表 > ")}
    if kind=="ask_choice":
        args["buttons"] = [s.strip() for s in input("1 到 4 个按钮，用 | 分隔 > ").split("|")]
    if kind=="notify":
        args.update(seconds=15,quiet=True)
    print("等待手表回应…")
    return message(kind,args)


def display(result):
    code = result["status"]
    words = {
        "ready":"PC 已启动", "stopped":"PC 已停止", "starting":"正在启动",
        "bound":"已绑定所选会话", "unbound":"已解除绑定", "busy":"已有问答，请稍后再试",
        "shown":"手表已显示", "timeout":"超时，无法确认手表是否收到", "offline":"PC 连接中断或尚未启动",
        "rejected":"请求未被接受，请检查输入、会话文件或手表回应",
        "exported":"已生成 desktop/private/private_profile.h，含密码，请勿分享。",
        "prepared":"已准备好手机证书和本机加密凭据。尚未启动局域网监听。",
        "different_mode":"请先用 02 停止当前模式，再切换启动方式。",
        "no_lan_profile":"尚未配置局域网，请先运行 06。",
        "start_failed":"启动失败，请检查依赖、网卡地址和端口。",
        "stop_failed":"尚未确认停止，请查看 03 状态。"}
    print(words.get(code,code))
    if code=="answered":
        print("手表回复",result.get("text",result.get("button","")))
    if "mode" not in result:
        return
    print("连接方式", "仅本机联调" if result["mode"]=="local" else "家庭局域网", "TLS",result["port"])
    weather = result["weather"]
    if weather:
        print("天气",str(weather["celsius"])+"°C",("","晴","云雾","降水")[weather["sky"]])
    if result["weatherFetch"]!="ok":
        print("正在获取天气" if result["weatherFetch"]=="pending" else "天气获取失败，5 分钟后重试")
    print("Codex",result["state"] if result["selected"] else "尚未绑定，请运行 04")
    age = result["watchAckAge"]
    print("手表回执", "本次尚未收到" if age is None else f"{age} 秒前")


def main(argv):
    op = argv[0]
    if op=="serve":
        App().run(argv[1:]==["lan"])
        return
    if op=="mcp":
        stdio()
        return
    if op=="start":
        result = start(argv[1:]==["lan"])
    elif op=="stop":
        result = stop()
    elif op=="status":
        result = status()
    elif op=="bind":
        result = bind(argv[1] if len(argv)>1 else input("粘贴本机 Codex 会话链接或 ID，输入 - 解除绑定 > "))
    elif op=="message":
        result = interactive()
    elif op=="send":
        req = json.loads(sys.stdin.buffer.readline(4097))
        result = message(req["name"],req["arguments"])
    elif op=="phone":
        if not sys.stdout.isatty() or not sys.stdin.isatty():
            raise ValueError("interactive console required")
        cfg=h.load(h.PROFILE)
        print("MQTT BLE Bridge   TLS 8883    Client ID: watch206-iphone")
        print("Broker:",cfg["ip"],"    Username: watch")
        print("Password:",cfg["password"])
        input("请勿分享屏幕或截图。抄好密码后按回车关闭。")
        return
    elif op=="export-profile":
        h.export_profile()
        result = {"status":"exported"}
    elif op=="provision":
        h.private_dir()
        h.provision(input("本机固定局域网 IPv4 > ").strip())
        result = {"status":"prepared"}
    else:
        raise ValueError()
    if sys.stdout.isatty() and not os.getenv("WATCH206_BATCH") and op!="send":
        display(result)
        if op in ("start","stop") and result["status"] in ("ready","stopped"):
            time.sleep(2)
    else:
        print(json.dumps(result,ensure_ascii=False),flush=True)
    if result["status"] in ("rejected","start_failed","stop_failed","no_lan_profile","offline","different_mode"):
        sys.exit(1)


if __name__=="__main__":
    try:
        main(sys.argv[1:])
    except KeyboardInterrupt:
        sys.exit(130)
    except Exception as e:
        if sys.stderr.isatty() and len(sys.argv)>1 and sys.argv[1] in ("bind","provision","message"):
            print({"bind":"请检查会话链接或 ID，须为本机可读取的会话。",
                   "provision":"请先停止程序，确认私网 IPv4 和已有配对文件。不会覆盖原文件。",
                   "message":"请检查选项和消息格式。"}[sys.argv[1]],file=sys.stderr)
        print(json.dumps({"status":"error","type":type(e).__name__}),file=sys.stderr)
        sys.exit(1)
