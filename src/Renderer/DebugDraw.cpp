#include "DebugDraw.h"

namespace sf::Renderer::Debug {

	Config config;
	glm::vec3 colliderColor = { 0.0f, 0.0f, 0.0f };
	glm::vec3 meshSphereColor = { 0.0f, 1.0f, 0.0f };
	glm::vec3 skinnedMeshSphereColor = { 0.0f, 0.8f, 0.8f };

	std::vector<LineVertex> lineVector;
}

void sf::Renderer::Debug::AddLine(const glm::vec3& a, const glm::vec3& b, const glm::vec3& color)
{
	lineVector.resize(lineVector.size() + 2);
	lineVector[lineVector.size() - 2] = { a, color };
	lineVector[lineVector.size() - 1] = { b, color };
}

void sf::Renderer::Debug::AddCollider(const Collider& collider, const Transform& transform, const glm::vec3* color)
{
	const glm::vec3& ccolor = color == nullptr ? colliderColor : *color;
	switch (collider.mode)
	{
	case CollisionMode::Sphere:
		AddSphere(collider.data.sphere.ApplyTransform(transform), ccolor);
		break;
	case CollisionMode::Capsule:
		AddCapsule(collider.data.capsule.ApplyTransform(transform), ccolor);
		break;
	case CollisionMode::Box:
		AddBox(collider.data.box.ApplyTransform(transform), ccolor);
		break;
	case CollisionMode::MeshBoundingSphere:
		AddSphere(collider.data.meshData->GetBoundingSphere().ApplyTransform(transform), ccolor);
		break;
	case CollisionMode::MeshBoundingAAB:
	case CollisionMode::Mesh:
		AddBox(collider.data.meshData->GetBoundingAAB().ApplyTransform(transform), ccolor);
		break;
	}
}

void sf::Renderer::Debug::AddSphere(const Sphere& sphere, const glm::vec3& color)
{
	AddLine(sphere.center + glm::vec3(sphere.radius, 0.0f, 0.0f), sphere.center - glm::vec3(sphere.radius, 0.0f, 0.0f), color);
	AddLine(sphere.center + glm::vec3(0.0f, sphere.radius, 0.0f), sphere.center - glm::vec3(0.0f, sphere.radius, 0.0f), color);
	AddLine(sphere.center + glm::vec3(0.0f, 0.0f, sphere.radius), sphere.center - glm::vec3(0.0f, 0.0f, sphere.radius), color);
}
void sf::Renderer::Debug::AddCapsule(const Capsule& capsule, const glm::vec3& color)
{
	AddLine(capsule.centerA + glm::vec3(capsule.radius, 0.0f, 0.0f), capsule.centerA - glm::vec3(capsule.radius, 0.0f, 0.0f), color);
	AddLine(capsule.centerA + glm::vec3(0.0f, capsule.radius, 0.0f), capsule.centerA - glm::vec3(0.0f, capsule.radius, 0.0f), color);
	AddLine(capsule.centerA + glm::vec3(0.0f, 0.0f, capsule.radius), capsule.centerA - glm::vec3(0.0f, 0.0f, capsule.radius), color);
	AddLine(capsule.centerB + glm::vec3(capsule.radius, 0.0f, 0.0f), capsule.centerB - glm::vec3(capsule.radius, 0.0f, 0.0f), color);
	AddLine(capsule.centerB + glm::vec3(0.0f, capsule.radius, 0.0f), capsule.centerB - glm::vec3(0.0f, capsule.radius, 0.0f), color);
	AddLine(capsule.centerB + glm::vec3(0.0f, 0.0f, capsule.radius), capsule.centerB - glm::vec3(0.0f, 0.0f, capsule.radius), color);
	AddLine(capsule.centerA, capsule.centerB, color);
}
void sf::Renderer::Debug::AddBox(const Box& box, const glm::vec3& color)
{
	AddLine(box.center + box.orientation * glm::vec3(-box.size.x * 0.5f, -box.size.y * 0.5f, -box.size.z * 0.5f), box.center + box.orientation * glm::vec3(-box.size.x * 0.5f, -box.size.y * 0.5f, +box.size.z * 0.5f), color);
	AddLine(box.center + box.orientation * glm::vec3(-box.size.x * 0.5f, -box.size.y * 0.5f, +box.size.z * 0.5f), box.center + box.orientation * glm::vec3(+box.size.x * 0.5f, -box.size.y * 0.5f, +box.size.z * 0.5f), color);
	AddLine(box.center + box.orientation * glm::vec3(+box.size.x * 0.5f, -box.size.y * 0.5f, +box.size.z * 0.5f), box.center + box.orientation * glm::vec3(+box.size.x * 0.5f, -box.size.y * 0.5f, -box.size.z * 0.5f), color);
	AddLine(box.center + box.orientation * glm::vec3(+box.size.x * 0.5f, -box.size.y * 0.5f, -box.size.z * 0.5f), box.center + box.orientation * glm::vec3(-box.size.x * 0.5f, -box.size.y * 0.5f, -box.size.z * 0.5f), color);

	AddLine(box.center + box.orientation * glm::vec3(-box.size.x * 0.5f, +box.size.y * 0.5f, -box.size.z * 0.5f), box.center + box.orientation * glm::vec3(-box.size.x * 0.5f, +box.size.y * 0.5f, +box.size.z * 0.5f), color);
	AddLine(box.center + box.orientation * glm::vec3(-box.size.x * 0.5f, +box.size.y * 0.5f, +box.size.z * 0.5f), box.center + box.orientation * glm::vec3(+box.size.x * 0.5f, +box.size.y * 0.5f, +box.size.z * 0.5f), color);
	AddLine(box.center + box.orientation * glm::vec3(+box.size.x * 0.5f, +box.size.y * 0.5f, +box.size.z * 0.5f), box.center + box.orientation * glm::vec3(+box.size.x * 0.5f, +box.size.y * 0.5f, -box.size.z * 0.5f), color);
	AddLine(box.center + box.orientation * glm::vec3(+box.size.x * 0.5f, +box.size.y * 0.5f, -box.size.z * 0.5f), box.center + box.orientation * glm::vec3(-box.size.x * 0.5f, +box.size.y * 0.5f, -box.size.z * 0.5f), color);

	AddLine(box.center + box.orientation * glm::vec3(-box.size.x * 0.5f, -box.size.y * 0.5f, -box.size.z * 0.5f), box.center + box.orientation * glm::vec3(-box.size.x * 0.5f, +box.size.y * 0.5f, -box.size.z * 0.5f), color);
	AddLine(box.center + box.orientation * glm::vec3(-box.size.x * 0.5f, -box.size.y * 0.5f, +box.size.z * 0.5f), box.center + box.orientation * glm::vec3(-box.size.x * 0.5f, +box.size.y * 0.5f, +box.size.z * 0.5f), color);
	AddLine(box.center + box.orientation * glm::vec3(+box.size.x * 0.5f, -box.size.y * 0.5f, +box.size.z * 0.5f), box.center + box.orientation * glm::vec3(+box.size.x * 0.5f, +box.size.y * 0.5f, +box.size.z * 0.5f), color);
	AddLine(box.center + box.orientation * glm::vec3(+box.size.x * 0.5f, -box.size.y * 0.5f, -box.size.z * 0.5f), box.center + box.orientation * glm::vec3(+box.size.x * 0.5f, +box.size.y * 0.5f, -box.size.z * 0.5f), color);
}

