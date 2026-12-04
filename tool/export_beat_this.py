#!/usr/bin/env python3
"""Exports the Beat This! small beat tracker to ONNX for SideDeck's analyzer.

Beat This! (Foscarin, Schlüter, Widmer, ISMIR 2024; CPJKU, JKU Linz) is MIT
licensed, code and weights. This script makes assets/models/beat_this_small.onnx
from the official "small0" checkpoint and checks the export against PyTorch.

Setup (any Linux/WSL with Python 3.10+):
  python3 -m venv ~/bt-venv && . ~/bt-venv/bin/activate
  pip install torch torchaudio --index-url https://download.pytorch.org/whl/cpu
  pip install einops rotary-embedding-torch soxr numpy onnx onnxruntime onnxscript
  git clone https://github.com/CPJKU/beat_this

Run:
  python tool/export_beat_this.py --beat-this path/to/beat_this --out assets/models/beat_this_small.onnx

The model takes a log-mel spectrogram (1, frames, 128) at 50 frames per second
and returns beat and downbeat logits (1, frames). The frame count is dynamic;
SideDeck feeds chunks of up to 1500 frames, like the reference inference.
"""

import argparse
import sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--beat-this", required=True, help="checkout of github.com/CPJKU/beat_this")
    ap.add_argument("--checkpoint", default="small0")
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    sys.path.insert(0, args.beat_this)
    import numpy as np
    import onnxruntime as ort
    import torch
    from beat_this.inference import load_model

    model = load_model(args.checkpoint, "cpu").eval()

    class Logits(torch.nn.Module):
        def __init__(self, m):
            super().__init__()
            self.m = m

        def forward(self, spect):
            out = self.m(spect)
            return out["beat"], out["downbeat"]

    wrapped = Logits(model).eval()
    example = torch.randn(1, 1500, 128)
    torch.onnx.export(
        wrapped,
        (example,),
        args.out,
        input_names=["spect"],
        output_names=["beat", "downbeat"],
        dynamic_axes={"spect": {1: "frames"}, "beat": {1: "frames"}, "downbeat": {1: "frames"}},
        opset_version=17,
        dynamo=False,
    )

    # The export must match PyTorch, at the training length and a shorter one.
    sess = ort.InferenceSession(args.out, providers=["CPUExecutionProvider"])
    rng = np.random.default_rng(0)
    for frames in (1500, 733):
        x = rng.uniform(0.0, 4.0, size=(1, frames, 128)).astype(np.float32)
        with torch.inference_mode():
            want_b, want_d = wrapped(torch.from_numpy(x))
        got_b, got_d = sess.run(None, {"spect": x})
        err = max(
            float(np.abs(got_b - want_b.numpy()).max()),
            float(np.abs(got_d - want_d.numpy()).max()),
        )
        print(f"{frames} frames: max |onnx - torch| = {err:.2e}")
        if err > 1e-3:
            sys.exit("export does not match PyTorch")
    print("ok:", args.out)


if __name__ == "__main__":
    main()
