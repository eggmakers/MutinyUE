#include "Sim/MutinyRlPolicy.h"

#include "Sim/MutinyRlObs.h"

#include "Misc/FileHelper.h"

namespace
{
	const char RlPolicyMagic[8] = { 'M', 'U', 'T', 'R', 'L', 'P', '0', '1' };

	struct FByteReader
	{
		const uint8* Data = nullptr;
		int64 Size = 0;
		int64 Pos = 0;

		bool ReadRaw(void* Dst, int64 Count)
		{
			if (Pos + Count > Size) return false;
			FMemory::Memcpy(Dst, Data + Pos, Count);
			Pos += Count;
			return true;
		}

		bool ReadInts(int32* Dst, int32 Count) { return ReadRaw(Dst, static_cast<int64>(Count) * sizeof(int32)); }

		bool ReadFloats(TArray<float>& Dst, int64 Count)
		{
			if (Pos + Count * static_cast<int64>(sizeof(float)) > Size) return false;
			Dst.SetNumUninitialized(static_cast<int32>(Count));
			FMemory::Memcpy(Dst.GetData(), Data + Pos, Count * static_cast<int64>(sizeof(float)));
			Pos += Count * static_cast<int64>(sizeof(float));
			return true;
		}
	};

	inline float Dot(const float* A, const float* B, int32 Count)
	{
		float Sum = 0.f;
		for (int32 i = 0; i < Count; ++i) Sum += A[i] * B[i];
		return Sum;
	}
}

bool FMutinyRlPolicyNet::Load(const FString& Path)
{
	bLoaded = false;
	LoadedPath = Path;

	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path))
	{
		UE_LOG(LogTemp, Warning, TEXT("RL policy: failed to read %s"), *Path);
		return false;
	}
	if (Bytes.Num() < 8 || FMemory::Memcmp(Bytes.GetData(), RlPolicyMagic, 8) != 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("RL policy: %s is not a Mutiny RL policy file"), *Path);
		return false;
	}

	FByteReader R;
	R.Data = Bytes.GetData();
	R.Size = Bytes.Num();
	R.Pos = 8;

	int32 Dims[5] = { 0, 0, 0, 0, 0 };
	if (!R.ReadInts(Dims, 5))
	{
		UE_LOG(LogTemp, Warning, TEXT("RL policy: truncated header in %s"), *Path);
		return false;
	}
	ObsDim = Dims[0];
	FeatDim = Dims[1];
	StateHidden = Dims[2];
	Emb = Dims[3];
	CandHidden = Dims[4];
	if (ObsDim <= 0 || ObsDim > MutinyRlObs::ObsDim || FeatDim <= 0 || FeatDim > RLNumCandidateFeatures || StateHidden <= 0 || Emb <= 0 || CandHidden <= 0)
	{
		// ObsDim / FeatDim 允许比当前 Build 出来的小：旧权重只读前 ObsDim 个观察、前 FeatDim 个候选特征
		//（新特征一律追加在末尾），所以旧权重不需要重新导出即可继续使用。
		UE_LOG(LogTemp, Warning, TEXT("RL policy: unsupported dims obs=%d feat=%d hidden=%d emb=%d cand=%d"), ObsDim, FeatDim, StateHidden, Emb, CandHidden);
		return false;
	}

	const int64 HeadIn = static_cast<int64>(Emb) + CandHidden;
	const bool bOk =
		R.ReadFloats(StateW0, static_cast<int64>(StateHidden) * ObsDim) &&
		R.ReadFloats(StateB0, StateHidden) &&
		R.ReadFloats(StateW1, static_cast<int64>(Emb) * StateHidden) &&
		R.ReadFloats(StateB1, Emb) &&
		R.ReadFloats(CandW0, static_cast<int64>(CandHidden) * FeatDim) &&
		R.ReadFloats(CandB0, CandHidden) &&
		R.ReadFloats(HeadW0, static_cast<int64>(Emb) * HeadIn) &&
		R.ReadFloats(HeadB0, Emb) &&
		R.ReadFloats(HeadW1, Emb) &&
		R.ReadFloats(HeadB1, 1) &&
		R.ReadFloats(ValueW, Emb) &&
		R.ReadFloats(ValueB, 1);
	if (!bOk)
	{
		UE_LOG(LogTemp, Warning, TEXT("RL policy: truncated weights in %s"), *Path);
		return false;
	}

	bLoaded = true;
	UE_LOG(LogTemp, Log, TEXT("RL policy loaded: %s (obs=%d feat=%d hidden=%d emb=%d cand=%d)"), *Path, ObsDim, FeatDim, StateHidden, Emb, CandHidden);
	return true;
}

