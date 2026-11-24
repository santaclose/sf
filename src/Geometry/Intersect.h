#pragma once

#include "Shapes.h"
#include "ClosestPoint.h"

#include <MeshData.h>

#include <glm/glm.hpp>
#include <limits>

namespace sf::Geometry
{
	namespace Internal
	{
		/* Crosses of nearly parallel edges have a noisy direction and are skipped, a face axis covers them */
		constexpr float SeparatingAxisMinLength2 = 1e-10f;

		/* Separating axis tests: two convex shapes are apart if their projections on some axis don't overlap. Overlapping on
		every candidate axis means they intersect, and the axis with the least overlap is the shortest way to push them apart,
		which gives the contact normal and depth */
		struct SeparatingAxisTest
		{
			float depth = std::numeric_limits<float>::max();
			glm::vec3 normal = glm::vec3(0.0f);

			/* A projects on axis to [minA, maxA] and B to [minB, maxB], axis is normalized. Returns false if they are apart,
			otherwise keeps the axis if it has the least overlap so far, with normal pointing from A to B */
			inline bool Test(const glm::vec3& axis, float minA, float maxA, float minB, float maxB)
			{
				float overlapPositive = maxA - minB; // pushing B towards +axis
				float overlapNegative = maxB - minA; // pushing B towards -axis
				float overlap = glm::min(overlapPositive, overlapNegative);
				if (overlap <= 0.0f)
					return false;
				if (overlap < depth)
				{
					depth = overlap;
					normal = overlapPositive < overlapNegative ? axis : -axis;
				}
				return true;
			}
		};

		/* Half the length of the box's projection on axis, axes are the box's unit axes */
		inline float BoxProjectionRadius(const glm::vec3 axes[3], const glm::vec3& halfSize, const glm::vec3& axis)
		{
			return
				halfSize.x * glm::abs(glm::dot(axes[0], axis)) +
				halfSize.y * glm::abs(glm::dot(axes[1], axis)) +
				halfSize.z * glm::abs(glm::dot(axes[2], axis));
		}
	}

	inline bool IntersectPlaneSegment(
		const glm::vec3& planePoint, const glm::vec3& planeNormal,
		const glm::vec3& segA, const glm::vec3& segB,
		glm::vec3* out = nullptr)
	{
		glm::vec3 segDisp = segB - segA;
		float ratio = glm::dot(planePoint - segA, planeNormal) / glm::dot(segDisp, planeNormal);
		if (out != nullptr)
			*out = segA + segDisp * ratio;
		return ratio >= 0.0f && ratio <= 1.0f;
	}

	inline bool IntersectTriangleSegment(
		const glm::vec3& triA, const glm::vec3& triB, const glm::vec3& triC,
		const glm::vec3& segA, const glm::vec3& segB,
		glm::vec3* out = nullptr)
	{
		glm::vec3 normal = glm::cross(triB - triA, triC - triA);
		glm::vec3 planePoint;
		if (!IntersectPlaneSegment(triA, normal, segA, segB, &planePoint))
			return false;
		if (!PointLandsInTriangle(planePoint, triA, triB, triC))
			return false;
		if (out != nullptr)
			*out = planePoint;
		return true;
	}

	struct ContactData
	{
		glm::vec3 normalA;
		glm::vec3 normalB;
		float depth;
	};

	inline bool IntersectSphereSphere(
		const Sphere& sphereA,
		const Sphere& sphereB,
		ContactData* out = nullptr)
	{
		assert(sphereA.radius >= 0.0f && sphereB.radius >= 0.0f);
		float radiusSum = sphereA.radius + sphereB.radius;
		float dis2 = glm::distance2(sphereA.center, sphereB.center);
		if (dis2 < radiusSum * radiusSum)
		{
			if (out != nullptr)
			{
				out->normalA = glm::normalize(sphereB.center - sphereA.center);
				out->normalB = -out->normalA;
				out->depth = radiusSum - glm::sqrt(dis2);
			}
			return true;
		}
		return false;
	}

