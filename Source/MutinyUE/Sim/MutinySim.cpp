#include "Sim/MutinySim.h"

// ---------------------------------------------------------------------------
// Static data
// ---------------------------------------------------------------------------

static const FWeaponInfo GWeaponInfo[NumWeapons] =
{
	{ EWeapon::Cherry,    TEXT("樱桃炸弹"),   TEXT("cherry"),    TEXT("无限弹药，命中即爆，基础低伤害。"),             55.f,  18.f, 260.f, 260.f,  920.f,  9.f, 1.00f, 0.00f, 0.0f, 1, false, false },
	{ EWeapon::Dynamite,  TEXT("炸药"),       TEXT("dynamite"),  TEXT("会反弹，停稳后2秒爆炸，大范围高伤害。"),       110.f, 45.f, 520.f, 350.f, 1050.f, 10.f, 1.00f, 0.45f, 2.0f, 1, false, true  },
	{ EWeapon::Rum,       TEXT("朗姆酒瓶"),   TEXT("rum"),       TEXT("命中爆炸并点燃地面，火焰持续灼烧。"),         70.f,  22.f, 300.f, 280.f,  950.f,  9.f, 1.00f, 0.00f, 0.0f, 1, false, false },
	{ EWeapon::Banana,    TEXT("香蕉"),       TEXT("banana"),    TEXT("高弹跳，再次点击引爆，5秒后自动爆炸。"),       105.f, 50.f, 480.f, 330.f, 1000.f,  9.f, 1.00f, 0.62f, 5.0f, 1, false, true  },
	{ EWeapon::Parachute, TEXT("降落伞炸弹"), TEXT("parachute"), TEXT("抛向高空缓降，移动鼠标用气流左右推动。"),     120.f, 40.f, 420.f, 300.f,  900.f, 11.f, 1.00f, 0.00f, 0.0f, 1, false, false },
	{ EWeapon::Crate,     TEXT("木箱"),       TEXT("crate"),     TEXT("一次摆放3个木箱，可挡弹、可被炸毁。"),          0.f,   0.f,   0.f,   0.f,    0.f, 18.f, 1.00f, 0.05f, 0.0f, 3, true,  false },
	{ EWeapon::Barrel,    TEXT("火药桶"),     TEXT("barrel"),    TEXT("一次摆放2个火药桶，受爆炸波及会连锁引爆。"),     95.f, 40.f, 480.f,   0.f,    0.f, 16.f, 1.00f, 0.05f, 0.0f, 2, true,  false },
	{ EWeapon::Seagull,   TEXT("海鸥"),       TEXT("seagull"),   TEXT("先拖拽划出航线；飞行中点击投下鸟屎弹（单发30伤害，可连投3枚）。"), 55.f, 30.f, 460.f, 0.f, 0.f, 8.f, 1.00f, 0.00f, 0.0f, 1, false, false },
	{ EWeapon::Cannon,    TEXT("船炮"),       TEXT("cannon"),    TEXT("在自身周围摆放船炮，拉插销瞄准后远程直射。"),     65.f,  35.f, 420.f,1150.f, 1300.f,  9.f, 0.08f, 0.00f, 0.0f, 1, false, false },
	{ EWeapon::Anchor,    TEXT("锚"),         TEXT("anchor"),    TEXT("点击位置从顶端垂直砸落，巨型锚头大范围爆炸。"),   115.f,  55.f, 500.f, 700.f,  700.f, 24.f, 1.00f, 0.00f, 0.0f, 1, false, false },
	{ EWeapon::Voodoo,    TEXT("巫毒娃娃"),   TEXT("voodoo"),    TEXT("先点选敌人，再投掷娃娃；目标沿同方向被弹飞。"),    0.f,   0.f,   0.f, 320.f,  980.f,  9.f, 0.88f, 0.00f, 0.0f, 1, false, false },
	{ EWeapon::TidalWave, TEXT("海啸"),       TEXT("wave"),      TEXT("巨大海啸横扫画面底部，伤害并冲走低处的所有海盗。"), 0.f,  45.f, 520.f,   0.f,    0.f, 40.f, 1.00f, 0.00f, 0.0f, 1, false, false },
	{ EWeapon::Boulder,   TEXT("巨石"),       TEXT("boulder"),   TEXT("巨大滚石撞击并击飞海盗，可把敌人撞进海里。"),      50.f,  12.f, 520.f, 380.f, 1100.f, 34.f, 1.10f, 0.25f, 0.0f, 1, false, true  },
	{ EWeapon::Pieces,    TEXT("八枚金币"),   TEXT("coins"),     TEXT("逐枚投出八枚金币，每枚的伤害都与樱桃炸弹相同。"),   55.f,  18.f,  70.f, 240.f,  900.f,  6.f, 1.00f, 0.00f, 0.0f, 1, false, false }
};

const FWeaponInfo& WeaponInfo(EWeapon W)
{
	int32 Index = FMath::Clamp(static_cast<int32>(W), 0, NumWeapons - 1);
	return GWeaponInfo[Index];
}

static const FMapInfo GMapInfo[] =
{
	{ EMapId::Docks,       TEXT("双船对峙"), TEXT("3v3 · 巨型海盗船与中央礁石"),   TEXT("bg_docks"),       3,  3200, 1800, 1680, 8 },
	{ EMapId::Archipelago, TEXT("群岛栈桥"), TEXT("5v5 · 大型栈桥与多层甲板"),     TEXT("bg_archipelago"), 5,  4480, 2520, 2360, 8 },
	{ EMapId::Flagship,    TEXT("旗舰堡垒"), TEXT("10v10 · 巨型旗舰与中央岩堡"),   TEXT("bg_flagship"),   10,  5760, 3240, 3040, 8 }
};

const FMapInfo& MapInfo(EMapId Id)
{
	int32 Index = FMath::Clamp(static_cast<int32>(Id), 0, static_cast<int32>(EMapId::Count) - 1);
	return GMapInfo[Index];
}

// ---------------------------------------------------------------------------
// Terrain
// ---------------------------------------------------------------------------

void FTerrainGrid::Init(int32 InW, int32 InH, int32 InCell)
{
	W = InW;
	H = InH;
	Cell = FMath::Max(1, InCell);
	Cells.Reset();
	Cells.SetNumZeroed(W * H);
	ClearDirtyRect();
}

void FTerrainGrid::MarkDirty(int32 X0, int32 Y0, int32 X1, int32 Y1)
{
	if (X0 > X1 || Y0 > Y1) return;
	if (!bHasDirtyRect)
	{
		bHasDirtyRect = true;
		DirtyMinX = X0; DirtyMinY = Y0; DirtyMaxX = X1; DirtyMaxY = Y1;
	}
	else
	{
		DirtyMinX = FMath::Min(DirtyMinX, X0);
		DirtyMinY = FMath::Min(DirtyMinY, Y0);
		DirtyMaxX = FMath::Max(DirtyMaxX, X1);
		DirtyMaxY = FMath::Max(DirtyMaxY, Y1);
	}
}

bool FTerrainGrid::IsSolidCell(int32 X, int32 Y) const
{
	if (X < 0 || X >= W) return true;   // map side walls
	if (Y < 0) return false;            // open sky
	if (Y >= H) return false;           // bottom is water/void
	return Cells[Y * W + X] != 0;
}

bool FTerrainGrid::IsSolidPoint(const FVector2D& P) const
{
	int32 CX = FMath::FloorToInt(P.X / Cell);
	int32 CY = FMath::FloorToInt(P.Y / Cell);
	return IsSolidCell(CX, CY);
}

void FTerrainGrid::FillRectWorld(float X0, float Y0, float X1, float Y1, uint8 Mat)
{
	if (X1 < X0) Swap(X0, X1);
	if (Y1 < Y0) Swap(Y0, Y1);
	int32 Cx0 = FMath::FloorToInt(X0 / Cell);
	int32 Cy0 = FMath::FloorToInt(Y0 / Cell);
	int32 Cx1 = FMath::CeilToInt(X1 / Cell) - 1;
	int32 Cy1 = FMath::CeilToInt(Y1 / Cell) - 1;
	for (int32 Y = Cy0; Y <= Cy1; ++Y)
	{
		for (int32 X = Cx0; X <= Cx1; ++X)
		{
			Set(X, Y, Mat);
		}
	}
}

void FTerrainGrid::FillCircleWorld(float Cx, float Cy, float R, uint8 Mat)
{
	int32 Cx0 = FMath::FloorToInt((Cx - R) / Cell);
	int32 Cy0 = FMath::FloorToInt((Cy - R) / Cell);
	int32 Cx1 = FMath::CeilToInt((Cx + R) / Cell);
	int32 Cy1 = FMath::CeilToInt((Cy + R) / Cell);
	float R2 = R * R;
	for (int32 Y = Cy0; Y <= Cy1; ++Y)
	{
		for (int32 X = Cx0; X <= Cx1; ++X)
		{
			float Px = (X + 0.5f) * Cell;
			float Py = (Y + 0.5f) * Cell;
			float Dx = Px - Cx;
			float Dy = Py - Cy;
			if (Dx * Dx + Dy * Dy <= R2)
			{
				Set(X, Y, Mat);
			}
		}
	}
}

void FTerrainGrid::FillPolygonWorld(const TArray<FVector2D>& Poly, uint8 Mat)
{
	if (Poly.Num() < 3) return;
	float MinX = Poly[0].X, MaxX = Poly[0].X, MinY = Poly[0].Y, MaxY = Poly[0].Y;
	for (const FVector2D& V : Poly)
	{
		MinX = FMath::Min(MinX, static_cast<float>(V.X));
		MaxX = FMath::Max(MaxX, static_cast<float>(V.X));
		MinY = FMath::Min(MinY, static_cast<float>(V.Y));
		MaxY = FMath::Max(MaxY, static_cast<float>(V.Y));
	}
	int32 Cx0 = FMath::FloorToInt(MinX / Cell);
	int32 Cy0 = FMath::FloorToInt(MinY / Cell);
	int32 Cx1 = FMath::CeilToInt(MaxX / Cell);
	int32 Cy1 = FMath::CeilToInt(MaxY / Cell);
	for (int32 Y = Cy0; Y <= Cy1; ++Y)
	{
		for (int32 X = Cx0; X <= Cx1; ++X)
		{
			FVector2D P((X + 0.5f) * Cell, (Y + 0.5f) * Cell);
			bool bInside = false;
			for (int32 i = 0, j = Poly.Num() - 1; i < Poly.Num(); j = i++)
			{
				const FVector2D& A = Poly[i];
				const FVector2D& B = Poly[j];
				if (((A.Y > P.Y) != (B.Y > P.Y)) &&
					(P.X < (B.X - A.X) * (P.Y - A.Y) / (B.Y - A.Y) + A.X))
				{
					bInside = !bInside;
				}
			}
			if (bInside) Set(X, Y, Mat);
		}
	}
}

bool FTerrainGrid::CarveCircle(const FVector2D& Center, float Radius, int32* OutRemoved)
{
	bool bChanged = false;
	int32 Removed = 0;
	float R2 = Radius * Radius;
	int32 Cx0 = FMath::FloorToInt((Center.X - Radius) / Cell);
	int32 Cy0 = FMath::FloorToInt((Center.Y - Radius) / Cell);
	int32 Cx1 = FMath::CeilToInt((Center.X + Radius) / Cell);
	int32 Cy1 = FMath::CeilToInt((Center.Y + Radius) / Cell);
	int32 MinCX = W, MinCY = H, MaxCX = -1, MaxCY = -1;
	for (int32 Y = Cy0; Y <= Cy1; ++Y)
	{
		for (int32 X = Cx0; X <= Cx1; ++X)
		{
			if (!InBounds(X, Y)) continue;
			float Px = (X + 0.5f) * Cell;
			float Py = (Y + 0.5f) * Cell;
			float Dx = Px - Center.X;
			float Dy = Py - Center.Y;
			if (Dx * Dx + Dy * Dy <= R2 && Cells[Y * W + X] != 0)
			{
				Cells[Y * W + X] = 0;
				bChanged = true;
				++Removed;
				MinCX = FMath::Min(MinCX, X); MinCY = FMath::Min(MinCY, Y);
				MaxCX = FMath::Max(MaxCX, X); MaxCY = FMath::Max(MaxCY, Y);
			}
		}
	}
	if (bChanged) MarkDirty(MinCX, MinCY, MaxCX, MaxCY);
	if (OutRemoved) *OutRemoved = Removed;
	return bChanged;
}

int32 FTerrainGrid::PruneUnsupported(int32 AnchorMinWorldY)
{
	const int32 Total = W * H;
	if (Total <= 0) return 0;
	// Cells near the waterline/bottom are structural anchors; everything else must be
	// connected to one of them, otherwise it is considered unsupported and vanishes.
	int32 AnchorStartY = FMath::Clamp(FMath::FloorToInt(static_cast<float>(AnchorMinWorldY) / Cell), 0, H - 1);
	TArray<uint8> Supported;
	Supported.SetNumZeroed(Total);
	TArray<int32> Queue;
	Queue.Reserve(Total / 4 + 16);
	for (int32 Y = AnchorStartY; Y < H; ++Y)
	{
		const int32 Row = Y * W;
		for (int32 X = 0; X < W; ++X)
		{
			if (Cells[Row + X] != 0)
			{
				Supported[Row + X] = 1;
				Queue.Add(Row + X);
			}
		}
	}
	int32 Head = 0;
	while (Head < Queue.Num())
	{
		const int32 Idx = Queue[Head++];
		const int32 X = Idx % W;
		const int32 Y = Idx / W;
		auto Visit = [&](int32 NX, int32 NY)
		{
			if (NX < 0 || NY < 0 || NX >= W || NY >= H) return;
			const int32 NIdx = NY * W + NX;
			if (Supported[NIdx] || Cells[NIdx] == 0) return;
			Supported[NIdx] = 1;
			Queue.Add(NIdx);
		};
		Visit(X - 1, Y); Visit(X + 1, Y); Visit(X, Y - 1); Visit(X, Y + 1);
	}
	int32 Removed = 0;
	int32 MinCX = W, MinCY = H, MaxCX = -1, MaxCY = -1;
	for (int32 Y = 0; Y < H; ++Y)
	{
		for (int32 X = 0; X < W; ++X)
		{
			const int32 Idx = Y * W + X;
			if (Cells[Idx] != 0 && !Supported[Idx])
			{
				Cells[Idx] = 0;
				++Removed;
				MinCX = FMath::Min(MinCX, X); MinCY = FMath::Min(MinCY, Y);
				MaxCX = FMath::Max(MaxCX, X); MaxCY = FMath::Max(MaxCY, Y);
			}
		}
	}
	if (Removed > 0) MarkDirty(MinCX, MinCY, MaxCX, MaxCY);
	return Removed;
}

float FTerrainGrid::FindSurfaceY(float WorldX, float StartY, float MaxDist, float HalfWidth) const
{
	int32 Cx = FMath::FloorToInt(WorldX / Cell);
	int32 Cy0 = FMath::Clamp(FMath::FloorToInt((StartY - MaxDist) / Cell), 0, H - 1);
	int32 Cy1 = FMath::Clamp(FMath::FloorToInt((StartY + MaxDist) / Cell), 0, H - 1);
	int32 HalfCols = FMath::Max(1, FMath::CeilToInt(HalfWidth / Cell));
	float Best = -1.f;
	float BestDist = 1e9f;
	for (int32 Cy = Cy0; Cy <= Cy1; ++Cy)
	{
		if (!IsSolidCell(Cx, Cy)) continue;
		if (IsSolidCell(Cx, Cy - 1) || IsSolidCell(Cx, Cy - 2)) continue;
		bool bClear = true;
		for (int32 Ox = -HalfCols; Ox <= HalfCols && bClear; ++Ox)
		{
			for (int32 Oy = 1; Oy <= 3; ++Oy)
			{
				if (IsSolidCell(Cx + Ox, Cy - Oy)) { bClear = false; break; }
			}
		}
		if (!bClear) continue;
		float SurfY = Cy * Cell;
		float Dist = FMath::Abs(SurfY - StartY);
		if (Dist < BestDist) { BestDist = Dist; Best = SurfY; }
	}
	return Best;
}

// ---------------------------------------------------------------------------
// Map generation
// ---------------------------------------------------------------------------

static void MirrorRect(FTerrainGrid& T, int32 MapW, float X0, float Y0, float X1, float Y1, uint8 Mat)
{
	T.FillRectWorld(MapW - X1, Y0, MapW - X0, Y1, Mat);
}

