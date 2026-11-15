#pragma once

#include <cassert>

#include <Geometry/Geometry.h>

#include <Scene/Entity.h>
#include <Components/Transform.h>
#include <Components/Collider.h>

namespace sf::EntityIntersect {

	bool SphereCapsule(Entity sphereEntity, Entity capsuleEntity, Geometry::ContactData* out = nullptr)
	{
		const Collider& sphereCollider = sphereEntity.GetComponent<Collider>();
		const Collider& capsuleCollider = capsuleEntity.GetComponent<Collider>();
		assert(sphereCollider.mode == CollisionMode::Sphere);
		assert(capsuleCollider.mode == CollisionMode::Capsule);
		Sphere worldSpaceA = sphereCollider.data.sphere.ApplyTransform(sphereEntity.GetComponent<Transform>());
		Capsule worldSpaceB = capsuleCollider.data.capsule.ApplyTransform(capsuleEntity.GetComponent<Transform>());
		return Geometry::IntersectSphereCapsule(worldSpaceA, worldSpaceB, out);
	}

	bool CapsuleCapsule(Entity entityA, Entity entityB, Geometry::ContactData* out = nullptr)
	{
		const Collider& colliderA = entityA.GetComponent<Collider>();
		const Collider& colliderB = entityB.GetComponent<Collider>();
		assert(colliderA.mode == CollisionMode::Capsule);
		assert(colliderB.mode == CollisionMode::Capsule);
		Capsule worldSpaceA = colliderA.data.capsule.ApplyTransform(entityA.GetComponent<Transform>());
		Capsule worldSpaceB = colliderB.data.capsule.ApplyTransform(entityB.GetComponent<Transform>());
		return Geometry::IntersectCapsuleCapsule(worldSpaceA, worldSpaceB, out);
	}

	bool SphereMesh(Entity sphereEntity, Entity meshEntity, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		const Collider& sphereCollider = sphereEntity.GetComponent<Collider>();
		const Collider& meshCollider = meshEntity.GetComponent<Collider>();
		assert(sphereCollider.mode == CollisionMode::Sphere);
		assert(meshCollider.mode == CollisionMode::Mesh);
		Transform& meshTransform = meshEntity.GetComponent<Transform>();
		Sphere worldSpaceSphere = sphereCollider.data.sphere.ApplyTransform(sphereEntity.GetComponent<Transform>());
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
			}
		}
		return res;
	}

	bool CapsuleMesh(Entity capsuleEntity, Entity meshEntity, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		const Collider& capsuleCollider = capsuleEntity.GetComponent<Collider>();
		const Collider& meshCollider = meshEntity.GetComponent<Collider>();
		assert(capsuleCollider.mode == CollisionMode::Capsule);
		assert(meshCollider.mode == CollisionMode::Mesh);
		Transform& meshTransform = meshEntity.GetComponent<Transform>();
		Capsule worldSpaceCapsule = capsuleCollider.data.capsule.ApplyTransform(capsuleEntity.GetComponent<Transform>());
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
			}
		}
		return res;
	}

	bool BoxMesh(Entity boxEntity, Entity meshEntity)
	{
		const Collider& boxCollider = boxEntity.GetComponent<Collider>();
		const Collider& meshCollider = meshEntity.GetComponent<Collider>();
		assert(boxCollider.mode == CollisionMode::Box);
		assert(meshCollider.mode == CollisionMode::Mesh);
		Box worldSpaceBox = boxCollider.data.box.ApplyTransform(boxEntity.GetComponent<Transform>());
		Box boxInMeshEntitySpace = worldSpaceBox.ApplyTransform(meshEntity.GetComponent<Transform>().Inverse());
		if (!Geometry::IntersectSphereBox(meshCollider.data.meshData->GetBoundingSphere(), boxInMeshEntitySpace))
			return false;
		return Geometry::IntersectBoxMesh(boxInMeshEntitySpace, *meshCollider.data.meshData);
	}

	bool MeshBoundingSpheres(Entity a, Entity b)
	{
		const Collider& colliderA = a.GetComponent<Collider>();
		const Collider& colliderB = b.GetComponent<Collider>();
		// Mesh colliders also have a bounding sphere, so they're valid here too
		assert(colliderA.mode == CollisionMode::MeshBoundingSphere || colliderA.mode == CollisionMode::Mesh);
		assert(colliderB.mode == CollisionMode::MeshBoundingSphere || colliderB.mode == CollisionMode::Mesh);
		Sphere worldSpaceA = colliderA.data.meshData->GetBoundingSphere().ApplyTransform(a.GetComponent<Transform>());
		return Geometry::IntersectSphereSphere(worldSpaceA.ApplyTransform(b.GetComponent<Transform>().Inverse()), colliderB.data.meshData->GetBoundingSphere());
	}

	bool RayMesh(const glm::vec3& rayOrigin, const glm::vec3& rayDir, Entity meshEntity, Geometry::RayHit* out = nullptr)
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

	bool MovingSphereMesh(Entity sphereEntity, const glm::vec3& disp, Entity meshEntity, Geometry::RayHit* out = nullptr)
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

	bool MovingCapsuleMesh(Entity capsuleEntity, const glm::vec3& disp, Entity meshEntity, Geometry::RayHit* out = nullptr)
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
