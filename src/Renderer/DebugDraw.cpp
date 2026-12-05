#include "DebugDraw.h"

#include <Geometry/ClosestPoint.h>

namespace sf::Renderer::Debug {

	Config config;
	glm::vec3 colliderColor = { 0.0f, 0.0f, 0.0f };
	glm::vec3 meshSphereColor = { 0.0f, 1.0f, 0.0f };
	glm::vec3 skinnedMeshSphereColor = { 0.0f, 0.8f, 0.8f };
	glm::vec3 impostorColor = { 1.0f, 0.2f, 0.8f };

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
		AddBox(collider.data.meshData->GetBoundingAAB().ApplyTransform(transform), ccolor);
		break;
	case CollisionMode::Mesh:
		AddMesh(*collider.data.meshData, transform, ccolor);
		break;
	}
}

bool sf::Renderer::Debug::IsColliderCloserThan(const Collider& collider, const Transform& transform, const glm::vec3& point, float distance)
{
	AAB bounds;
	switch (collider.mode)
	{
	case CollisionMode::Sphere: bounds = BoundingAAB(collider.data.sphere.ApplyTransform(transform)); break;
	case CollisionMode::Capsule: bounds = BoundingAAB(collider.data.capsule.ApplyTransform(transform)); break;
	case CollisionMode::Box: bounds = BoundingAAB(collider.data.box.ApplyTransform(transform)); break;
	case CollisionMode::MeshBoundingSphere: bounds = BoundingAAB(collider.data.meshData->GetBoundingSphere().ApplyTransform(transform)); break;
	case CollisionMode::MeshBoundingAAB:
	case CollisionMode::Mesh: bounds = BoundingAAB(collider.data.meshData->GetBoundingAAB().ApplyTransform(transform)); break;
	}
	glm::vec3 closestPoint = Geometry::ClosestPointPointAAB(point, bounds.min, bounds.max);
	return glm::distance2(point, closestPoint) < distance * distance;
}

bool sf::Renderer::Debug::IsSphereCloserThan(const Sphere& sphere, const glm::vec3& point, float distance)
{
	float maxCenterDistance = distance + sphere.radius;
	return glm::distance2(point, sphere.center) < maxCenterDistance * maxCenterDistance;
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

void sf::Renderer::Debug::AddMesh(const MeshData& meshData, const Transform& transform, const glm::vec3& color)
{
	uint32_t primitiveVertexCount = meshData.vertexCountPerPrimitive;
	for (uint32_t i = 0; i + primitiveVertexCount <= meshData.indexCount; i += primitiveVertexCount)
	{
		/* Each edge, the last vertex goes back to the first one */
		for (uint32_t j = 0; j < primitiveVertexCount; j++)
		{
			const glm::vec3* a = meshData.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshData.indexBuffer[i + j]);
			const glm::vec3* b = meshData.ReadVertexComponent<glm::vec3>(Buffer::Component::Position, meshData.indexBuffer[i + (j + 1) % primitiveVertexCount]);
			AddLine(transform.ApplyToPoint(*a), transform.ApplyToPoint(*b), color);
		}
	}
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
void sf::Renderer::Debug::AddImpostorQuad(const Sphere& sphere, const glm::vec3& cameraPosition)
{
	glm::vec3 toCamera = glm::normalize(cameraPosition - sphere.center);
	glm::vec3 up = glm::abs(toCamera.y) > 0.999f ? glm::vec3(0.0f, 0.0f, -1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
	glm::vec3 right = glm::normalize(glm::cross(up, toCamera));
	up = glm::cross(toCamera, right);
	glm::vec3 corners[4] = {
		sphere.center + (-right - up) * sphere.radius,
		sphere.center + (right - up) * sphere.radius,
		sphere.center + (right + up) * sphere.radius,
		sphere.center + (-right + up) * sphere.radius };
	for (int i = 0; i < 4; i++)
		AddLine(corners[i], corners[(i + 1) % 4], impostorColor);
}

const std::vector<sf::Renderer::Debug::LineVertex>& sf::Renderer::Debug::GetLines()
{
	return lineVector;
}

void sf::Renderer::Debug::FrameEnd()
{
	lineVector.clear();
}