static TArray<FVector2D> MirrorPoly(const TArray<FVector2D>& Poly, int32 MapW)
{
	TArray<FVector2D> Out;
	Out.Reserve(Poly.Num());
	for (const FVector2D& P : Poly)
	{
		Out.Add(FVector2D(MapW - P.X, P.Y));
	}
	return Out;
}

static void BuildMapTerrain(MutinySim& Sim)
{
	FTerrainGrid& T = Sim.Terrain;
	const int32 W = Sim.MapW;
	const int32 H = Sim.MapH;
	const uint8 Wood = static_cast<uint8>(EBlockMat::Wood);
	const uint8 Rock = static_cast<uint8>(EBlockMat::Rock);
	const uint8 Grass = static_cast<uint8>(EBlockMat::Grass);

	if (Sim.MapId == EMapId::Docks)
	{
		// ================= Left galleon (huge pirate ship) =================
		// Hull + keel + bowsprit
		T.FillPolygonWorld({ FVector2D(220,1180), FVector2D(1500,1180), FVector2D(1410,1500), FVector2D(300,1500) }, Wood);
		T.FillPolygonWorld({ FVector2D(360,1500), FVector2D(1380,1500), FVector2D(1040,1620), FVector2D(640,1620) }, Wood);
		T.FillPolygonWorld({ FVector2D(1500,1180), FVector2D(1640,1060), FVector2D(1660,1120), FVector2D(1420,1340) }, Wood);

		// Stern castle (rear)
		T.FillRectWorld(180, 920, 560, 1180, Wood);
		T.FillRectWorld(150, 884, 590, 924, Wood);
		T.FillRectWorld(300, 990, 340, 1004, Wood);

		// Forecastle (toward the bow)
		T.FillRectWorld(1120, 1040, 1480, 1180, Wood);
		T.FillRectWorld(1100, 1004, 1510, 1044, Wood);

		// Three masts with yards and a crow's nest
		T.FillRectWorld(840, 430, 886, 1180, Wood);
		T.FillRectWorld(690, 770, 1036, 804, Wood);
		T.FillRectWorld(760, 620, 966, 650, Wood);
		T.FillRectWorld(1210, 560, 1250, 1040, Wood);
		T.FillRectWorld(1120, 830, 1350, 860, Wood);
		T.FillRectWorld(410, 560, 448, 920, Wood);
		T.FillRectWorld(290, 700, 568, 730, Wood);

		// Gun ports carved through the hull
		T.FillRectWorld(400, 1320, 470, 1362, 0);
		T.FillRectWorld(700, 1320, 770, 1362, 0);
		T.FillRectWorld(1000, 1320, 1070, 1362, 0);
		T.FillRectWorld(1280, 1320, 1350, 1362, 0);

		// ================= Right galleon (mirrored) =================
		T.FillPolygonWorld(MirrorPoly({ FVector2D(220,1180), FVector2D(1500,1180), FVector2D(1410,1500), FVector2D(300,1500) }, W), Wood);
		T.FillPolygonWorld(MirrorPoly({ FVector2D(360,1500), FVector2D(1380,1500), FVector2D(1040,1620), FVector2D(640,1620) }, W), Wood);
		T.FillPolygonWorld(MirrorPoly({ FVector2D(1500,1180), FVector2D(1640,1060), FVector2D(1660,1120), FVector2D(1420,1340) }, W), Wood);
		MirrorRect(T, W, 180, 920, 560, 1180, Wood);
		MirrorRect(T, W, 150, 884, 590, 924, Wood);
		MirrorRect(T, W, 300, 990, 340, 1004, Wood);
		MirrorRect(T, W, 1120, 1040, 1480, 1180, Wood);
		MirrorRect(T, W, 1100, 1004, 1510, 1044, Wood);
		MirrorRect(T, W, 840, 430, 886, 1180, Wood);
		MirrorRect(T, W, 690, 770, 1036, 804, Wood);
		MirrorRect(T, W, 760, 620, 966, 650, Wood);
		MirrorRect(T, W, 1210, 560, 1250, 1040, Wood);
		MirrorRect(T, W, 1120, 830, 1350, 860, Wood);
		MirrorRect(T, W, 410, 560, 448, 920, Wood);
		MirrorRect(T, W, 290, 700, 568, 730, Wood);
		MirrorRect(T, W, 400, 1320, 470, 1362, 0);
		MirrorRect(T, W, 700, 1320, 770, 1362, 0);
		MirrorRect(T, W, 1000, 1320, 1070, 1362, 0);
		MirrorRect(T, W, 1280, 1320, 1350, 1362, 0);

		// Central rock island
		T.FillPolygonWorld({ FVector2D(1460,1680), FVector2D(1510,1440), FVector2D(1600,1300), FVector2D(1700,1260), FVector2D(1790,1320), FVector2D(1840,1460), FVector2D(1880,1680) }, Rock);
		T.FillPolygonWorld({ FVector2D(1600,1330), FVector2D(1655,1295), FVector2D(1715,1295), FVector2D(1765,1330) }, Grass);
	}
	else if (Sim.MapId == EMapId::Archipelago)
	{
		// ================= Left side: large wooden dock + tall platforms =================
		T.FillRectWorld(120, 1560, 1820, 1648, Wood);
		T.FillRectWorld(200, 1648, 236, 2480, Wood);
		T.FillRectWorld(620, 1648, 656, 2480, Wood);
		T.FillRectWorld(1040, 1648, 1076, 2480, Wood);
		T.FillRectWorld(1460, 1648, 1496, 2480, Wood);
		T.FillRectWorld(1760, 1648, 1796, 2480, Wood);

		// Mid-level deck
		T.FillRectWorld(380, 1180, 900, 1244, Wood);
		T.FillRectWorld(430, 1244, 466, 1560, Wood);
		T.FillRectWorld(810, 1244, 846, 1560, Wood);

		// High deck + ship-like mast / crow's nest
		T.FillRectWorld(1080, 960, 1740, 1024, Wood);
		T.FillRectWorld(1130, 1024, 1166, 1560, Wood);
		T.FillRectWorld(1650, 1024, 1686, 1560, Wood);
		T.FillRectWorld(1440, 700, 1482, 960, Wood);
		T.FillRectWorld(1200, 820, 1760, 854, Wood);
		T.FillRectWorld(1340, 680, 1620, 720, Wood);

		// Bridge over the middle water
		T.FillRectWorld(1760, 1500, 2250, 1560, Wood);
		T.FillRectWorld(1840, 1560, 1876, 2360, Wood);
		T.FillRectWorld(2140, 1560, 2176, 2360, Wood);

		// Rocky islands
		T.FillCircleWorld(1520, 2100, 220, Rock);
		T.FillCircleWorld(1490, 1960, 100, Grass);
		T.FillCircleWorld(1010, 2200, 150, Rock);

		// ================= Right side (mirrored) =================
		MirrorRect(T, W, 120, 1560, 1820, 1648, Wood);
		MirrorRect(T, W, 200, 1648, 236, 2480, Wood);
		MirrorRect(T, W, 620, 1648, 656, 2480, Wood);
		MirrorRect(T, W, 1040, 1648, 1076, 2480, Wood);
		MirrorRect(T, W, 1460, 1648, 1496, 2480, Wood);
		MirrorRect(T, W, 1760, 1648, 1796, 2480, Wood);
		MirrorRect(T, W, 380, 1180, 900, 1244, Wood);
		MirrorRect(T, W, 430, 1244, 466, 1560, Wood);
		MirrorRect(T, W, 810, 1244, 846, 1560, Wood);
		MirrorRect(T, W, 1080, 960, 1740, 1024, Wood);
		MirrorRect(T, W, 1130, 1024, 1166, 1560, Wood);
		MirrorRect(T, W, 1650, 1024, 1686, 1560, Wood);
		MirrorRect(T, W, 1440, 700, 1482, 960, Wood);
		MirrorRect(T, W, 1200, 820, 1760, 854, Wood);
		MirrorRect(T, W, 1340, 680, 1620, 720, Wood);
		MirrorRect(T, W, 1760, 1500, 2250, 1560, Wood);
		MirrorRect(T, W, 1840, 1560, 1876, 2360, Wood);
		MirrorRect(T, W, 2140, 1560, 2176, 2360, Wood);
		T.FillCircleWorld(W - 1520, 2100, 220, Rock);
		T.FillCircleWorld(W - 1490, 1960, 100, Grass);
		T.FillCircleWorld(W - 1010, 2200, 150, Rock);

		// Central rock
		T.FillCircleWorld(W * 0.5f, 2280, 120, Rock);
	}
	else
	{
		// ================= Left flagship =================
		// Hull, keel and bowsprit
		T.FillPolygonWorld({ FVector2D(220,2200), FVector2D(2680,2200), FVector2D(2560,2640), FVector2D(360,2640) }, Wood);
		T.FillPolygonWorld({ FVector2D(440,2640), FVector2D(2480,2640), FVector2D(1900,2860), FVector2D(1020,2860) }, Wood);
		T.FillPolygonWorld({ FVector2D(2680,2200), FVector2D(2780,2040), FVector2D(2800,2120), FVector2D(2500,2400) }, Wood);

		// Stern castle + roof
		T.FillRectWorld(200, 1780, 760, 2200, Wood);
		T.FillRectWorld(170, 1735, 800, 1785, Wood);

		// Forecastle + cap
		T.FillRectWorld(2220, 1900, 2660, 2200, Wood);
		T.FillRectWorld(2200, 1855, 2680, 1910, Wood);

		// Multi-level main decks
		T.FillRectWorld(880, 1600, 2240, 1660, Wood);
		T.FillRectWorld(960, 1660, 1000, 2200, Wood);
		T.FillRectWorld(1540, 1660, 1580, 2200, Wood);
		T.FillRectWorld(2140, 1660, 2180, 2200, Wood);

		T.FillRectWorld(1180, 1200, 2000, 1260, Wood);
		T.FillRectWorld(1250, 1260, 1290, 1600, Wood);
		T.FillRectWorld(1900, 1260, 1940, 1600, Wood);

		T.FillRectWorld(1380, 880, 1780, 940, Wood);
		T.FillRectWorld(1450, 940, 1490, 1200, Wood);
		T.FillRectWorld(1680, 940, 1720, 1200, Wood);

		// Masts, yards, crow's nest
		T.FillRectWorld(1500, 420, 1554, 2200, Wood);
		T.FillRectWorld(1180, 720, 1940, 758, Wood);
		T.FillRectWorld(1310, 560, 1820, 596, Wood);
		T.FillRectWorld(1360, 430, 1760, 470, Wood);
		T.FillRectWorld(2300, 880, 2342, 2200, Wood);
		T.FillRectWorld(2080, 1280, 2560, 1314, Wood);
		T.FillRectWorld(2140, 1080, 2500, 1112, Wood);
		T.FillRectWorld(690, 960, 730, 1780, Wood);
		T.FillRectWorld(480, 1220, 930, 1252, Wood);
		T.FillRectWorld(540, 1080, 880, 1110, Wood);

		// Gun ports
		T.FillRectWorld(340, 2380, 410, 2425, 0);
		T.FillRectWorld(700, 2380, 770, 2425, 0);
		T.FillRectWorld(1100, 2380, 1170, 2425, 0);
		T.FillRectWorld(1500, 2380, 1570, 2425, 0);
		T.FillRectWorld(1900, 2380, 1970, 2425, 0);
		T.FillRectWorld(2300, 2380, 2370, 2425, 0);

		// ================= Right flagship (mirrored) =================
		T.FillPolygonWorld(MirrorPoly({ FVector2D(220,2200), FVector2D(2680,2200), FVector2D(2560,2640), FVector2D(360,2640) }, W), Wood);
		T.FillPolygonWorld(MirrorPoly({ FVector2D(440,2640), FVector2D(2480,2640), FVector2D(1900,2860), FVector2D(1020,2860) }, W), Wood);
		T.FillPolygonWorld(MirrorPoly({ FVector2D(2680,2200), FVector2D(2780,2040), FVector2D(2800,2120), FVector2D(2500,2400) }, W), Wood);
		MirrorRect(T, W, 200, 1780, 760, 2200, Wood);
		MirrorRect(T, W, 170, 1735, 800, 1785, Wood);
		MirrorRect(T, W, 2220, 1900, 2660, 2200, Wood);
		MirrorRect(T, W, 2200, 1855, 2680, 1910, Wood);
		MirrorRect(T, W, 880, 1600, 2240, 1660, Wood);
		MirrorRect(T, W, 960, 1660, 1000, 2200, Wood);
		MirrorRect(T, W, 1540, 1660, 1580, 2200, Wood);
		MirrorRect(T, W, 2140, 1660, 2180, 2200, Wood);
		MirrorRect(T, W, 1180, 1200, 2000, 1260, Wood);
		MirrorRect(T, W, 1250, 1260, 1290, 1600, Wood);
		MirrorRect(T, W, 1900, 1260, 1940, 1600, Wood);
		MirrorRect(T, W, 1380, 880, 1780, 940, Wood);
		MirrorRect(T, W, 1450, 940, 1490, 1200, Wood);
		MirrorRect(T, W, 1680, 940, 1720, 1200, Wood);
		MirrorRect(T, W, 1500, 420, 1554, 2200, Wood);
		MirrorRect(T, W, 1180, 720, 1940, 758, Wood);
		MirrorRect(T, W, 1310, 560, 1820, 596, Wood);
		MirrorRect(T, W, 1360, 430, 1760, 470, Wood);
		MirrorRect(T, W, 2300, 880, 2342, 2200, Wood);
		MirrorRect(T, W, 2080, 1280, 2560, 1314, Wood);
		MirrorRect(T, W, 2140, 1080, 2500, 1112, Wood);
		MirrorRect(T, W, 690, 960, 730, 1780, Wood);
		MirrorRect(T, W, 480, 1220, 930, 1252, Wood);
		MirrorRect(T, W, 540, 1080, 880, 1110, Wood);
		MirrorRect(T, W, 340, 2380, 410, 2425, 0);
		MirrorRect(T, W, 700, 2380, 770, 2425, 0);
		MirrorRect(T, W, 1100, 2380, 1170, 2425, 0);
		MirrorRect(T, W, 1500, 2380, 1570, 2425, 0);
		MirrorRect(T, W, 1900, 2380, 1970, 2425, 0);
		MirrorRect(T, W, 2300, 2380, 2370, 2425, 0);

		// Central fortress island
		T.FillPolygonWorld({ FVector2D(2650,3040), FVector2D(2700,2360), FVector2D(2790,2100), FVector2D(2970,2100), FVector2D(3060,2360), FVector2D(3110,3040) }, Rock);
		T.FillRectWorld(2680, 1860, 3080, 1905, Wood);
		T.FillRectWorld(2720, 1905, 2760, 2100, Wood);
		T.FillRectWorld(3000, 1905, 3040, 2100, Wood);
		T.CarveCircle(FVector2D(W * 0.5f, 2680), 110);
	}

	Sim.bTerrainDirty = true;
}

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

void MutinySim::InitMatch(EMapId InMap, int32 InTeamSize, int32 InSeed)
{
	MapId = InMap;
	const FMapInfo& MI = MapInfo(InMap);
	MapW = MI.Width;
	MapH = MI.Height;
	WaterY = MI.WaterY;
	TeamSize = FMath::Clamp(InTeamSize, 1, MI.Capacity);
	Seed = static_cast<uint64>(InSeed);
	Rand.Initialize(InSeed);
	Terrain.Init(MapW / MI.CellSize, MapH / MI.CellSize, MI.CellSize);
	BuildMapTerrain(*this);

	Phase = EBattlePhase::Placement;
	CurrentTurnTeam = ETeam::Red;
	TurnNumber = 1;
	Pirates.Reset();
	Projectiles.Reset();
	Props.Reset();
	Fires.Reset();
	Chests.Reset();
	Seagull = FSeagull();
	Wave = FActiveWave();
	Explosions.Reset();
	Splashes.Reset();
	FloatTexts.Reset();
	PirateStats.Reset();
	Shots.Reset();
	Records = FMatchRecords();
	DeathCounter = 0;
	NextShotId = 1;
	ElapsedTime = 0.f;
	NextPirateId = 0;
	NextProjectileId = 1;
	NextPropId = 1;
	bResolving = false;
	bResolvingEndsTurn = true;
	ResolvingActorId = -1;
	bPlacing = false;
	PlacementsLeft = 0;
	bPiecesMode = false;
	PiecesPirateId = -1;
	PiecesLeft = 0;
	bCannonAiming = false;
	AimingCannonPropId = -1;
	AimingPirateId = -1;
	bResolutionPending = false;
	WindX = 0.f;
	ResolveSettleTimer = 0.f;
	ResolveAge = 0.f;
	bTerrainDirty = true;
}

