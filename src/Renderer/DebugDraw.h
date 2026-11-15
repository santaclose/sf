#pragma once
#pragma once

#include <Components/Mesh.h>
#include <Components/SkinnedMesh.h>

#include <Geometry/Shapes.h>
#include <Components/Collider.h>

namespace sf::Renderer::Debug {

	struct Config
	{
		bool colliders = false;
		bool skeletons = false;
		bool skeletonsModelSpace = false;
		bool meshBoundingSpheres = false;
		bool skinnedMeshBoundingSpheres = false;
	};

	struct LineVertex {
		glm::vec3 pos;
		glm::vec3 color;
	};

	void AddLine(const glm::vec3& a, const glm::vec3& b, const glm::vec3& color);

	void AddSphere(const Sphere& sphere, const glm::vec3& color);
	void AddCapsule(const Capsule& capsule, const glm::vec3& color);
	void AddBox(const Box& box, const glm::vec3& color);

	void AddCollider(const Collider& collider, const Transform& transform, const glm::vec3* color = nullptr);

	void AddSkeleton(const SkinnedMesh& mesh, const Transform& transform);
	void AddSkeletonModelSpace(const SkinnedMesh& mesh, const Transform& transform);

	void AddMeshBoundingSphere(const Sphere& sphere);
	void AddSkinnedMeshBoundingSphere(const Sphere& sphere);

	const std::vector<LineVertex>& GetLines();
#ifdef SF_USE_OPENGL
	void Draw(uint32_t sharedGpuDataUbo);
#endif
	void FrameEnd();
	void Terminate();
}