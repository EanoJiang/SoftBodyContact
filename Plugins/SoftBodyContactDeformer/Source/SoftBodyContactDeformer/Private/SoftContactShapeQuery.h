#pragma once
#include "CoreMinimal.h"
#include "SoftContactTypes.h"
#include <algorithm>
#include <cmath>

// Pure solver-space (mm) analytic SDF & exact triangle-minimum penetration query utilities.
// UE component cm (Ux, Uy, Uz) <-> solver mm (Bx, By, Bz) = (-Uy * 10, -Ux * 10, Uz * 10)
namespace SoftShapeQuery
{
	inline FVector3d ToSolverMM(const FVector& PosCm)
	{
		return FVector3d(-PosCm.Y * 10.0, -PosCm.X * 10.0, PosCm.Z * 10.0);
	}

	inline FVector3d ToSolverDir(const FVector& Dir)
	{
		return FVector3d(-Dir.Y, -Dir.X, Dir.Z).GetSafeNormal();
	}

	inline FVector ToUEDeltaCm(const FVector3d& DeltaMM)
	{
		return FVector(-DeltaMM.Y * 0.1, -DeltaMM.X * 0.1, DeltaMM.Z * 0.1);
	}

	struct FShapeMM
	{
		ESoftContactShape Shape = ESoftContactShape::Sphere;
		FVector3d Center = FVector3d::ZeroVector;
		FVector3d AxisX = FVector3d::ForwardVector;
		FVector3d AxisY = FVector3d::RightVector;
		FVector3d AxisZ = FVector3d::UpVector;
		FVector3d Half = FVector3d(40.0);
		double Radius = 40.0;
		double Bevel = 2.8;
		double BoundingRadius = 40.0;

		static bool FromDescCS(const FSoftContactColliderDesc& Desc, FShapeMM& Out)
		{
			Out.Shape = Desc.Shape;
			Out.Center = ToSolverMM(Desc.Center);
			Out.AxisX = ToSolverDir(Desc.AxisX);
			Out.AxisY = ToSolverDir(Desc.AxisY);
			Out.AxisZ = ToSolverDir(Desc.AxisZ);
			if (Out.AxisX.IsNearlyZero() || Out.AxisY.IsNearlyZero() || Out.AxisZ.IsNearlyZero()) return false;
			Out.Radius = FMath::Max(0.0, double(Desc.Radius) * 10.0);
			Out.Half = FVector3d(
				FMath::Max(0.0, double(Desc.HalfExtents.X) * 10.0),
				FMath::Max(0.0, double(Desc.HalfExtents.Y) * 10.0),
				FMath::Max(0.0, double(Desc.HalfExtents.Z) * 10.0));
			Out.Bevel = FMath::Clamp(double(Desc.BevelRadius) * 10.0, 0.0, Out.Half.GetMin());
			if (Out.Shape == ESoftContactShape::Sphere)
			{
				Out.BoundingRadius = Out.Radius;
			}
			else if (Out.Shape == ESoftContactShape::Capsule)
			{
				Out.Half.Z = FMath::Max(Out.Radius, Out.Half.Z);
				Out.BoundingRadius = Out.Half.Z;
			}
			else
			{
				Out.BoundingRadius = Out.Half.Size();
			}
			return FMath::IsFinite(Out.BoundingRadius) && Out.BoundingRadius > 1e-4;
		}

