#include "DebugDraw.h"

#ifdef SF_USE_OPENGL
#include <Renderer/GlShader.h>
#endif

namespace sf::Renderer::Debug {

	Config config;
	glm::vec3 colliderColor = { 0.0f, 0.0f, 0.0f };
	glm::vec3 meshSphereColor = { 0.0f, 1.0f, 0.0f };
	glm::vec3 skinnedMeshSphereColor = { 0.0f, 0.8f, 0.8f };

	std::vector<LineVertex> lineVector;
#ifdef SF_USE_OPENGL
	bool lineDataInitialized = false;
	uint32_t lineVBO, lineVAO;
	GlShader lineShader;
	Buffer::Layout positionColorVertexLayout = Buffer::Layout({
		Buffer::Component::Position,
		Buffer::Component::Color
	});
#endif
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
	case CollisionMode::Mesh:
	case CollisionMode::MeshBoundingAABB:
		AddBox(collider.data.meshData->GetBoundingAABB().ApplyTransform(transform), ccolor);
		break;
	case CollisionMode::MeshBoundingSphere:
		AddSphere(collider.data.meshData->GetBoundingSphere().ApplyTransform(transform), ccolor);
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

#ifdef SF_USE_OPENGL
void sf::Renderer::Debug::Draw(uint32_t sharedGpuDataUbo)
{
	if (lineVector.size() == 0)
		return;
	glDisable(GL_DEPTH_TEST);
	if (!lineDataInitialized)
	{
		glGenVertexArrays(1, &lineVAO);
		glGenBuffers(1, &lineVBO);

		glBindVertexArray(lineVAO);
		glBindBuffer(GL_ARRAY_BUFFER, lineVBO);
		glBufferData(GL_ARRAY_BUFFER, lineVector.size() * sizeof(LineVertex), lineVector.data(), GL_DYNAMIC_DRAW);

		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(LineVertex), (void*)offsetof(LineVertex, pos));
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(LineVertex), (void*)offsetof(LineVertex, color));

		Material lineMat;
		lineMat.vertShaderFilePath = "assets/shaders/drawLines.vert";
		lineMat.fragShaderFilePath = "assets/shaders/drawLines.frag";
		lineShader.Create(lineMat, positionColorVertexLayout);

		lineDataInitialized = true;
	}

	lineShader.Bind();
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
	glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);

	glBindBufferBase(GL_UNIFORM_BUFFER, 0, sharedGpuDataUbo);

	glBindVertexArray(lineVAO);
	glBindBuffer(GL_ARRAY_BUFFER, lineVBO);

	glBufferData(GL_ARRAY_BUFFER, lineVector.size() * sizeof(LineVertex), lineVector.data(), GL_DYNAMIC_DRAW);

	glDrawArrays(GL_LINES, 0, lineVector.size());

	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glEnable(GL_DEPTH_TEST);
}
#endif

void sf::Renderer::Debug::FrameEnd()
{
	lineVector.clear();
}

void sf::Renderer::Debug::Terminate()
{
#ifdef SF_USE_OPENGL
	if (lineDataInitialized)
	{
		lineShader.Delete();
		glDeleteBuffers(1, &lineVBO);
		glDeleteVertexArrays(1, &lineVAO);
	}
#endif
}
