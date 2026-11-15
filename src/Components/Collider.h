#pragma once

#include <Geometry/Shapes.h>
#include <MeshData.h>

namespace sf
{
	enum class CollisionMode
	{
		Sphere,
		Capsule,
		Box,
		Mesh,
		MeshBoundingAABB,
		MeshBoundingSphere,
	};

	union ColliderData
	{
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
}