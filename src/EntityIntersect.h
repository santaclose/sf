#pragma once

#include <cassert>

#include <Geometry/Geometry.h>

#include <Scene/Entity.h>
#include <Components/Transform.h>
#include <Components/Collider.h>

/* Every pair of Sphere, Capsule, Box, mesh bounding sphere, mesh bounding box and Mesh, sorted by complexity.
Mesh bounding sphere and mesh bounding box tests use a Mesh collider's bounding geometry instead of its triangles.
Boxes are tested as a list of 12 triangles moved to the box's transform (Geometry::Intersect*BoxTriangles), plus a
check for the other shape being completely inside the box, which no triangle would catch. Box vs mesh uses
Geometry::IntersectBoxMesh instead, which tests each mesh triangle against the box directly. A shape completely
inside a mesh is not detected. Tests that can find more than one contact take outMax, outCount and out like the
mesh tests, tests between two boxes or meshes don't compute contacts */

namespace sf::EntityIntersect {

	inline Sphere GetWorldSphere(Entity entity)
	{
		const Collider& collider = entity.GetComponent<Collider>();
		assert(collider.mode == CollisionMode::Sphere);
		return collider.data.sphere.ApplyTransform(entity.GetComponent<Transform>());
	}

	inline Capsule GetWorldCapsule(Entity entity)
	{
		const Collider& collider = entity.GetComponent<Collider>();
		assert(collider.mode == CollisionMode::Capsule);
		return collider.data.capsule.ApplyTransform(entity.GetComponent<Transform>());
	}

	inline Box GetWorldBox(Entity entity)
	{
		const Collider& collider = entity.GetComponent<Collider>();
		assert(collider.mode == CollisionMode::Box);
		return collider.data.box.ApplyTransform(entity.GetComponent<Transform>());
	}

	inline Sphere GetWorldMeshBoundingSphere(Entity entity)
	{
		const Collider& collider = entity.GetComponent<Collider>();
		assert(collider.mode == CollisionMode::Mesh);
		return collider.data.meshData->GetBoundingSphere().ApplyTransform(entity.GetComponent<Transform>());
	}

	inline Box GetWorldMeshBoundingBox(Entity entity)
	{
		const Collider& collider = entity.GetComponent<Collider>();
		assert(collider.mode == CollisionMode::Mesh);
		return collider.data.meshData->GetBoundingAABB().ApplyTransform(entity.GetComponent<Transform>());
	}

	/* World space shape against a mesh entity, the shape is moved into the mesh's space instead of moving every vertex */
	inline bool SphereMesh(const Sphere& worldSpaceSphere, Entity meshEntity, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		const Collider& meshCollider = meshEntity.GetComponent<Collider>();
		assert(meshCollider.mode == CollisionMode::Mesh);
		const Transform& meshTransform = meshEntity.GetComponent<Transform>();
		Sphere sphereInMeshEntitySpace = worldSpaceSphere.ApplyTransform(meshTransform.Inverse());
		if (!Geometry::IntersectSphereSphere(meshCollider.data.meshData->GetBoundingSphere(), sphereInMeshEntitySpace))
			return false;
		bool res = Geometry::IntersectSphereMesh(
			sphereInMeshEntitySpace,
			*meshCollider.data.meshData, outMax, outCount, out);
		if (res && outMax != 0)
		{
			for (uint32_t i = 0; i < *outCount; i++)
			{
				out[i].normalA = meshTransform.ApplyToDirection(out[i].normalA);
				out[i].normalB = meshTransform.ApplyToDirection(out[i].normalB);
				out[i].depth *= meshTransform.scale;
			}
		}
		return res;
	}

	inline bool CapsuleMesh(const Capsule& worldSpaceCapsule, Entity meshEntity, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		const Collider& meshCollider = meshEntity.GetComponent<Collider>();
		assert(meshCollider.mode == CollisionMode::Mesh);
		const Transform& meshTransform = meshEntity.GetComponent<Transform>();
		Capsule capsuleInMeshEntitySpace = worldSpaceCapsule.ApplyTransform(meshTransform.Inverse());
		if (!Geometry::IntersectSphereCapsule(meshCollider.data.meshData->GetBoundingSphere(), capsuleInMeshEntitySpace))
			return false;
		bool res = Geometry::IntersectCapsuleMesh(
			capsuleInMeshEntitySpace,
			*meshCollider.data.meshData, outMax, outCount, out);
		if (res && outMax != 0)
		{
			for (uint32_t i = 0; i < *outCount; i++)
			{
				out[i].normalA = meshTransform.ApplyToDirection(out[i].normalA);
				out[i].normalB = meshTransform.ApplyToDirection(out[i].normalB);
				out[i].depth *= meshTransform.scale;
			}
		}
		return res;
	}

