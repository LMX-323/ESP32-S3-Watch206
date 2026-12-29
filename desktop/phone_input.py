"""Local console only. No password in argv, clipboard, files or logs."""
import sys
from pathlib import Path
from reportlab.graphics.barcode import qrencoder as qr
def matrix(value):
    code=qr.QRCode(4,qr.QRErrorCorrectLevel.M)
    code.addData(qr.QR8bitByte(value))
    code.make()
    assert len(code.modules)==33
    return code.modules
def main():
    if sys.argv[1:]==['--test']:
        cells=matrix('ABCDabcd0123456789-_'*2)
        assert all(len(row)==33 and None not in row for row in cells)
        print('PASS synthetic QR matrix')
        return
    if not (sys.stdin.isatty() and sys.stdout.isatty()):
        raise SystemExit('Open from the local Windows desktop.')
    import tkinter as tk
    sys.path.insert(0,str(Path(__file__).resolve().parent))
    import host
    cells=matrix(host.load(host.PROFILE)['password'])
    window=tk.Tk()
    window.title('Watch206 | watch')
    window.resizable(False,False)
    tk.Label(window,text='仅供本人扫码，勿截图或分享。90 秒后自动关闭。',pady=12).pack()
    scale=10
    canvas=tk.Canvas(window,width=41*scale,height=41*scale,bg='white',highlightthickness=0)
    canvas.pack()
    for y,row in enumerate(cells,4):
        for x,black in enumerate(row,4):
            if black: canvas.create_rectangle(x*scale,y*scale,(x+1)*scale,(y+1)*scale,fill='black',outline='')
    tk.Label(window,text='相机识别后，仅复制文本至 Bridge 密码栏。勿点搜索。',pady=12).pack()
    window.bind('<Escape>',lambda event:window.destroy())
    window.after(90000,window.destroy)
    window.mainloop()
if __name__=='__main__':main()
