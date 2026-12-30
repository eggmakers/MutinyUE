// mini_ue: a minimal subset of Unreal Engine's CoreMinimal.h so that the game's
// pure-C++ simulation sources (Source/MutinyUE/Sim/*.cpp) can be compiled headless
// (MSVC + CMake) for reinforcement-learning training.
//
// Semantics that matter for determinism follow UE 5.9:
//  - FVector2D uses double components (FVector2D == TVector2<double> in UE5).
//  - FRandomStream uses the same LCG as UE (see Engine/Source/Runtime/Core/Public/Math/RandomStream.h).
//  - FMath float functions dispatch to the *f variants (expf/sqrtf/...).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <limits>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

// ---------------------------------------------------------------- basic types
typedef int8_t int8;
typedef int16_t int16;
typedef int32_t int32;
typedef int64_t int64;
typedef uint8_t uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef uint64_t uint64;
typedef wchar_t TCHAR;
typedef char ANSICHAR;

#ifndef TEXT
#define TEXT(x) L##x
#endif

#ifndef FORCEINLINE
#define FORCEINLINE inline
#endif
#ifndef FORCENOINLINE
#define FORCENOINLINE
#endif
#ifndef UE_NODISCARD
#define UE_NODISCARD
#endif

// No-op assertion/logging macros (the sim has no UE-side invariants we need headless).
#ifndef check
#define check(expr) ((void)0)
#endif
#ifndef checkf
#define checkf(expr, ...) ((void)0)
#endif
#ifndef verify
#define verify(expr) ((void)0)
#endif
#ifndef ensure
#define ensure(expr) ((void)0)
#endif
#ifndef ensureMsgf
#define ensureMsgf(expr, ...) ((void)0)
#endif
#ifndef UE_LOG
#define UE_LOG(category, verbosity, fmt, ...) ((void)0)
#endif

static constexpr float UE_SMALL_NUMBER = 1.e-8f;
static constexpr float UE_KINDA_SMALL_NUMBER = 1.e-4f;
static constexpr float PI = 3.1415926535897932f;

// ---------------------------------------------------------------- FMemory
struct FMemory
{
	static void Memzero(void* Dst, size_t Count) { std::memset(Dst, 0, Count); }
	static void Memcpy(void* Dst, const void* Src, size_t Count) { std::memcpy(Dst, Src, Count); }
	static void Memset(void* Dst, uint8 Value, size_t Count) { std::memset(Dst, Value, Count); }
	static int32 Memcmp(const void* A, const void* B, size_t Count) { return std::memcmp(A, B, Count); }
};

// ---------------------------------------------------------------- FMath
struct FMath
{
	template <typename A, typename B>
	static constexpr auto Max(A X, B Y) -> typename std::common_type<A, B>::type
	{
		using T = typename std::common_type<A, B>::type;
		return static_cast<T>(X) > static_cast<T>(Y) ? static_cast<T>(X) : static_cast<T>(Y);
	}
	template <typename A, typename B>
	static constexpr auto Min(A X, B Y) -> typename std::common_type<A, B>::type
	{
		using T = typename std::common_type<A, B>::type;
		return static_cast<T>(X) < static_cast<T>(Y) ? static_cast<T>(X) : static_cast<T>(Y);
	}
	template <typename A, typename B, typename C>
	static constexpr auto Clamp(A X, B Lo, C Hi) -> typename std::common_type<A, B, C>::type
	{
		using T = typename std::common_type<A, B, C>::type;
		const T V = static_cast<T>(X);
		const T L = static_cast<T>(Lo);
		const T H = static_cast<T>(Hi);
		return V < L ? L : (V > H ? H : V);
	}
	template <typename T>
	static constexpr T Abs(T X) { return X < T(0) ? -X : X; }
	template <typename T>
	static constexpr T Square(T X) { return X * X; }
	template <typename A, typename B, typename Alpha>
	static constexpr auto Lerp(A X, B Y, Alpha Al) -> typename std::common_type<A, B, Alpha>::type
	{
		using T = typename std::common_type<A, B, Alpha>::type;
		return static_cast<T>(X) + (static_cast<T>(Y) - static_cast<T>(X)) * static_cast<T>(Al);
	}
	static inline int32 FloorToInt(float F) { return static_cast<int32>(std::floor(F)); }
	static inline int32 FloorToInt(double F) { return static_cast<int32>(std::floor(F)); }
	static inline int32 CeilToInt(float F) { return static_cast<int32>(std::ceil(F)); }
	static inline int32 CeilToInt(double F) { return static_cast<int32>(std::ceil(F)); }
	static inline int32 RoundToInt(float F) { return FloorToInt(F + 0.5f); }
	static inline int32 RoundToInt(double F) { return FloorToInt(F + 0.5); }
	static inline int32 TruncToInt(float F) { return static_cast<int32>(F); }
	static inline int32 TruncToInt(double F) { return static_cast<int32>(F); }

