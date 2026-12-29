"""Optional Volcengine ASR for short Watch206 replies. No background capture."""
import base64
import http.client
import io
import json
import re
import uuid
import wave


class RecognitionError(OSError):
    pass


def recognize(pcm, key, timeout):
    if not isinstance(key, str) or not re.fullmatch(r"[!-~]{8,512}",key):
        raise RecognitionError("invalid key")
    if not 12800 <= len(pcm) <= 320000 or len(pcm)%2:
        raise RecognitionError("invalid PCM length")
    stream=io.BytesIO()
    with wave.open(stream,"wb") as wav:
        wav.setparams((1,2,16000,0,"NONE","not compressed"))
        wav.writeframes(pcm)
    headers={"X-Api-Key":key,"X-Api-Resource-Id":"volc.bigasr.auc_turbo",
             "X-Api-Request-Id":str(uuid.uuid4()),"X-Api-Sequence":"-1",
             "Content-Type":"application/json"}
    body={"user":{"uid":"watch206"},
          "audio":{"format":"wav","rate":16000,"bits":16,"channel":1,
                   "data":base64.b64encode(stream.getvalue()).decode("ascii")},
          "request":{"model_name":"bigmodel","enable_itn":True,"enable_punc":True}}
    conn=http.client.HTTPSConnection("openspeech.bytedance.com",timeout=timeout)
    try:
        conn.request("POST","/api/v3/auc/bigmodel/recognize/flash",
                     json.dumps(body).encode("ascii"),headers)
        response=conn.getresponse()
        if response.status in (401,403):
            raise RecognitionError("auth")
        if response.status!=200 or response.getheader("X-Api-Status-Code")!="20000000":
            raise RecognitionError("service")
        data=response.read(65537)
        if len(data)>65536:
            raise RecognitionError("oversize")
        text=json.loads(data)["result"]["text"]
        if not isinstance(text,str):
            raise RecognitionError("format")
        return " ".join(text.split())
    except (KeyError,TypeError,ValueError,http.client.HTTPException):
        raise RecognitionError("format") from None
    finally:
        conn.close()