void MutinySim::InitLoadout(FPirate& P)
{
	for (int32 i = 0; i < NumWeapons; ++i) P.Ammo[i] = 0;
	P.Ammo[static_cast<int32>(EWeapon::Cherry)] = -1; // infinite
	if (P.bCaptain)
	{
		P.Ammo[static_cast<int32>(EWeapon::Dynamite)] = 2;
		P.Ammo[static_cast<int32>(EWeapon::Rum)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::Banana)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::Parachute)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::Crate)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::Barrel)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::Seagull)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::Cannon)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::Anchor)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::Voodoo)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::TidalWave)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::Boulder)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::Pieces)] = 1;
	}
	else
	{
		P.Ammo[static_cast<int32>(EWeapon::Dynamite)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::Rum)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::Crate)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::Barrel)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::Boulder)] = 1;
		P.Ammo[static_cast<int32>(EWeapon::Pieces)] = 1;
	}
}

void MutinySim::BeginBattle()
{
	Phase = EBattlePhase::Battle;
	bResolving = false;
	bPlacing = false;
	bPiecesMode = false;
	PiecesPirateId = -1;
	PiecesLeft = 0;
	bCannonAiming = false;
	bResolutionPending = false;
	WindX = 0.f;
	ResolveAge = 0.f;
	ResolveSettleTimer = 0.f;
	BeginTurnResetFlags();
}

void MutinySim::SetCurrentTeam(ETeam InTeam)
{
	CurrentTurnTeam = InTeam;
	WindX = 0.f;
	ClearActionState();
	BeginTurnResetFlags();
}

void MutinySim::BeginTurnResetFlags()
{
	for (FPirate& P : Pirates)
	{
		P.bUsedThrowSelf = false;
	}
}

void MutinySim::ClearActionState()
{
	bResolving = false;
	bResolvingEndsTurn = true;
	ResolvingActorId = -1;
	bPlacing = false;
	PlacementsLeft = 0;
	PlacingPirateId = -1;
	bPiecesMode = false;
	PiecesPirateId = -1;
	PiecesLeft = 0;
	bCannonAiming = false;
	AimingCannonPropId = -1;
	AimingPirateId = -1;
	bResolutionPending = false;
	ResolveSettleTimer = 0.f;
	ResolveAge = 0.f;
}

void MutinySim::DropTurnChest()
{
	// Decrement fire durations once per turn.
	for (int32 i = Fires.Num() - 1; i >= 0; --i)
	{
		Fires[i].TurnsLeft--;
		if (Fires[i].TurnsLeft <= 0) Fires.RemoveAtSwap(i);
	}

	// Drop a chest over a random standable spot, biased to the center.
	TArray<FVector2D> Spots;
	GetStandablePoints(ETeam::Red, Spots);
	TArray<FVector2D> Spots2;
	GetStandablePoints(ETeam::Blue, Spots2);
	Spots.Append(Spots2);
	if (Spots.Num() > 0)
	{
		const FVector2D& P = Spots[Rand.RandRange(0, Spots.Num() - 1)];
		FChest C;
		C.Pos = FVector2D(P.X, FMath::Max(10.f, P.Y - 320.f));
		C.Vel = FVector2D(0.f, 0.f);
		Chests.Add(C);
		if (Chests.Num() > 8) Chests.RemoveAt(0);
	}
}

void MutinySim::UpdateFx(float Dt)
{
	ElapsedTime += Dt;
	for (FPirate& P : Pirates)
	{
		P.AnimTime += Dt;
		P.HitFlash = FMath::Max(0.f, P.HitFlash - Dt);
		if (!P.bAlive) P.DeathTime += Dt;
	}
	for (int32 i = Explosions.Num() - 1; i >= 0; --i)
	{
		Explosions[i].Age += Dt;
		if (Explosions[i].Age >= Explosions[i].Duration) Explosions.RemoveAtSwap(i);
	}
	for (int32 i = Splashes.Num() - 1; i >= 0; --i)
	{
		Splashes[i].Age += Dt;
		if (Splashes[i].Age >= Splashes[i].Duration) Splashes.RemoveAtSwap(i);
	}
	for (int32 i = FloatTexts.Num() - 1; i >= 0; --i)
	{
		FloatTexts[i].Age += Dt;
		FloatTexts[i].Pos.Y -= 28.f * Dt;
		if (FloatTexts[i].Age >= FloatTexts[i].Duration) FloatTexts.RemoveAtSwap(i);
	}
}

// ---------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------

int32 MutinySim::NumAlive(ETeam Team) const
{
	int32 N = 0;
	for (const FPirate& P : Pirates) if (P.Team == Team && P.bAlive) ++N;
	return N;
}

int32 MutinySim::PickAIActor(ETeam Team, int32& Slot) const
{
	TArray<int32> Ids;
	int32 CaptainId = -1;
	for (const FPirate& P : Pirates)
	{
		if (!P.bAlive || P.Team != Team) continue;
		Ids.Add(P.Id);
		if (P.bCaptain) CaptainId = P.Id;
	}
	if (Ids.Num() == 0) return -1;
	if (CaptainId >= 0)
	{
		Ids.Remove(CaptainId);
		Ids.Insert(CaptainId, 0);
	}
	const int32 Count = Ids.Num();
	const int32 Index = ((Slot % Count) + Count) % Count;
	Slot++;
	return Ids[Index];
}

int32 MutinySim::NumPlaced(ETeam Team) const
{
	int32 N = 0;
	for (const FPirate& P : Pirates) if (P.Team == Team) ++N;
	return N;
}

int32 MutinySim::NumCaptainsPlaced(ETeam Team) const
{
	int32 N = 0;
	for (const FPirate& P : Pirates) if (P.Team == Team && P.bCaptain) ++N;
	return N;
}

float MutinySim::TeamHp(ETeam Team) const
{
	float H = 0.f;
	for (const FPirate& P : Pirates) if (P.Team == Team && P.bAlive) H += P.Hp;
	return H;
}

float MutinySim::TeamMaxHp(ETeam Team) const
{
	return TeamSize * 100.f;
}

int32 MutinySim::RemainingPlacements(ETeam Team) const
{
	return FMath::Max(0, TeamSize - NumPlaced(Team));
}

bool MutinySim::CanPlaceType(ETeam Team, bool bCaptain) const
{
	if (Phase != EBattlePhase::Placement) return false;
	if (NumPlaced(Team) >= TeamSize) return false;
	if (bCaptain) return NumCaptainsPlaced(Team) < 1;
	int32 CrewPlaced = NumPlaced(Team) - NumCaptainsPlaced(Team);
	return CrewPlaced < CrewCount();
}

FPirate* MutinySim::FindPirate(int32 Id)
{
	for (FPirate& P : Pirates) if (P.Id == Id) return &P;
	return nullptr;
}

const FPirate* MutinySim::FindPirate(int32 Id) const
{
	for (const FPirate& P : Pirates) if (P.Id == Id) return &P;
	return nullptr;
}

FPirate* MutinySim::FindPirateAt(const FVector2D& Pt, float ExtraRadius, int32 ExcludeId)
{
	for (FPirate& P : Pirates)
	{
		if (!P.bAlive || P.Id == ExcludeId) continue;
		if (FVector2D::DistSquared(P.Pos, Pt) <= FMath::Square(P.Radius + ExtraRadius)) return &P;
	}
	return nullptr;
}

FPirateStats* MutinySim::FindStats(int32 PirateId)
{
	for (FPirateStats& S : PirateStats) if (S.PirateId == PirateId) return &S;
	return nullptr;
}

const FPirateStats* MutinySim::FindStats(int32 PirateId) const
{
	for (const FPirateStats& S : PirateStats) if (S.PirateId == PirateId) return &S;
	return nullptr;
}

FPirateStats& MutinySim::StatsFor(int32 PirateId)
{
	if (FPirateStats* S = FindStats(PirateId)) return *S;
	FPirateStats NewStats;
	NewStats.PirateId = PirateId;
	const int32 Index = PirateStats.Add(NewStats);
	return PirateStats[Index];
}

int32 MutinySim::NewShot(int32 PirateId, EWeapon Weapon)
{
	if (bPreviewMode) return -1;
	const FPirate* P = FindPirate(PirateId);
	FShotRecord S;
	S.Id = NextShotId++;
	S.PirateId = PirateId;
	S.Team = P ? P->Team : CurrentTurnTeam;
	S.Weapon = Weapon;
	S.Origin = P ? P->Pos : FVector2D::ZeroVector;
	Shots.Add(S);
	if (FPirateStats* St = FindStats(PirateId))
	{
		St->Shots++;
		St->WeaponUses[static_cast<int32>(Weapon)]++;
	}
	return S.Id;
}

FShotRecord* MutinySim::FindShot(int32 ShotId)
{
	// Shot ids are handed out sequentially from NextShotId and Shots is append-only,
	// so the index is O(1); the id check guards against stale references.
	if (ShotId < 0 || Shots.Num() == 0) return nullptr;
	const int32 Idx = ShotId - Shots[0].Id;
	if (Idx < 0 || Idx >= Shots.Num() || Shots[Idx].Id != ShotId) return nullptr;
	return &Shots[Idx];
}

const FShotRecord* MutinySim::FindShot(int32 ShotId) const
{
	if (ShotId < 0 || Shots.Num() == 0) return nullptr;
	const int32 Idx = ShotId - Shots[0].Id;
	if (Idx < 0 || Idx >= Shots.Num() || Shots[Idx].Id != ShotId) return nullptr;
	return &Shots[Idx];
}

void MutinySim::MarkShotHit(int32 ShotId, bool bEnemy)
{
	if (bPreviewMode || ShotId < 0) return;
	FShotRecord* S = Shots.FindByPredicate([ShotId](const FShotRecord& R) { return R.Id == ShotId; });
	if (!S) return;
	if (!bEnemy)
	{
		S->bHitFriendly = true;
		return;
	}
	if (S->bHitEnemy) return;
	S->bHitEnemy = true;
	if (FPirateStats* St = FindStats(S->PirateId))
	{
		St->ShotHits++;
		St->WeaponHits[static_cast<int32>(S->Weapon)]++;
	}
}

bool MutinySim::IsOwnHalf(ETeam Team, float X) const
{
	const float Half = MapW * 0.5f;
	if (Team == ETeam::Red) return X >= 30.f && X <= Half - 26.f;
	return X >= Half + 26.f && X <= MapW - 30.f;
}

bool MutinySim::HasActiveBanana(int32 OwnerId) const
{
	for (const FProjectile& P : Projectiles)
	{
		if (!P.bDead && P.Kind == EWeapon::Banana && (OwnerId < 0 || P.OwnerId == OwnerId)) return true;
	}
	return false;
}

int32 MutinySim::CountActiveProjectiles() const
{
	int32 N = 0;
	for (const FProjectile& P : Projectiles) if (!P.bDead) ++N;
	return N;
}

FVector2D MutinySim::GetCameraFocusPoint() const
{
	for (const FProjectile& P : Projectiles)
	{
		if (!P.bDead) return P.Pos;
	}
	if (Seagull.bActive) return Seagull.Pos;
	if (Wave.bActive) return FVector2D(Wave.X, WaterY - Wave.Height * 0.5f);
	if (Explosions.Num() > 0) return Explosions.Last().Pos;
	if (bResolving && ResolvingActorId >= 0)
	{
		if (const FPirate* P = FindPirate(ResolvingActorId)) return P->Pos;
	}
	return FVector2D(MapW * 0.5f, MapH * 0.5f);
}

// ---------------------------------------------------------------------------
// Placement
// ---------------------------------------------------------------------------

bool MutinySim::IsPlacementValid(ETeam Team, const FVector2D& Pos) const
{
	if (!IsOwnHalf(Team, Pos.X)) return false;
	if (Pos.Y > WaterY - 30.f) return false;
	if (Pos.Y < 40.f) return false;
	// Must not intersect solid terrain (circle of radius 20 above feet).
	const float R = 20.f;
	for (int32 dy = -5; dy <= 0; ++dy)
	{
		for (int32 dx = -3; dx <= 3; ++dx)
		{
			FVector2D Q(Pos.X + dx * 6.f, Pos.Y + dy * 6.f);
			if (Terrain.IsSolidPoint(Q)) return false;
		}
	}
	// Need solid support under the feet.
	FVector2D Foot(Pos.X, Pos.Y + R + 3.f);
	if (!Terrain.IsSolidPoint(Foot)) return false;
	// Clearance around body.
	if (Terrain.IsSolidPoint(FVector2D(Pos.X - 12.f, Pos.Y)) || Terrain.IsSolidPoint(FVector2D(Pos.X + 12.f, Pos.Y))) return false;
	// Not too close to another pirate.
	for (const FPirate& P : Pirates)
	{
		if (P.bAlive && FVector2D::DistSquared(P.Pos, Pos) < FMath::Square(50.f)) return false;
	}
	return true;
}

bool MutinySim::GetPlacementCandidate(ETeam Team, const FVector2D& Click, FVector2D& OutPos) const
{
	const float Half = MapW * 0.5f;
	if (Team == ETeam::Red && Click.X > Half - 8.f) return false;
	if (Team == ETeam::Blue && Click.X < Half + 8.f) return false;
	float MinX = Team == ETeam::Red ? 46.f : Half + 46.f;
	float MaxX = Team == ETeam::Red ? Half - 46.f : MapW - 46.f;
	float BestScore = 1e9f;
	FVector2D Best = Click;
	bool bFound = false;
	const float R = 20.f;
	for (float X = MinX; X <= MaxX; X += 8.f)
	{
		float SurfY = Terrain.FindSurfaceY(X, Click.Y, 190.f, R);
		if (SurfY < 0.f) continue;
		FVector2D Pos(X, SurfY - R);
		if (!IsPlacementValid(Team, Pos)) continue;
		float Score = FMath::Abs(X - Click.X) * 1.0f + FMath::Abs(SurfY - Click.Y) * 0.9f;
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Pos;
			bFound = true;
		}
	}
	OutPos = Best;
	return bFound;
}

bool MutinySim::PlacePirate(ETeam Team, bool bCaptain, const FVector2D& Pos)
{
	if (!CanPlaceType(Team, bCaptain)) return false;
	if (!IsPlacementValid(Team, Pos)) return false;
	FPirate P;
	P.Id = NextPirateId++;
	P.Team = Team;
	P.bCaptain = bCaptain;
	P.Pos = Pos;
	P.Vel = FVector2D::ZeroVector;
	P.bGrounded = true;
	P.bAlive = true;
	P.Hp = P.MaxHp = 100.f;
	InitLoadout(P);
	Pirates.Add(P);
	FPirateStats St;
	St.PirateId = P.Id;
	St.Team = Team;
	St.bCaptain = bCaptain;
	PirateStats.Add(St);
	return true;
}

void MutinySim::GetStandablePoints(ETeam Team, TArray<FVector2D>& Out) const
{
	const float Half = MapW * 0.5f;
	float MinX = Team == ETeam::Red ? 48.f : Half + 48.f;
	float MaxX = Team == ETeam::Red ? Half - 48.f : MapW - 48.f;
	for (float X = MinX; X <= MaxX; X += 24.f)
	{
		// Find every distinct surface in the column.
		int32 Cx = FMath::FloorToInt(X / Terrain.Cell);
		int32 Surface = -1;
		for (int32 Cy = 3; Cy < Terrain.H; ++Cy)
		{
			if (Terrain.IsSolidCell(Cx, Cy) && !Terrain.IsSolidCell(Cx, Cy - 1) && !Terrain.IsSolidCell(Cx, Cy - 2))
			{
				float SurfY = Cy * Terrain.Cell;
				if (SurfY < WaterY - 24.f)
				{
					FVector2D Pos(X, SurfY - 20.f);
					if (IsPlacementValid(Team, Pos))
					{
						Out.Add(Pos);
						Surface = Cy;
						Cy += 6;
					}
				}
			}
		}
		(void)Surface;
	}
}