	static inline float Sqrt(float F) { return std::sqrt(F); }
	static inline double Sqrt(double F) { return std::sqrt(F); }
	static inline float Exp(float F) { return std::exp(F); }
	static inline double Exp(double F) { return std::exp(F); }
	static inline float Log(float F) { return std::log(F); }
	static inline float Sin(float F) { return std::sin(F); }
	static inline double Sin(double F) { return std::sin(F); }
	static inline float Cos(float F) { return std::cos(F); }
	static inline double Cos(double F) { return std::cos(F); }
	static inline float Tan(float F) { return std::tan(F); }
	static inline float Atan2(float Y, float X) { return std::atan2(Y, X); }
	static inline double Atan2(double Y, double X) { return std::atan2(Y, X); }
	static inline float Asin(float F) { return std::asin(F); }
	static inline float Acos(float F) { return std::acos(F); }
	static inline float Fmod(float X, float Y) { return std::fmod(X, Y); }
	static inline float Pow(float A, float B) { return std::pow(A, B); }
	static inline double Pow(double A, double B) { return std::pow(A, B); }
	static inline float DegreesToRadians(float Deg) { return Deg * (PI / 180.f); }
	static inline float RadiansToDegrees(float Rad) { return Rad * (180.f / PI); }

	template <typename T>
	static constexpr T Sign(T X) { return X > T(0) ? T(1) : (X < T(0) ? T(-1) : T(0)); }

	template <typename A, typename B, typename Tol>
	static constexpr bool IsNearlyEqual(A X, B Y, Tol Tolerance = UE_SMALL_NUMBER)
	{
		using T = typename std::common_type<A, B, Tol>::type;
		const T D = static_cast<T>(X) - static_cast<T>(Y);
		return Abs(D) <= static_cast<T>(Tolerance);
	}
	static constexpr bool IsNearlyZero(float F, float Tolerance = UE_SMALL_NUMBER) { return Abs(F) <= Tolerance; }
};

// ---------------------------------------------------------------- FVector2D (double, like UE5)
struct FVector2D
{
	double X = 0.0;
	double Y = 0.0;

	FVector2D() = default;
	FVector2D(double InX, double InY) : X(InX), Y(InY) {}
	template <typename A, typename B, typename = typename std::enable_if<std::is_arithmetic<A>::value && std::is_arithmetic<B>::value>::type>
	FVector2D(A InX, B InY) : X(static_cast<double>(InX)), Y(static_cast<double>(InY)) {}

	static const FVector2D ZeroVector;

	FVector2D operator+(const FVector2D& O) const { return FVector2D(X + O.X, Y + O.Y); }
	FVector2D operator-(const FVector2D& O) const { return FVector2D(X - O.X, Y - O.Y); }
	FVector2D operator-() const { return FVector2D(-X, -Y); }
	FVector2D operator*(double S) const { return FVector2D(X * S, Y * S); }
	FVector2D operator*(float S) const { return FVector2D(X * S, Y * S); }
	FVector2D operator/(double S) const { return FVector2D(X / S, Y / S); }
	FVector2D& operator+=(const FVector2D& O) { X += O.X; Y += O.Y; return *this; }
	FVector2D& operator-=(const FVector2D& O) { X -= O.X; Y -= O.Y; return *this; }
	FVector2D& operator*=(double S) { X *= S; Y *= S; return *this; }
	bool operator==(const FVector2D& O) const { return X == O.X && Y == O.Y; }
	bool operator!=(const FVector2D& O) const { return !(*this == O); }

	double SizeSquared() const { return X * X + Y * Y; }
	double Size() const { return std::sqrt(X * X + Y * Y); }
	bool IsNearlyZero(double Tolerance = UE_SMALL_NUMBER) const
	{
		return std::fabs(X) <= Tolerance && std::fabs(Y) <= Tolerance;
	}
	double Dot(const FVector2D& O) const { return X * O.X + Y * O.Y; }
	FVector2D GetSafeNormal(double Tolerance = UE_SMALL_NUMBER) const
	{
		const double Len = Size();
		return Len > Tolerance ? FVector2D(X / Len, Y / Len) : FVector2D(0.0, 0.0);
	}
	FVector2D GetSafeNormal2D(double Tolerance = UE_SMALL_NUMBER) const { return GetSafeNormal(Tolerance); }

