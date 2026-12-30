"""Candidate-scoring policy network (DeepSets / pointer style).

State encoder: obs (5760) -> 512 -> 256 embedding.
Candidate encoder: 44 features -> 64 embedding.
Score head: [state_emb, cand_emb] -> 256 -> 1 logit per candidate (masked softmax).
Value head: state_emb -> 1.

旧检查点（候选特征 40 维）会自动补零到当前维度（新增特征权重为 0，输出与原模型逐位一致）。
"""

import numpy as np
import torch
import torch.nn as nn

from .env import NUM_FEATURES, OBS_DIM


class CandidatePolicy(nn.Module):
    def __init__(self, obs_dim=OBS_DIM, feat_dim=NUM_FEATURES, state_hidden=512, emb=256, cand_hidden=64):
        super().__init__()
        self.obs_dim = obs_dim
        self.feat_dim = feat_dim
        self.state_hidden = state_hidden
        self.emb = emb
        self.cand_hidden = cand_hidden

        self.state_enc = nn.Sequential(
            nn.Linear(obs_dim, state_hidden),
            nn.ReLU(),
            nn.Linear(state_hidden, emb),
            nn.ReLU(),
        )
        self.cand_enc = nn.Sequential(
            nn.Linear(feat_dim, cand_hidden),
            nn.ReLU(),
        )
        self.head = nn.Sequential(
            nn.Linear(emb + cand_hidden, emb),
            nn.ReLU(),
            nn.Linear(emb, 1),
        )
        self.value_head = nn.Linear(emb, 1)

    def arch(self):
        return dict(
            obs_dim=self.obs_dim,
            feat_dim=self.feat_dim,
            state_hidden=self.state_hidden,
            emb=self.emb,
            cand_hidden=self.cand_hidden,
        )

    def pad_feat_dim(self, feat_dim):
        """把候选特征维度补零到 feat_dim（旧模型行为逐位不变）。"""
        if feat_dim == self.feat_dim:
            return self
        if feat_dim < self.feat_dim:
            raise ValueError("cannot shrink feat_dim %d -> %d" % (self.feat_dim, feat_dim))
        old = self.cand_enc[0]
        new = nn.Linear(feat_dim, old.out_features)
        with torch.no_grad():
            new.weight.zero_()
            new.weight[:, :old.in_features] = old.weight
            new.bias.copy_(old.bias)
        self.cand_enc[0] = new
        self.feat_dim = feat_dim
        return self

    def pad_obs_dim(self, obs_dim):
        """把观察维度补零到 obs_dim（旧模型行为逐位不变）。"""
        if obs_dim == self.obs_dim:
            return self
        if obs_dim < self.obs_dim:
            raise ValueError("cannot shrink obs_dim %d -> %d" % (self.obs_dim, obs_dim))
        old = self.state_enc[0]
        new = nn.Linear(obs_dim, old.out_features)
        with torch.no_grad():
            new.weight.zero_()
            new.weight[:, :old.in_features] = old.weight
            new.bias.copy_(old.bias)
        self.state_enc[0] = new
        self.obs_dim = obs_dim
        return self

    def forward(self, obs, feats, mask):
        """obs [B,D] float, feats [B,N,F] float, mask [B,N] bool (True = valid candidate)."""
        s = self.state_enc(obs)                                   # [B, emb]
        c = self.cand_enc(feats)                                  # [B, N, cand_hidden]
        n = c.size(1)
        s_exp = s.unsqueeze(1).expand(-1, n, -1)
        logits = self.head(torch.cat([s_exp, c], dim=-1)).squeeze(-1)  # [B, N]
        mask = mask.bool()
        logits = logits.masked_fill(~mask, -1e9)
        v = self.value_head(s).squeeze(-1)                        # [B]
        return logits, v

    @torch.no_grad()
    def act(self, obs, feats, deterministic=False):
        """Single-decision inference. obs [D], feats [N,F]."""
        device = next(self.parameters()).device
        obs_t = torch.as_tensor(obs, dtype=torch.float32, device=device).unsqueeze(0)
        feats_t = torch.as_tensor(feats, dtype=torch.float32, device=device).unsqueeze(0)
        mask_t = torch.ones((1, feats.shape[0]), dtype=torch.bool, device=device)
        logits, v = self(obs_t, feats_t, mask_t)
        logits = logits[0]
        if deterministic:
            a = int(torch.argmax(logits).item())
            lp = float(torch.log_softmax(logits, dim=-1)[a].item())
        else:
            dist = torch.distributions.Categorical(logits=logits)
            a_t = dist.sample()
            a = int(a_t.item())
            lp = float(dist.log_prob(a_t).item())
        return a, lp, float(v[0].item())


def _pad_input_weights(arch, weights, key, arch_key, target):
    old = int(arch.get(arch_key, target))
    if old == target:
        return arch, weights
    w = weights[key]
    w = w.detach().cpu().numpy() if hasattr(w, "detach") else np.asarray(w)
    new_w = np.zeros((w.shape[0], target), dtype=w.dtype)
    new_w[:, :old] = w[:, :old]
    weights = dict(weights)
    weights[key] = new_w
    arch = dict(arch)
    arch[arch_key] = target
    return arch, weights


def make_policy(arch, weights=None, device="cpu"):
    """Build a policy from a checkpoint arch/state_dict.

    旧检查点（obs 5760 / feat 40）会自动零填充到当前维度：新特征权重为 0，输出与原模型逐位一致。
    """
    arch = dict(arch)
    for key, arch_key, target in (("cand_enc.0.weight", "feat_dim", NUM_FEATURES),
                                  ("state_enc.0.weight", "obs_dim", OBS_DIM)):
        if int(arch.get(arch_key, target)) != target:
            if weights is None:
                arch[arch_key] = target
            else:
                arch, weights = _pad_input_weights(arch, weights, key, arch_key, target)
    policy = CandidatePolicy(**arch)
    if weights is not None:
        policy.load_state_dict({k: torch.as_tensor(v) for k, v in weights.items()})
    policy.to(device)
    return policy