	inline bool IntersectSphereCapsule(
		const Sphere& sphere,
		const Capsule& capsule,
		ContactData* out = nullptr)
	{
		assert(sphere.radius >= 0.0f && capsule.radius >= 0.0f);
		glm::vec3 pointOnLine = ClosestPointPointSegment(sphere.center, capsule.centerA, capsule.centerB);
		float radiusSum = capsule.radius + sphere.radius;
		float dis2 = glm::distance2(pointOnLine, sphere.center);
		if (dis2 < radiusSum * radiusSum)
		{
			if (out != nullptr)
			{
				out->normalA = glm::normalize(pointOnLine - sphere.center);
				out->normalB = -out->normalA;
				out->depth = radiusSum - glm::sqrt(dis2);
			}
			return true;
		}
		return false;
	}

	inline bool IntersectSphereBox(
		const Sphere& sphere,
		const Box& box,
		ContactData* out = nullptr)
	{
		assert(sphere.radius >= 0.0f && box.size.x >= 0.0f && box.size.y >= 0.0f && box.size.z >= 0.0f);
		glm::quat undoRotationQuat = glm::conjugate(box.orientation);
		glm::vec3 localSphereCenter = undoRotationQuat * (sphere.center - box.center);
		glm::vec3 halfSize = box.size * 0.5f;
		glm::vec3 closestPoint = ClosestPointPointAAB(localSphereCenter, -halfSize, halfSize);
		float dis2 = glm::distance2(localSphereCenter, closestPoint);
		if (dis2 >= sphere.radius * sphere.radius)
			return false;
		if (out != nullptr)
		{
			glm::vec3 localNormal;
			if (dis2 > 1e-12f)
			{
				float dis = glm::sqrt(dis2);
				localNormal = (localSphereCenter - closestPoint) / dis;
				out->depth = sphere.radius - dis;
			}
			else
			{
				/* The center is inside, there is no direction to the closest point, push out through the closest face */
				glm::vec3 distanceToFace = halfSize - glm::abs(localSphereCenter);
				int axis = distanceToFace.x < distanceToFace.y ? (distanceToFace.x < distanceToFace.z ? 0 : 2) : (distanceToFace.y < distanceToFace.z ? 1 : 2);
				localNormal = glm::vec3(0.0f);
				localNormal[axis] = localSphereCenter[axis] < 0.0f ? -1.0f : 1.0f;
				out->depth = glm::max(distanceToFace[axis], 0.0f) + sphere.radius;
			}
			out->normalB = box.orientation * localNormal;
			out->normalA = -out->normalB;
		}
		return true;
	}

	inline bool IntersectSphereTriangle(
		const Sphere& sphere,
		const glm::vec3& triA, const glm::vec3& triB, const glm::vec3& triC,
		ContactData* out = nullptr)
	{
		assert(sphere.radius >= 0.0f);
		glm::vec3 closestPointInTriangle = ClosestPointPointTriangle(sphere.center, triA, triB, triC);
		float dis2 = glm::distance2(sphere.center, closestPointInTriangle);
		if (dis2 < sphere.radius * sphere.radius)
		{
			if (out != nullptr)
			{
				out->normalA = glm::normalize(closestPointInTriangle - sphere.center);
				out->normalB = glm::normalize(glm::cross(triB - triA, triC - triB));
				out->depth = sphere.radius - glm::sqrt(dis2);
			}
			return true;
		}
		return false;
	}