	inline bool BoxMesh(const Box& worldSpaceBox, Entity meshEntity)
	{
		const Collider& meshCollider = meshEntity.GetComponent<Collider>();
		assert(meshCollider.mode == CollisionMode::Mesh);
		Box boxInMeshEntitySpace = worldSpaceBox.ApplyTransform(meshEntity.GetComponent<Transform>().Inverse());
		if (!Geometry::IntersectSphereBox(meshCollider.data.meshData->GetBoundingSphere(), boxInMeshEntitySpace))
			return false;
		return Geometry::IntersectBoxMesh(boxInMeshEntitySpace, *meshCollider.data.meshData);
	}

	inline bool SphereSphere(Entity entityA, Entity entityB, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectSphereSphere(GetWorldSphere(entityA), GetWorldSphere(entityB), out);
	}

	inline bool SphereCapsule(Entity sphereEntity, Entity capsuleEntity, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectSphereCapsule(GetWorldSphere(sphereEntity), GetWorldCapsule(capsuleEntity), out);
	}

	inline bool SphereBox(Entity sphereEntity, Entity boxEntity, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectSphereBoxTriangles(GetWorldSphere(sphereEntity), GetWorldBox(boxEntity), outMax, outCount, out);
	}

	inline bool SphereMeshBoundingSphere(Entity sphereEntity, Entity meshEntity, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectSphereSphere(GetWorldSphere(sphereEntity), GetWorldMeshBoundingSphere(meshEntity), out);
	}

	inline bool SphereMeshBoundingBox(Entity sphereEntity, Entity meshEntity, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectSphereBoxTriangles(GetWorldSphere(sphereEntity), GetWorldMeshBoundingBox(meshEntity), outMax, outCount, out);
	}

	inline bool SphereMesh(Entity sphereEntity, Entity meshEntity, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		return SphereMesh(GetWorldSphere(sphereEntity), meshEntity, outMax, outCount, out);
	}

	inline bool CapsuleCapsule(Entity entityA, Entity entityB, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectCapsuleCapsule(GetWorldCapsule(entityA), GetWorldCapsule(entityB), out);
	}

	inline bool CapsuleBox(Entity capsuleEntity, Entity boxEntity, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectCapsuleBoxTriangles(GetWorldCapsule(capsuleEntity), GetWorldBox(boxEntity), outMax, outCount, out);
	}

	inline bool CapsuleMeshBoundingSphere(Entity capsuleEntity, Entity meshEntity, Geometry::ContactData* out = nullptr)
	{
		bool res = Geometry::IntersectSphereCapsule(GetWorldMeshBoundingSphere(meshEntity), GetWorldCapsule(capsuleEntity), out);
		if (res && out != nullptr)
			std::swap(out->normalA, out->normalB);
		return res;
	}

	inline bool CapsuleMeshBoundingBox(Entity capsuleEntity, Entity meshEntity, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectCapsuleBoxTriangles(GetWorldCapsule(capsuleEntity), GetWorldMeshBoundingBox(meshEntity), outMax, outCount, out);
	}

	inline bool CapsuleMesh(Entity capsuleEntity, Entity meshEntity, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		return CapsuleMesh(GetWorldCapsule(capsuleEntity), meshEntity, outMax, outCount, out);
	}

	inline bool BoxBox(Entity entityA, Entity entityB)
	{
		return Geometry::IntersectBoxBoxTriangles(GetWorldBox(entityA), GetWorldBox(entityB));
	}

	inline bool BoxMeshBoundingSphere(Entity boxEntity, Entity meshEntity, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		bool res = Geometry::IntersectSphereBoxTriangles(GetWorldMeshBoundingSphere(meshEntity), GetWorldBox(boxEntity), outMax, outCount, out);
		if (res && outMax != 0)
			for (uint32_t i = 0; i < *outCount; i++)
				std::swap(out[i].normalA, out[i].normalB);
		return res;
	}

