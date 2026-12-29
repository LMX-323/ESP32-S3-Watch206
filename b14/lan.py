"""Watch206 LAN1. No discovery, saved passwords or plaintext fallback."""
import hmac
import ipaddress
import secrets
import socket
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.exceptions import InvalidTag

LAN='同网 Wi-Fi'
NETWORKS=tuple(map(ipaddress.ip_network,('10.0.0.0/8','172.16.0.0/12','192.168.0.0/16')))

def address(text):
    try:ip=ipaddress.IPv4Address(text.strip())
    except ValueError:raise ValueError('请填写手表 Wi-Fi 页显示的 IPv4 地址') from None
    if not any(ip in network for network in NETWORKS):
        raise ValueError('只接受家庭或办公局域网的私有 IPv4 地址')
    return str(ip)

def pairing(text):
    try:key=bytes.fromhex(text.replace('-',''))
    except ValueError:key=b''
    if len(key)!=16:raise ValueError('请输入手表两行配对码，共 32 个十六进制字符')
    return key

def nonce(direction,seq):
    return direction+bytes(7)+seq.to_bytes(4,'big')

class LanLink:
    def __init__(self,host,key):
        self.sock=socket.create_connection((address(host),20615),timeout=3)
        try:
            challenge=self.read_exact(16)
            client=secrets.token_bytes(16)
            self.sock.sendall(client)
            self.aead=AESGCM(hmac.digest(key,challenge+client,'sha256'))
            self.tx=self.rx=0
        except Exception:
            self.close()
            raise

    def read_exact(self,n):
        data=bytearray()
        while len(data)<n:
            part=self.sock.recv(n-len(data))
            if not part:raise ConnectionError('同网连接关闭，请核对配对码或重新开启 LAN')
            data.extend(part)
        return bytes(data)

    def sendall(self,data):
        if not 1<=len(data)<=335:raise ValueError('命令长度异常')
        size=len(data).to_bytes(2,'big')
        packet=self.aead.encrypt(nonce(b'P',self.tx),data,size)
        self.tx+=1
        self.sock.sendall(size+packet)

    def readline(self,limit):
        header=self.read_exact(2)
        size=int.from_bytes(header,'big')
        if not 1<=size<=min(300,limit):raise ValueError('应答长度异常')
        try:
            data=self.aead.decrypt(nonce(b'W',self.rx),self.read_exact(size+16),header)
        except InvalidTag:
            raise ConnectionError('同网应答验证失败') from None
        self.rx+=1
        return data

    def close(self):
        self.sock.close()
