#pragma once

#include <cassert>

#include <Geometry/Geometry.h>

#include <Scene/Entity.h>
#include <Components/Transform.h>
#include <Components/Collider.h>

/* Tests against a box find one contact: spheres and capsules use the closest point on the box, boxes against boxes and
mesh triangles use separating axis tests. A shape completely inside a mesh is not detected. Tests against a mesh find
one contact per triangle and take outMax, outCount and out, mesh vs mesh doesn't compute contacts */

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
		assert(UsesMeshData(collider.mode));
		return collider.data.meshData->GetBoundingSphere().ApplyTransform(entity.GetComponent<Transform>());
	}

	inline Box GetWorldMeshBoundingBox(Entity entity)
	{
		const Collider& collider = entity.GetComponent<Collider>();
		assert(UsesMeshData(collider.mode));
		return collider.data.meshData->GetBoundingAAB().ApplyTransform(entity.GetComponent<Transform>());
	}

	/* World space AAB containing the collider, mesh colliders use their mesh's bounding box */
	inline AAB GetWorldBounds(Entity entity)
	{
		switch (entity.GetComponent<Collider>().mode)
		{
		case CollisionMode::Sphere: return BoundingAAB(GetWorldSphere(entity));
		case CollisionMode::Capsule: return BoundingAAB(GetWorldCapsule(entity));
		case CollisionMode::Box: return BoundingAAB(GetWorldBox(entity));
		case CollisionMode::MeshBoundingSphere: return BoundingAAB(GetWorldMeshBoundingSphere(entity));
		case CollisionMode::MeshBoundingAAB:
		case CollisionMode::Mesh: return BoundingAAB(GetWorldMeshBoundingBox(entity));
		}
		assert(false);
		return AAB();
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

	inline bool BoxMesh(const Box& worldSpaceBox, Entity meshEntity, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		const Collider& meshCollider = meshEntity.GetComponent<Collider>();
		assert(meshCollider.mode == CollisionMode::Mesh);
		const Transform& meshTransform = meshEntity.GetComponent<Transform>();
		Box boxInMeshEntitySpace = worldSpaceBox.ApplyTransform(meshTransform.Inverse());
		if (!Geometry::IntersectSphereBox(meshCollider.data.meshData->GetBoundingSphere(), boxInMeshEntitySpace))
			return false;
		bool res = Geometry::IntersectBoxMesh(
			boxInMeshEntitySpace,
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

	inline bool SphereSphere(Entity entityA, Entity entityB, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectSphereSphere(GetWorldSphere(entityA), GetWorldSphere(entityB), out);
	}

	inline bool SphereCapsule(Entity sphereEntity, Entity capsuleEntity, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectSphereCapsule(GetWorldSphere(sphereEntity), GetWorldCapsule(capsuleEntity), out);
	}

	inline bool SphereBox(Entity sphereEntity, Entity boxEntity, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectSphereBox(GetWorldSphere(sphereEntity), GetWorldBox(boxEntity), out);
	}

	inline bool SphereMeshBoundingSphere(Entity sphereEntity, Entity meshEntity, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectSphereSphere(GetWorldSphere(sphereEntity), GetWorldMeshBoundingSphere(meshEntity), out);
	}

	inline bool SphereMeshBoundingAAB(Entity sphereEntity, Entity meshEntity, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectSphereBox(GetWorldSphere(sphereEntity), GetWorldMeshBoundingBox(meshEntity), out);
	}

	inline bool SphereMesh(Entity sphereEntity, Entity meshEntity, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		return SphereMesh(GetWorldSphere(sphereEntity), meshEntity, outMax, outCount, out);
	}

	inline bool CapsuleCapsule(Entity entityA, Entity entityB, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectCapsuleCapsule(GetWorldCapsule(entityA), GetWorldCapsule(entityB), out);
	}

	inline bool CapsuleBox(Entity capsuleEntity, Entity boxEntity, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectCapsuleBox(GetWorldCapsule(capsuleEntity), GetWorldBox(boxEntity), out);
	}

	inline bool CapsuleMeshBoundingSphere(Entity capsuleEntity, Entity meshEntity, Geometry::ContactData* out = nullptr)
	{
		bool res = Geometry::IntersectSphereCapsule(GetWorldMeshBoundingSphere(meshEntity), GetWorldCapsule(capsuleEntity), out);
		if (res && out != nullptr)
			std::swap(out->normalA, out->normalB);
		return res;
	}

	inline bool CapsuleMeshBoundingAAB(Entity capsuleEntity, Entity meshEntity, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectCapsuleBox(GetWorldCapsule(capsuleEntity), GetWorldMeshBoundingBox(meshEntity), out);
	}

	inline bool CapsuleMesh(Entity capsuleEntity, Entity meshEntity, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		return CapsuleMesh(GetWorldCapsule(capsuleEntity), meshEntity, outMax, outCount, out);
	}

	inline bool BoxBox(Entity entityA, Entity entityB, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectBoxBox(GetWorldBox(entityA), GetWorldBox(entityB), out);
	}

	inline bool BoxMeshBoundingSphere(Entity boxEntity, Entity meshEntity, Geometry::ContactData* out = nullptr)
	{
		bool res = Geometry::IntersectSphereBox(GetWorldMeshBoundingSphere(meshEntity), GetWorldBox(boxEntity), out);
		if (res && out != nullptr)
			std::swap(out->normalA, out->normalB);
		return res;
	}

	inline bool BoxMeshBoundingAAB(Entity boxEntity, Entity meshEntity, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectBoxBox(GetWorldBox(boxEntity), GetWorldMeshBoundingBox(meshEntity), out);
	}

	inline bool BoxMesh(Entity boxEntity, Entity meshEntity, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		return BoxMesh(GetWorldBox(boxEntity), meshEntity, outMax, outCount, out);
	}

	inline bool MeshBoundingSphereMeshBoundingSphere(Entity entityA, Entity entityB, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectSphereSphere(GetWorldMeshBoundingSphere(entityA), GetWorldMeshBoundingSphere(entityB), out);
	}

	inline bool MeshBoundingSphereMeshBoundingAAB(Entity entityA, Entity entityB, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectSphereBox(GetWorldMeshBoundingSphere(entityA), GetWorldMeshBoundingBox(entityB), out);
	}

	inline bool MeshBoundingSphereMesh(Entity entityA, Entity entityB, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		return SphereMesh(GetWorldMeshBoundingSphere(entityA), entityB, outMax, outCount, out);
	}

	inline bool MeshBoundingAABMeshBoundingAAB(Entity entityA, Entity entityB, Geometry::ContactData* out = nullptr)
	{
		return Geometry::IntersectBoxBox(GetWorldMeshBoundingBox(entityA), GetWorldMeshBoundingBox(entityB), out);
	}

	inline bool MeshBoundingAABMesh(Entity entityA, Entity entityB, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		return BoxMesh(GetWorldMeshBoundingBox(entityA), entityB, outMax, outCount, out);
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

		const AAB& boundsA = meshA.GetBoundingAAB();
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

	/* Tests two collider entities with the pair test their collision modes call for. Contacts go to out (up to outMax,
	the number found in outCount) with normalA on entityA's side; Mesh vs Mesh doesn't compute contacts and reports none */
	inline bool Intersect(Entity entityA, Entity entityB, uint32_t outMax = 0, uint32_t* outCount = nullptr, Geometry::ContactData* out = nullptr)
	{
		if (outCount != nullptr)
			*outCount = 0;

		/* The pair tests take the simpler mode first, so test the other way around and flip the contacts back */
		CollisionMode modeA = entityA.GetComponent<Collider>().mode;
		CollisionMode modeB = entityB.GetComponent<Collider>().mode;
		if (modeA > modeB)
		{
			bool res = Intersect(entityB, entityA, outMax, outCount, out);
			if (res && outMax != 0)
				for (uint32_t i = 0; i < *outCount; i++)
					std::swap(out[i].normalA, out[i].normalB);
			return res;
		}

		/* Tests that find at most one contact write it to out[0] */
		Geometry::ContactData* single = outMax != 0 ? out : nullptr;
		auto singleContact = [&](bool res) {
			if (res && single != nullptr)
				*outCount = 1;
			return res;
		};

		switch (modeA)
		{
		case CollisionMode::Sphere:
			switch (modeB)
			{
			case CollisionMode::Sphere: return singleContact(SphereSphere(entityA, entityB, single));
			case CollisionMode::Capsule: return singleContact(SphereCapsule(entityA, entityB, single));
			case CollisionMode::Box: return singleContact(SphereBox(entityA, entityB, single));
			case CollisionMode::MeshBoundingSphere: return singleContact(SphereMeshBoundingSphere(entityA, entityB, single));
			case CollisionMode::MeshBoundingAAB: return singleContact(SphereMeshBoundingAAB(entityA, entityB, single));
			case CollisionMode::Mesh: return SphereMesh(entityA, entityB, outMax, outCount, out);
			}
			break;
		case CollisionMode::Capsule:
			switch (modeB)
			{
			case CollisionMode::Capsule: return singleContact(CapsuleCapsule(entityA, entityB, single));
			case CollisionMode::Box: return singleContact(CapsuleBox(entityA, entityB, single));
			case CollisionMode::MeshBoundingSphere: return singleContact(CapsuleMeshBoundingSphere(entityA, entityB, single));
			case CollisionMode::MeshBoundingAAB: return singleContact(CapsuleMeshBoundingAAB(entityA, entityB, single));
			case CollisionMode::Mesh: return CapsuleMesh(entityA, entityB, outMax, outCount, out);
			default: break;
			}
			break;
		case CollisionMode::Box:
			switch (modeB)
			{
			case CollisionMode::Box: return singleContact(BoxBox(entityA, entityB, single));
			case CollisionMode::MeshBoundingSphere: return singleContact(BoxMeshBoundingSphere(entityA, entityB, single));
			case CollisionMode::MeshBoundingAAB: return singleContact(BoxMeshBoundingAAB(entityA, entityB, single));
			case CollisionMode::Mesh: return BoxMesh(entityA, entityB, outMax, outCount, out);
			default: break;
			}
			break;
		case CollisionMode::MeshBoundingSphere:
			switch (modeB)
			{
			case CollisionMode::MeshBoundingSphere: return singleContact(MeshBoundingSphereMeshBoundingSphere(entityA, entityB, single));
			case CollisionMode::MeshBoundingAAB: return singleContact(MeshBoundingSphereMeshBoundingAAB(entityA, entityB, single));
			case CollisionMode::Mesh: return MeshBoundingSphereMesh(entityA, entityB, outMax, outCount, out);
			default: break;
			}
			break;
		case CollisionMode::MeshBoundingAAB:
			switch (modeB)
			{
			case CollisionMode::MeshBoundingAAB: return singleContact(MeshBoundingAABMeshBoundingAAB(entityA, entityB, single));
			case CollisionMode::Mesh: return MeshBoundingAABMesh(entityA, entityB, outMax, outCount, out);
			default: break;
			}
			break;
		case CollisionMode::Mesh:
			assert(out == nullptr);
			return MeshMesh(entityA, entityB);
		}
		assert(false);
		return false;
	}

	inline bool RayMesh(const glm::vec3& rayOrigin, const glm::vec3& rayDir, Entity meshEntity, Geometry::RayHit* out = nullptr)
	{
		const Collider& meshCollider = meshEntity.GetComponent<Collider>();
		assert(meshCollider.mode == CollisionMode::Mesh);
		const Transform& meshTransform = meshEntity.GetComponent<Transform>();
		Transform meshTransformInverse = meshTransform.Inverse();
		glm::vec3 rayOriginInMeshEntitySpace = meshTransformInverse.ApplyToPoint(rayOrigin);
		glm::vec3 rayDirInMeshEntitySpace = meshTransformInverse.ApplyToDirection(rayDir);
		if (!Geometry::IntersectRaySphere(rayOriginInMeshEntitySpace, rayDirInMeshEntitySpace, meshCollider.data.meshData->GetBoundingSphere()))
			return false;
		if (!Geometry::IntersectRayMesh(rayOriginInMeshEntitySpace, rayDirInMeshEntitySpace, *meshCollider.data.meshData, out))
			return false;
		if (out != nullptr)
		{
			out->distance *= meshTransform.scale;
			out->point = meshTransform.ApplyToPoint(out->point);
			out->normal = meshTransform.ApplyToDirection(out->normal);
		}
		return true;
	}

	/* Ray against the entity's collider in its collision mode */
	inline bool Ray(const glm::vec3& rayOrigin, const glm::vec3& rayDir, Entity entity, Geometry::RayHit* out = nullptr)
	{
		switch (entity.GetComponent<Collider>().mode)
		{
		case CollisionMode::Sphere: return Geometry::IntersectRaySphere(rayOrigin, rayDir, GetWorldSphere(entity), out);
		case CollisionMode::Capsule: return Geometry::IntersectRayCapsule(rayOrigin, rayDir, GetWorldCapsule(entity), out);
		case CollisionMode::Box: return Geometry::IntersectRayBox(rayOrigin, rayDir, GetWorldBox(entity), out);
		case CollisionMode::MeshBoundingSphere: return Geometry::IntersectRaySphere(rayOrigin, rayDir, GetWorldMeshBoundingSphere(entity), out);
		case CollisionMode::MeshBoundingAAB: return Geometry::IntersectRayBox(rayOrigin, rayDir, GetWorldMeshBoundingBox(entity), out);
		case CollisionMode::Mesh: return RayMesh(rayOrigin, rayDir, entity, out);
		}
		assert(false);
		return false;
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
