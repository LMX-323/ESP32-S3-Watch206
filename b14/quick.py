"""Local discovery for a user-requested, single measurement session."""
import hmac
import secrets
import socket
import time
from pathlib import Path
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import ec
from lan import address


HINT=Path(__file__).resolve().parents[1]/'private'/'B14'/'last-watch-ip.txt'

def last_watch():
    try:return address(HINT.read_text(encoding='ascii'))
    except (OSError,ValueError):return None

def remember_watch(host):
    # The address is only a routing hint. Never persist credentials.
    try:
        host=address(host)
        if host!=last_watch():
            HINT.parent.mkdir(parents=True,exist_ok=True)
            HINT.write_text(host,encoding='ascii')
    except (OSError,ValueError):pass

def make_request():
    private=ec.generate_private_key(ec.SECP256R1())
    public=private.public_key().public_bytes(serialization.Encoding.X962,
                                              serialization.PublicFormat.UncompressedPoint)
    return private,b'P206'+secrets.token_bytes(8)+public


def derive(private,request,reply):
    if len(reply)!=77 or reply[:12]!=b'W206'+request[4:12] or reply[12]!=4:
        raise ValueError('发现应答不匹配')
    public=ec.EllipticCurvePublicKey.from_encoded_point(ec.SECP256R1(),reply[12:])
    shared=private.exchange(ec.ECDH(),public)
    material=hmac.digest(shared,request+reply,'sha256')
    code=1+int.from_bytes(material[-4:],'big')%99999999
    return material[:16],f'{code:08d}',b'Y206'+material[16:28]


def discover(stop,notify):
    private,query=make_request()
    deadline=time.monotonic()+60
    preferred=last_watch()
    broadcast='255.255.255.255'
    targets=(preferred,preferred,broadcast) if preferred else (broadcast,)
    sent=0
    next_send=0
    selected=None
    with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock:
        sock.setsockopt(socket.SOL_SOCKET,socket.SO_BROADCAST,1)
        sock.settimeout(.2)
        sock.bind(('',0))
        while not stop.is_set() and time.monotonic()<deadline:
            now=time.monotonic()
            if not selected and now>=next_send:
                target=targets[sent%len(targets)]
                sent+=1
                try:sock.sendto(query,(target,20616))
                except OSError:
                    if len(targets)==1:raise
                    # A disabled virtual adapter must not break the WLAN path.
                    if sent%3==0:notify('route','广播不可用，仍在尝试上次的手表地址')
                next_send=now+.7
            try:data,src=sock.recvfrom(128)
            except ConnectionResetError:
                # Windows reports an ICMP port-unreachable until the Wi-Fi page opens.
                if not selected:notify('route','手表发现端口未开启，请保留 Wi-Fi 连接并关闭手动 LAN')
                continue
            except socket.timeout:continue
            if src[1]!=20616:continue
            if selected:
                if src==selected and hmac.compare_digest(data,accepted):
                    return src[0],key
                continue
            try:
                address(src[0])
                key,code,accepted=derive(private,query,data)
            except ValueError:continue
            selected=src
            deadline=now+30
            notify('confirm',code)
    if not stop.is_set():
        if selected:raise TimeoutError('已找到手表，但未收到确认。重新打开 Wi-Fi 设置页并再试一次。')
        raise TimeoutError('未找到手表。保持手表 Wi-Fi 页亮屏，若显示两行码请先关闭 LAN，再点一键测量。')