	inline bool BoxMeshBoundingBox(Entity boxEntity, Entity meshEntity)
	{
		return Geometry::IntersectBoxBoxTriangles(GetWorldBox(boxEntity), GetWorldMeshBoundingBox(meshEntity));
	}

	inline bool BoxMesh(Entity boxEntity, Entity meshEntity)
	{
		return BoxMesh(GetWorldBox(boxEntity), meshEntity);
	}

	inline bool MeshBoundingSphereMeshBoundingSphere(Entity entityA, Entity entityB, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectSphereSphere(GetWorldMeshBoundingSphere(entityA), GetWorldMeshBoundingSphere(entityB), out);
	}

	inline bool MeshBoundingSphereMeshBoundingBox(Entity entityA, Entity entityB, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectSphereBoxTriangles(GetWorldMeshBoundingSphere(entityA), GetWorldMeshBoundingBox(entityB), outMax, outCount, out);
	}

	inline bool MeshBoundingSphereMesh(Entity entityA, Entity entityB, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		return SphereMesh(GetWorldMeshBoundingSphere(entityA), entityB, outMax, outCount, out);
	}

	inline bool MeshBoundingBoxMeshBoundingBox(Entity entityA, Entity entityB)
	{
		return Geometry::IntersectBoxBoxTriangles(GetWorldMeshBoundingBox(entityA), GetWorldMeshBoundingBox(entityB));
	}

	inline bool MeshBoundingBoxMesh(Entity entityA, Entity entityB)
	{
		return BoxMesh(GetWorldMeshBoundingBox(entityA), entityB);
	}