int32 FMutinyRlPolicyNet::Select(const float* Obs, const TArray<FRlCandidate>& Cands, TArray<float>* OutScores,
	float Temperature) const
{
	const int32 NumCands = Cands.Num();
	if (!bLoaded || NumCands <= 0 || Obs == nullptr) return -1;

	// The logit vector is always materialised (argmax / sampling both read it back).
	TArray<float> TempLogits;
	if (OutScores == nullptr)
	{
		TempLogits.SetNumUninitialized(NumCands);
		OutScores = &TempLogits;
	}

	TArray<float> S1, S2, CE, H;
	S1.SetNumUninitialized(StateHidden);
	S2.SetNumUninitialized(Emb);
	CE.SetNumUninitialized(CandHidden);
	H.SetNumUninitialized(Emb);
	TArray<float> HeadIn;
	HeadIn.SetNumUninitialized(Emb + CandHidden);

	for (int32 i = 0; i < StateHidden; ++i)
	{
		S1[i] = FMath::Max(0.f, StateB0[i] + Dot(StateW0.GetData() + static_cast<int64>(i) * ObsDim, Obs, ObsDim));
	}
	for (int32 i = 0; i < Emb; ++i)
	{
		S2[i] = FMath::Max(0.f, StateB1[i] + Dot(StateW1.GetData() + static_cast<int64>(i) * StateHidden, S1.GetData(), StateHidden));
	}
	FMemory::Memcpy(HeadIn.GetData(), S2.GetData(), sizeof(float) * Emb);

	const int32 HeadInDim = Emb + CandHidden;
	if (OutScores) OutScores->SetNumUninitialized(NumCands);

	for (int32 c = 0; c < NumCands; ++c)
	{
		const float* Feat = Cands[c].Feat;
		for (int32 j = 0; j < CandHidden; ++j)
		{
			CE[j] = FMath::Max(0.f, CandB0[j] + Dot(CandW0.GetData() + static_cast<int64>(j) * FeatDim, Feat, FeatDim));
		}
		FMemory::Memcpy(HeadIn.GetData() + Emb, CE.GetData(), sizeof(float) * CandHidden);

		for (int32 i = 0; i < Emb; ++i)
		{
			H[i] = FMath::Max(0.f, HeadB0[i] + Dot(HeadW0.GetData() + static_cast<int64>(i) * HeadInDim, HeadIn.GetData(), HeadInDim));
		}
		const float Logit = HeadB1[0] + Dot(HeadW1.GetData(), H.GetData(), Emb);
		if (OutScores) (*OutScores)[c] = Logit;
	}

	// Temperature == 0: deterministic argmax（标准强度）；> 0: softmax 采样（更容易被针对/更多变化）。
	if (Temperature > 0.f && NumCands > 1)
	{
		float MaxLogit = -1e30f;
		for (int32 c = 0; c < NumCands; ++c)
		{
			const float L = OutScores ? (*OutScores)[c] : 0.f;
			if (L > MaxLogit) MaxLogit = L;
		}
		TArray<float> Probs;
		Probs.SetNumUninitialized(NumCands);
		float Sum = 0.f;
		const float InvT = 1.f / Temperature;
		for (int32 c = 0; c < NumCands; ++c)
		{
			Probs[c] = FMath::Exp(((*OutScores)[c] - MaxLogit) * InvT);
			Sum += Probs[c];
		}
		const float R = FMath::FRand() * Sum;
		float Acc = 0.f;
		for (int32 c = 0; c < NumCands; ++c)
		{
			Acc += Probs[c];
			if (R <= Acc) return c;
		}
		return NumCands - 1;
	}

	int32 BestIdx = 0;
	float BestScore = -1e30f;
	for (int32 c = 0; c < NumCands; ++c)
	{
		const float L = OutScores ? (*OutScores)[c] : -1e30f;
		if (L > BestScore)
		{
			BestScore = L;
			BestIdx = c;
		}
	}
	return BestIdx;
}
