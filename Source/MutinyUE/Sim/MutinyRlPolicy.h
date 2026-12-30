#pragma once

#include "CoreMinimal.h"
#include "Sim/MutinyCandidates.h"

// ---------------------------------------------------------------------------
// In-game inference for the trained candidate-scoring policy (exported by
// Tools/rl/export_policy.py). Pure float32 MLP forward pass, no autograd.
//   state_enc: 5760 -> 512 -> 256 (ReLU)
//   cand_enc:  40 -> 64 (ReLU)
//   head:      [256 + 64] -> 256 -> 1 logit
// ---------------------------------------------------------------------------

struct FMutinyRlPolicyNet
{
	int32 ObsDim = 0;
	int32 FeatDim = 0;
	int32 StateHidden = 0;
	int32 Emb = 0;
	int32 CandHidden = 0;

	TArray<float> StateW0, StateB0; // [StateHidden, ObsDim], [StateHidden]
	TArray<float> StateW1, StateB1; // [Emb, StateHidden], [Emb]
	TArray<float> CandW0, CandB0;   // [CandHidden, FeatDim], [CandHidden]
	TArray<float> HeadW0, HeadB0;   // [Emb, Emb + CandHidden], [Emb]
	TArray<float> HeadW1, HeadB1;   // [1, Emb], [1]
	TArray<float> ValueW, ValueB;   // [1, Emb], [1]

	bool bLoaded = false;
	FString LoadedPath;

	bool Load(const FString& Path);

	// Scores candidates against an observation; returns the argmax index.
	// OutScores (optional) receives NumCands logits.
	// Temperature > 0 samples from softmax(logits / Temperature) instead of argmax
	// (used as an easy/hard difficulty knob: larger = more random).
	int32 Select(const float* Obs, const TArray<FRlCandidate>& Cands, TArray<float>* OutScores = nullptr,
		float Temperature = 0.f) const;
};