	/* Tests every triangle of one mesh against every triangle of the other, after checking the bounding spheres */
	inline bool MeshMesh(Entity entityA, Entity entityB)
	{
		const Collider& colliderA = entityA.GetComponent<Collider>();
		const Collider& colliderB = entityB.GetComponent<Collider>();
		assert(colliderA.mode == CollisionMode::Mesh);
		assert(colliderB.mode == CollisionMode::Mesh);
		const MeshData& meshA = *colliderA.data.meshData;
		const MeshData& meshB = *colliderB.data.meshData;

		/* Work in A's space, B's triangles are moved there one at a time */
		Transform bToA = entityA.GetComponent<Transform>().Inverse();
		bToA.Apply(entityB.GetComponent<Transform>());
		if (!Geometry::IntersectSphereSphere(meshA.GetBoundingSphere(), meshB.GetBoundingSphere().ApplyTransform(bToA)))
			return false;

		const AABB& boundsA = meshA.GetBoundingAABB();
		for (uint32_t j = 0; j < meshB.indexCount; j += 3)
		{
			glm::vec3 b0 = bToA.ApplyToPoint(*meshB.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshB.indexBuffer[j + 0]));
			glm::vec3 b1 = bToA.ApplyToPoint(*meshB.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshB.indexBuffer[j + 1]));
			glm::vec3 b2 = bToA.ApplyToPoint(*meshB.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshB.indexBuffer[j + 2]));
			/* Skip B triangles that can't reach any A triangle */
			glm::vec3 triangleMin = glm::min(b0, glm::min(b1, b2));
			glm::vec3 triangleMax = glm::max(b0, glm::max(b1, b2));
			if (glm::any(glm::lessThan(triangleMax, boundsA.min)) || glm::any(glm::greaterThan(triangleMin, boundsA.max)))
				continue;
			for (uint32_t i = 0; i < meshA.indexCount; i += 3)
			{
				const glm::vec3* a0 = meshA.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshA.indexBuffer[i + 0]);
				const glm::vec3* a1 = meshA.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshA.indexBuffer[i + 1]);
				const glm::vec3* a2 = meshA.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshA.indexBuffer[i + 2]);
				if (Geometry::IntersectTriangleTriangle(*a0, *a1, *a2, b0, b1, b2))
					return true;
			}
		}
		return false;
	}

	inline bool RayMesh(const glm::vec3& rayOrigin, const glm::vec3& rayDir, Entity meshEntity, Geometry::RayHit* out = nullptr)
	{
		const Collider& meshCollider = meshEntity.GetComponent<Collider>();
		assert(meshCollider.mode == CollisionMode::Mesh);
		Transform meshTransformInverse = meshEntity.GetComponent<Transform>().Inverse();
		glm::vec3 rayOriginInMeshEntitySpace = meshTransformInverse.ApplyToPoint(rayOrigin);
		glm::vec3 rayDirInMeshEntitySpace = meshTransformInverse.ApplyToDirection(rayDir);
		if (!Geometry::IntersectRaySphere(rayOriginInMeshEntitySpace, rayDirInMeshEntitySpace, meshCollider.data.meshData->GetBoundingSphere()))
			return false;
		return Geometry::IntersectRayMesh(rayOriginInMeshEntitySpace, rayDirInMeshEntitySpace, *meshCollider.data.meshData, out);
	}

	inline bool MovingSphereMesh(Entity sphereEntity, const glm::vec3& disp, Entity meshEntity, Geometry::RayHit* out = nullptr)
	{
		const Collider& sphereCollider = sphereEntity.GetComponent<Collider>();
		const Collider& meshCollider = meshEntity.GetComponent<Collider>();
		assert(sphereCollider.mode == CollisionMode::Sphere);
		assert(meshCollider.mode == CollisionMode::Mesh);
		Sphere worldSpaceSphere = sphereCollider.data.sphere.ApplyTransform(sphereEntity.GetComponent<Transform>());
		Transform meshTransform = meshEntity.GetComponent<Transform>();
		Transform meshTransformInverse = meshTransform.Inverse();
		glm::vec3 dispInMeshEntitySpace = meshTransformInverse.ApplyToDirection(disp) * meshTransformInverse.scale;
		Sphere sphereInMeshEntitySpace = worldSpaceSphere.ApplyTransform(meshTransformInverse);
		Capsule sweptSphere;
		sweptSphere.centerA = sphereInMeshEntitySpace.center;
		sweptSphere.centerB = sphereInMeshEntitySpace.center + dispInMeshEntitySpace;
		sweptSphere.radius = sphereInMeshEntitySpace.radius;
		if (!Geometry::IntersectSphereCapsule(meshCollider.data.meshData->GetBoundingSphere(), sweptSphere))
			return false;
		bool res = Geometry::MovingSphereMesh(
			sphereInMeshEntitySpace, dispInMeshEntitySpace,
			*meshCollider.data.meshData, out);
		if (res && out != nullptr)
		{
			out->point = meshTransform.ApplyToPoint(out->point);
			out->normal = meshTransform.ApplyToDirection(out->normal);
			out->distance *= meshTransform.scale;
		}
		return res;
	}

	inline bool MovingCapsuleMesh(Entity capsuleEntity, const glm::vec3& disp, Entity meshEntity, Geometry::RayHit* out = nullptr)
	{
		const Collider& capsuleCollider = capsuleEntity.GetComponent<Collider>();
		const Collider& meshCollider = meshEntity.GetComponent<Collider>();
		assert(capsuleCollider.mode == CollisionMode::Capsule);
		assert(meshCollider.mode == CollisionMode::Mesh);
		Capsule worldSpaceCapsule = capsuleCollider.data.capsule.ApplyTransform(capsuleEntity.GetComponent<Transform>());
		Transform meshTransform = meshEntity.GetComponent<Transform>();
		Transform meshTransformInverse = meshTransform.Inverse();
		glm::vec3 dispInMeshEntitySpace = meshTransformInverse.ApplyToDirection(disp) * meshTransformInverse.scale;
		Capsule capsuleInMeshEntitySpace = worldSpaceCapsule.ApplyTransform(meshTransformInverse);
		Capsule sweptCapsuleBounds;
		sweptCapsuleBounds.centerA = (capsuleInMeshEntitySpace.centerA + capsuleInMeshEntitySpace.centerB) / 2.0f;
		sweptCapsuleBounds.centerB = sweptCapsuleBounds.centerA + dispInMeshEntitySpace;
		sweptCapsuleBounds.radius = capsuleInMeshEntitySpace.radius * 2 + glm::distance(capsuleInMeshEntitySpace.centerA, capsuleInMeshEntitySpace.centerB);
		if (!Geometry::IntersectSphereCapsule(meshCollider.data.meshData->GetBoundingSphere(), sweptCapsuleBounds))
			return false;
		bool res = Geometry::MovingCapsuleMesh(
			capsuleInMeshEntitySpace, dispInMeshEntitySpace,
			*meshCollider.data.meshData, out);
		if (res && out != nullptr)
		{
			out->point = meshTransform.ApplyToPoint(out->point);
			out->normal = meshTransform.ApplyToDirection(out->normal);
			out->distance *= meshTransform.scale;
		}
		return res;
	}
}
