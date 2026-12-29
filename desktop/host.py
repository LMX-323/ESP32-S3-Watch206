"""Windows lifecycle and broker material. No system service or firewall changes."""
import ctypes as c
import datetime as dt
import ipaddress
import json
import os
from pathlib import Path
import secrets
import subprocess as sp
import msvcrt

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec

HOME = Path(__file__).resolve().parent
DATA = HOME/"private"
LAB = HOME.parent/"lab"
BIN = LAB/"broker"
LOCK = DATA/"instance.lock"
CONTROL = DATA/"control.bin"
BIND = DATA/"thread.bin"
PROFILE = DATA/"lan.bin"
LOOP = "127.0.0.1"
DEVICE = "demo01"
kernel = c.WinDLL("kernel32",use_last_error=True)
crypto = c.WinDLL("crypt32",use_last_error=True)
P = c.c_void_p


class Blob(c.Structure):
    _fields_ = [("size",c.c_uint32),("data",P)]


def protect(buf, decode=False):
    src = Blob(len(buf), c.cast(c.c_char_p(buf), P))
    out = Blob()
    fn = crypto.CryptUnprotectData if decode else crypto.CryptProtectData
    if not fn(c.byref(src),None,None,None,None,1,c.byref(out)):
        raise c.WinError(c.get_last_error())
    try:
        return c.string_at(out.data, out.size)
    finally:
        kernel.LocalFree(P(out.data))


def save(path, obj):
    tmp = path.with_suffix("."+secrets.token_hex(6))
    tmp.write_bytes(protect(json.dumps(obj).encode()))
    os.replace(tmp,path)


def load(path):
    return json.loads(protect(path.read_bytes(),True))


def private_dir():
    DATA.mkdir(exist_ok=True)
    if DATA.is_symlink() or DATA.is_junction():
        raise ValueError("private directory must be local")
    # Protected DACL, this process's user and LocalSystem only.
    adv = c.WinDLL("advapi32",use_last_error=True)
    token = P()
    if not adv.OpenProcessToken(P(-1),8,c.byref(token)):
        raise c.WinError(c.get_last_error())
    descriptor = P()
    sid = c.c_wchar_p()
    try:
        buf = c.create_string_buffer(4096)
        if not adv.GetTokenInformation(token,1,buf,len(buf),c.byref(c.c_ulong())):
            raise c.WinError(c.get_last_error())
        if not adv.ConvertSidToStringSidW(P.from_buffer(buf),c.byref(sid)):
            raise c.WinError(c.get_last_error())
        acl = f"D:P(A;OICI;FA;;;{sid.value})(A;OICI;FA;;;SY)"
        if not adv.ConvertStringSecurityDescriptorToSecurityDescriptorW(acl,1,c.byref(descriptor),None):
            raise c.WinError(c.get_last_error())
        if not adv.SetFileSecurityW(str(DATA),0x80000004,descriptor):
            raise c.WinError(c.get_last_error())
    finally:
        kernel.CloseHandle(token)
        if descriptor:
            kernel.LocalFree(descriptor)
        if sid:
            kernel.LocalFree(sid)


def job():
    # This process holds the only handle. Closing the host also ends its children.
    kernel.CreateJobObjectW.restype = P
    handle = P(kernel.CreateJobObjectW(None,None))
    info = c.create_string_buffer(144 if c.sizeof(P)==8 else 112)
    c.c_uint32.from_buffer(info,16).value = 0x2000  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    if not handle or not kernel.SetInformationJobObject(handle,9,info,len(info)):
        raise c.WinError(c.get_last_error())
    if not kernel.AssignProcessToJobObject(handle,P(-1)):
        raise c.WinError(c.get_last_error())


def lock():
    f = LOCK.open("a+b")
    f.seek(0)
    try:
        msvcrt.locking(f.fileno(),msvcrt.LK_NBLCK,1)
    except OSError:
        f.close()
        raise RuntimeError("already running")
    return f


def running():
    if not LOCK.exists():
        return False
    try:
        lock().close()
        return False
    except RuntimeError:
        return True


