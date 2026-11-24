#pragma once

#include <glm/glm.hpp>

namespace sf::Geometry
{
	inline bool PointInTriangle2D(
		const glm::vec2& point,
		const glm::vec2& triA, const glm::vec2& triB, const glm::vec2& triC)
	{
		float abp = Math::Cross2D(triB - triA, point - triA);
		float bcp = Math::Cross2D(triC - triB, point - triB);
		float cap = Math::Cross2D(triA - triC, point - triC);

		return abp > 0.0f && bcp > 0.0f && cap > 0.0f;
	}

	inline glm::vec2 ClosestPointPointSegment2D(
		const glm::vec2& point,
		const glm::vec2& segA, const glm::vec2& segB)
	{
		glm::vec2 ab = segB - segA;
		glm::vec2 ap = point - segA;
		float l2 = glm::dot(ab, ab);

		if (l2 < 0.00001f)
			return segA;

		float t = glm::dot(ab, ap) / l2;
		t = glm::clamp(t, 0.0f, 1.0f);
		return segA + t * ab;
	}

	inline glm::vec2 ClosestPointPointTriangle2D(
		const glm::vec2& point,
		const glm::vec2& triA, const glm::vec2& triB, const glm::vec2& triC)
	{
		float abp = Math::Cross2D(triB - triA, point - triA);
		float bcp = Math::Cross2D(triC - triB, point - triB);
		float cap = Math::Cross2D(triA - triC, point - triC);

		if (abp < 0.0f && bcp < 0.0f)
			return triB;

		if (bcp < 0.0f && cap < 0.0f)
			return triC;

		if (cap < 0.0f && abp < 0.0f)
			return triA;

		if (abp < 0.0f)
			return ClosestPointPointSegment2D(point, triA, triB);

		if (bcp < 0.0f)
			return ClosestPointPointSegment2D(point, triB, triC);

		if (cap < 0.0f)
			return ClosestPointPointSegment2D(point, triC, triA);

		return point;
	}

	inline bool IntersectSegmentRectangle2D(
			const glm::vec2& segA, const glm::vec2& segB,
			const glm::vec2& boxMin, const glm::vec2& boxMax)
	{
		float t0 = 0, t1 = 1;
		float dx = segB.x - segA.x, dy = segB.y - segA.y;

		float pArray[4] = { -dx, dx, -dy, dy };
		float qArray[4] = { -(boxMin.x - segA.x), (boxMax.x - segA.x), -(boxMin.y - segA.y), (boxMax.y - segA.y) };

		for (int edge = 0; edge < 4; edge++)
		{
				float r = qArray[edge] / pArray[edge];

				if (pArray[edge] == 0 && qArray[edge] < 0)
						return false;

				if (pArray[edge] < 0)
				{
						if (r > t1)
								return false;
						else if
								(r > t0) t0 = r;
				}
				else if (pArray[edge] > 0)
				{
						if (r < t0)
								return false;
						else if (r < t1)
								t1 = r;
				}
		}
		return true;
	}

	inline bool IntersectCircleCircle2D(
		const glm::vec2& centerA, float radiusA,
		const glm::vec2& centerB, float radiusB,
		glm::vec2& outA, glm::vec2& outB)
	{
		glm::vec2 d = centerB - centerA;
		float distSq = glm::dot(d, d);

		if (distSq <= 1e-12f)
			return false;

		float dist = glm::sqrt(distSq);
		if (dist > radiusA + radiusB || dist < glm::abs(radiusA - radiusB))
			return false;

		float a = (radiusA * radiusA - radiusB * radiusB + distSq) / (2.0f * dist);

		float hSq = radiusA * radiusA - a * a;
		if (hSq < 0.0f)
			hSq = 0.0f; // clamp precision error

		float h = glm::sqrt(hSq); // the unavoidable sqrt
		glm::vec2 mid = centerA + (a / dist) * d;
		glm::vec2 perp(-d.y / dist, d.x / dist);
		outA = mid + h * perp;
		outB = mid - h * perp;

		return true;
	}
}