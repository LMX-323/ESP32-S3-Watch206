"""Serve only the public DER trust anchor, to the paired iPhone, for five minutes."""
from pathlib import Path
import hashlib, http.server, time, sys, threading, urllib.request
from cryptography import x509
from cryptography.hazmat.primitives import serialization
home=Path(__file__).resolve().parent
import ipaddress
sys.path.insert(0,str(home))
import host

def private_ip(value):
    ip=ipaddress.IPv4Address(value)
    if not any(ip in ipaddress.ip_network(n) for n in ("10.0.0.0/8","172.16.0.0/12","192.168.0.0/16")):
        raise ValueError("private LAN IPv4 required")
    return str(ip)

class OnlyPhone(http.server.HTTPServer):
    def verify_request(self, request, addr):
        request.settimeout(3)
        return addr[0]==self.phone
class Cert(http.server.BaseHTTPRequestHandler):
    def log_message(self,*args): pass
    def do_HEAD(self):
        if self.path != '/watch.cer':
            self.send_error(404)
            return False
        self.send_response(200)
        self.send_header('Content-Type','application/x-x509-ca-cert')
        self.send_header('Content-Length',str(len(body)))
        self.send_header('Cache-Control','no-store')
        self.end_headers()
        return True
    def do_GET(self):
        if self.do_HEAD():
            self.wfile.write(body)
            self.server.done=True
def serve(test):
    global body
    cfg=host.credentials(host.LOOP) if test else host.load(host.PROFILE)
    body=x509.load_pem_x509_certificate(cfg["ca"].encode()).public_bytes(serialization.Encoding.DER)
    fingerprint=hashlib.sha256(body).hexdigest().upper()
    bind=(host.LOOP,0) if test else (private_ip(cfg["ip"]),8899)
    phone=host.LOOP if test else private_ip(input("手机当前局域网 IPv4 > ").strip())
    with OnlyPhone(bind,Cert) as server:
        server.phone=phone
        server.timeout=.5
        server.done=False
        url='http://%s:%s/watch.cer'%server.server_address
        def run():
            end=time.monotonic()+(6 if test else 300)
            while not server.done and time.monotonic()<end: server.handle_request()
        if test:
            assert not server.verify_request(type('Mock',(),{'settimeout':lambda *args:None})(),('192.168.1.99',0))
            thread=threading.Thread(target=run,daemon=True)
            thread.start()
            client=urllib.request.build_opener(urllib.request.ProxyHandler({}))
            try: client.open(url+'/../private/lan.bin',timeout=2)
            except urllib.error.HTTPError as e: assert e.code==404
            else: raise AssertionError()
            with client.open(url,timeout=2) as response:
                assert response.read()==body
            thread.join(3)
            assert not thread.is_alive() and server.done
            print('PASS isolated certificate transfer, exact route, IP and auto-close')
        else:
            print(f'仅限手机 {phone}，下载完成或 5 分钟后自动关闭。按 Ctrl+C 提前关闭。')
            print('在 iPhone Safari 输入',url)
            print('信任前请核对证书 SHA-256',fingerprint,flush=True)
            run()
            print('证书已发送' if server.done else '已超时关闭')
if __name__=='__main__': serve(sys.argv[1:]==['--test'])