	static double DistSquared(const FVector2D& A, const FVector2D& B) { return (A - B).SizeSquared(); }
	static double Distance(const FVector2D& A, const FVector2D& B) { return (A - B).Size(); }
};
inline FVector2D operator*(double S, const FVector2D& V) { return FVector2D(V.X * S, V.Y * S); }
inline const FVector2D FVector2D::ZeroVector(0.0, 0.0);

// ---------------------------------------------------------------- FLinearColor
struct FLinearColor
{
	float R = 1.f, G = 1.f, B = 1.f, A = 1.f;
	FLinearColor() = default;
	FLinearColor(float InR, float InG, float InB, float InA = 1.f) : R(InR), G(InG), B(InB), A(InA) {}
	static const FLinearColor White;
};
inline const FLinearColor FLinearColor::White(1.f, 1.f, 1.f, 1.f);

// ---------------------------------------------------------------- FString (minimal)
struct FString
{
	std::wstring Data;

	FString() = default;
	FString(const TCHAR* In) : Data(In ? In : L"") {}
	FString(const std::wstring& In) : Data(In) {}

	int32 Len() const { return static_cast<int32>(Data.size()); }
	const TCHAR* operator*() const { return Data.c_str(); }
	FString Left(int32 Count) const { return FString(Data.substr(0, static_cast<size_t>(Count < 0 ? 0 : Count))); }
	bool IsEmpty() const { return Data.empty(); }

	FString& operator+=(const FString& O) { Data += O.Data; return *this; }
	FString& operator+=(const TCHAR* O) { if (O) Data += O; return *this; }
	bool operator==(const FString& O) const { return Data == O.Data; }
	bool operator!=(const FString& O) const { return Data != O.Data; }

	friend FString operator+(const FString& A, const FString& B) { return FString(A.Data + B.Data); }
	friend FString operator+(const FString& A, const TCHAR* B) { return FString(A.Data + (B ? B : L"")); }
	friend FString operator+(const TCHAR* A, const FString& B) { return FString((A ? A : L"") + B.Data); }

	static FString FromInt(int32 V)
	{
		wchar_t Buf[24];
		swprintf(Buf, 24, L"%d", V);
		return FString(Buf);
	}

	template <typename... Args>
	static FString Printf(const TCHAR* Fmt, Args... InArgs)
	{
		wchar_t Buf[1024];
		swprintf(Buf, 1024, Fmt, InArgs...);
		return FString(Buf);
	}
};

// ---------------------------------------------------------------- TArray
template <typename T>
class TArray
{
public:
	std::vector<T> V;

	TArray() = default;
	TArray(std::initializer_list<T> Init) : V(Init) {}

	int32 Num() const { return static_cast<int32>(V.size()); }
	bool IsEmpty() const { return V.empty(); }
	bool IsValidIndex(int32 Index) const { return Index >= 0 && Index < Num(); }

	int32 Add(const T& Item) { V.push_back(Item); return static_cast<int32>(V.size()) - 1; }
	int32 Add(T&& Item) { V.push_back(std::move(Item)); return static_cast<int32>(V.size()) - 1; }
	int32 Insert(const T& Item, int32 Index)
	{
		const int32 At = Index < 0 ? 0 : (Index > Num() ? Num() : Index);
		V.insert(V.begin() + At, Item);
		return At;
	}
	template <typename... Args>
	T& Emplace(Args&&... InArgs) { V.emplace_back(std::forward<Args>(InArgs)...); return V.back(); }

	void Reset() { V.clear(); }
	void Empty() { V.clear(); }
	void Reserve(int32 Count) { if (Count > 0) V.reserve(static_cast<size_t>(Count)); }
	void SetNum(int32 Count) { V.resize(Count < 0 ? 0 : static_cast<size_t>(Count)); }
	void SetNumZeroed(int32 Count) { V.assign(Count < 0 ? 0 : static_cast<size_t>(Count), T()); }
	void Init(const T& Value, int32 Count) { V.assign(Count < 0 ? 0 : static_cast<size_t>(Count), Value); }

	void Append(const TArray<T>& Other) { V.insert(V.end(), Other.V.begin(), Other.V.end()); }

	void RemoveAt(int32 Index)
	{
		if (IsValidIndex(Index)) V.erase(V.begin() + Index);
	}
	void RemoveAtSwap(int32 Index)
	{
		if (IsValidIndex(Index))
		{
			V[static_cast<size_t>(Index)] = std::move(V.back());
			V.pop_back();
		}
	}
	int32 Remove(const T& Item)
	{
		const size_t Before = V.size();
		V.erase(std::remove(V.begin(), V.end(), Item), V.end());
		return static_cast<int32>(Before - V.size());
	}
	bool Contains(const T& Item) const
	{
		return std::find(V.begin(), V.end(), Item) != V.end();
	}
	T& Last() { return V.back(); }
	const T& Last() const { return V.back(); }