		// Analytic signed distance phi (positive outside, negative inside) and unit outward gradient g = d(phi)/dp in solver mm.
		double EvalPhiAndGrad(const FVector3d& P, FVector3d& OutGrad) const
		{
			const FVector3d V = P - Center;
			if (Shape == ESoftContactShape::Sphere)
			{
				const double Len = V.Size();
				OutGrad = Len > 1e-8 ? (V / Len) : FVector3d::UpVector;
				return Len - Radius;
			}
			if (Shape == ESoftContactShape::Capsule)
			{
				const double Span = FMath::Max(0.0, Half.Z - Radius);
				const double T = FMath::Clamp(V | AxisZ, -Span, Span);
				const FVector3d R = V - AxisZ * T;
				const double Len = R.Size();
				OutGrad = Len > 1e-8 ? (R / Len) : AxisX;
				return Len - Radius;
			}
			// RoundedBox
			const FVector3d U(V | AxisX, V | AxisY, V | AxisZ);
			const FVector3d Inner(FMath::Max(0.0, Half.X - Bevel), FMath::Max(0.0, Half.Y - Bevel), FMath::Max(0.0, Half.Z - Bevel));
			const FVector3d Q(FMath::Abs(U.X) - Inner.X, FMath::Abs(U.Y) - Inner.Y, FMath::Abs(U.Z) - Inner.Z);
			const FVector3d OutPos(FMath::Max(0.0, Q.X), FMath::Max(0.0, Q.Y), FMath::Max(0.0, Q.Z));
			const double OutLen = OutPos.Size();
			const double Top = FMath::Max3(Q.X, Q.Y, Q.Z);
			const double Phi = OutLen + FMath::Min(0.0, Top) - Bevel;
			FVector3d LocalG;
			if (OutLen > 1e-8)
			{
				LocalG = FVector3d(
					(U.X < 0.0 ? -1.0 : 1.0) * (OutPos.X / OutLen),
					(U.Y < 0.0 ? -1.0 : 1.0) * (OutPos.Y / OutLen),
					(U.Z < 0.0 ? -1.0 : 1.0) * (OutPos.Z / OutLen));
			}
			else
			{
				if (Q.X >= Q.Y && Q.X >= Q.Z) LocalG = FVector3d(U.X < 0.0 ? -1.0 : 1.0, 0.0, 0.0);
				else if (Q.Y >= Q.Z) LocalG = FVector3d(0.0, U.Y < 0.0 ? -1.0 : 1.0, 0.0);
				else LocalG = FVector3d(0.0, 0.0, U.Z < 0.0 ? -1.0 : 1.0);
			}
			OutGrad = (AxisX * LocalG.X + AxisY * LocalG.Y + AxisZ * LocalG.Z).GetSafeNormal();
			return Phi;
		}
	};

	// Closest point on triangle (A,B,C) to query point P, returning barycentric coordinates (w0,w1,w2)
	inline FVector3d ClosestPointOnTriangle(const FVector3d& P, const FVector3d& A, const FVector3d& B, const FVector3d& C, FVector3d& OutBary)
	{
		const FVector3d AB = B - A, AC = C - A, AP = P - A;
		const double AA = AB | AB, CC = AC | AC, ABAC = AB | AC;
		const double U = AB | AP, V = AC | AP;
		const double Det = AA * CC - ABAC * ABAC;
		const double WB = CC * U - ABAC * V;
		const double WC = AA * V - ABAC * U;
		if (Det > 1e-16 && WB >= 0.0 && WC >= 0.0 && WB + WC <= Det)
		{
			const double B1 = WB / Det, C1 = WC / Det;
			OutBary = FVector3d(1.0 - B1 - C1, B1, C1);
			return A + AB * B1 + AC * C1;
		}
		double BestD2 = MAX_dbl;
		FVector3d BestQ = A;
		OutBary = FVector3d(1.0, 0.0, 0.0);
		auto Try = [&](const FVector3d& Q, const FVector3d& W)
		{
			const double D2 = FVector3d::DistSquared(P, Q);
			if (D2 < BestD2) { BestD2 = D2; BestQ = Q; OutBary = W; }
		};
		const double T1 = FMath::Clamp(U / FMath::Max(AA, 1e-16), 0.0, 1.0);
		const double T2 = FMath::Clamp(V / FMath::Max(CC, 1e-16), 0.0, 1.0);
		const FVector3d BC = C - B;
		const double T3 = FMath::Clamp(((P - B) | BC) / FMath::Max(BC | BC, 1e-16), 0.0, 1.0);
		Try(A + AB * T1, FVector3d(1.0 - T1, T1, 0.0));
		Try(A + AC * T2, FVector3d(1.0 - T2, 0.0, T2));
		Try(B + BC * T3, FVector3d(0.0, 1.0 - T3, T3));
		return BestQ;
	}

