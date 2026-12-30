"""Export a trained CandidatePolicy checkpoint to the binary format read by
the in-game C++ RL AI (Source/MutinyUE/Sim/MutinyRlPolicy.cpp).

Usage (from Tools/rl):
    python export_policy.py --policy runs/ppo_v4/policy.pt --out ../../Content/RL/policy_v4.bin

Binary layout (little-endian):
    char[8]  "MUTRLP01"
    int32    obs_dim, feat_dim, state_hidden, emb, cand_hidden
    float32  tensors in this order (row-major, identical to PyTorch):
        state_enc.0.weight [state_hidden, obs_dim]
        state_enc.0.bias   [state_hidden]
        state_enc.2.weight [emb, state_hidden]
        state_enc.2.bias   [emb]
        cand_enc.0.weight  [cand_hidden, feat_dim]
        cand_enc.0.bias    [cand_hidden]
        head.0.weight      [emb, emb + cand_hidden]
        head.0.bias        [emb]
        head.2.weight      [1, emb]
        head.2.bias        [1]
        value_head.weight  [1, emb]
        value_head.bias    [1]
"""

import argparse
import os
import struct

import numpy as np
import torch

MAGIC = b"MUTRLP01"

TENSOR_ORDER = [
    "state_enc.0.weight",
    "state_enc.0.bias",
    "state_enc.2.weight",
    "state_enc.2.bias",
    "cand_enc.0.weight",
    "cand_enc.0.bias",
    "head.0.weight",
    "head.0.bias",
    "head.2.weight",
    "head.2.bias",
    "value_head.weight",
    "value_head.bias",
]


def export(policy_path, out_path):
    ck = torch.load(policy_path, map_location="cpu")
    arch = ck["arch"]
    sd = ck["state_dict"]

    dims = [arch["obs_dim"], arch["feat_dim"], arch["state_hidden"], arch["emb"], arch["cand_hidden"]]
    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    total = 0
    with open(out_path, "wb") as f:
        f.write(MAGIC)
        f.write(struct.pack("<5i", *dims))
        for name in TENSOR_ORDER:
            arr = sd[name].detach().cpu().numpy().astype("<f4")
            f.write(np.ascontiguousarray(arr).tobytes())
            total += arr.size
    size = os.path.getsize(out_path)
    print("exported %s (iter=%s)" % (out_path, ck.get("iter", "?")))
    print("  dims: obs=%d feat=%d state_hidden=%d emb=%d cand_hidden=%d" % tuple(dims))
    print("  %d float32 params, %.2f MB" % (total, size / 1024.0 / 1024.0))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--policy", default="runs/ppo_v4/policy.pt")
    ap.add_argument("--out", default="../../Content/RL/policy_v4.bin")
    args = ap.parse_args()
    export(args.policy, args.out)


if __name__ == "__main__":
    main()