	template <typename Pred>
	T* FindByPredicate(Pred P)
	{
		for (T& Item : V) if (P(Item)) return &Item;
		return nullptr;
	}
	template <typename Pred>
	const T* FindByPredicate(Pred P) const
	{
		for (const T& Item : V) if (P(Item)) return &Item;
		return nullptr;
	}

	T& operator[](int32 Index) { return V[static_cast<size_t>(Index)]; }
	const T& operator[](int32 Index) const { return V[static_cast<size_t>(Index)]; }

	typename std::vector<T>::iterator begin() { return V.begin(); }
	typename std::vector<T>::iterator end() { return V.end(); }
	typename std::vector<T>::const_iterator begin() const { return V.begin(); }
	typename std::vector<T>::const_iterator end() const { return V.end(); }
};

// ---------------------------------------------------------------- TMap / TPair
template <typename K, typename V>
struct TPair
{
	K Key;
	V Value;

	TPair() = default;
	TPair(const K& InKey, const V& InValue) : Key(InKey), Value(InValue) {}
};

template <typename K, typename V>
class TMap
{
public:
	std::vector<TPair<K, V>> Items;

	int32 Num() const { return static_cast<int32>(Items.size()); }
	void Reset() { Items.clear(); }

	V& FindOrAdd(const K& Key)
	{
		for (TPair<K, V>& P : Items) if (P.Key == Key) return P.Value;
		Items.push_back(TPair<K, V>(Key, V()));
		return Items.back().Value;
	}
	V* Find(const K& Key)
	{
		for (TPair<K, V>& P : Items) if (P.Key == Key) return &P.Value;
		return nullptr;
	}
	const V* Find(const K& Key) const
	{
		for (const TPair<K, V>& P : Items) if (P.Key == Key) return &P.Value;
		return nullptr;
	}
	bool Contains(const K& Key) const { return Find(Key) != nullptr; }

	typename std::vector<TPair<K, V>>::iterator begin() { return Items.begin(); }
	typename std::vector<TPair<K, V>>::iterator end() { return Items.end(); }
	typename std::vector<TPair<K, V>>::const_iterator begin() const { return Items.begin(); }
	typename std::vector<TPair<K, V>>::const_iterator end() const { return Items.end(); }
};

// ---------------------------------------------------------------- FRandomStream (same LCG as UE)
struct FRandomStream
{
	int32 InitialSeed = 0;
	mutable uint32 Seed = 0;

	FRandomStream() = default;
	FRandomStream(int32 InSeed) { Initialize(InSeed); }

	void Initialize(int32 InSeed)
	{
		InitialSeed = InSeed;
		Seed = static_cast<uint32>(InSeed);
	}
	void Reset() const { Seed = static_cast<uint32>(InitialSeed); }
	int32 GetInitialSeed() const { return InitialSeed; }
	int32 GetCurrentSeed() const { return static_cast<int32>(Seed); }

	void MutateSeed() const
	{
		Seed = (Seed * 196314165u) + 907633515u;
	}
	float GetFraction() const
	{
		MutateSeed();
		uint32 Bits = 0x3F800000u | (Seed >> 9);
		float Result = 0.f;
		std::memcpy(&Result, &Bits, sizeof(Result));
		return Result - 1.0f;
	}
	uint32 GetUnsignedInt() const
	{
		MutateSeed();
		return Seed;
	}
	float FRand() const { return GetFraction(); }
	int32 RandHelper(int32 A) const
	{
		return (A > 0) ? FMath::TruncToInt(GetFraction() * static_cast<float>(A)) : 0;
	}
	int32 RandRange(int32 Min, int32 Max) const
	{
		const int32 Range = (Max - Min) + 1;
		return Min + RandHelper(Range);
	}
	double FRandRange(double InMin, double InMax) const
	{
		return InMin + (InMax - InMin) * static_cast<double>(FRand());
	}
	bool RandBool() const { return RandHelper(2) == 1; }
};

// ---------------------------------------------------------------- misc
struct FIntPoint
{
	int32 X = 0;
	int32 Y = 0;
	FIntPoint() = default;
	FIntPoint(int32 InX, int32 InY) : X(InX), Y(InY) {}
};

template <typename T>
inline void Swap(T& A, T& B) { T Tmp = A; A = B; B = Tmp; }