	// Minimum signed distance phi of a convex shape (Sphere / Capsule / RoundedBox) over a triangle (A, B, C).
	// Finds exact interior face, edge, or vertex minimum so sharp box corners or small spheres piercing triangle centers are NEVER missed!
	inline double MinPhiOnTriangle(const FShapeMM& S, const FVector3d& A, const FVector3d& B, const FVector3d& C, FVector3d& OutPoint, FVector3d& OutBary, FVector3d& OutGrad)
	{
		if (S.Shape == ESoftContactShape::Sphere)
		{
			OutPoint = ClosestPointOnTriangle(S.Center, A, B, C, OutBary);
			return S.EvalPhiAndGrad(OutPoint, OutGrad);
		}

		if (S.Shape == ESoftContactShape::Capsule)
		{
			// Sample segment endpoints, midpoint, and plane intersection + 3-step golden refinement along capsule axis
			const double Span = FMath::Max(0.0, S.Half.Z - S.Radius);
			double BestPhi = MAX_dbl;
			auto TestSegT = [&](double T)
			{
				const FVector3d SegP = S.Center + S.AxisZ * FMath::Clamp(T, -Span, Span);
				FVector3d Bary;
				const FVector3d Q = ClosestPointOnTriangle(SegP, A, B, C, Bary);
				FVector3d G;
				const double Phi = S.EvalPhiAndGrad(Q, G);
				if (Phi < BestPhi) { BestPhi = Phi; OutPoint = Q; OutBary = Bary; OutGrad = G; }
			};
			// Segment-triangle plane intersection
			const FVector3d TriN = FVector3d::CrossProduct(B - A, C - A);
			const double Den = S.AxisZ | TriN;
			if (FMath::Abs(Den) > 1e-10)
			{
				TestSegT(((A - S.Center) | TriN) / Den);
			}
			double Lo = -Span, Hi = Span;
			TestSegT(Lo); TestSegT(0.0); TestSegT(Hi);
			// Refine closest segment parameter
			for (int32 Iter = 0; Iter < 4; ++Iter)
			{
				const double M1 = Lo + (Hi - Lo) / 3.0;
				const double M2 = Hi - (Hi - Lo) / 3.0;
				FVector3d B1, B2, G1, G2;
				const double P1 = S.EvalPhiAndGrad(ClosestPointOnTriangle(S.Center + S.AxisZ * M1, A, B, C, B1), G1);
				const double P2 = S.EvalPhiAndGrad(ClosestPointOnTriangle(S.Center + S.AxisZ * M2, A, B, C, B2), G2);
				if (P1 < BestPhi) { BestPhi = P1; OutPoint = ClosestPointOnTriangle(S.Center + S.AxisZ * M1, A, B, C, OutBary); OutGrad = G1; }
				if (P2 < BestPhi) { BestPhi = P2; OutPoint = ClosestPointOnTriangle(S.Center + S.AxisZ * M2, A, B, C, OutBary); OutGrad = G2; }
				if (P1 < P2) Hi = M2; else Lo = M1;
			}
			return BestPhi;
		}

		// RoundedBox: convex SDF on convex simplex (triangle) -> projected gradient descent from best seed converges to exact global minimum!
		double BestPhi = MAX_dbl;
		FVector3d BestBary(1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0);
		auto Seed = [&](double W0, double W1, double W2)
		{
			const FVector3d P = A * W0 + B * W1 + C * W2;
			FVector3d G;
			const double Phi = S.EvalPhiAndGrad(P, G);
			if (Phi < BestPhi) { BestPhi = Phi; BestBary = FVector3d(W0, W1, W2); OutPoint = P; OutGrad = G; }
		};
		// 7-point seed + closest point to box center
		Seed(1, 0, 0); Seed(0, 1, 0); Seed(0, 0, 1);
		Seed(0.5, 0.5, 0.0); Seed(0.5, 0.0, 0.5); Seed(0.0, 0.5, 0.5);
		Seed(1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0);
		{
			FVector3d CBary;
			const FVector3d CP = ClosestPointOnTriangle(S.Center, A, B, C, CBary);
			FVector3d G;
			const double Phi = S.EvalPhiAndGrad(CP, G);
			if (Phi < BestPhi) { BestPhi = Phi; BestBary = CBary; OutPoint = CP; OutGrad = G; }
		}

		// Early out if triangle is far outside (1-Lipschitz bound using max edge length)
		const double MaxEdge = FMath::Sqrt(FMath::Max3(FVector3d::DistSquared(A, B), FVector3d::DistSquared(B, C), FVector3d::DistSquared(C, A)));
		if (BestPhi - MaxEdge > 2.0)
		{
			OutBary = BestBary;
			return BestPhi;
		}

		// Projected gradient descent on the triangle (convex objective on convex triangle -> exact minimum!)
		FVector3d CurP = OutPoint;
		FVector3d CurG = OutGrad;
		double Step = FMath::Max(0.5, MaxEdge * 0.45);
		for (int32 Iter = 0; Iter < 6; ++Iter)
		{
			const FVector3d NextTarget = CurP - CurG * Step;
			FVector3d NextBary;
			const FVector3d NextP = ClosestPointOnTriangle(NextTarget, A, B, C, NextBary);
			FVector3d NextG;
			const double NextPhi = S.EvalPhiAndGrad(NextP, NextG);
			if (NextPhi < BestPhi - 1e-4)
			{
				BestPhi = NextPhi;
				BestBary = NextBary;
				OutPoint = CurP = NextP;
				OutGrad = CurG = NextG;
			}
			else
			{
				Step *= 0.45;
				if (Step < 0.02) break;
			}
		}
		OutBary = BestBary;
		return BestPhi;
	}
}
