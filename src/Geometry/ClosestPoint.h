#pragma once

#include "Shapes.h"

#include <utility>
#include <glm/gtx/norm.hpp>

namespace sf::Geometry
{
	inline glm::vec3 ClosestPointPointSegment(
		const glm::vec3& point,
		const glm::vec3& segA, const glm::vec3& segB)
	{
		glm::vec3 AB = segB - segA;
		float t = glm::dot(point - segA, AB) / glm::dot(AB, AB);
		return segA + glm::clamp(t, 0.0f, 1.0f) * AB;
	}

	inline glm::vec3 ClosestPointPointPlane(
		const glm::vec3& point,
		const glm::vec3& planeUnormal, const glm::vec3& planePoint)
	{
		float distance = glm::dot(point - planePoint, planeUnormal);
		return point - distance * planeUnormal;
	}

	inline glm::vec3 ClosestPointPointTriangle(
		const glm::vec3& point,
		const glm::vec3& triA, const glm::vec3& triB, const glm::vec3& triC)
	{
		const glm::vec3 ab = triB - triA;
		const glm::vec3 ac = triC - triA;
		const glm::vec3 ap = point - triA;

		// Corners
		const float d1 = glm::dot(ab, ap);
		const float d2 = glm::dot(ac, ap);
		if (d1 <= 0.0f && d2 <= 0.0f)
			return triA;

		const glm::vec3 bp = point - triB;
		const float d3 = glm::dot(ab, bp);
		const float d4 = glm::dot(ac, bp);
		if (d3 >= 0.0f && d4 <= d3)
			return triB;

		const glm::vec3 cp = point - triC;
		const float d5 = glm::dot(ab, cp);
		const float d6 = glm::dot(ac, cp);
		if (d6 >= 0.0f && d5 <= d6)
			return triC;

		// Edges
		const float vc = d1 * d4 - d3 * d2;
		if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f)
		{
			const float v = d1 / (d1 - d3);
			return triA + v * ab;
		}