void sf::Renderer::Debug::AddSkeleton(const SkinnedMesh& mesh, const Transform& transform)
{
	uint32_t boneCount = mesh.skeletonData->GetBoneCount();
	for (uint32_t i = 0; i < boneCount; i++)
	{
		const BoneData& currentBone = mesh.skeletonData->GetBoneData(i);
		Transform parentT = transform;
		if (currentBone.parent >= 0)
			parentT.Apply(mesh.skeletonData->GetBoneTransform(currentBone.parent));
		Transform childT = transform;
		childT.Apply(mesh.skeletonData->GetBoneTransform(i));
		float boneRatio = (float) i / (float) boneCount;
		AddLine(parentT.position, childT.position, glm::vec3(0.0f, 1.0f - boneRatio, boneRatio));
	}
}
void sf::Renderer::Debug::AddSkeletonModelSpace(const SkinnedMesh& mesh, const Transform& transform)
{
	uint32_t boneCount = mesh.skeletonData->GetBoneCount();
	for (uint32_t i = 0; i < boneCount; i++)
	{
		const BoneData& currentBone = mesh.skeletonData->GetBoneData(i);
		Transform parentT = transform;
		if (currentBone.parent >= 0)
			parentT.Apply(mesh.skeletonData->GetInverseModelTransform(currentBone.parent).Inverse());
		Transform childT = transform;
		childT.Apply(currentBone.invModelTransform.Inverse());
		float boneRatio = (float) i / (float) boneCount;
		AddLine(parentT.position, childT.position, glm::vec3(0.0f, 1.0f - boneRatio, boneRatio));
	}
}

void sf::Renderer::Debug::AddMeshBoundingSphere(const Sphere& sphere)
{
	const Sphere& sc = sphere;
	AddLine(sc.center + glm::vec3(sc.radius, 0.0f, 0.0f), sc.center - glm::vec3(sc.radius, 0.0f, 0.0f), meshSphereColor);
	AddLine(sc.center + glm::vec3(0.0f, sc.radius, 0.0f), sc.center - glm::vec3(0.0f, sc.radius, 0.0f), meshSphereColor);
	AddLine(sc.center + glm::vec3(0.0f, 0.0f, sc.radius), sc.center - glm::vec3(0.0f, 0.0f, sc.radius), meshSphereColor);
}
void sf::Renderer::Debug::AddSkinnedMeshBoundingSphere(const Sphere& sphere)
{
	const Sphere& sc = sphere;
	AddLine(sc.center + glm::vec3(sc.radius, 0.0f, 0.0f), sc.center - glm::vec3(sc.radius, 0.0f, 0.0f), skinnedMeshSphereColor);
	AddLine(sc.center + glm::vec3(0.0f, sc.radius, 0.0f), sc.center - glm::vec3(0.0f, sc.radius, 0.0f), skinnedMeshSphereColor);
	AddLine(sc.center + glm::vec3(0.0f, 0.0f, sc.radius), sc.center - glm::vec3(0.0f, 0.0f, sc.radius), skinnedMeshSphereColor);
}

const std::vector<sf::Renderer::Debug::LineVertex>& sf::Renderer::Debug::GetLines()
{
	return lineVector;
}

void sf::Renderer::Debug::FrameEnd()
{
	lineVector.clear();
}
