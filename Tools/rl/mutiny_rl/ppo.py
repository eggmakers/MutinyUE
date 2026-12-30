"""PPO over candidate-scoring logits (masked categorical)."""

import numpy as np
import torch

from .env import NUM_FEATURES


def build_batch(episodes, feat_dim=None):
    """Flatten episodes into padded tensors."""
    if feat_dim is None:
        feat_dim = NUM_FEATURES
    obs = np.concatenate([e["obs"] for e in episodes], axis=0).astype(np.float32)
    acts = np.concatenate([e["acts"] for e in episodes], axis=0).astype(np.int64)
    logps = np.concatenate([e["logps"] for e in episodes], axis=0).astype(np.float32)
    adv = np.concatenate([e["adv"] for e in episodes], axis=0).astype(np.float32)
    ret = np.concatenate([e["ret"] for e in episodes], axis=0).astype(np.float32)
    feats = [f for e in episodes for f in e["feats"]]
    b = len(feats)
    n_max = max(f.shape[0] for f in feats)
    feats_p = np.zeros((b, n_max, feat_dim), dtype=np.float32)
    mask = np.zeros((b, n_max), dtype=bool)
    for i, f in enumerate(feats):
        n = f.shape[0]
        feats_p[i, :n] = f
        mask[i, :n] = True
    return dict(
        obs=obs, feats=feats_p, mask=mask, acts=acts, old_logps=logps,
        adv=adv, ret=ret, num_candidates=np.sum(mask, axis=1),
    )


def ppo_update(policy, optimizer, batch, device="cpu", epochs=4, minibatch=512,
               clip=0.2, ent_coef=0.01, vf_coef=0.5, max_grad_norm=0.5):
    obs_t = torch.as_tensor(batch["obs"], device=device)
    feats_t = torch.as_tensor(batch["feats"], device=device)
    mask_t = torch.as_tensor(batch["mask"], device=device)
    acts_t = torch.as_tensor(batch["acts"], device=device)
    old_logp_t = torch.as_tensor(batch["old_logps"], device=device)
    adv_t = torch.as_tensor(batch["adv"], device=device)
    ret_t = torch.as_tensor(batch["ret"], device=device)

    b = obs_t.shape[0]
    adv_t = (adv_t - adv_t.mean()) / (adv_t.std() + 1e-8)

    stats = {}
    for _ in range(epochs):
        perm = torch.randperm(b, device=device)
        for start in range(0, b, minibatch):
            idx = perm[start:start + minibatch]
            logits, v = policy(obs_t[idx], feats_t[idx], mask_t[idx])
            logp_all = torch.log_softmax(logits, dim=-1)
            logp = logp_all.gather(1, acts_t[idx].unsqueeze(1)).squeeze(1)
            probs = logp_all.exp()
            entropy = -(probs * logp_all).sum(-1)

            ratio = torch.exp(logp - old_logp_t[idx])
            adv_mb = adv_t[idx]
            surr1 = ratio * adv_mb
            surr2 = torch.clamp(ratio, 1.0 - clip, 1.0 + clip) * adv_mb
            policy_loss = -torch.min(surr1, surr2).mean()
            value_loss = ((v - ret_t[idx]) ** 2).mean()
            loss = policy_loss + vf_coef * value_loss - ent_coef * entropy.mean()

            optimizer.zero_grad(set_to_none=True)
            loss.backward()
            torch.nn.utils.clip_grad_norm_(policy.parameters(), max_grad_norm)
            optimizer.step()

            stats["policy_loss"] = float(policy_loss.item())
            stats["value_loss"] = float(value_loss.item())
            stats["entropy"] = float(entropy.mean().item())
            stats["approx_kl"] = float((old_logp_t[idx] - logp).mean().item())
    return stats
