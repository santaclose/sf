#pragma once

#include <Geometry/Shapes.h>
#include <MeshData.h>

namespace sf
{
	/* Ordered by test complexity, EntityIntersect::Intersect relies on it. */
	enum class CollisionMode
	{
		Sphere,
		Capsule,
		Box,
		MeshBoundingSphere,
		MeshBoundingAAB,
		Mesh,
	};

	inline bool UsesMeshData(CollisionMode mode)
	{
		return mode == CollisionMode::MeshBoundingSphere || mode == CollisionMode::MeshBoundingAAB || mode == CollisionMode::Mesh;
	}

	union ColliderData
	{
		/* Used by MeshBoundingSphere, MeshBoundingAAB and Mesh */
		const MeshData* meshData;
		Sphere sphere;
		Capsule capsule;
		Box box;
	};

	struct Collider
	{
		CollisionMode mode;
		ColliderData data;
	};

	/* Marks an entity whose collider is in its scene's collision grid, added by Entity::MakeStatic. worldBounds are
	the bounds it was inserted with, so it's removed from the same cells even if it moved since */
	struct StaticCollider
	{
		AAB worldBounds;
	};
}