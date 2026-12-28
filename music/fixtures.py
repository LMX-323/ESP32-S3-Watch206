"""Write synthetic, non-musical signals to a NEW offline card image only."""
import math, struct, sys, wave
from pathlib import Path
import lameenc
root=Path(sys.argv[1])
root.mkdir(exist_ok=False)
music=root/"Music"
music.mkdir()
def samples(rate, seconds, channels):
    return b"".join(struct.pack("<h",int(2600*math.sin(2*math.pi*997*i/rate)))*channels
                    for i in range(rate*seconds))
def wav(path, hz, seconds, channels=1):
    with wave.open(str(path),'wb') as out:
        out.setparams((channels,2,hz,0,'NONE',''))
        out.writeframes(samples(hz,seconds,channels))
def mp3(path,hz,seconds,channels):
    encoder=lameenc.Encoder()
    encoder.set_bit_rate(128)
    encoder.set_in_sample_rate(hz)
    encoder.set_channels(channels)
    encoder.set_quality(2)
    path.write_bytes(encoder.encode(samples(hz,seconds,channels))+encoder.flush())
mp3(music/'01 立体声测试.MP3',44100,12,2)
# A self-contained ID3v2.3 fixture. No downloaded recordings.
def frame(tag,payload):
    return tag+struct.pack(">I",len(payload))+bytes(2)+payload
jpg=Path('music/demo-cover.jpg').read_bytes()
title=frame(b'TIT2',b'\x01'+'暮色航线'.encode('utf-16'))
artist=frame(b'TPE1',b'\x03'+'声学测试'.encode())
apic=frame(b'APIC',b'\0image/jpeg\0\x03\0'+jpg)
tag=title+artist+apic
mp=music/'01 立体声测试.MP3'
mp.write_bytes(b'ID3\x03\0\0'+bytes((len(tag)>>shift)&127 for shift in [21,14,7,0])+tag+mp.read_bytes())
wav(music/'02 单声道测试.wav',16000,9)
(music/'02 单声道测试.jpg').write_bytes(jpg)
(music/'03 长文件名与中文显示边界测试 123456789.png').write_bytes(b'\x89PNG\r\n\x1a\nbad')

wav(music/'03 长文件名与中文显示边界测试 123456789.wav',48000,2,2)
(music/'04 损坏样本.mp3').write_bytes(bytes(140000))
wav(music/'05 采样率异常.wav',17777,1)
(music/'06 无效文件.wav').write_bytes(b'RIFF')
album=music/'录音'
album.mkdir()
(album/'folder.jpg').write_bytes(jpg)
mp3(album/'07 单声道.mp3',22050,2,1)
wav(root/'Z.WAV',8000,1)
(root/'skip.flac').write_bytes(b'ignored')
(root/'.hidden.mp3').write_bytes(b'ignored')
assert (root/'Z.WAV').read_bytes()[:4]==b'RIFF'
# A long, untagged VBR test exercises sparse-table thinning. Keep it outside
# the simulated card so it never appears in the portable demo.
vbr=lameenc.Encoder()
vbr.set_in_sample_rate(44100)
vbr.set_channels(1)
vbr.set_vbr(lameenc.VBR_MTRH)
vbr.set_vbr_quality(5)
block=samples(44100,1,1)
with (root.parent/'long-vbr.mp3').open('wb') as f:
    for i in range(440):
        f.write(vbr.encode(block if i%4 else bytes(len(block))))
    f.write(vbr.flush())
print('Synthetic TF fixture verified')