		const float vb = d5 * d2 - d1 * d6;
		if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f)
		{
			const float v = d2 / (d2 - d6);
			return triA + v * ac;
		}

		const float va = d3 * d6 - d5 * d4;
		if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f)
		{
			const float v = (d4 - d3) / ((d4 - d3) + (d5 - d6));
			return triB + v * (triC - triB);
		}

		// Face
		const float denom = 1.f / (va + vb + vc);
		const float v = vb * denom;
		const float w = vc * denom;
		return triA + v * ab + w * ac;
	}

	inline glm::vec3 ClosestPointPointAAB(
		const glm::vec3& point,
		const glm::vec3& boxMin, const glm::vec3& boxMax)
	{
		return glm::clamp(point, boxMin, boxMax);
	}

	inline glm::vec3 ClosestPointPointBox(
		const glm::vec3& point,
		const Box& box)
	{
		glm::quat undoRotationQuat = glm::conjugate(box.orientation);
		glm::vec3 localPoint = undoRotationQuat * (point - box.center);
		return box.orientation * glm::clamp(localPoint, -box.size * 0.5f, box.size * 0.5f);
	}

	inline void ClosestPointsSegmentSegment(
		const glm::vec3& seg0A, const glm::vec3& seg0B,
		const glm::vec3& seg1A, const glm::vec3& seg1B,
		glm::vec3& out0, glm::vec3& out1)
	{
		glm::vec3 seg1 = seg1B - seg1A;
		float lineDirSqrMag = glm::dot(seg1, seg1);
		glm::vec3 inPlaneA = seg0A - ((glm::dot(seg0A - seg1A, seg1) / lineDirSqrMag) * seg1);
		glm::vec3 inPlaneB = seg0B - ((glm::dot(seg0B - seg1A, seg1) / lineDirSqrMag) * seg1);
		glm::vec3 inPlaneBA = inPlaneB - inPlaneA;
		float t = glm::dot(seg1A - inPlaneA, inPlaneBA) / glm::dot(inPlaneBA, inPlaneBA);
		t = (inPlaneA != inPlaneB) ? t : 0.0f; // Zero's t if parallel
		glm::vec3 AB = seg0B - seg0A;
		glm::vec3 seg0toLine1 = seg0A + glm::clamp(t, 0.0f, 1.0f) * AB;
		{
			glm::vec3 ba = seg1B - seg1A; t = glm::dot(seg0toLine1 - seg1A, ba) / glm::dot(ba, ba);
			out1 = seg1A + glm::clamp(t, 0.0f, 1.0f) * ba;
		}
		{
			glm::vec3 ba = seg0B - seg0A; t = glm::dot(out1 - seg0A, ba) / glm::dot(ba, ba);
			out0 = seg0A + glm::clamp(t, 0.0f, 1.0f) * ba;
		}
	}

	inline void ClosestPointsSegmentPlane(
		const glm::vec3& segA, const glm::vec3& segB,
		const glm::vec3& planeUnormal, const glm::vec3& planePoint,
		glm::vec3& outSeg, glm::vec3& outPlane)
	{
		const glm::vec3 dir = segB - segA;

		const float da = glm::dot(planeUnormal, segA - planePoint);
		const float db = glm::dot(planeUnormal, segB - planePoint);

		// Segment crosses (or touches) the plane.
		if ((da <= 0.0f && db >= 0.0f) || (da >= 0.0f && db <= 0.0f))
		{
			const float t = da / (da - db); // Safe unless segment is coplanar.
			outSeg = segA + t * dir;
			outPlane = outSeg;
			return;
		}

		// Choose the endpoint closest to the plane.
		if (glm::abs(da) < glm::abs(db))
			outSeg = segA;
		else
			outSeg = segB;

		// Orthogonal projection onto the plane.
		const float invLenSq = 1.0f / glm::dot(planeUnormal, planeUnormal);
		outPlane = outSeg - planeUnormal * (glm::dot(planeUnormal, outSeg - planePoint) * invLenSq);
	}

	inline void ClosestPointsSegmentTriangle(
		const glm::vec3& segA, const glm::vec3& segB,
		const glm::vec3& triA, const glm::vec3& triB, const glm::vec3& triC,
		glm::vec3& outSeg, glm::vec3& outTri)
	{
		// Plane normal (doesn't need to be normalized)
		const glm::vec3 planeNormal = glm::cross(triB - triA, triC - triA);

		// First, compute the closest point between the segment and the triangle's plane.
		glm::vec3 planeSeg, planePoint;
		ClosestPointsSegmentPlane(
			segA, segB,
			planeNormal, triA,
			planeSeg, planePoint);

		// Is the projected/intersection point inside the triangle?
		const glm::vec3 edgePerpA = glm::cross(planeNormal, triB - triA);
		const glm::vec3 edgePerpB = glm::cross(planeNormal, triC - triB);
		const glm::vec3 edgePerpC = glm::cross(planeNormal, triA - triC);

		if (glm::dot(edgePerpA, planePoint - triA) >= 0.0f &&
			glm::dot(edgePerpB, planePoint - triB) >= 0.0f &&
			glm::dot(edgePerpC, planePoint - triC) >= 0.0f)
		{
			outSeg = planeSeg;
			outTri = planePoint;
			return;
		}

		// Otherwise, the closest point must lie on an edge.
		glm::vec3 edgeClosest[6];

		ClosestPointsSegmentSegment(segA, segB, triA, triB,
			edgeClosest[0], edgeClosest[1]);
		ClosestPointsSegmentSegment(segA, segB, triB, triC,
			edgeClosest[2], edgeClosest[3]);
		ClosestPointsSegmentSegment(segA, segB, triC, triA,
			edgeClosest[4], edgeClosest[5]);

		float minDist2 = glm::distance2(edgeClosest[0], edgeClosest[1]);
		outSeg = edgeClosest[0];
		outTri = edgeClosest[1];

		for (int i = 2; i < 6; i += 2)
		{
			float dist2 = glm::distance2(edgeClosest[i], edgeClosest[i + 1]);
			if (dist2 < minDist2)
			{
				minDist2 = dist2;
				outSeg = edgeClosest[i];
				outTri = edgeClosest[i + 1];
			}
		}
	}

	/* The squared distance from the segment to the box sums, over the axes where the segment point is outside the box,
	its squared distance to that face's plane. Between the points where the segment crosses face planes those axes don't
	change, so the distance is a quadratic there and each piece is minimized exactly */
	inline void ClosestPointsSegmentAAB(
		const glm::vec3& segA, const glm::vec3& segB,
		const glm::vec3& boxMin, const glm::vec3& boxMax,
		glm::vec3& outSegment, glm::vec3& outAAB, bool& intersects)
	{
		glm::vec3 segDisp = segB - segA;

		/* Segment parameters where it crosses a face plane, sorted */
		float pieceEnds[8] = { 0.0f, 1.0f };
		uint32_t pieceEndCount = 2;
		for (int axis = 0; axis < 3; axis++)
		{
			if (segDisp[axis] == 0.0f)
				continue;
			float planeTs[2] = { (boxMin[axis] - segA[axis]) / segDisp[axis], (boxMax[axis] - segA[axis]) / segDisp[axis] };
			for (float t : planeTs)
				if (t > 0.0f && t < 1.0f)
					pieceEnds[pieceEndCount++] = t;
		}
		for (uint32_t i = 1; i < pieceEndCount; i++)
			for (uint32_t j = i; j > 0 && pieceEnds[j - 1] > pieceEnds[j]; j--)
				std::swap(pieceEnds[j - 1], pieceEnds[j]);

		outSegment = segA;
		outAAB = glm::clamp(segA, boxMin, boxMax);
		float bestDistance2 = glm::distance2(outSegment, outAAB);
		for (uint32_t i = 0; i + 1 < pieceEndCount; i++)
		{
			float t0 = pieceEnds[i], t1 = pieceEnds[i + 1];
			/* The faces outside of which the piece lies, its middle tells */
			glm::vec3 middle = segA + segDisp * ((t0 + t1) * 0.5f);
			float quadratic = 0.0f, linear = 0.0f;
			for (int axis = 0; axis < 3; axis++)
			{
				float plane;
				if (middle[axis] < boxMin[axis])
					plane = boxMin[axis];
				else if (middle[axis] > boxMax[axis])
					plane = boxMax[axis];
				else
					continue;
				quadratic += segDisp[axis] * segDisp[axis];
				linear += segDisp[axis] * (segA[axis] - plane);
			}
			float t = quadratic > 0.0f ? glm::clamp(-linear / quadratic, t0, t1) : t0;
			glm::vec3 segmentPoint = segA + segDisp * t;
			glm::vec3 aabPoint = glm::clamp(segmentPoint, boxMin, boxMax);
			float distance2 = glm::distance2(segmentPoint, aabPoint);
			if (distance2 < bestDistance2)
			{
				bestDistance2 = distance2;
				outSegment = segmentPoint;
				outAAB = aabPoint;
			}
		}
		intersects = bestDistance2 == 0.0f;
	}
}