	inline bool IntersectSphereMesh(
		const Sphere& sphere,
		const MeshData& meshData,
		uint32_t outMax = 0, uint32_t* outCount = nullptr, ContactData* out = nullptr)
	{
		if (outMax > 0)
			*outCount = 0;
		for (uint32_t j = 0; j < meshData.indexCount; j += 3)
		{
			const glm::vec3* a = meshData.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshData.indexBuffer[j + 0]);
			const glm::vec3* b = meshData.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshData.indexBuffer[j + 1]);
			const glm::vec3* c = meshData.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshData.indexBuffer[j + 2]);
			if (outMax == 0)
			{
				if (IntersectSphereTriangle(sphere, *a, *b, *c))
					return true;
			}
			else
			{
				if (IntersectSphereTriangle(sphere, *a, *b, *c, &out[*outCount]))
				{
					(*outCount)++;
					if (*outCount == outMax)
						return true;
				}
			}
		}
		if (outMax == 0)
			return false;
		else
			return *outCount > 0;
	}

	inline bool IntersectCapsuleCapsule(
		const Capsule& capsuleA,
		const Capsule& capsuleB,
		ContactData* out = nullptr)
	{
		assert(capsuleA.radius >= 0.0f && capsuleB.radius >= 0.0f);
		glm::vec3 a, b;
		ClosestPointsSegmentSegment(capsuleA.centerA, capsuleA.centerB, capsuleB.centerA, capsuleB.centerB, a, b);
		float radiusSum = capsuleA.radius + capsuleB.radius;
		float dis2 = glm::distance2(a, b);
		if (dis2 < radiusSum * radiusSum)
		{
			if (out != nullptr)
			{
				out->normalA = glm::normalize(b - a);
				out->normalB = -out->normalA;
				out->depth = radiusSum - glm::sqrt(dis2);
			}
			return true;
		}
		return false;
	}

	/* Like IntersectSphereBox, with the segment's closest point to the box as the sphere center */
	inline bool IntersectCapsuleBox(const Capsule& capsule, const Box& box, ContactData* out = nullptr)
	{
		assert(capsule.radius >= 0.0f && box.size.x >= 0.0f && box.size.y >= 0.0f && box.size.z >= 0.0f);
		glm::quat undoRotationQuat = glm::conjugate(box.orientation);
		glm::vec3 localCapsuleA = undoRotationQuat * (capsule.centerA - box.center);
		glm::vec3 localCapsuleB = undoRotationQuat * (capsule.centerB - box.center);
		glm::vec3 halfSize = box.size * 0.5f;

		glm::vec3 closestSegmentPoint, closestAABPoint;
		bool segmentIntersectsAAB;
		ClosestPointsSegmentAAB(localCapsuleA, localCapsuleB, -halfSize, halfSize, closestSegmentPoint, closestAABPoint, segmentIntersectsAAB);
		float dis2 = glm::distance2(closestSegmentPoint, closestAABPoint);
		if (dis2 >= capsule.radius * capsule.radius)
			return false;
		if (out != nullptr)
		{
			glm::vec3 localNormal;
			if (dis2 > 1e-12f)
			{
				float dis = glm::sqrt(dis2);
				localNormal = (closestSegmentPoint - closestAABPoint) / dis;
				out->depth = capsule.radius - dis;
			}
			else
			{
				/* The segment goes into the box, there is no direction between the closest points. Push it out along the
				separating axis with the least overlap: the box's axes and their crosses with the segment. The capsule's
				projection is the segment's grown by the radius, so every axis overlaps by at least the radius */
				glm::vec3 segDisp = localCapsuleB - localCapsuleA;
				glm::vec3 boxAxes[3] = { glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f) };
				glm::vec3 candidates[6];
				uint32_t candidateCount = 0;
				for (uint32_t i = 0; i < 3; i++)
				{
					candidates[candidateCount++] = boxAxes[i];
					glm::vec3 c = glm::cross(segDisp, boxAxes[i]);
					float length2 = glm::length2(c);
					if (length2 > Internal::SeparatingAxisMinLength2 * glm::length2(segDisp))
						candidates[candidateCount++] = c / glm::sqrt(length2);
				}
				Internal::SeparatingAxisTest sat;
				for (uint32_t i = 0; i < candidateCount; i++)
				{
					float boxRadius = glm::dot(halfSize, glm::abs(candidates[i]));
					float pA = glm::dot(localCapsuleA, candidates[i]);
					float pB = glm::dot(localCapsuleB, candidates[i]);
					sat.Test(candidates[i], -boxRadius, boxRadius, glm::min(pA, pB) - capsule.radius, glm::max(pA, pB) + capsule.radius);
				}
				localNormal = sat.normal;
				out->depth = sat.depth;
			}
			out->normalB = box.orientation * localNormal;
			out->normalA = -out->normalB;
		}
		return true;
	}

	inline bool IntersectCapsuleTriangle(
		const Capsule& capsule,
		const glm::vec3& triA, const glm::vec3& triB, const glm::vec3& triC,
		ContactData* out = nullptr)
	{
		assert(capsule.radius >= 0.0f);
		glm::vec3 a, b;
		ClosestPointsSegmentTriangle(capsule.centerA, capsule.centerB, triA, triB, triC, a, b);
		float dis2 = glm::distance2(a, b);
		float radius2 = capsule.radius * capsule.radius;
		if (dis2 < radius2)
		{
			if (out != nullptr)
			{
				out->normalB = glm::normalize(glm::cross(triB - triA, triC - triB));
				/* The segment goes through the triangle, there is no direction between the closest points */
				out->normalA = dis2 > 1e-12f ? glm::normalize(b - a) : -out->normalB;
				out->depth = capsule.radius - glm::sqrt(dis2);
			}
			return true;
		}
		return false;
	}

	inline bool IntersectCapsuleMesh(
		const Capsule& capsule,
		const MeshData& meshData,
		uint32_t outMax = 0, uint32_t* outCount = nullptr, ContactData* out = nullptr)
	{
		if (outMax > 0)
			*outCount = 0;
		for (uint32_t j = 0; j < meshData.indexCount; j += 3)
		{
			const glm::vec3* a = meshData.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshData.indexBuffer[j + 0]);
			const glm::vec3* b = meshData.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshData.indexBuffer[j + 1]);
			const glm::vec3* c = meshData.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshData.indexBuffer[j + 2]);
			if (outMax == 0)
			{
				if (IntersectCapsuleTriangle(capsule, *a, *b, *c))
					return true;
			}
			else
			{
				if (IntersectCapsuleTriangle(capsule, *a, *b, *c, &out[*outCount]))
				{
					(*outCount)++;
					if (*outCount == outMax)
						return true;
				}
			}
		}
		if (outMax == 0)
			return false;
		else
			return *outCount > 0;
	}

	inline bool IntersectBoxBox(const Box& boxA, const Box& boxB, ContactData* out = nullptr)
	{
		assert(boxA.size.x >= 0.0f && boxA.size.y >= 0.0f && boxA.size.z >= 0.0f);
		assert(boxB.size.x >= 0.0f && boxB.size.y >= 0.0f && boxB.size.z >= 0.0f);
		glm::vec3 axesA[3] = { boxA.orientation * glm::vec3(1.0f, 0.0f, 0.0f), boxA.orientation * glm::vec3(0.0f, 1.0f, 0.0f), boxA.orientation * glm::vec3(0.0f, 0.0f, 1.0f) };
		glm::vec3 axesB[3] = { boxB.orientation * glm::vec3(1.0f, 0.0f, 0.0f), boxB.orientation * glm::vec3(0.0f, 1.0f, 0.0f), boxB.orientation * glm::vec3(0.0f, 0.0f, 1.0f) };
		glm::vec3 halfSizeA = boxA.size * 0.5f;
		glm::vec3 halfSizeB = boxB.size * 0.5f;
		glm::vec3 centerDisp = boxB.center - boxA.center;

		glm::vec3 candidates[15];
		uint32_t candidateCount = 0;
		for (uint32_t i = 0; i < 3; i++)
		{
			candidates[candidateCount++] = axesA[i];
			candidates[candidateCount++] = axesB[i];
		}
		for (uint32_t i = 0; i < 3; i++)
		{
			for (uint32_t j = 0; j < 3; j++)
			{
				glm::vec3 edgeCross = glm::cross(axesA[i], axesB[j]);
				float length2 = glm::length2(edgeCross);
				if (length2 > Internal::SeparatingAxisMinLength2)
					candidates[candidateCount++] = edgeCross / glm::sqrt(length2);
			}
		}

		/* A is centered at 0 on each axis, B at its center's projection */
		Internal::SeparatingAxisTest sat;
		for (uint32_t i = 0; i < candidateCount; i++)
		{
			float radiusA = Internal::BoxProjectionRadius(axesA, halfSizeA, candidates[i]);
			float radiusB = Internal::BoxProjectionRadius(axesB, halfSizeB, candidates[i]);
			float centerB = glm::dot(centerDisp, candidates[i]);
			if (!sat.Test(candidates[i], -radiusA, radiusA, centerB - radiusB, centerB + radiusB))
				return false;
		}
		if (out != nullptr)
		{
			out->normalA = sat.normal;
			out->normalB = -sat.normal;
			out->depth = sat.depth;
		}
		return true;
	}

	inline bool IntersectBoxTriangle(
		const Box& box,
		const glm::vec3& triA, const glm::vec3& triB, const glm::vec3& triC,
		ContactData* out = nullptr)
	{
		assert(box.size.x >= 0.0f && box.size.y >= 0.0f && box.size.z >= 0.0f);
		glm::quat undoRotationQuat = glm::conjugate(box.orientation);
		glm::vec3 localTri[3] = {
			undoRotationQuat * (triA - box.center),
			undoRotationQuat * (triB - box.center),
			undoRotationQuat * (triC - box.center) };
		glm::vec3 triEdges[3] = { localTri[1] - localTri[0], localTri[2] - localTri[1], localTri[0] - localTri[2] };
		glm::vec3 boxAxes[3] = { glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f) };
		glm::vec3 halfSize = box.size * 0.5f;

		glm::vec3 candidates[13];
		uint32_t candidateCount = 0;
		for (uint32_t i = 0; i < 3; i++)
			candidates[candidateCount++] = boxAxes[i];
		/* Triangle edges aren't unit length, so the threshold is relative to the crossed vectors' lengths */
		auto addCross = [&](const glm::vec3& u, const glm::vec3& v) {
			glm::vec3 c = glm::cross(u, v);
			float length2 = glm::length2(c);
			if (length2 > Internal::SeparatingAxisMinLength2 * glm::length2(u) * glm::length2(v))
				candidates[candidateCount++] = c / glm::sqrt(length2);
		};
		addCross(triEdges[0], triEdges[1]);
		for (uint32_t i = 0; i < 3; i++)
			for (uint32_t j = 0; j < 3; j++)
				addCross(boxAxes[i], triEdges[j]);

		Internal::SeparatingAxisTest sat;
		for (uint32_t i = 0; i < candidateCount; i++)
		{
			float radius = glm::dot(halfSize, glm::abs(candidates[i]));
			float p0 = glm::dot(localTri[0], candidates[i]);
			float p1 = glm::dot(localTri[1], candidates[i]);
			float p2 = glm::dot(localTri[2], candidates[i]);
			if (!sat.Test(candidates[i], -radius, radius, glm::min(p0, glm::min(p1, p2)), glm::max(p0, glm::max(p1, p2))))
				return false;
		}
		if (out != nullptr)
		{
			out->normalA = box.orientation * sat.normal;
			out->normalB = glm::normalize(glm::cross(triB - triA, triC - triB));
			out->depth = sat.depth;
		}
		return true;
	}

	inline bool IntersectBoxMesh(
		const Box& box,
		const MeshData& meshData,
		uint32_t outMax = 0, uint32_t* outCount = nullptr, ContactData* out = nullptr)
	{
		if (outMax > 0)
			*outCount = 0;
		for (uint32_t j = 0; j < meshData.indexCount; j += 3)
		{
			const glm::vec3* a = meshData.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshData.indexBuffer[j + 0]);
			const glm::vec3* b = meshData.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshData.indexBuffer[j + 1]);
			const glm::vec3* c = meshData.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshData.indexBuffer[j + 2]);
			if (outMax == 0)
			{
				if (IntersectBoxTriangle(box, *a, *b, *c))
					return true;
			}
			else
			{
				if (IntersectBoxTriangle(box, *a, *b, *c, &out[*outCount]))
				{
					(*outCount)++;
					if (*outCount == outMax)
						return true;
				}
			}
		}
		if (outMax == 0)
			return false;
		else
			return *outCount > 0;
	}

	inline bool IntersectTriangleTriangle(
		const glm::vec3& tri0A, const glm::vec3& tri0B, const glm::vec3& tri0C,
		const glm::vec3& tri1A, const glm::vec3& tri1B, const glm::vec3& tri1C)
	{
		return
			IntersectTriangleSegment(tri0A, tri0B, tri0C, tri1A, tri1B) ||
			IntersectTriangleSegment(tri0A, tri0B, tri0C, tri1B, tri1C) ||
			IntersectTriangleSegment(tri0A, tri0B, tri0C, tri1C, tri1A) ||
			IntersectTriangleSegment(tri1A, tri1B, tri1C, tri0A, tri0B) ||
			IntersectTriangleSegment(tri1A, tri1B, tri1C, tri0B, tri0C) ||
			IntersectTriangleSegment(tri1A, tri1B, tri1C, tri0C, tri0A);
	}
}