def credentials(ip):
    addr = ipaddress.IPv4Address(ip)
    if ip != LOOP and not any(addr in ipaddress.ip_network(n) for n in
                              ("10.0.0.0/8","172.16.0.0/12","192.168.0.0/16")):
        raise ValueError("private IPv4 required")
    key = ec.generate_private_key(ec.SECP256R1())
    name = x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME,"Watch206 local")])
    now = dt.datetime.now(dt.timezone.utc)
    # Issue just this server certificate. No issuing private key is exported.
    issuer = ec.generate_private_key(ec.SECP256R1())
    root = x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME,"Watch206 LAN " + ip)])
    def builder(subject, key, days):
        return (x509.CertificateBuilder().subject_name(subject).issuer_name(root)
                .public_key(key.public_key()).serial_number(x509.random_serial_number())
                .not_valid_before(now-dt.timedelta(minutes=10)).not_valid_after(now+dt.timedelta(days=days))
                .add_extension(x509.SubjectKeyIdentifier.from_public_key(key.public_key()),False)
                .add_extension(x509.AuthorityKeyIdentifier.from_issuer_public_key(issuer.public_key()),False))
    ca=(builder(root,issuer,370)
        .add_extension(x509.BasicConstraints(ca=True,path_length=0),True)
        .add_extension(x509.KeyUsage(False,False,False,False,False,True,True,False,False),True)
        .sign(issuer,hashes.SHA256()))
    cert=(builder(name,key,365)
          .add_extension(x509.BasicConstraints(ca=False,path_length=None),True)
          .add_extension(x509.KeyUsage(True,False,False,False,False,False,False,False,False),True)
          .add_extension(x509.ExtendedKeyUsage([x509.oid.ExtendedKeyUsageOID.SERVER_AUTH]),False)
          .add_extension(x509.SubjectAlternativeName([x509.IPAddress(ipaddress.ip_address(x))
                                                     for x in {ip,LOOP}]),False)
          .sign(issuer,hashes.SHA256()))
    pem = serialization.Encoding.PEM
    return dict(ip=ip, ca=ca.public_bytes(pem).decode(), cert=cert.public_bytes(pem).decode(),
                key=key.private_bytes(pem,serialization.PrivateFormat.PKCS8,
                                      serialization.NoEncryption()).decode(),
                password=secrets.token_urlsafe(28))


def provision(ip):
    if ip == LOOP:
        raise ValueError("use a LAN IP")
    with lock():
        if PROFILE.exists():
            cfg = load(PROFILE)
            if cfg["ip"] != ip:
                raise ValueError("existing LAN profile has another IP")
        else:
            cfg = credentials(ip)
            save(PROFILE,cfg)
        ca=x509.load_pem_x509_certificate(cfg["ca"].encode())
        (HOME/"Watch206-LAN.cer").write_bytes(ca.public_bytes(serialization.Encoding.DER))
        (HOME/"Watch206-LAN.pem").write_bytes(cfg["ca"].encode())


def export_profile():
    # Explicit opt-in for private builds. Never copy the broker's signing key.
    with lock():
        cfg=load(PROFILE)
        with (DATA/"private_profile.h").open("x",encoding="ascii") as f:
            for field,value in dict(DEVICE=DEVICE, HOST=cfg["ip"], USERNAME="watch",
                                    PASSWORD=cfg["password"], CA_PEM=cfg["ca"]).items():
                f.write(f"#define MQ_{field} {json.dumps(value)}\n")


def broker_config(root,cfg,port,secret):
    (root/"trust.pem").write_text(cfg["ca"],encoding="ascii")
    (root/"cert.pem").write_text(cfg["cert"],encoding="ascii")
    (root/"key.pem").write_text(cfg["key"],encoding="ascii")
    (root/"pw").write_text(f'pc:{secret}\nwatch:{cfg["password"]}\n',encoding="ascii")
    sp.run([BIN/"mosquitto_passwd.exe","-U","pw"],cwd=root,capture_output=True,
           timeout=8,check=True,creationflags=sp.CREATE_NO_WINDOW)
    topics = ("down/weather","down/codex","down/message","up/ack","up/reply")
    with (root/"acl").open("w",encoding="ascii") as f:
        for user in ("pc","watch"):
            f.write("user "+user+"\n")
            for item in topics:
                # Phone-only LAN profiles publish replies only. Direct stations also ACK snapshots.
                if user=="watch" and item=="up/ack" and cfg["ip"]!=LOOP and not (DATA/"private_profile.h").is_file():
                    continue
                action = "write" if (user=="pc")==item.startswith("down") else "read"
                f.write(f"topic {action} watch206/v1/{DEVICE}/{item}\n")
    log = "stderr" if os.environ.get("WATCH206_DIAG")=="1" else "none"
    (root/"mosq.conf").write_text(f"""listener {port} {cfg['ip']}
allow_anonymous false
persistence false
certfile cert.pem
keyfile key.pem
tls_version tlsv1.2
max_packet_size 1024
message_size_limit 512
password_file pw
acl_file acl
log_dest {log}
log_type error
log_type warning
log_type notice
log_type information
connection_messages true
""",encoding="ascii")
    return sp.Popen([BIN/"mosquitto.exe","-c","mosq.conf"],cwd=root,
                    stdin=sp.DEVNULL,stdout=sp.DEVNULL,stderr=(root/"events.log").open("wb") if log=="stderr" else sp.DEVNULL,
                    creationflags=sp.CREATE_NO_WINDOW)