bool MutinySim::ChooseAIPlacement(ETeam Team, bool bCaptain, FVector2D& OutPos)
{
	if (!CanPlaceType(Team, bCaptain)) return false;
	TArray<FVector2D> Spots;
	GetStandablePoints(Team, Spots);
	if (Spots.Num() == 0) return false;

	float BestScore = -1e9f;
	FVector2D Best = Spots[0];
	const float Half = MapW * 0.5f;
	for (const FVector2D& S : Spots)
	{
		// Prefer being spread out, some height, and not too close to water.
		float MinTeamDist = 1e9f;
		for (const FPirate& P : Pirates)
		{
			if (P.Team == Team) MinTeamDist = FMath::Min(MinTeamDist, static_cast<float>(FVector2D::Distance(P.Pos, S)));
		}
		if (MinTeamDist < 52.f) continue;
		float WaterClear = FMath::Clamp((WaterY - S.Y) / 180.f, 0.f, 1.f);
		float Spread = FMath::Clamp(MinTeamDist / 220.f, 0.f, 1.f);
		float Height = FMath::Clamp((WaterY - S.Y) / 500.f, 0.f, 1.f) * 0.6f;
		float TowardCenter = Team == ETeam::Red ? (S.X / Half) : ((MapW - S.X) / Half);
		float Score = Spread * 1.4f + WaterClear * 1.2f + Height + TowardCenter * 0.55f + Rand.FRandRange(0.f, 0.9f);
		// Captain prefers slightly back, crew spread forward.
		if (bCaptain) Score += (1.f - TowardCenter) * 0.6f;
		if (Score > BestScore) { BestScore = Score; Best = S; }
	}
	OutPos = Best;
	return true;
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------

static FVector2D SafeNormal(const FVector2D& V, const FVector2D& Fallback = FVector2D(1.f, -0.5f))
{
	float L = V.Size();
	if (L < 0.001f) return Fallback;
	return V / L;
}

static FVector2D ProjectileSpawnPos(const FVector2D& PiratePos, const FVector2D& Velocity)
{
	// Always spawn clearly outside the thrower's body so flat/downhill throws do not blow up in-hand.
	return PiratePos + FVector2D(0.f, -10.f) + SafeNormal(Velocity) * 30.f;
}

FVector2D MutinySim::GetLaunchVelocity(const FPirate& Pirate, EWeapon Weapon, const FVector2D& PullVector) const
{
	// Slingshot: pulling back (opposite of launch direction). PullVector is world mouse - start.
	const FWeaponInfo& Info = WeaponInfo(Weapon);
	FVector2D LaunchDir = -PullVector;
	float Len = LaunchDir.Size();
	if (Len < 0.001f) return FVector2D(0.f, -Info.MinSpeed);
	float T = FMath::Clamp((Len - 24.f) / 210.f, 0.f, 1.f);
	float Speed = FMath::Lerp(Info.MinSpeed, Info.MaxSpeed, T);
	return SafeNormal(LaunchDir) * Speed;
}

bool MutinySim::ThrowSelf(int32 PirateId, const FVector2D& Velocity)
{
	if (Phase != EBattlePhase::Battle) return false;
	if (bResolving || bPlacing || bCannonAiming) return false;
	FPirate* P = FindPirate(PirateId);
	if (!P || !P->bAlive || P->Team != CurrentTurnTeam || P->bUsedThrowSelf) return false;
	P->Vel = Velocity;
	P->bGrounded = false;
	P->bSelfThrown = true;
	P->ThrowStartPos = P->Pos;
	P->bKnocked = false;
	P->bUsedThrowSelf = true;
	P->AirTime = 0.f;
	if (!bPreviewMode)
	{
		if (FPirateStats* St = FindStats(PirateId)) St->ThrowSelfCount++;
	}
	bResolving = true;
	bResolvingEndsTurn = false;
	ResolvingActorId = PirateId;
	ResolveAge = 0.f;
	ResolveSettleTimer = 0.f;
	return true;
}

void MutinySim::AddProjectile(const FProjectile& P)
{
	Projectiles.Add(P);
}

void MutinySim::SpawnWeaponProjectile(int32 PirateId, EWeapon Weapon, const FVector2D& Start, const FVector2D& Velocity, int32 TargetPirateId, int32 ShotId)
{
	FProjectile P;
	P.Id = NextProjectileId++;
	P.OwnerId = PirateId;
	const FPirate* Pir = FindPirate(PirateId);
	P.Team = Pir ? Pir->Team : CurrentTurnTeam;
	P.Kind = Weapon;
	P.Pos = Start;
	P.Vel = Velocity;
	P.Radius = WeaponInfo(Weapon).ProjRadius;
	P.TargetPirateId = TargetPirateId;
	P.ShotId = ShotId;
	switch (Weapon)
	{
	case EWeapon::Dynamite: P.MaxAge = 9.f; P.Fuse = 2.f; break;
	case EWeapon::Banana: P.MaxAge = 5.6f; P.bDetonatable = true; break;
	case EWeapon::Parachute: P.MaxAge = 16.f; break;
	case EWeapon::Cannon: P.MaxAge = 5.f; P.Radius = 9.f; break;
	case EWeapon::Anchor: P.MaxAge = 4.5f; P.Radius = WeaponInfo(EWeapon::Anchor).ProjRadius; break;
	case EWeapon::Voodoo: P.MaxAge = 7.f; P.VoodooLaunchVel = Velocity; break;
	case EWeapon::Boulder: P.MaxAge = 6.f; break;
	case EWeapon::Pieces: P.MaxAge = 4.5f; break;
	default: P.MaxAge = 6.f; break;
	}
	if (Weapon == EWeapon::Voodoo || Weapon == EWeapon::Anchor)
	{
		P.VoodooLaunchVel = Velocity;
	}
	AddProjectile(P);
}

bool MutinySim::UseProjectileWeapon(int32 PirateId, EWeapon Weapon, const FVector2D& LaunchVel, const FVector2D& TargetPos, int32 VoodooTarget)
{
	if (Phase != EBattlePhase::Battle) return false;
	if (bResolving || bPlacing || bCannonAiming || bPiecesMode) return false;
	if (Weapon == EWeapon::Pieces) return false;
	FPirate* P = FindPirate(PirateId);
	if (!P || !P->bAlive || P->Team != CurrentTurnTeam) return false;
	const FWeaponInfo& Info = WeaponInfo(Weapon);
	if (Info.bPlacement) return false;
	int32 Wi = static_cast<int32>(Weapon);
	if (P->Ammo[Wi] == 0) return false;

	if (Weapon == EWeapon::Voodoo)
	{
		if (VoodooTarget < 0) return false;
		const FPirate* Target = FindPirate(VoodooTarget);
		if (!Target || !Target->bAlive || Target->Team == P->Team) return false;
	}
	const int32 ShotId = NewShot(PirateId, Weapon);
	if (Weapon == EWeapon::Anchor)
	{
		FProjectile Pr;
		Pr.Id = NextProjectileId++;
		Pr.OwnerId = PirateId;
		Pr.Team = P->Team;
		Pr.Kind = EWeapon::Anchor;
		Pr.Pos = FVector2D(TargetPos.X, -40.f);
		Pr.Vel = FVector2D(0.f, 760.f);
		Pr.Radius = Info.ProjRadius;
		Pr.MaxAge = 4.5f;
		Pr.ShotId = ShotId;
		AddProjectile(Pr);
	}
	else
	{
		FVector2D Start = ProjectileSpawnPos(P->Pos, LaunchVel);
		SpawnWeaponProjectile(PirateId, Weapon, Start, LaunchVel, VoodooTarget, ShotId);
	}

	if (Weapon != EWeapon::Cherry) P->Ammo[Wi] = FMath::Max(0, P->Ammo[Wi] - 1);
	bResolving = true;
	bResolvingEndsTurn = true;
	ResolvingActorId = PirateId;
	WindX = 0.f;
	ResolveAge = 0.f;
	ResolveSettleTimer = 0.f;
	return true;
}

bool MutinySim::StartPlacementWeapon(int32 PirateId, EWeapon Weapon)
{
	if (Phase != EBattlePhase::Battle) return false;
	if (bResolving || bPlacing || bCannonAiming) return false;
	FPirate* P = FindPirate(PirateId);
	if (!P || !P->bAlive || P->Team != CurrentTurnTeam) return false;
	if (!WeaponInfo(Weapon).bPlacement) return false;
	int32 Wi = static_cast<int32>(Weapon);
	if (P->Ammo[Wi] == 0) return false;
	if (Weapon != EWeapon::Cherry) P->Ammo[Wi] = FMath::Max(0, P->Ammo[Wi] - 1);
	bPlacing = true;
	PlacingWeapon = Weapon;
	PlacingPirateId = PirateId;
	PlacementsLeft = WeaponInfo(Weapon).PackCount;
	ResolvingActorId = PirateId;
	return true;
}

void MutinySim::SpawnProp(EPropKind Kind, ETeam Team, int32 OwnerPirate, const FVector2D& Pos, int32 ShotId)
{
	FProp P;
	P.Id = NextPropId++;
	P.Kind = Kind;
	P.Team = Team;
	P.OwnerPirate = OwnerPirate;
	P.Pos = FVector2D(FMath::Clamp(Pos.X, 12.f, static_cast<float>(MapW - 12)), FMath::Clamp(Pos.Y, 10.f, static_cast<float>(WaterY + 30)));
	P.ShotId = ShotId;
	switch (Kind)
	{
	case EPropKind::Crate: P.Radius = 18.f; P.Hp = 30.f; break;
	case EPropKind::Barrel: P.Radius = 16.f; P.Hp = 20.f; break;
	case EPropKind::Cannon: P.Radius = 22.f; P.Hp = 60.f; break;
	}
	Props.Add(P);
}

bool MutinySim::PlacePropAt(const FVector2D& Pos)
{
	if (!bPlacing || PlacementsLeft <= 0) return false;
	EPropKind Kind = EPropKind::Crate;
	if (PlacingWeapon == EWeapon::Barrel) Kind = EPropKind::Barrel;
	const FPirate* Owner = FindPirate(PlacingPirateId);
	int32 ShotId = -1;
	if (Kind == EPropKind::Barrel)
	{
		// Each placed barrel is its own "shot"; it counts as a hit if its blast hurts an enemy.
		ShotId = NewShot(PlacingPirateId, EWeapon::Barrel);
	}
	else if (!bPreviewMode)
	{
		// Crates are pure cover: counted as weapon uses, never as shots for accuracy.
		if (FPirateStats* St = FindStats(PlacingPirateId)) St->WeaponUses[static_cast<int32>(EWeapon::Crate)]++;
	}
	SpawnProp(Kind, Owner ? Owner->Team : CurrentTurnTeam, PlacingPirateId, Pos, ShotId);
	PlacementsLeft--;
	if (PlacementsLeft <= 0) FinishPlacement();
	return true;
}

void MutinySim::FinishPlacement()
{
	if (!bPlacing) return;
	bPlacing = false;
	bResolving = true;
	bResolvingEndsTurn = true;
	ResolveAge = 0.f;
	ResolveSettleTimer = 0.f;
}

bool MutinySim::StartPiecesWeapon(int32 PirateId)
{
	if (Phase != EBattlePhase::Battle) return false;
	if (bResolving || bPlacing || bCannonAiming || bPiecesMode || bResolutionPending) return false;
	FPirate* P = FindPirate(PirateId);
	if (!P || !P->bAlive || P->Team != CurrentTurnTeam) return false;
	int32 Wi = static_cast<int32>(EWeapon::Pieces);
	if (P->Ammo[Wi] == 0) return false;
	P->Ammo[Wi] = FMath::Max(0, P->Ammo[Wi] - 1);
	bPiecesMode = true;
	PiecesPirateId = PirateId;
	PiecesLeft = 8;
	ResolvingActorId = PirateId;
	WindX = 0.f;
	return true;
}

bool MutinySim::ThrowPiece(const FVector2D& Velocity)
{
	if (Phase != EBattlePhase::Battle) return false;
	if (!bPiecesMode || PiecesLeft <= 0) return false;
	if (bResolving || bPlacing || bCannonAiming) return false;
	FPirate* P = FindPirate(PiecesPirateId);
	if (!P || !P->bAlive || P->Team != CurrentTurnTeam) return false;
	FProjectile Pr;
	Pr.Id = NextProjectileId++;
	Pr.OwnerId = PiecesPirateId;
	Pr.Team = P->Team;
	Pr.Kind = EWeapon::Pieces;
	Pr.Pos = ProjectileSpawnPos(P->Pos, Velocity);
	Pr.Vel = Velocity;
	Pr.Radius = 6.f;
	Pr.MaxAge = 4.5f;
	Pr.DamageScale = 1.f;
	Pr.ShotId = NewShot(PiecesPirateId, EWeapon::Pieces);
	AddProjectile(Pr);
	PiecesLeft--;
	ResolvingActorId = PiecesPirateId;
	WindX = 0.f;
	if (PiecesLeft <= 0)
	{
		// Last coin: close pieces mode and let the turn end once every coin has exploded.
		bPiecesMode = false;
		bResolving = true;
		bResolvingEndsTurn = true;
		ResolveAge = 0.f;
		ResolveSettleTimer = 0.f;
	}
	// Otherwise the next coin can be thrown immediately, even while earlier coins are still flying.
	return true;
}

void MutinySim::FinishPieces()
{
	if (!bPiecesMode || bResolving) return;
	bPiecesMode = false;
	PiecesLeft = 0;
	bResolving = true;
	bResolvingEndsTurn = true;
	ResolveAge = 0.f;
	ResolveSettleTimer = 0.f;
}

bool MutinySim::PlaceCannon(int32 PirateId, const FVector2D& Pos)
{
	if (Phase != EBattlePhase::Battle) return false;
	if (bResolving || bPlacing || bCannonAiming) return false;
	FPirate* P = FindPirate(PirateId);
	if (!P || !P->bAlive || P->Team != CurrentTurnTeam) return false;
	int32 Wi = static_cast<int32>(EWeapon::Cannon);
	if (P->Ammo[Wi] == 0) return false;
	FVector2D Clamped = Pos;
	FVector2D To = Clamped - P->Pos;
	float Dist = To.Size();
	if (Dist > 240.f)
	{
		Clamped = P->Pos + To / Dist * 240.f;
	}
	Clamped.Y = FMath::Clamp(Clamped.Y, 8.f, static_cast<float>(WaterY + 20));
	P->Ammo[Wi] = FMath::Max(0, P->Ammo[Wi] - 1);
	SpawnProp(EPropKind::Cannon, P->Team, PirateId, Clamped);
	AimingCannonPropId = Props.Last().Id;
	AimingPirateId = PirateId;
	bCannonAiming = true;
	ResolvingActorId = PirateId;
	return true;
}

FVector2D MutinySim::ComputeCannonMuzzle() const
{
	for (const FProp& Pr : Props)
	{
		if (!Pr.bDead && Pr.Id == AimingCannonPropId) return Pr.Pos;
	}
	return FVector2D::ZeroVector;
}

bool MutinySim::FireCannon(const FVector2D& AimDir)
{
	if (!bCannonAiming) return false;
	FVector2D Start = ComputeCannonMuzzle();
	if (Start.IsNearlyZero()) { bCannonAiming = false; return false; }
	FVector2D Dir = SafeNormal(AimDir);
	FProjectile Pr;
	Pr.Id = NextProjectileId++;
	Pr.OwnerId = AimingPirateId;
	const FPirate* P = FindPirate(AimingPirateId);
	Pr.Team = P ? P->Team : CurrentTurnTeam;
	Pr.Kind = EWeapon::Cannon;
	Pr.Pos = Start + Dir * 30.f;
	Pr.Vel = Dir * 1280.f;
	Pr.Radius = 9.f;
	Pr.MaxAge = 5.f;
	Pr.ShotId = NewShot(AimingPirateId, EWeapon::Cannon);
	AddProjectile(Pr);
	// The ship cannon is consumed by the shot and disappears immediately after firing.
	for (int32 i = Props.Num() - 1; i >= 0; --i)
	{
		if (Props[i].Id == AimingCannonPropId)
		{
			Props.RemoveAtSwap(i);
			break;
		}
	}
	bCannonAiming = false;
	AimingCannonPropId = -1;
	AimingPirateId = -1;
	bResolving = true;
	bResolvingEndsTurn = true;
	ResolveAge = 0.f;
	ResolveSettleTimer = 0.f;
	return true;
}

void MutinySim::CancelCannon()
{
	if (!bCannonAiming) return;
	for (int32 i = Props.Num() - 1; i >= 0; --i)
	{
		if (Props[i].Id == AimingCannonPropId) { Props.RemoveAtSwap(i); break; }
	}
	if (FPirate* P = FindPirate(AimingPirateId))
	{
		P->Ammo[static_cast<int32>(EWeapon::Cannon)] = FMath::Min(3, P->Ammo[static_cast<int32>(EWeapon::Cannon)] + 1);
	}
	bCannonAiming = false;
	AimingCannonPropId = -1;
	AimingPirateId = -1;
	ResolvingActorId = -1;
}

bool MutinySim::LaunchSeagull(int32 PirateId, const TArray<FVector2D>& Path, bool bAutoDrop)
{
	if (Phase != EBattlePhase::Battle) return false;
	if (bResolving || bPlacing || bCannonAiming) return false;
	FPirate* P = FindPirate(PirateId);
	if (!P || !P->bAlive || P->Team != CurrentTurnTeam) return false;
	int32 Wi = static_cast<int32>(EWeapon::Seagull);
	if (P->Ammo[Wi] == 0) return false;
	if (Path.Num() < 2) return false;
	P->Ammo[Wi] = FMath::Max(0, P->Ammo[Wi] - 1);
	Seagull = FSeagull();
	Seagull.bActive = true;
	Seagull.OwnerId = PirateId;
	Seagull.Team = P->Team;
	Seagull.Pos = P->Pos + FVector2D(0.f, -26.f);
	Seagull.Path = Path;
	// Ensure the path starts at the seagull's current position.
	Seagull.Path[0] = Seagull.Pos;
	Seagull.Segment = 0;
	Seagull.SegmentT = 0.f;
	Seagull.Speed = 620.f;
	Seagull.BombsLeft = 3;
	Seagull.bAutoDrop = bAutoDrop;
	Seagull.AutoDropped = 0;
	Seagull.Age = 0.f;
	Seagull.Traveled = 0.f;
	Seagull.TotalLength = 0.f;
	Seagull.ShotId = NewShot(PirateId, EWeapon::Seagull);
	for (int32 i = 1; i < Seagull.Path.Num(); ++i)
	{
		Seagull.TotalLength += FVector2D::Distance(Seagull.Path[i - 1], Seagull.Path[i]);
	}
	Seagull.Dir = SafeNormal(Seagull.Path[1] - Seagull.Path[0], FVector2D(1.f, 0.f));
	bResolving = true;
	bResolvingEndsTurn = true;
	ResolvingActorId = PirateId;
	ResolveAge = 0.f;
	ResolveSettleTimer = 0.f;
	return true;
}

bool MutinySim::DropSeagullBomb()
{
	if (!Seagull.bActive || Seagull.BombsLeft <= 0) return false;
	// Bird-poop bombs keep part of the seagull's forward momentum and fall in a parabola.
	FProjectile Pr;
	Pr.Id = NextProjectileId++;
	Pr.OwnerId = Seagull.OwnerId;
	Pr.Team = Seagull.Team;
	Pr.Kind = EWeapon::Seagull;
	Pr.Pos = Seagull.Pos + FVector2D(0.f, 8.f);
	Pr.Vel = FVector2D(Seagull.Dir.X * 250.f, 40.f + Seagull.Dir.Y * 120.f);
	Pr.Radius = 8.f;
	Pr.MaxAge = 6.f;
	Pr.DamageScale = 1.0f;
	Pr.ShotId = Seagull.ShotId;
	AddProjectile(Pr);
	Seagull.BombsLeft--;
	return true;
}

bool MutinySim::DetonateBanana()
{
	for (FProjectile& Pr : Projectiles)
	{
		if (!Pr.bDead && Pr.Kind == EWeapon::Banana && Pr.OwnerId == ResolvingActorId)
		{
			ImpactProjectile(Pr, Pr.Pos);
			Pr.bDead = true;
			return true;
		}
	}
	return false;
}

bool MutinySim::UseTidalWave(int32 PirateId)
{
	if (Phase != EBattlePhase::Battle) return false;
	if (bResolving || bPlacing || bCannonAiming) return false;
	FPirate* P = FindPirate(PirateId);
	if (!P || !P->bAlive || P->Team != CurrentTurnTeam) return false;
	int32 Wi = static_cast<int32>(EWeapon::TidalWave);
	if (P->Ammo[Wi] == 0) return false;
	P->Ammo[Wi] = FMath::Max(0, P->Ammo[Wi] - 1);
	Wave = FActiveWave();
	Wave.bActive = true;
	Wave.Team = P->Team;
	Wave.OwnerId = PirateId;
	Wave.ShotId = NewShot(PirateId, EWeapon::TidalWave);
	Wave.Dir = P->Team == ETeam::Red ? 1.f : -1.f;
	Wave.X = P->Team == ETeam::Red ? -120.f : MapW + 120.f;
	Wave.Speed = 1150.f;
	Wave.Height = 320.f;
	Wave.Age = 0.f;
	Wave.HitIds.Reset();
	// Extinguish fires near the water band.
	for (int32 i = Fires.Num() - 1; i >= 0; --i)
	{
		if (Fires[i].Pos.Y > WaterY - Wave.Height) Fires.RemoveAtSwap(i);
	}
	bResolving = true;
	bResolvingEndsTurn = true;
	ResolvingActorId = PirateId;
	ResolveAge = 0.f;
	ResolveSettleTimer = 0.f;
	return true;
}

void MutinySim::EndGo()
{
	if (bPlacing) FinishPlacement();
}

// ---------------------------------------------------------------------------
// Preview
// ---------------------------------------------------------------------------

FPreviewResult MutinySim::PreviewAction(int32 PirateId, EWeapon Weapon, const FVector2D& LaunchVel, const FVector2D& TargetPos, int32 VoodooTarget) const
{
	MutinySim Copy = *this;
	Copy.bPreviewMode = true;
	Copy.PreviewPoints.Reset();
	Copy.PreviewImpactPos = FVector2D::ZeroVector;
	Copy.PreviewImpactRadius = WeaponInfo(Weapon).Radius;
	Copy.bPreviewHasImpact = false;
	Copy.bPreviewHitWater = false;
	Copy.PreviewProjId = -1;
	Copy.Projectiles.Reset();
	Copy.Seagull.bActive = false;
	Copy.Wave.bActive = false;
	Copy.bResolving = false;
	Copy.bPlacing = false;
	Copy.bCannonAiming = false;
	Copy.Explosions.Reset();
	Copy.Splashes.Reset();
	Copy.FloatTexts.Reset();

	const FPirate* P = Copy.FindPirate(PirateId);
	if (!P) return FPreviewResult();

	FProjectile Pr;
	Pr.Id = Copy.NextProjectileId++;
	Pr.OwnerId = PirateId;
	Pr.Team = P->Team;
	Pr.Kind = Weapon;
	Pr.Radius = WeaponInfo(Weapon).ProjRadius;
	Pr.bPreview = true;
	Pr.MaxAge = 8.f;
	if (Weapon == EWeapon::Anchor)
	{
		Pr.Pos = FVector2D(TargetPos.X, -30.f);
		Pr.Vel = FVector2D(0.f, 760.f);
		Pr.Radius = WeaponInfo(Weapon).ProjRadius;
		Pr.MaxAge = 4.f;
	}
	else if (Weapon == EWeapon::Pieces)
	{
		Pr.Pos = ProjectileSpawnPos(P->Pos, LaunchVel);
		Pr.Vel = LaunchVel;
		Pr.Radius = 6.f;
		Pr.MaxAge = 4.f;
	}
	else
	{
		Pr.Pos = ProjectileSpawnPos(P->Pos, LaunchVel);
		Pr.Vel = LaunchVel;
		if (Weapon == EWeapon::Dynamite) { Pr.Fuse = 2.f; Pr.MaxAge = 9.f; }
		if (Weapon == EWeapon::Banana) { Pr.MaxAge = 5.6f; Pr.bDetonatable = true; }
		if (Weapon == EWeapon::Parachute) Pr.MaxAge = 10.f;
		if (Weapon == EWeapon::Voodoo) { Pr.VoodooLaunchVel = LaunchVel; Pr.TargetPirateId = VoodooTarget; }
	}
	Copy.PreviewProjId = Pr.Id;
	Copy.Projectiles.Add(Pr);

	const float Step = 1.f / 60.f;
	for (int32 i = 0; i < 450; ++i)
	{
		FProjectile* Active = nullptr;
		for (FProjectile& Q : Copy.Projectiles)
		{
			if (Q.Id == Copy.PreviewProjId) { Active = &Q; break; }
		}
		if (!Active) break;
		Copy.IntegrateProjectile(*Active, Step);
		if (Active->bDead) break;
		if (i % 2 == 0) Copy.PreviewPoints.Add(Active->Pos);
		if ((Weapon == EWeapon::Banana || Weapon == EWeapon::Dynamite) && Active->Pos.Y > Copy.WaterY + 20.f)
		{
			Copy.bPreviewHitWater = true;
			break;
		}
	}
	Copy.PreviewPoints.Add(Copy.PreviewImpactPos.IsNearlyZero() ? (Copy.Projectiles.Num() > 0 ? Copy.Projectiles[0].Pos : P->Pos) : Copy.PreviewImpactPos);

	FPreviewResult R;
	R.Points = Copy.PreviewPoints;
	R.ImpactPos = Copy.PreviewImpactPos;
	R.ExplosionRadius = Copy.PreviewImpactRadius;
	R.bHasImpact = Copy.bPreviewHasImpact;
	R.bHitWater = Copy.bPreviewHitWater;
	R.bValid = true;
	return R;
}

FPreviewResult MutinySim::PreviewSelfThrow(int32 PirateId, const FVector2D& Velocity) const
{
	MutinySim Copy = *this;
	Copy.bPreviewMode = true;
	Copy.PreviewPoints.Reset();
	Copy.bResolving = false;
	Copy.bPlacing = false;
	Copy.bCannonAiming = false;
	Copy.Projectiles.Reset();
	Copy.Seagull.bActive = false;
	Copy.Wave.bActive = false;
	FPirate* P = Copy.FindPirate(PirateId);
	if (!P) return FPreviewResult();
	P->Vel = Velocity;
	P->bGrounded = false;
	P->bSelfThrown = true;
	const float Step = 1.f / 60.f;
	bool bHitWater = false;
	for (int32 i = 0; i < 300; ++i)
	{
		FPirate* Q = Copy.FindPirate(PirateId);
		if (!Q || !Q->bAlive) { bHitWater = true; break; }
		Copy.IntegratePirate(*Q, Step);
		if (i % 2 == 0) Copy.PreviewPoints.Add(Q->Pos);
		if (!Q->bAlive || Q->Pos.Y + Q->Radius > Copy.WaterY)
		{
			bHitWater = true;
			break;
		}
		if (Q->bGrounded && i > 5) break;
	}
	FPreviewResult R;
	R.Points = Copy.PreviewPoints;
	if (const FPirate* Final = Copy.FindPirate(PirateId))
	{
		R.Points.Add(Final->Pos);
		R.ImpactPos = Final->Pos;
		if (!Final->bAlive || Final->Pos.Y + Final->Radius > Copy.WaterY) bHitWater = true;
	}
	R.bHasImpact = R.Points.Num() > 0;
	R.bHitWater = bHitWater;
	R.bValid = true;
	return R;
}

FPreviewResult MutinySim::PreviewCannon(const FVector2D& Start, const FVector2D& Dir) const
{
	MutinySim Copy = *this;
	Copy.bPreviewMode = true;
	Copy.PreviewPoints.Reset();
	Copy.PreviewImpactPos = FVector2D::ZeroVector;
	Copy.PreviewImpactRadius = WeaponInfo(EWeapon::Cannon).Radius;
	Copy.bPreviewHasImpact = false;
	Copy.Projectiles.Reset();
	Copy.Seagull.bActive = false;
	Copy.Wave.bActive = false;
	Copy.bResolving = false;

	FProjectile Pr;
	Pr.Id = Copy.NextProjectileId++;
	Pr.OwnerId = -1;
	Pr.Team = CurrentTurnTeam;
	Pr.Kind = EWeapon::Cannon;
	Pr.Pos = Start + SafeNormal(Dir) * 30.f;
	Pr.Vel = SafeNormal(Dir) * 1280.f;
	Pr.Radius = 9.f;
	Pr.MaxAge = 4.f;
	Pr.bPreview = true;
	Copy.PreviewProjId = Pr.Id;
	Copy.Projectiles.Add(Pr);
	const float Step = 1.f / 60.f;
	for (int32 i = 0; i < 300; ++i)
	{
		FProjectile* Active = nullptr;
		for (FProjectile& Q : Copy.Projectiles) if (Q.Id == Copy.PreviewProjId) { Active = &Q; break; }
		if (!Active) break;
		Copy.IntegrateProjectile(*Active, Step);
		if (Active->bDead) break;
		if (i % 2 == 0) Copy.PreviewPoints.Add(Active->Pos);
	}
	Copy.PreviewPoints.Add(Copy.PreviewImpactPos);
	FPreviewResult R;
	R.Points = Copy.PreviewPoints;
	R.ImpactPos = Copy.PreviewImpactPos;
	R.ExplosionRadius = Copy.PreviewImpactRadius;
	R.bHasImpact = Copy.bPreviewHasImpact;
	R.bValid = true;
	return R;
}

// ---------------------------------------------------------------------------
// Simulation update
// ---------------------------------------------------------------------------

void MutinySim::Update(float Delta)
{
	float Dt = FMath::Clamp(Delta, 0.f, 0.12f);
	UpdateFx(Dt);
	if (Phase != EBattlePhase::Battle) return;

	const float Step = 1.f / 120.f;
	float Remaining = Dt;
	int32 Guard = 0;
	while (Remaining > 0.0001f && Guard++ < 40)
	{
		float S = FMath::Min(Step, Remaining);
		Substep(S);
		Remaining -= S;
	}

	if (bResolving)
	{
		ResolveAge += Dt;
		if (!bResolvingEndsTurn && ResolvingActorId >= 0)
		{
			const FPirate* Actor = FindPirate(ResolvingActorId);
			if (!Actor || !Actor->bAlive) bResolvingEndsTurn = true;
		}
		bool bSettled = true;
		for (const FProjectile& P : Projectiles) if (!P.bDead) { bSettled = false; break; }
		if (bSettled && Seagull.bActive) bSettled = false;
		if (bSettled && Wave.bActive) bSettled = false;
		if (bSettled)
		{
			for (const FProp& Pr : Props) if (!Pr.bDead && !Pr.bGrounded) { bSettled = false; break; }
		}
		if (bSettled)
		{
			for (const FPirate& P : Pirates) if (P.bAlive && !P.bGrounded) { bSettled = false; break; }
		}
		if (bSettled) ResolveSettleTimer += Dt;
		else ResolveSettleTimer = 0.f;

		// A short settle tail keeps the end of an action snappy; the timeout is only a backstop.
		if (ResolveSettleTimer >= 0.08f || ResolveAge > 12.f)
		{
			bResolving = false;
			bResolutionPending = true;
			bPendingEndsTurn = bResolvingEndsTurn;
			bResolvingEndsTurn = true;
			ResolveSettleTimer = 0.f;
			ResolveAge = 0.f;
		}
	}
}

bool MutinySim::ConsumeResolution(bool& bOutEndsTurn)
{
	if (!bResolutionPending) return false;
	bResolutionPending = false;
	bOutEndsTurn = bPendingEndsTurn;
	return true;
}

void MutinySim::Substep(float Dt)
{
	// Pirates
	for (FPirate& P : Pirates)
	{
		if (P.bAlive) IntegratePirate(P, Dt);
	}
	// Props (gravity / triggers)
	UpdateProps(Dt);
	ResolvePropCollisions();
	ResolvePiratePropCollisions();
	// Projectiles
	for (int32 i = Projectiles.Num() - 1; i >= 0; --i)
	{
		FProjectile& Pr = Projectiles[i];
		if (Pr.bDead) { Projectiles.RemoveAtSwap(i); continue; }
		IntegrateProjectile(Pr, Dt);
		if (Pr.bDead) Projectiles.RemoveAtSwap(i);
	}
	// Seagull / wave / fires / chests
	UpdateSeagull(Dt);
	UpdateWave(Dt);
	UpdateFires(Dt);
	UpdateChests(Dt);
}

void MutinySim::IntegratePirate(FPirate& P, float Dt)
{
	const bool bWasGrounded = P.bGrounded;
	P.Vel.Y += 1250.f * Dt;
	if (P.bGrounded) P.Vel.X *= FMath::Exp(-9.f * Dt);
	else P.Vel.X *= FMath::Exp(-0.15f * Dt);
	float Speed = P.Vel.Size();
	if (Speed > 1800.f) P.Vel *= 1800.f / Speed;
	const float PreCollisionVelY = P.Vel.Y;

	FVector2D Norm = FVector2D::ZeroVector;
	float ImpactSpeed = 0.f;
	bool bHit = ResolveCircleTerrain(P.Pos, P.Vel, P.Radius, Dt, 0.04f, Norm, ImpactSpeed);
	P.bGrounded = bHit && Norm.Y < -0.35f;

	if (bHit && !bWasGrounded)
	{
		P.bKnocked = false;
		// Only a descending contact counts as landing; the launch frame still grazes the ground.
		if (P.bSelfThrown && PreCollisionVelY > 30.f)
		{
			AddSelfThrowDistance(P);
		}
	}
	if (P.bGrounded)
	{
		if (FMath::Abs(P.Vel.X) < 5.f) P.Vel.X = 0.f;
	}
	if (P.bAlive && P.Pos.Y > WaterY + 10.f)
	{
		KillPirate(P, true);
	}
	else if (P.bAlive && P.Pos.Y > MapH + 200.f)
	{
		KillPirate(P, true);
	}
	// fell out of the world sideways safety
	if (P.bAlive && (P.Pos.X < -60.f || P.Pos.X > MapW + 60.f))
	{
		KillPirate(P, true);
	}
}

void MutinySim::IntegrateProp(FProp& P, float Dt)
{
	P.Age += Dt;
	P.Vel.Y += 1250.f * Dt;
	if (P.bGrounded) P.Vel.X *= FMath::Exp(-8.f * Dt);
	float Sp = P.Vel.Size();
	if (Sp > 1500.f) P.Vel *= 1500.f / Sp;
	FVector2D Norm = FVector2D::ZeroVector;
	float Impact = 0.f;
	bool bHit = ResolveCircleTerrain(P.Pos, P.Vel, P.Radius, Dt, 0.05f, Norm, Impact);
	P.bGrounded = bHit && Norm.Y < -0.35f;
	P.Angle += P.Vel.X * Dt * 0.02f;
	if (P.Pos.Y > WaterY + 8.f)
	{
		P.bDead = true;
		Splash(P.Pos);
	}
}

void MutinySim::UpdateProps(float Dt)
{
	for (int32 i = Props.Num() - 1; i >= 0; --i)
	{
		FProp& P = Props[i];
		if (P.bDead) { Props.RemoveAtSwap(i); continue; }
		if (P.bTriggered)
		{
			P.TriggerTimer -= Dt;
			if (P.TriggerTimer <= 0.f && !P.bDead)
			{
				FVector2D Pos = P.Pos;
				EPropKind Kind = P.Kind;
				ETeam Team = P.Team;
				P.bDead = true;
				if (Kind == EPropKind::Barrel)
				{
					ExplodeAt(Pos, 95.f, 40.f, 480.f, Team, P.OwnerPirate, EWeapon::Barrel, P.ShotId);
				}
				continue;
			}
			if (P.bDead) continue;
		}
		IntegrateProp(P, Dt);
	}
}

FVector2D MutinySim::PropHalfExtent(const FProp& P) const
{
	const float H = P.Radius + 1.f;
	switch (P.Kind)
	{
	case EPropKind::Crate: return FVector2D(H, H);
	case EPropKind::Barrel: return FVector2D(H, H + 2.f);
	case EPropKind::Cannon: return FVector2D(H + 2.f, H - 3.f);
	default: return FVector2D(H, H);
	}
}

void MutinySim::ResolvePropCollisions()
{
	if (Props.Num() < 2) return;
	for (int32 Iter = 0; Iter < 3; ++Iter)
	{
		for (int32 i = 0; i < Props.Num(); ++i)
		{
			FProp& A = Props[i];
			if (A.bDead) continue;
			const FVector2D HA = PropHalfExtent(A);
			for (int32 j = i + 1; j < Props.Num(); ++j)
			{
				FProp& B = Props[j];
				if (B.bDead) continue;
				const FVector2D HB = PropHalfExtent(B);
				const FVector2D D = B.Pos - A.Pos;
				const float PX = (HA.X + HB.X) - FMath::Abs(D.X);
				if (PX <= 0.f) continue;
				const float PY = (HA.Y + HB.Y) - FMath::Abs(D.Y);
				if (PY <= 0.f) continue;
				if (PX < PY)
				{
					const float S = D.X >= 0.f ? 1.f : -1.f;
					const float Corr = PX * 0.5f;
					A.Pos.X -= S * Corr;
					B.Pos.X += S * Corr;
					const float Rel = (B.Vel.X - A.Vel.X) * S;
					if (Rel < 0.f)
					{
						const float J = -(1.f + 0.04f) * Rel * 0.5f;
						A.Vel.X -= J * S;
						B.Vel.X += J * S;
					}
				}
				else
				{
					const float S = D.Y >= 0.f ? 1.f : -1.f; // S>0: B is below A, so A rests on B.
					const float Corr = PY * 0.5f;
					A.Pos.Y -= S * Corr;
					B.Pos.Y += S * Corr;
					const float Rel = (B.Vel.Y - A.Vel.Y) * S;
					if (Rel < 0.f)
					{
						const float J = -(1.f + 0.02f) * Rel * 0.5f;
						A.Vel.Y -= J * S;
						B.Vel.Y += J * S;
					}
					// Friction between stacked boxes.
					const float AvgX = (A.Vel.X + B.Vel.X) * 0.5f;
					A.Vel.X = FMath::Lerp(A.Vel.X, AvgX, 0.35f);
					B.Vel.X = FMath::Lerp(B.Vel.X, AvgX, 0.35f);
					if (S > 0.f)
					{
						if (A.Vel.Y > B.Vel.Y) A.Vel.Y = B.Vel.Y;
						if (B.bGrounded) A.bGrounded = true;
					}
					else
					{
						if (B.Vel.Y > A.Vel.Y) B.Vel.Y = A.Vel.Y;
						if (A.bGrounded) B.bGrounded = true;
					}
				}
			}
		}
	}
}

void MutinySim::ResolvePiratePropCollisions()
{
	if (Props.Num() == 0) return;
	for (FProp& P : Props)
	{
		if (P.bDead) continue;
		const FVector2D HE = PropHalfExtent(P);
		for (FPirate& Pir : Pirates)
		{
			if (!Pir.bAlive) continue;
			const FVector2D Closest(FMath::Clamp(Pir.Pos.X, P.Pos.X - HE.X, P.Pos.X + HE.X),
				FMath::Clamp(Pir.Pos.Y, P.Pos.Y - HE.Y, P.Pos.Y + HE.Y));
			FVector2D Delta = Pir.Pos - Closest;
			const float DistSq = Delta.SizeSquared();
			const float RR = Pir.Radius + 1.f;
			if (DistSq >= RR * RR) continue;
			FVector2D N;
			float Pen;
			if (DistSq > 0.0001f)
			{
				const float Dist = FMath::Sqrt(DistSq);
				N = Delta / Dist;
				Pen = RR - Dist;
			}
			else
			{
				const float DL = Pir.Pos.X - (P.Pos.X - HE.X);
				const float DR = (P.Pos.X + HE.X) - Pir.Pos.X;
				const float DT = Pir.Pos.Y - (P.Pos.Y - HE.Y);
				const float DB = (P.Pos.Y + HE.Y) - Pir.Pos.Y;
				const float M = FMath::Min(FMath::Min(DL, DR), FMath::Min(DT, DB));
				if (M == DL) { N = FVector2D(-1.f, 0.f); Pen = RR + DL; }
				else if (M == DR) { N = FVector2D(1.f, 0.f); Pen = RR + DR; }
				else if (M == DT) { N = FVector2D(0.f, -1.f); Pen = RR + DT; }
				else { N = FVector2D(0.f, 1.f); Pen = RR + DB; }
			}
			Pir.Pos += N * Pen;
			const float Vn = Pir.Vel.Dot(N);
			if (Vn < 0.f) Pir.Vel -= (1.f + 0.05f) * Vn * N;
			if (N.Y < -0.55f)
			{
				// Standing on top of a crate/barrel.
				Pir.bGrounded = true;
				if (Pir.Vel.Y > 0.f) Pir.Vel.Y = 0.f;
			}
			if (FMath::Abs(N.X) > 0.7f && Pir.bGrounded)
			{
				// Walking/pushing against a box nudges it physically.
				P.Vel.X += -N.X * FMath::Clamp(FMath::Abs(Pir.Vel.X) * 0.12f, 0.f, 70.f);
			}
		}
	}
}

void MutinySim::TriggerPropExplosion(FProp& P, float Delay)
{
	if (P.bDead || P.bTriggered) return;
	if (P.Kind == EPropKind::Barrel)
	{
		P.bTriggered = true;
		P.TriggerTimer = Delay;
	}
}

void MutinySim::IntegrateProjectile(FProjectile& P, float Dt)
{
	P.Age += Dt;
	const FWeaponInfo& Info = WeaponInfo(P.Kind);

	if (P.Age > P.MaxAge)
	{
		if (P.Kind == EWeapon::Dynamite || P.Kind == EWeapon::Banana || P.Kind == EWeapon::Parachute || P.Kind == EWeapon::Rum)
		{
			ImpactProjectile(P, P.Pos);
		}
		else if (P.Kind == EWeapon::Boulder)
		{
			if (bPreviewMode && !bPreviewHasImpact) { PreviewImpactPos = P.Pos; PreviewImpactRadius = Info.Radius; bPreviewHasImpact = true; }
		}
		P.bDead = true;
		return;
	}

	bool bChute = (P.Kind == EWeapon::Parachute && P.Age > 0.35f && P.Vel.Y > 0.f);
	float G = 1300.f * Info.GravityScale;
	if (P.Kind == EWeapon::Cannon) G = 75.f;
	if (bChute) G = 110.f;
	P.Vel.Y += G * Dt;
	if (bChute)
	{
		if (P.Vel.Y > 95.f) P.Vel.Y = 95.f;
		P.Vel.X += (WindX - P.Vel.X) * 2.2f * Dt;
	}
	if (P.Kind == EWeapon::Boulder && P.bGrounded) P.Vel.X *= FMath::Exp(-2.5f * Dt);
	float Sp = P.Vel.Size();
	if (Sp > 1700.f) P.Vel *= 1700.f / Sp;

	float Rest = Info.bBouncy ? Info.Bounce : 0.f;
	if (P.Kind == EWeapon::Boulder) Rest = 0.26f;
	FVector2D Norm = FVector2D::ZeroVector;
	float ImpactSpeed = 0.f;
	bool bHit = ResolveCircleTerrain(P.Pos, P.Vel, P.Radius, Dt, Rest, Norm, ImpactSpeed);
	if (bHit)
	{
		P.bGrounded = Norm.Y < -0.35f;
		if (P.Kind == EWeapon::Boulder && P.bGrounded)
		{
			P.Vel.X *= FMath::Exp(-3.2f * Dt);
		}
	}

	if (P.Kind == EWeapon::Dynamite || P.Kind == EWeapon::Banana || P.Kind == EWeapon::Boulder)
	{
		if (bHit && P.Vel.Size() < 55.f) P.RestTime += Dt;
		else if (!P.bGrounded) P.RestTime = FMath::Max(0.f, P.RestTime - Dt * 0.5f);

		if (P.Kind == EWeapon::Dynamite)
		{
			if (P.RestTime > 0.28f)
			{
				P.Fuse -= Dt;
				if (P.Fuse <= 0.f)
				{
					ImpactProjectile(P, P.Pos);
					P.bDead = true;
					return;
				}
			}
		}
		else if (P.Kind == EWeapon::Banana)
		{
			if (P.Age > 5.2f)
			{
				ImpactProjectile(P, P.Pos);
				P.bDead = true;
				return;
			}
		}
		else if (P.Kind == EWeapon::Boulder)
		{
			if (P.RestTime > 0.55f || P.Age > 5.2f)
			{
				if (bPreviewMode && !bPreviewHasImpact) { PreviewImpactPos = P.Pos; PreviewImpactRadius = Info.Radius; bPreviewHasImpact = true; }
				P.bDead = true;
				return;
			}
		}
	}
	else if (bHit)
	{
		ImpactProjectile(P, P.Pos);
		P.bDead = true;
		return;
	}

	if (P.Pos.Y > WaterY + 12.f)
	{
		Splash(P.Pos);
		P.bDead = true;
		if (bPreviewMode)
		{
			bPreviewHitWater = true;
			if (!bPreviewHasImpact) { PreviewImpactPos = P.Pos; bPreviewHasImpact = true; }
		}
		return;
	}

	// Pirate collision
	if (P.Kind != EWeapon::Voodoo && P.Kind != EWeapon::Dynamite && P.Kind != EWeapon::Banana)
	{
		for (FPirate& Pir : Pirates)
		{
			if (!Pir.bAlive) continue;
			// Do not let a freshly thrown projectile detonate on its own thrower in the first frames.
			if (Pir.Id == P.OwnerId && P.Age < 0.22f) continue;
			float RR = P.Radius + Pir.Radius;
			if (FVector2D::DistSquared(P.Pos, Pir.Pos) <= RR * RR)
			{
				if (P.Kind == EWeapon::Boulder)
				{
					if (!P.HitIds.Contains(Pir.Id))
					{
						P.HitIds.Add(Pir.Id);
						FVector2D Dir = SafeNormal(P.Vel, FVector2D(0.f, -1.f));
						float Push = FMath::Clamp(P.Vel.Size() * 0.75f, 220.f, 900.f);
						Pir.Vel += Dir * Push + FVector2D(0.f, -170.f);
						Pir.bGrounded = false;
						Pir.bKnocked = true;
						Pir.AirTime = 0.f;
						Pir.HitFlash = 0.2f;
						FDamageSource Src;
						Src.PirateId = P.OwnerId; Src.Team = P.Team; Src.Weapon = P.Kind; Src.ShotId = P.ShotId;
						if (!bPreviewMode)
						{
							if (FPirateStats* St = FindStats(Pir.Id)) St->KnockedCount++;
						}
						DamagePirate(Pir, Info.Damage, Pir.Pos + FVector2D(0.f, -44.f), FLinearColor(1.f, 0.8f, 0.3f), &Src);
						P.Vel *= 0.55f;
						if (bPreviewMode)
						{
							PreviewImpactPos = Pir.Pos; PreviewImpactRadius = Info.Radius; bPreviewHasImpact = true;
							P.bDead = true; return;
						}
					}
				}
				else
				{
					ImpactProjectile(P, P.Pos);
					P.bDead = true;
					return;
				}
			}
		}
	}

	// Prop collision
	for (FProp& Prop : Props)
	{
		if (Prop.bDead) continue;
		float RR = P.Radius + Prop.Radius;
		if (FVector2D::DistSquared(P.Pos, Prop.Pos) <= RR * RR)
		{
			if (P.Kind == EWeapon::Boulder)
			{
				Prop.Hp -= 20.f;
				if (Prop.Kind == EPropKind::Barrel) TriggerPropExplosion(Prop, 0.05f);
				else if (Prop.Hp <= 0.f) Prop.bDead = true;
				P.Vel *= 0.6f;
			}
			else if (Info.bBouncy)
			{
				FVector2D N2 = SafeNormal(P.Pos - Prop.Pos, FVector2D(0.f, -1.f));
				float Vn = P.Vel.Dot(N2);
				if (Vn < 0.f) P.Vel -= (1.f + Info.Bounce) * Vn * N2;
				P.Pos = Prop.Pos + N2 * (RR + 1.f);
				P.RestTime = 0.f;
			}
			else
			{
				// 木箱挡下敌方一发（掩体奖励）：记到摆这个木箱的人头上。
				if (!bPreviewMode && Prop.Kind == EPropKind::Crate && Prop.Team != P.Team)
				{
					if (FPirateStats* St = FindStats(Prop.OwnerPirate)) St->CrateBlocks++;
				}
				ImpactProjectile(P, P.Pos);
				P.bDead = true;
				return;
			}
		}
	}
}

void MutinySim::ImpactProjectile(FProjectile& Proj, const FVector2D& At)
{
	if (Proj.bDead) return;
	const EWeapon K = Proj.Kind;
	const FWeaponInfo& Info = WeaponInfo(K);
	if (Proj.bPreview)
	{
		Proj.bDead = true;
		if (!bPreviewHasImpact || !bPreviewMode)
		{
			PreviewImpactPos = At;
			PreviewImpactRadius = (K == EWeapon::Voodoo) ? 0.f : Info.Radius;
			bPreviewHasImpact = true;
		}
		if (!bPreviewMode) return;
		if (K == EWeapon::Voodoo)
		{
			// Preview just stops where the doll lands.
			PreviewImpactRadius = 0.f;
		}
		return;
	}

	switch (K)
	{
	case EWeapon::Cherry:
		ExplodeAt(At, Info.Radius, Info.Damage * Proj.DamageScale, Info.Knockback, Proj.Team, Proj.OwnerId, K, Proj.ShotId);
		break;
	case EWeapon::Dynamite:
		ExplodeAt(At, Info.Radius, Info.Damage, Info.Knockback, Proj.Team, Proj.OwnerId, K, Proj.ShotId);
		break;
	case EWeapon::Rum:
		ExplodeAt(At, Info.Radius, Info.Damage, Info.Knockback, Proj.Team, Proj.OwnerId, K, Proj.ShotId);
		AddFire(At, 80.f, 2, Proj.Team, Proj.OwnerId, Proj.ShotId, K);
		break;
	case EWeapon::Banana:
		ExplodeAt(At, Info.Radius, Info.Damage, Info.Knockback, Proj.Team, Proj.OwnerId, K, Proj.ShotId);
		break;
	case EWeapon::Parachute:
		ExplodeAt(At, Info.Radius, Info.Damage, Info.Knockback, Proj.Team, Proj.OwnerId, K, Proj.ShotId);
		break;
	case EWeapon::Seagull:
		// Bird-poop bombs dropped by the seagull: 30 center damage with strong knockback.
		ExplodeAt(At, Info.Radius, Info.Damage, Info.Knockback, Proj.Team, Proj.OwnerId, K, Proj.ShotId);
		break;
	case EWeapon::Pieces:
		// Every coin hits as hard as a cherry bomb (same blast radius and damage).
		ExplodeAt(At, Info.Radius, WeaponInfo(EWeapon::Cherry).Damage * Proj.DamageScale, Info.Knockback, Proj.Team, Proj.OwnerId, K, Proj.ShotId);
		break;
	case EWeapon::Cannon:
		ExplodeAt(At, Info.Radius, Info.Damage, Info.Knockback, Proj.Team, Proj.OwnerId, K, Proj.ShotId);
		break;
	case EWeapon::Anchor:
		ExplodeAt(At, Info.Radius, Info.Damage, Info.Knockback, Proj.Team, Proj.OwnerId, K, Proj.ShotId);
		break;
	case EWeapon::Voodoo:
		if (FPirate* Target = FindPirate(Proj.TargetPirateId))
		{
			if (Target->bAlive)
			{
				Target->Vel = Proj.VoodooLaunchVel * 0.9f;
				Target->bGrounded = false;
				Target->bKnocked = true;
				Target->AirTime = 0.f;
				AddFloat(Target->Pos + FVector2D(0.f, -48.f), TEXT("巫毒!"), FLinearColor(0.8f, 0.45f, 1.f));
				if (!bPreviewMode)
				{
					Target->LastDamagerId = Proj.OwnerId;
					Target->LastDamagerTeam = Proj.Team;
					Target->LastDamageTime = ElapsedTime;
					Target->LastDamagerWeapon = EWeapon::Voodoo;
					if (FPirateStats* TS = FindStats(Target->Id))
					{
						TS->VoodooHits++;
						TS->KnockedCount++;
					}
					MarkShotHit(Proj.ShotId, true);
				}
			}
		}
		break;
	case EWeapon::Boulder:
		if (bPreviewMode)
		{
			if (!bPreviewHasImpact) { PreviewImpactPos = At; PreviewImpactRadius = Info.Radius; bPreviewHasImpact = true; }
		}
		break;
	default:
		break;
	}
	Proj.bDead = true;
}

bool MutinySim::FindTerrainNormal(const FVector2D& Pos, float Radius, FVector2D& OutNormal, float& OutPenetration) const
{
	const int32 Cell = Terrain.Cell;
	int32 Cx0 = FMath::FloorToInt((Pos.X - Radius) / Cell);
	int32 Cx1 = FMath::FloorToInt((Pos.X + Radius) / Cell);
	int32 Cy0 = FMath::FloorToInt((Pos.Y - Radius) / Cell);
	int32 Cy1 = FMath::FloorToInt((Pos.Y + Radius) / Cell);
	float BestPen = 0.f;
	FVector2D BestN = FVector2D::ZeroVector;
	for (int32 Cy = Cy0; Cy <= Cy1; ++Cy)
	{
		for (int32 Cx = Cx0; Cx <= Cx1; ++Cx)
		{
			if (!Terrain.IsSolidCell(Cx, Cy)) continue;
			// Cell bounds; treat the map sides as tall walls.
			float MinX = Cx * Cell;
			float MaxX = (Cx + 1) * Cell;
			float MinY = Cy * Cell;
			float MaxY = (Cy + 1) * Cell;
			if (Cx < 0) { MinX = -100000.f; MaxX = 0.f; }
			if (Cx >= Terrain.W) { MinX = static_cast<float>(Terrain.W * Cell); MaxX = 100000.f; }
			float Qx = FMath::Clamp(Pos.X, MinX, MaxX);
			float Qy = FMath::Clamp(Pos.Y, MinY, MaxY);
			FVector2D Delta(Pos.X - Qx, Pos.Y - Qy);
			float DistSq = Delta.X * Delta.X + Delta.Y * Delta.Y;
			if (DistSq >= Radius * Radius) continue;
			FVector2D N;
			float Pen;
			if (DistSq > 0.0001f)
			{
				float Dist = FMath::Sqrt(DistSq);
				N = Delta / Dist;
				Pen = Radius - Dist;
			}
			else
			{
				// Center is inside the solid cell: push toward the nearest face.
				float DL = Pos.X - MinX;
				float DR = MaxX - Pos.X;
				float DT = Pos.Y - MinY;
				float DB = MaxY - Pos.Y;
				float M = FMath::Min(FMath::Min(DL, DR), FMath::Min(DT, DB));
				if (M == DL) { N = FVector2D(1.f, 0.f); Pen = Radius + DL; }
				else if (M == DR) { N = FVector2D(-1.f, 0.f); Pen = Radius + DR; }
				else if (M == DT) { N = FVector2D(0.f, 1.f); Pen = Radius + DT; }
				else { N = FVector2D(0.f, -1.f); Pen = Radius + DB; }
			}
			// Prefer the normal that pushes most vertically upward (floor support) when tie.
			if (Pen > BestPen || (FMath::IsNearlyEqual(Pen, BestPen, 0.2f) && N.Y < BestN.Y))
			{
				BestPen = Pen;
				BestN = N;
			}
		}
	}
	if (BestPen > 0.f)
	{
		OutNormal = BestN;
		OutPenetration = BestPen;
		return true;
	}
	return false;
}

bool MutinySim::ResolveCircleTerrain(FVector2D& Pos, FVector2D& Vel, float Radius, float Dt, float Restitution, FVector2D& OutNormal, float& OutImpactSpeed)
{
	bool bAny = false;
	OutNormal = FVector2D::ZeroVector;
	OutImpactSpeed = 0.f;
	float Dist = Vel.Size() * Dt;
	int32 Steps = FMath::Clamp(FMath::CeilToInt(Dist / 4.f), 1, 8);
	float SubDt = Dt / static_cast<float>(Steps);
	for (int32 S = 0; S < Steps; ++S)
	{
		Pos += Vel * SubDt;
		for (int32 Iter = 0; Iter < 3; ++Iter)
		{
			bool bHit = false;
			FVector2D N = FVector2D::ZeroVector;
			float Pen = 0.f;

			// World side walls.
			if (Pos.X - Radius < 0.f)
			{
				N = FVector2D(1.f, 0.f); Pen = Radius - Pos.X;
			}
			else if (Pos.X + Radius > static_cast<float>(MapW))
			{
				N = FVector2D(-1.f, 0.f); Pen = Pos.X + Radius - MapW;
			}
			else
			{
				bHit = FindTerrainNormal(Pos, Radius, N, Pen);
			}
			if (!bHit && Pen <= 0.f) break;

			if (!bHit) bHit = true;
			Pos += N * (Pen + 0.02f);
			float Vn = Vel.Dot(N);
			if (Vn < 0.f)
			{
				OutImpactSpeed = FMath::Max(OutImpactSpeed, -Vn);
				Vel -= (1.f + Restitution) * Vn * N;
				if (Restitution <= 0.001f)
				{
					// Kill velocity along the contact normal.
					float Rem = Vel.Dot(N);
					if (Rem < 0.f) Vel -= Rem * N;
				}
			}
			OutNormal = N;
			bAny = true;
		}
	}
	return bAny;
}

void MutinySim::UpdateFires(float Dt)
{
	for (int32 i = Fires.Num() - 1; i >= 0; --i)
	{
		FFireZone& F = Fires[i];
		F.Age += Dt;
		F.TickTimer -= Dt;
		if (F.TickTimer <= 0.f)
		{
			F.TickTimer = 0.5f;
			FDamageSource Src;
			Src.PirateId = F.OwnerId; Src.Team = F.Team; Src.Weapon = F.Weapon; Src.ShotId = F.ShotId;
			for (FPirate& P : Pirates)
			{
				if (!P.bAlive) continue;
				if (FVector2D::DistSquared(P.Pos, F.Pos) < FMath::Square(F.Radius + P.Radius * 0.3f))
				{
					DamagePirate(P, 4.f, P.Pos + FVector2D(0.f, -40.f), FLinearColor(1.f, 0.55f, 0.15f), &Src);
				}
			}
			for (FProp& Pr : Props)
			{
				if (!Pr.bDead && Pr.Kind == EPropKind::Barrel &&
					FVector2D::DistSquared(Pr.Pos, F.Pos) < FMath::Square(F.Radius) && !Pr.bTriggered)
				{
					TriggerPropExplosion(Pr, 0.12f);
				}
			}
		}
	}
}

void MutinySim::AddFire(const FVector2D& Center, float Radius, int32 Turns, ETeam Team, int32 OwnerId, int32 ShotId, EWeapon SourceWeapon)
{
	FFireZone F;
	F.Pos = Center;
	F.Radius = Radius;
	F.TurnsLeft = Turns;
	F.Team = Team;
	F.OwnerId = OwnerId;
	F.ShotId = ShotId;
	F.Weapon = SourceWeapon;
	F.TickTimer = 0.2f;
	Fires.Add(F);
}

void MutinySim::UpdateSeagull(float Dt)
{
	if (!Seagull.bActive) return;
	Seagull.Age += Dt;
	if (Seagull.Age > 11.f || Seagull.Path.Num() < 2)
	{
		Seagull.bActive = false;
		return;
	}
	while (Seagull.Segment < Seagull.Path.Num() - 1)
	{
		FVector2D Target = Seagull.Path[Seagull.Segment + 1];
		FVector2D Delta = Target - Seagull.Pos;
		float Dist = Delta.Size();
		float Move = Seagull.Speed * Dt;
		if (Dist > 1.f) Seagull.Dir = Delta / Dist;
		if (Dist <= Move || Dist < 1.f)
		{
			Seagull.Pos = Target;
			Seagull.Segment++;
			Seagull.Traveled += Dist;
			Dt = FMath::Max(0.f, Dt - Dist / Seagull.Speed);
		}
		else
		{
			Seagull.Pos += Delta / Dist * Move;
			Seagull.Traveled += Move;
			break;
		}
		if (Dt <= 0.f) break;
	}

	if (Seagull.bAutoDrop)
	{
		float Progress = Seagull.TotalLength > 1.f ? FMath::Clamp(Seagull.Traveled / Seagull.TotalLength, 0.f, 1.f) : 1.f;
		static const float Thresholds[3] = { 0.22f, 0.5f, 0.78f };
		while (Seagull.AutoDropped < 3 && Seagull.BombsLeft > 0 && Progress >= Thresholds[Seagull.AutoDropped])
		{
			DropSeagullBomb();
			Seagull.AutoDropped++;
		}
		if (Seagull.AutoDropped >= 3 && Seagull.BombsLeft <= 0)
		{
			Seagull.bActive = false;
			return;
		}
	}

	if (Seagull.Segment >= Seagull.Path.Num() - 1)
	{
		// Drop remaining auto bombs, then finish.
		if (Seagull.bAutoDrop && Seagull.BombsLeft > 0)
		{
			while (Seagull.BombsLeft > 0) DropSeagullBomb();
		}
		Seagull.bActive = false;
	}
}

void MutinySim::UpdateWave(float Dt)
{
	if (!Wave.bActive) return;
	Wave.Age += Dt;
	Wave.X += Wave.Dir * Wave.Speed * Dt;

	for (FPirate& P : Pirates)
	{
		if (!P.bAlive || Wave.HitIds.Contains(P.Id)) continue;
		if (FMath::Abs(P.Pos.X - Wave.X) < 130.f && P.Pos.Y > WaterY - Wave.Height)
		{
			Wave.HitIds.Add(P.Id);
			P.Vel += FVector2D(Wave.Dir * 540.f, -300.f);
			P.bGrounded = false;
			P.bKnocked = true;
			P.AirTime = 0.f;
			if (!bPreviewMode)
			{
				if (FPirateStats* St = FindStats(P.Id)) St->KnockedCount++;
			}
			FDamageSource Src;
			Src.PirateId = Wave.OwnerId; Src.Team = Wave.Team; Src.Weapon = EWeapon::TidalWave; Src.ShotId = Wave.ShotId;
			DamagePirate(P, 45.f, P.Pos + FVector2D(0.f, -46.f), FLinearColor(0.4f, 0.8f, 1.f), &Src);
			Splash(P.Pos);
		}
	}
	for (int32 i = Fires.Num() - 1; i >= 0; --i)
	{
		if (FMath::Abs(Fires[i].Pos.X - Wave.X) < 170.f) Fires.RemoveAtSwap(i);
	}
	for (int32 i = Projectiles.Num() - 1; i >= 0; --i)
	{
		if (!Projectiles[i].bDead && FMath::Abs(Projectiles[i].Pos.X - Wave.X) < 120.f && Projectiles[i].Pos.Y > WaterY - Wave.Height)
		{
			Splash(Projectiles[i].Pos);
			Projectiles[i].bDead = true;
		}
	}
	for (FProp& Pr : Props)
	{
		if (!Pr.bDead && FMath::Abs(Pr.Pos.X - Wave.X) < 120.f && Pr.Pos.Y > WaterY - Wave.Height)
		{
			Pr.bDead = true;
			Splash(Pr.Pos);
		}
	}
	if (Wave.X < -180.f || Wave.X > MapW + 180.f)
	{
		Wave.bActive = false;
	}
}

void MutinySim::UpdateChests(float Dt)
{
	for (int32 i = Chests.Num() - 1; i >= 0; --i)
	{
		FChest& C = Chests[i];
		IntegrateChest(C, Dt);
		if (C.Pos.Y > WaterY + 12.f)
		{
			Splash(C.Pos);
			Chests.RemoveAtSwap(i);
			continue;
		}
		bool bOpened = false;
		for (FPirate& P : Pirates)
		{
			if (!P.bAlive) continue;
			if (FVector2D::DistSquared(C.Pos, P.Pos) <= FMath::Square(P.Radius + 28.f))
			{
				OpenChest(C, P);
				bOpened = true;
				break;
			}
		}
		if (bOpened) Chests.RemoveAtSwap(i);
	}
}

void MutinySim::IntegrateChest(FChest& C, float Dt)
{
	C.Age += Dt;
	C.Vel.Y += 900.f * Dt;
	if (C.bGrounded) C.Vel.X *= FMath::Exp(-8.f * Dt);
	FVector2D Norm = FVector2D::ZeroVector;
	float Impact = 0.f;
	bool bHit = ResolveCircleTerrain(C.Pos, C.Vel, 22.f, Dt, 0.15f, Norm, Impact);
	C.bGrounded = bHit && Norm.Y < -0.35f;
}

void MutinySim::OpenChest(FChest& C, FPirate& P)
{
	if (FPirateStats* St = FindStats(P.Id)) St->ChestsOpened++;
	// Grant 2 distinct random weapons (not the infinite cherry bomb), each +2 ammo capped at 3.
	TArray<int32> Candidates;
	for (int32 w = 1; w < NumWeapons; ++w)
	{
		if (P.Ammo[w] < 3) Candidates.Add(w);
	}
	FString Gained;
	if (Candidates.Num() > 0)
	{
		int32 IdxA = Rand.RandRange(0, Candidates.Num() - 1);
		int32 WA = Candidates[IdxA];
		Candidates.RemoveAtSwap(IdxA);
		P.Ammo[WA] = FMath::Min(3, P.Ammo[WA] + 2);
		Gained = WeaponInfo(static_cast<EWeapon>(WA)).Name;
		if (Candidates.Num() > 0)
		{
			int32 WB = Candidates[Rand.RandRange(0, Candidates.Num() - 1)];
			P.Ammo[WB] = FMath::Min(3, P.Ammo[WB] + 2);
			Gained += FString(TEXT("+")) + WeaponInfo(static_cast<EWeapon>(WB)).Name;
		}
		LastChestWeaponCount = 2;
		AddFloat(P.Pos + FVector2D(0.f, -58.f), FString(TEXT("宝箱: ")) + Gained, FLinearColor(1.f, 0.82f, 0.3f));
	}
	else
	{
		AddFloat(P.Pos + FVector2D(0.f, -58.f), TEXT("宝箱已空"), FLinearColor(0.8f, 0.8f, 0.8f));
	}
	Splash(FVector2D(C.Pos.X, WaterY));
}

// ---------------------------------------------------------------------------
// Damage / explosions
// ---------------------------------------------------------------------------

void MutinySim::Splash(const FVector2D& Pos)
{
	FSplashFx S;
	S.Pos = FVector2D(Pos.X, FMath::Min(static_cast<float>(Pos.Y), WaterY + 4.f));
	Splashes.Add(S);
}

void MutinySim::AddFloat(const FVector2D& Pos, const FString& Text, const FLinearColor& Color)
{
	FFloatText T;
	T.Pos = Pos;
	T.Text = Text;
	T.Color = Color;
	FloatTexts.Add(T);
	if (FloatTexts.Num() > 60) FloatTexts.RemoveAt(0);
}

void MutinySim::DamagePirate(FPirate& P, float Dmg, const FVector2D& TextPos, const FLinearColor& Color, const FDamageSource* Source)
{
	if (!P.bAlive || Dmg <= 0.f) return;
	const float Applied = FMath::Min(Dmg, P.Hp);
	P.Hp -= Dmg;
	P.HitFlash = 0.2f;
	AddFloat(TextPos, FString::FromInt(FMath::RoundToInt(Dmg)), Color);
	if (!bPreviewMode) RecordDamage(P, Applied, Source);
	if (P.Hp <= 0.f)
	{
		P.Hp = 0.f;
		KillPirate(P, false, Source);
	}
}

void MutinySim::KillPirate(FPirate& P, bool bDrowned, const FDamageSource* KillSource)
{
	if (!P.bAlive) return;
	if (P.bSelfThrown) AddSelfThrowDistance(P);
	P.bAlive = false;
	P.bDrowned = bDrowned;
	P.Hp = 0.f;
	P.DeathTime = 0.f;
	if (!bPreviewMode) RecordKill(P, bDrowned, KillSource);
	if (bDrowned)
	{
		AddFloat(P.Pos + FVector2D(0.f, -42.f), TEXT("溺水!"), FLinearColor(0.4f, 0.8f, 1.f));
		Splash(P.Pos);
	}
	else
	{
		AddFloat(P.Pos + FVector2D(0.f, -48.f), TEXT("阵亡"), FLinearColor(1.f, 0.35f, 0.3f));
	}
}

void MutinySim::RecordDamage(FPirate& Victim, float Applied, const FDamageSource* Source)
{
	if (bPreviewMode || Applied <= 0.f) return;
	FPirateStats* V = FindStats(Victim.Id);
	const bool bHasSource = Source != nullptr && Source->PirateId >= 0;
	const bool bFriendly = bHasSource && Source->Team == Victim.Team;
	if (bHasSource)
	{
		Victim.LastDamagerId = Source->PirateId;
		Victim.LastDamagerTeam = Source->Team;
		Victim.LastDamageTime = ElapsedTime;
		Victim.LastDamagerWeapon = Source->Weapon;
	}
	if (V)
	{
		if (bFriendly) V->TakenFriendly += Applied;
		else V->TakenEnemy += Applied;
		V->HitsTaken++;
		if (Source && Source->Weapon == EWeapon::Seagull) V->SeagullHits++;
	}
	if (!bHasSource) return;
	FPirateStats* A = FindStats(Source->PirateId);
	if (!A) return;
	const int32 Wi = static_cast<int32>(Source->Weapon);
	if (bFriendly)
	{
		A->DamageFriendly += Applied;
		if (Applied > Records.MaxFriendlyHit)
		{
			Records.MaxFriendlyHit = Applied;
			Records.MaxFriendlyHitPirate = Source->PirateId;
		}
		MarkShotHit(Source->ShotId, false);
		return;
	}
	A->DamageEnemy += Applied;
	A->HitsLanded++;
	A->MaxSingleHit = FMath::Max(A->MaxSingleHit, Applied);
	A->WeaponDamage[Wi] += Applied;
	if (V) V->EnemyCredit.FindOrAdd(Source->PirateId) += Applied;
	MarkShotHit(Source->ShotId, true);
	if (Applied > Records.MaxSingleHit)
	{
		Records.MaxSingleHit = Applied;
		Records.MaxSingleHitPirate = Source->PirateId;
		Records.MaxSingleHitWeapon = Source->Weapon;
	}
	if (Source->ShotId >= 0)
	{
		FShotRecord* Shot = FindShot(Source->ShotId);
		if (Shot)
		{
			const float Dist = FVector2D::Distance(Shot->Origin, Victim.Pos);
			if (Dist > Records.FarthestHit)
			{
				Records.FarthestHit = Dist;
				Records.FarthestHitPirate = Source->PirateId;
				Records.FarthestHitWeapon = Source->Weapon;
			}
			// 一发武器打中第 2 个及以后的敌人 → AOE 多杀（reward v6 的大额奖励来源）。
			const uint32 Bit = (Victim.Id >= 0 && Victim.Id < 32) ? (1u << Victim.Id) : 0u;
			if (Bit == 0u || (Shot->EnemyVictimMask & Bit) == 0u)
			{
				Shot->EnemyVictimMask |= Bit;
				Shot->EnemyVictims++;
				if (Shot->EnemyVictims >= 2)
				{
					A->AoeExtra++;
					if (Shot->EnemyVictims == 2) A->AoeShots++;
				}
			}
		}
	}
}

void MutinySim::RecordKill(FPirate& Victim, bool bDrowned, const FDamageSource* KillSource)
{
	if (bPreviewMode) return;
	FPirateStats* V = FindStats(Victim.Id);
	if (V)
	{
		V->bDrowned = bDrowned;
		V->DeathTurn = TurnNumber;
		V->DeathOrder = ++DeathCounter;
	}
	int32 KillerId = -1;
	bool bKillerFriendly = false;
	bool bIndirect = false;
	bool bHasKillSource = false;
	EWeapon KillerWeapon = EWeapon::Cherry;
	if (!bDrowned && KillSource && KillSource->PirateId >= 0)
	{
		KillerId = KillSource->PirateId;
		bKillerFriendly = KillSource->Team == Victim.Team;
		KillerWeapon = KillSource->Weapon;
		bHasKillSource = true;
	}
	else if (Victim.LastDamagerId >= 0 && (ElapsedTime - Victim.LastDamageTime) <= 6.f)
	{
		// Drowned / fell out of the world shortly after being hit or flung: credit the indirect kill.
		KillerId = Victim.LastDamagerId;
		bKillerFriendly = Victim.LastDamagerTeam == Victim.Team;
		KillerWeapon = Victim.LastDamagerWeapon;
		bIndirect = true;
	}
	if (KillerId >= 0)
	{
		if (FPirateStats* KS = FindStats(KillerId))
		{
			if (bKillerFriendly)
			{
				if (bIndirect) KS->FriendlyIndirectKills++;
				else KS->FriendlyKills++;
			}
			else
			{
				if (bIndirect)
				{
					KS->IndirectKills++;
					KS->DrownKillsByWeapon[static_cast<int32>(KillerWeapon)]++;
				}
				else KS->Kills++;
			}
			if (!bKillerFriendly && Records.FirstBloodPirate < 0)
			{
				Records.FirstBloodPirate = KillerId;
				Records.FirstBloodTeam = KS->Team;
				Records.FirstBloodWeapon = KillerWeapon;
			}
		}
		if (bHasKillSource && KillSource->ShotId >= 0)
		{
			FShotRecord* Shot = FindShot(KillSource->ShotId);
			if (Shot)
			{
				Shot->Kills++;
				if (!bKillerFriendly && Shot->Kills > Records.MaxMultiKill)
				{
					Records.MaxMultiKill = Shot->Kills;
					Records.MaxMultiKillPirate = Shot->PirateId;
					Records.MaxMultiKillWeapon = Shot->Weapon;
				}
			}
		}
	}
	// Assists: every other enemy who hurt this victim before it died.
	if (V)
	{
		for (const TPair<int32, float>& Pair : V->EnemyCredit)
		{
			if (Pair.Key == KillerId) continue;
			FPirateStats* AS = FindStats(Pair.Key);
			if (!AS || AS->Team == Victim.Team) continue;
			AS->Assists++;
		}
	}
}

void MutinySim::AddSelfThrowDistance(FPirate& P)
{
	if (!P.bSelfThrown) return;
	P.bSelfThrown = false;
	if (bPreviewMode) return;
	const float Dist = FVector2D::Distance(P.Pos, P.ThrowStartPos);
	if (FPirateStats* St = FindStats(P.Id))
	{
		St->ThrowSelfDistance += Dist;
		if (Dist > Records.LongestThrow)
		{
			Records.LongestThrow = Dist;
			Records.LongestThrowPirate = P.Id;
		}
	}
}

int32 MutinySim::FindShieldingCrateOwner(const FVector2D& From, const FVector2D& To) const
{
	const FVector2D ToTarget = To - From;
	const float Len = static_cast<float>(ToTarget.Size());
	if (Len < 1.f) return -1;
	const FVector2D Dir = ToTarget / Len;
	for (int32 i = 0; i < Props.Num(); ++i)
	{
		const FProp& Pr = Props[i];
		if (Pr.bDead || Pr.Kind != EPropKind::Crate) continue;
		const FVector2D Rel = Pr.Pos - From;
		const float Along = static_cast<float>(Rel.Dot(Dir));
		if (Along <= 14.f || Along >= Len - 6.f) continue; // 必须挡在爆炸点与目标之间
		const FVector2D Perp = Rel - Dir * Along;
		if (static_cast<float>(Perp.Size()) <= Pr.Radius + 34.f) return Pr.OwnerPirate;
	}
	return -1;
}

bool MutinySim::IsShieldedByCrate(const FVector2D& From, const FVector2D& To) const
{
	return FindShieldingCrateOwner(From, To) >= 0;
}

float MutinySim::RoofGap(const FVector2D& Pos) const
{
	const int32 Cx = FMath::Clamp(FMath::FloorToInt(static_cast<float>(Pos.X) / FMath::Max(1, Terrain.Cell)), 0, FMath::Max(0, Terrain.W - 1));
	const int32 Cy0 = FMath::FloorToInt(static_cast<float>(Pos.Y) / FMath::Max(1, Terrain.Cell));
	for (int32 Cy = Cy0; Cy >= 0; --Cy)
	{
		if (Terrain.At(Cx, Cy) != 0)
		{
			return FMath::Clamp(static_cast<float>(Pos.Y) - static_cast<float>(Cy * Terrain.Cell), 0.f, 600.f);
		}
	}
	return 600.f;
}

void MutinySim::ExplodeAt(const FVector2D& Center, float Radius, float MaxDamage, float Knockback, ETeam OwnerTeam, int32 OwnerId, EWeapon SourceWeapon, int32 ShotId)
{
	if (bPreviewMode) return;

	// reward v6.2：记下爆炸前「敌方海盗头顶掩体厚度」，爆炸后再算一次，差值就是这次把对方掩体炸薄了多少
	//（10v10 残局里对手躲在洞里打不到，只有把洞顶炸开才有机会）。
	float RoofBefore[20];
	int32 RoofPirate[20];
	int32 NumRoof = 0;
	for (int32 i = 0; i < Pirates.Num() && NumRoof < 20; ++i)
	{
		const FPirate& P = Pirates[i];
		if (!P.bAlive || P.Team == OwnerTeam) continue;
		if (FVector2D::Distance(P.Pos, Center) > Radius + 260.f) continue;
		RoofBefore[NumRoof] = RoofGap(P.Pos);
		RoofPirate[NumRoof] = i;
		++NumRoof;
	}

	int32 TerrainRemoved = 0;
	bool bTerrainChanged = Terrain.CarveCircle(Center, Radius * 0.82f, &TerrainRemoved);
	// Anything in the scene that loses its structural support disappears immediately.
	if (bTerrainChanged)
	{
		const int32 Pruned = Terrain.PruneUnsupported(WaterY - 200);
		if (Pruned > 0)
		{
			TerrainRemoved += Pruned;
			bTerrainChanged = true;
		}
	}
	if (bTerrainChanged) bTerrainDirty = true;
	if (TerrainRemoved > 0 && OwnerId >= 0)
	{
		if (FPirateStats* St = FindStats(OwnerId)) St->TerrainDestroyed += TerrainRemoved;
	}
	if (bTerrainChanged && NumRoof > 0 && OwnerId >= 0)
	{
		float Dug = 0.f;
		for (int32 k = 0; k < NumRoof; ++k)
		{
			const FPirate& P = Pirates[RoofPirate[k]];
			if (!P.bAlive) continue;
			const float After = RoofGap(P.Pos);
			if (After < RoofBefore[k]) Dug += (RoofBefore[k] - After);
		}
		if (Dug > 0.f)
		{
			if (FPirateStats* St = FindStats(OwnerId)) St->RoofDug += Dug / 100.f;
		}
	}
	FExplosionFx Fx;
	Fx.Pos = Center;
	Fx.Radius = Radius;
	Explosions.Add(Fx);

	FDamageSource Src;
	Src.PirateId = OwnerId;
	Src.Team = OwnerTeam;
	Src.Weapon = SourceWeapon;
	Src.ShotId = ShotId;

	for (FPirate& P : Pirates)
	{
		if (!P.bAlive) continue;
		float D = FVector2D::Distance(P.Pos, Center);
		float Reach = Radius + P.Radius * 0.85f;
		if (D <= Reach)
		{
			float F = 1.f - FMath::Clamp(D / (Radius + 1.f), 0.f, 1.f);
			float Dmg = MaxDamage * (0.35f + 0.65f * F);
			// P4：中间隔着一个木箱 → 爆炸伤害减半（木箱自己也会被炸掉血/炸毁）
			const int32 ShieldOwner = FindShieldingCrateOwner(Center, P.Pos);
			if (ShieldOwner >= 0)
			{
				Dmg *= 0.5f;
				// 挡下这一发的木箱属于同队 → 记到主人头上（作为「掩体真的有用」的统计）
				const FPirate* CrateOwner = FindPirate(ShieldOwner);
				if (CrateOwner && CrateOwner->Team == P.Team)
				{
					if (FPirateStats* St = FindStats(ShieldOwner)) St->CrateShielded++;
				}
			}
			FVector2D Dir = P.Pos - Center;
			if (Dir.SizeSquared() < 1.f) Dir = FVector2D(0.f, -1.f);
			Dir = SafeNormal(Dir, FVector2D(0.f, -1.f));
			Dir.Y -= 0.42f;
			Dir = SafeNormal(Dir, FVector2D(0.f, -1.f));
			float Imp = Knockback * (0.38f + 0.62f * F);
			P.Vel += Dir * Imp;
			P.bGrounded = false;
			P.bKnocked = true;
			P.AirTime = 0.f;
			if (FPirateStats* St = FindStats(P.Id)) St->KnockedCount++;
			DamagePirate(P, Dmg, P.Pos + FVector2D(0.f, -46.f), FLinearColor(1.f, 0.55f, 0.25f), &Src);
		}
	}

	for (FProp& Pr : Props)
	{
		if (Pr.bDead) continue;
		float D = FVector2D::Distance(Pr.Pos, Center);
		if (D <= Radius + Pr.Radius)
		{
			if (Pr.Kind == EPropKind::Barrel)
			{
				TriggerPropExplosion(Pr, 0.09f + Rand.FRandRange(0.f, 0.04f));
			}
			else
			{
				Pr.Hp -= MaxDamage * 0.8f;
				if (Pr.Hp <= 0.f) { Pr.bDead = true; }
				FVector2D Dir = SafeNormal(Pr.Pos - Center, FVector2D(0.f, -1.f));
				Pr.Vel += Dir * Knockback * 0.35f;
				Pr.bGrounded = false;
			}
		}
	}
}

void MutinySim::GetFireExtinguishHelp()
{
	// Extinguish fires below the water line.
	for (int32 i = Fires.Num() - 1; i >= 0; --i)
	{
		if (Fires[i].Pos.Y > WaterY - 20.f) Fires.RemoveAtSwap(i);
	}
}

bool MutinySim::IsSeagullTargetPosition(const FVector2D& P) const
{
	return P.X > 0.f && P.X < MapW && P.Y > 0.f && P.Y < WaterY;
}
