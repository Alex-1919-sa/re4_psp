#!/usr/bin/env python3
"""ask the local model (192.168.178.245:9931): lm.py "question" [image ...] ; images are downscaled to 480 wide JPEG.
Needs the sandbox off. Prints the answer."""
import base64, io, json, sys, urllib.request

def img(p):
    try:
        from PIL import Image
        im = Image.open(p).convert("RGB")
        if im.width > 480:
            im = im.resize((480, im.height * 480 // im.width))
        b = io.BytesIO(); im.save(b, "JPEG", quality=85); data = b.getvalue()
    except ImportError:
        data = open(p, "rb").read()
    return {"type": "image_url", "image_url": {"url": "data:image/jpeg;base64," + base64.b64encode(data).decode()}}

q, ims = sys.argv[1], sys.argv[2:]
body = {"model": "x", "max_tokens": 800, "chat_template_kwargs": {"enable_thinking": False},
        "messages": [{"role": "user", "content": [{"type": "text", "text": q}] + [img(p) for p in ims]}]}
r = urllib.request.urlopen(urllib.request.Request("http://192.168.178.245:9931/v1/chat/completions",
                           json.dumps(body).encode(), {"Content-Type": "application/json"}), timeout=600)
print(json.load(r, strict=False)["choices"][0]["message"]["content"])
