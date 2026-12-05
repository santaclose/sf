#pragma once
#pragma once

#include <Components/Mesh.h>
#include <Components/SkinnedMesh.h>

#include <Geometry/Shapes.h>
#include <Components/Collider.h>

namespace sf::Renderer::Debug {

	struct Config
	{
		/* Distance is measured to the collider's bounds or the mesh's bounding sphere */
		float drawDistance = 30.0f;
		bool colliders = false;
		bool skeletons = false;
		bool skeletonsModelSpace = false;
		bool meshBoundingSpheres = false;
		bool skinnedMeshBoundingSpheres = false;
		/* The camera facing quad each impostor is drawn on */
		bool impostors = false;
	};

	struct LineVertex {
		glm::vec3 pos;
		glm::vec3 color;
	};

	void AddLine(const glm::vec3& a, const glm::vec3& b, const glm::vec3& color);

	void AddSphere(const Sphere& sphere, const glm::vec3& color);
	void AddCapsule(const Capsule& capsule, const glm::vec3& color);
	void AddBox(const Box& box, const glm::vec3& color);

	/* Mesh colliders draw every primitive's edges */
	void AddCollider(const Collider& collider, const Transform& transform, const glm::vec3* color = nullptr);
	bool IsColliderCloserThan(const Collider& collider, const Transform& transform, const glm::vec3& point, float distance);
	bool IsSphereCloserThan(const Sphere& sphere, const glm::vec3& point, float distance);
	void AddMesh(const MeshData& meshData, const Transform& transform, const glm::vec3& color);

	void AddSkeleton(const SkinnedMesh& mesh, const Transform& transform);
	void AddSkeletonModelSpace(const SkinnedMesh& mesh, const Transform& transform);

	void AddMeshBoundingSphere(const Sphere& sphere);
	void AddSkinnedMeshBoundingSphere(const Sphere& sphere);
	/* The quad impostor.vert builds around the world space bounding sphere, facing the camera */
	void AddImpostorQuad(const Sphere& sphere, const glm::vec3& cameraPosition);

	const std::vector<LineVertex>& GetLines();
	void FrameEnd();
}