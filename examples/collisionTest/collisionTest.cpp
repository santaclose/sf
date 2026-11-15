
#include <Scene/Entity.h>
#include <Scene/Scene.h>

#include <Components/Mesh.h>
#include <Components/Camera.h>
#include <Components/Transform.h>
#include <Components/Collider.h>

#include <Game.h>
#include <MeshData.h>
#include <Defaults.h>
#include <Random.h>
#include <EntityIntersect.h>
#include <Renderer/Renderer.h>

#include <Importer/ObjImporter.h>

#include "../Viewer.hpp"

#define MAX_TEST_COUNT 360

#define DRAW_SPHERE(sphere, color) Renderer::Debug::AddCollider(sphere.GetComponent<Collider>(), sphere.GetComponent<Transform>(), &color)
#define DRAW_CAPSULE(capsule, color) Renderer::Debug::AddCollider(capsule.GetComponent<Collider>(), capsule.GetComponent<Transform>(), &color)
#define DRAW_BOX(box, color) Renderer::Debug::AddCollider(box.GetComponent<Collider>(), box.GetComponent<Transform>(), &color)

namespace sf
{
	inline Sphere WorldSpaceSphere(Entity entity)
	{
		return entity.GetComponent<Collider>().data.sphere.ApplyTransform(entity.GetComponent<Transform>());
	}
	inline Capsule WorldSpaceCapsule(Entity entity)
	{
		return entity.GetComponent<Collider>().data.capsule.ApplyTransform(entity.GetComponent<Transform>());
	}
	inline Box WorldSpaceBox(Entity entity)
	{
		return entity.GetComponent<Collider>().data.box.ApplyTransform(entity.GetComponent<Transform>());
	}
}

namespace sf
{
	namespace Game
	{
		const glm::vec3 COLOR_WHITE = { 1.0f, 1.0f, 1.0f };
		const glm::vec3 COLOR_RED = { 1.0f, 0.0f, 0.0f };
		const glm::vec3 COLOR_LIGHT_RED = { 1.0f, 0.8f, 0.8f };
		const glm::vec3 COLOR_BLUE = { 0.0f, 0.0f, 1.0f };
		const glm::vec3 COLOR_LIGHT_BLUE = { 0.8f, 0.8f, 1.0f };
		const glm::vec3 COLOR_GREEN = { 0.0f, 1.0f, 0.0f };

		enum class TestCase
		{
			PointLineClosestPoint,
			PointTriangleClosestPoint,
			PointBoxClosestPoint,
			LineLineClosestPoints,
			LineTriangleClosestPoints,
			LineAABBClosestPoints,
			LineTriangleIntersection,
			CircleCircleIntersection,
			SphereSphereIntersection,
			SphereCapsuleIntersection,
			SphereBoxIntersection,
			CapsuleCapsuleIntersection,
			CapsuleBoxIntersection,
			BoxBoxIntersection,
			BoxTriangleIntersection,
			TriangleTriangleIntersection,
			MeshSphereIntersection,
			MeshCapsuleIntersection,
			MeshBoxIntersection,
			MovingSphereMesh,
			MovingCapsuleMesh,
		};
		TestCase currentTestCase;

		glm::vec3 aabbMin;
		glm::vec3 aabbMax;

		Scene scene;
		ExampleViewer viewer;

		uint32_t testCount;
		std::vector<glm::vec3> points;
		std::vector<glm::vec3> lines;
		std::vector<glm::vec3> triangles;
		std::vector<Entity> spheres;
		std::vector<Entity> capsules;
		std::vector<Entity> boxes;

		Entity monkey;
		Material monkeyMaterial;

		void GenerateShapesForCurrentCase()
		{
			monkey.SetEnabled(false);
			switch (currentTestCase)
			{
				case TestCase::PointLineClosestPoint:
				{
					glm::quat lineRotation = Random::Rotation();
					float lineLength = Random::Float() + 0.2f;
					lines[0] = lineRotation * glm::vec3(0.0f, +lineLength * 0.5f, 0.0f);
					lines[1] = lineRotation * glm::vec3(0.0f, -lineLength * 0.5f, 0.0f);
					for (int i = 0; i < MAX_TEST_COUNT; i++)
						points[i] = glm::mix(lines[0], lines[1], Random::Float()) + Random::UnitVec3() * 0.3f;
					break;
				}
				case TestCase::PointTriangleClosestPoint:
				{
					triangles[0] = Random::UnitVec3() * 0.5f;
					triangles[1] = Random::UnitVec3() * 0.5f;
					triangles[2] = Random::UnitVec3() * 0.5f;
					for (int i = 0; i < MAX_TEST_COUNT; i++)
						points[i] = Random::UnitVec3();
					break;
				}
				case TestCase::PointBoxClosestPoint:
				{
					boxes[0].GetComponent<Collider>().data.box.center = glm::vec3(0.0f, 0.0f, 0.0f);
					boxes[0].GetComponent<Collider>().data.box.orientation = Random::Rotation();
					boxes[0].GetComponent<Collider>().data.box.size = glm::vec3(
						Random::Float() * 1.5f + 0.5f,
						Random::Float() * 1.5f + 0.5f,
						Random::Float() * 1.5f + 0.5f);

					boxes[0].GetComponent<Transform>().position = glm::vec3(0.0f, 0.0f, 0.0f);
					boxes[0].GetComponent<Transform>().rotation = Random::Rotation();
					boxes[0].GetComponent<Transform>().scale = Random::Float() + 0.5f;
					for (int i = 0; i < MAX_TEST_COUNT; i++)
						points[i] = Random::UnitVec3();
					break;
				}
				case TestCase::LineLineClosestPoints:
				{
					glm::quat lineRotation = Random::Rotation();
					float lineLength = Random::Float() + 2.2f;
					lines[0] = lineRotation * glm::vec3(0.0f, +lineLength * 0.5f, 0.0f);
					lines[1] = lineRotation * glm::vec3(0.0f, -lineLength * 0.5f, 0.0f);
					for (int i = 0; i < MAX_TEST_COUNT; i++)
					{
						float randomValue = Random::Float();
						glm::vec3 randomVec = Random::UnitVec3();
						lines[i * 2 + 2] = glm::mix(lines[0], lines[1], randomValue) + randomVec * 0.3f + Random::UnitVec3() * 0.3f;
						lines[i * 2 + 2 + 1] = glm::mix(lines[0], lines[1], randomValue) + randomVec * 0.3f + Random::UnitVec3() * 0.3f;
					}
					break;
				}
				case TestCase::LineTriangleClosestPoints:
				{
					triangles[0] = Random::UnitVec3() * 0.5f;
					triangles[1] = Random::UnitVec3() * 0.5f;
					triangles[2] = Random::UnitVec3() * 0.5f;
					for (int i = 0; i < MAX_TEST_COUNT; i++)
					{
						lines[i * 2] = Random::UnitVec3();
						lines[i * 2 + 1] = lines[i * 2] + Random::UnitVec3() * 0.3f;
					}
					break;
				}
				case TestCase::LineAABBClosestPoints:
				{
					aabbMin = glm::vec3(-0.5f, -0.5f, -0.5f);
					aabbMax = glm::vec3(+0.5f, +0.5f, +0.5f);
					for (int i = 0; i < MAX_TEST_COUNT; i++)
					{
						lines[i * 2] = Random::UnitVec3();
						lines[i * 2 + 1] = lines[i * 2] + Random::UnitVec3() * 0.3f;
					}
					break;
				}
				case TestCase::LineTriangleIntersection:
				{
					glm::vec3 planeNormal = Random::UnitVec3();
					glm::vec3 planeY = glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), planeNormal));
					glm::vec3 planeX = glm::normalize(glm::cross(planeY, planeNormal));

					glm::vec2 triA2d = Random::UnitVec2();
					glm::vec2 triB2d = Random::UnitVec2();
					glm::vec2 triC2d = Random::UnitVec2();
					triangles[0] = planeX * triA2d.x + planeY * triA2d.y;
					triangles[1] = planeX * triB2d.x + planeY * triB2d.y;
					triangles[2] = planeX * triC2d.x + planeY * triC2d.y;
					glm::vec3 lineDirection = Random::UnitVec3();
					for (int i = 0; i < MAX_TEST_COUNT; i++)
					{
						glm::vec2 pointInPlane = Random::PointInCircle() * 1.2f;
						lines[i * 2 + 0] = planeX * pointInPlane.x + planeY * pointInPlane.y + lineDirection * (Random::Float() - 0.5f);
						lines[i * 2 + 1] = planeX * pointInPlane.x + planeY * pointInPlane.y + lineDirection * (Random::Float() - 0.5f);
					}
					break;
				}
				case TestCase::CircleCircleIntersection:
				{
					points[0] = glm::vec3(Random::UnitVec2(), Random::Float() + 0.5f);
					points[1] = glm::vec3(Random::UnitVec2(), Random::Float() + 0.5f);
					break;
				}
				case TestCase::SphereSphereIntersection:
				{
					spheres[0].GetComponent<Collider>().data.sphere.radius = 1.0f;
					spheres[0].GetComponent<Collider>().data.sphere.center = { 0.0f, 0.0f, 0.0f };
					spheres[0].GetComponent<Transform>().position = { 0.0f, 0.0f, 0.0f };
					spheres[0].GetComponent<Transform>().scale = 1.0f;
					for (int i = 0; i < MAX_TEST_COUNT; i++)
					{
						spheres[i + 1].GetComponent<Transform>().position = Random::UnitVec3();
						spheres[i + 1].GetComponent<Transform>().scale = Random::Float() * 0.2f + 0.05f;
						spheres[i + 1].GetComponent<Collider>().data.sphere.radius = Random::Float() * 0.2f + 0.05f;
						spheres[i + 1].GetComponent<Collider>().data.sphere.center = Random::UnitVec3() * 0.3f;
					}
					break;
				}
				case TestCase::SphereCapsuleIntersection:
				{
					glm::quat lineRotation = Random::Rotation();
					float lineLength = Random::Float() * 2.0f + 1.0f;

					capsules[0].GetComponent<Transform>().position = { 0.0f, 0.0f, 0.0f };
					capsules[0].GetComponent<Transform>().rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
					capsules[0].GetComponent<Transform>().scale = 1.0f;
					glm::vec3 centerA = lineRotation * glm::vec3(0.0f, +lineLength * 0.5f, 0.0f);
					glm::vec3 centerB = lineRotation * glm::vec3(0.0f, -lineLength * 0.5f, 0.0f);
					float radius = Random::Float() * 0.5 + 0.1f;
					capsules[0].GetComponent<Collider>().data.capsule.centerA = centerA;
					capsules[0].GetComponent<Collider>().data.capsule.centerB = centerB;
					capsules[0].GetComponent<Collider>().data.capsule.radius = radius;
					for (int i = 0; i < MAX_TEST_COUNT; i++)
					{
						spheres[i].GetComponent<Collider>().data.sphere.radius = Random::Float() * 0.1f + 0.1f;
						spheres[i].GetComponent<Collider>().data.sphere.center = glm::mix(centerA, centerB, Random::Float()) + Random::UnitVec3() * radius + Random::UnitVec3() * 0.5f;
					}
					break;
				}
				case TestCase::SphereBoxIntersection:
				{
					glm::quat transformRot = Random::Rotation();
					glm::quat colliderRot = Random::Rotation();
					glm::quat finalRot = transformRot * colliderRot;
					glm::vec3 finalSize = glm::vec3(
						Random::Float() * 1.5f + 0.5f,
						Random::Float() * 1.5f + 0.5f,
						Random::Float() * 1.5f + 0.5f);
					boxes[0].GetComponent<Transform>().position = { 0.0f, 0.0f, 0.0f };
					boxes[0].GetComponent<Transform>().rotation = transformRot;
					boxes[0].GetComponent<Transform>().scale = 1.0f;
					boxes[0].GetComponent<Collider>().data.box.center = { 0.0f, 0.0f, 0.0f };
					boxes[0].GetComponent<Collider>().data.box.orientation = colliderRot;
					boxes[0].GetComponent<Collider>().data.box.size = finalSize;
					for (int i = 0; i < MAX_TEST_COUNT; i++)
					{
						int faceAxis = Random::Int(3);
						int faceWhich = Random::Int(2);
						glm::vec3 localPos = glm::vec3{
							faceAxis == 0 ? (faceWhich == 0 ? -finalSize.x * 0.5f : finalSize.x * 0.5f) : (Random::Float() - 0.5f) * finalSize.x,
							faceAxis == 1 ? (faceWhich == 0 ? -finalSize.y * 0.5f : finalSize.y * 0.5f) : (Random::Float() - 0.5f) * finalSize.y,
							faceAxis == 2 ? (faceWhich == 0 ? -finalSize.z * 0.5f : finalSize.z * 0.5f) : (Random::Float() - 0.5f) * finalSize.z };
						spheres[i].GetComponent<Transform>().position = finalRot * localPos + Random::UnitVec3() * 0.3f;
						spheres[i].GetComponent<Transform>().scale = 1.0f;
						spheres[i].GetComponent<Collider>().data.sphere.center = { 0.0f, 0.0f, 0.0f };
						spheres[i].GetComponent<Collider>().data.sphere.radius = glm::mix(0.01f, 0.15f, Random::Float());
					}
					break;
				}
				case TestCase::CapsuleCapsuleIntersection:
				{
					glm::quat lineRotation = Random::Rotation();
					float lineLength = Random::Float() + 2.2f;
					glm::vec3 a = lineRotation * glm::vec3(0.0f, +lineLength * 0.5f, 0.0f);
					glm::vec3 b = lineRotation * glm::vec3(0.0f, -lineLength * 0.5f, 0.0f);
					float radius = Random::Float() + 0.5f;
					capsules[0].GetComponent<Collider>().data.capsule.centerA = a;
					capsules[0].GetComponent<Collider>().data.capsule.centerB = b;
					capsules[0].GetComponent<Collider>().data.capsule.radius = radius;
					for (int i = 0; i < MAX_TEST_COUNT; i++)
					{
						float randomValue = Random::Float();
						glm::vec3 randomVec = Random::UnitVec3() * (radius + 0.3f);
						capsules[i + 1].GetComponent<Collider>().data.capsule.radius = Random::Float() * 0.1f + 0.1f;
						capsules[i + 1].GetComponent<Collider>().data.capsule.centerA = glm::mix(a, b, randomValue) + randomVec + Random::UnitVec3() * 0.3f;
						capsules[i + 1].GetComponent<Collider>().data.capsule.centerB = glm::mix(a, b, randomValue) + randomVec + Random::UnitVec3() * 0.3f;
					}
					break;
				}
				case TestCase::CapsuleBoxIntersection:
				{
					glm::quat transformRot = Random::Rotation();
					glm::quat colliderRot = Random::Rotation();
					glm::quat finalRot = transformRot * colliderRot;
					glm::vec3 finalSize = glm::vec3(
						Random::Float() * 1.5f + 0.5f,
						Random::Float() * 1.5f + 0.5f,
						Random::Float() * 1.5f + 0.5f);
					boxes[0].GetComponent<Transform>().position = { 0.0f, 0.0f, 0.0f };
					boxes[0].GetComponent<Transform>().rotation = transformRot;
					boxes[0].GetComponent<Transform>().scale = 1.0f;
					boxes[0].GetComponent<Collider>().data.box.center = { 0.0f, 0.0f, 0.0f };
					boxes[0].GetComponent<Collider>().data.box.orientation = colliderRot;
					boxes[0].GetComponent<Collider>().data.box.size = finalSize;
					for (int i = 0; i < MAX_TEST_COUNT; i++)
					{
						int faceAxis = Random::Int(3);
						int faceWhich = Random::Int(2);
						glm::vec3 localPos = glm::vec3{
							faceAxis == 0 ? (faceWhich == 0 ? -finalSize.x * 0.5f : finalSize.x * 0.5f) : (Random::Float() - 0.5f) * finalSize.x,
							faceAxis == 1 ? (faceWhich == 0 ? -finalSize.y * 0.5f : finalSize.y * 0.5f) : (Random::Float() - 0.5f) * finalSize.y,
							faceAxis == 2 ? (faceWhich == 0 ? -finalSize.z * 0.5f : finalSize.z * 0.5f) : (Random::Float() - 0.5f) * finalSize.z };
						capsules[i].GetComponent<Transform>().position = finalRot * localPos + Random::UnitVec3() * 0.3f;
						capsules[i].GetComponent<Transform>().scale = 1.0f;
						float capsuleLength = Random::Float() * 0.3f;
						glm::quat capsuleRot = Random::Rotation();
						capsules[i].GetComponent<Collider>().data.capsule.centerA = capsuleRot * glm::vec3(+capsuleLength / 2.0f, 0.0f, 0.0f);
						capsules[i].GetComponent<Collider>().data.capsule.centerB = capsuleRot * glm::vec3(-capsuleLength / 2.0f, 0.0f, 0.0f);
						capsules[i].GetComponent<Collider>().data.capsule.radius = glm::mix(0.01f, 0.15f, Random::Float());
					}
					break;
				}
				case TestCase::BoxBoxIntersection:
				{
					glm::quat transformRot = Random::Rotation();
					glm::quat colliderRot = Random::Rotation();
					glm::quat finalRot = transformRot * colliderRot;
					glm::vec3 finalSize = glm::vec3(
						Random::Float() * 1.5f + 0.5f,
						Random::Float() * 1.5f + 0.5f,
						Random::Float() * 1.5f + 0.5f);
					boxes[0].GetComponent<Transform>().position = { 0.0f, 0.0f, 0.0f };
					boxes[0].GetComponent<Transform>().rotation = transformRot;
					boxes[0].GetComponent<Transform>().scale = 1.0f;
					boxes[0].GetComponent<Collider>().data.box.center = { 0.0f, 0.0f, 0.0f };
					boxes[0].GetComponent<Collider>().data.box.orientation = colliderRot;
					boxes[0].GetComponent<Collider>().data.box.size = finalSize;
					for (int i = 0; i < MAX_TEST_COUNT; i++)
					{
						int faceAxis = Random::Int(3);
						int faceWhich = Random::Int(2);
						glm::vec3 localPos = glm::vec3{
							faceAxis == 0 ? (faceWhich == 0 ? -finalSize.x * 0.5f : finalSize.x * 0.5f) : (Random::Float() - 0.5f) * finalSize.x,
							faceAxis == 1 ? (faceWhich == 0 ? -finalSize.y * 0.5f : finalSize.y * 0.5f) : (Random::Float() - 0.5f) * finalSize.y,
							faceAxis == 2 ? (faceWhich == 0 ? -finalSize.z * 0.5f : finalSize.z * 0.5f) : (Random::Float() - 0.5f) * finalSize.z };
						boxes[i + 1].GetComponent<Transform>().position = finalRot * localPos + Random::UnitVec3() * 0.3f;
						boxes[i + 1].GetComponent<Transform>().rotation = Random::Rotation();
						boxes[i + 1].GetComponent<Transform>().scale = 1.0f;
						boxes[i + 1].GetComponent<Collider>().data.box.center = { 0.0f, 0.0f, 0.0f };
						boxes[i + 1].GetComponent<Collider>().data.box.orientation = Random::Rotation();
						boxes[i + 1].GetComponent<Collider>().data.box.size = glm::vec3(
							Random::Float() * 0.05f + 0.05f,
							Random::Float() * 0.05f + 0.05f,
							Random::Float() * 0.05f + 0.05f);
					}
					break;
				}
				case TestCase::BoxTriangleIntersection:
				{
					glm::quat transformRot = Random::Rotation();
					glm::quat colliderRot = Random::Rotation();
					glm::quat finalRot = transformRot * colliderRot;
					glm::vec3 finalSize = glm::vec3(
						Random::Float() * 1.5f + 0.5f,
						Random::Float() * 1.5f + 0.5f,
						Random::Float() * 1.5f + 0.5f);
					boxes[0].GetComponent<Transform>().position = { 0.0f, 0.0f, 0.0f };
					boxes[0].GetComponent<Transform>().rotation = transformRot;
					boxes[0].GetComponent<Transform>().scale = 1.0f;
					boxes[0].GetComponent<Collider>().data.box.center = { 0.0f, 0.0f, 0.0f };
					boxes[0].GetComponent<Collider>().data.box.orientation = colliderRot;
					boxes[0].GetComponent<Collider>().data.box.size = finalSize;
					for (int i = 0; i < MAX_TEST_COUNT; i++)
					{
						int faceAxis = Random::Int(3);
						int faceWhich = Random::Int(2);
						glm::vec3 localPos = glm::vec3{
							faceAxis == 0 ? (faceWhich == 0 ? -finalSize.x * 0.5f : finalSize.x * 0.5f) : (Random::Float() - 0.5f) * finalSize.x,
							faceAxis == 1 ? (faceWhich == 0 ? -finalSize.y * 0.5f : finalSize.y * 0.5f) : (Random::Float() - 0.5f) * finalSize.y,
							faceAxis == 2 ? (faceWhich == 0 ? -finalSize.z * 0.5f : finalSize.z * 0.5f) : (Random::Float() - 0.5f) * finalSize.z };
						glm::vec3 triangleCenter = finalRot * localPos + Random::UnitVec3() * 0.15f;
						triangles[i * 3 + 0] = triangleCenter + Random::UnitVec3() * 0.15f;
						triangles[i * 3 + 1] = triangleCenter + Random::UnitVec3() * 0.15f;
						triangles[i * 3 + 2] = triangleCenter + Random::UnitVec3() * 0.15f;
					}
					break;
				}
				case TestCase::TriangleTriangleIntersection:
				{
					glm::vec3 planeNormal = Random::UnitVec3();
					glm::vec3 planeY = glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), planeNormal));
					glm::vec3 planeX = glm::normalize(glm::cross(planeY, planeNormal));

					glm::vec2 triA2d = Random::UnitVec2();
					glm::vec2 triB2d = Random::UnitVec2();
					glm::vec2 triC2d = Random::UnitVec2();
					triangles[0] = planeX * triA2d.x + planeY * triA2d.y;
					triangles[1] = planeX * triB2d.x + planeY * triB2d.y;
					triangles[2] = planeX * triC2d.x + planeY * triC2d.y;
					for (int i = 0; i < MAX_TEST_COUNT; i++)
					{
						glm::vec2 pointInPlane = Random::PointInCircle() * 1.2f;
						triangles[i * 3 + 0 + 3] = planeX * pointInPlane.x + planeY * pointInPlane.y + Random::UnitVec3() * 0.3f;
						triangles[i * 3 + 1 + 3] = planeX * pointInPlane.x + planeY * pointInPlane.y + Random::UnitVec3() * 0.3f;
						triangles[i * 3 + 2 + 3] = planeX * pointInPlane.x + planeY * pointInPlane.y + Random::UnitVec3() * 0.3f;
					}
					break;
				}
				case TestCase::MeshSphereIntersection:
				{
					monkey.SetEnabled(true);
					monkey.GetComponent<Transform>().rotation = Random::Rotation();
					monkey.GetComponent<Transform>().scale = Random::Float() * 0.4f + 0.3f;
					monkey.GetComponent<Transform>().position = Random::UnitVec3() * 0.3f;
					for (int i = 0; i < MAX_TEST_COUNT; i++)
					{
						spheres[i].GetComponent<Transform>().position = Random::PointInSphere();
						spheres[i].GetComponent<Transform>().scale = Random::Float() * 0.1f + 0.2f;
						spheres[i].GetComponent<Collider>().data.sphere.center = { 0.0f, 0.0f, 0.0f };
						spheres[i].GetComponent<Collider>().data.sphere.radius = Random::Float() * 0.8f;
					}
					break;
				}
				case TestCase::MeshCapsuleIntersection:
				{
					monkey.SetEnabled(true);
					monkey.GetComponent<Transform>().rotation = Random::Rotation();
					monkey.GetComponent<Transform>().scale = Random::Float() * 0.4f + 0.3f;
					monkey.GetComponent<Transform>().position = Random::UnitVec3() * 0.3f;
					for (int i = 0; i < MAX_TEST_COUNT; i++)
					{
						glm::quat rotation = Random::Rotation();
						float length = Random::Float() * 0.5f;
						capsules[i].GetComponent<Transform>().position = Random::PointInSphere();
						capsules[i].GetComponent<Transform>().rotation = Random::Rotation();
						capsules[i].GetComponent<Transform>().scale = Random::Float() * 0.1f + 0.2f;
						capsules[i].GetComponent<Collider>().data.capsule.centerA = rotation * glm::vec3{ 0.0f, +length * 0.5f, 0.0f };
						capsules[i].GetComponent<Collider>().data.capsule.centerB = rotation * glm::vec3{ 0.0f, -length * 0.5f, 0.0f };
						capsules[i].GetComponent<Collider>().data.capsule.radius = Random::Float() * 0.5f;
					}
					break;
				}
				case TestCase::MeshBoxIntersection:
				{
					monkey.SetEnabled(true);
					monkey.GetComponent<Transform>().rotation = Random::Rotation();
					monkey.GetComponent<Transform>().scale = Random::Float() * 0.4f + 0.3f;
					monkey.GetComponent<Transform>().position = Random::UnitVec3() * 0.3f;
					for (int i = 0; i < MAX_TEST_COUNT; i++)
					{
						boxes[i].GetComponent<Transform>().position = Random::PointInSphere();
						boxes[i].GetComponent<Transform>().scale = Random::Float() * 0.1f + 0.2f;
						boxes[i].GetComponent<Collider>().data.box.center = { 0.0f, 0.0f, 0.0f };
						boxes[i].GetComponent<Collider>().data.box.size = glm::abs(Random::UnitVec3());
						boxes[i].GetComponent<Collider>().data.box.orientation = Random::Rotation();
					}
					break;
				}
				case TestCase::MovingSphereMesh:
				{
					monkey.SetEnabled(true);
					monkey.GetComponent<Transform>() = Transform();

					spheres[0].GetComponent<Transform>().position = glm::vec3(-2.0f, 0.0f, 0.0f);
					spheres[0].GetComponent<Transform>().scale = Random::Float() * 0.4f + 0.2f;
					spheres[0].GetComponent<Collider>().data.sphere.center = Random::PointInSphere();
					spheres[0].GetComponent<Collider>().data.sphere.radius = Random::Float() * 0.4f + 0.2f;
					spheres[1].GetComponent<Transform>() = spheres[0].GetComponent<Transform>();
					spheres[1].GetComponent<Collider>().data.sphere = spheres[0].GetComponent<Collider>().data.sphere;
					break;
				}
				case TestCase::MovingCapsuleMesh:
				{
					monkey.SetEnabled(true);
					monkey.GetComponent<Transform>() = Transform();

					capsules[0].GetComponent<Transform>().position = glm::vec3(-2.0f, 0.0f, 0.0f);
					capsules[0].GetComponent<Transform>().scale = Random::Float() * 0.4f + 0.2f;
					capsules[0].GetComponent<Collider>().data.capsule.radius = Random::Float() * 0.4f + 0.2f;
					capsules[0].GetComponent<Collider>().data.capsule.centerA = Random::PointInSphere();
					capsules[0].GetComponent<Collider>().data.capsule.centerB = Random::PointInSphere();
					capsules[1].GetComponent<Transform>() = capsules[0].GetComponent<Transform>();
					capsules[1].GetComponent<Collider>().data.capsule = capsules[0].GetComponent<Collider>().data.capsule;
					break;
				}
			}
		}
	}

	Game::InitData Game::GetInitData()
	{
		return InitData();
	}

	void Game::Initialize(int argc, char** argv)
	{
		currentTestCase = TestCase::LineAABBClosestPoints;
		testCount = MAX_TEST_COUNT;

		aabbMin = glm::vec3(-1.0f, 0.0f, 0.0f);
		aabbMax = glm::vec3(-0.5f, 1.0f, 1.0f);

		viewer.Initialize(scene);

		points.resize(MAX_TEST_COUNT + 1);
		lines.resize(MAX_TEST_COUNT * 2 + 2);
		triangles.resize(MAX_TEST_COUNT * 3 + 3);

		spheres.resize(MAX_TEST_COUNT + 1);
		capsules.resize(MAX_TEST_COUNT + 1);
		boxes.resize(MAX_TEST_COUNT + 1);

		for (int i = 0; i < MAX_TEST_COUNT + 1; i++)
		{
			spheres[i] = scene.CreateEntity();
			capsules[i] = scene.CreateEntity();
			boxes[i] = scene.CreateEntity();
			spheres[i].AddComponent<Transform>();
			capsules[i].AddComponent<Transform>();
			boxes[i].AddComponent<Transform>();
			Collider& sphereCollider = spheres[i].AddComponent<Collider>();
			sphereCollider.mode = CollisionMode::Sphere;
			sphereCollider.data.sphere = Sphere();
			Collider& capsuleCollider = capsules[i].AddComponent<Collider>();
			capsuleCollider.mode = CollisionMode::Capsule;
			capsuleCollider.data.capsule = Capsule();
			Collider& boxCollider = boxes[i].AddComponent<Collider>();
			boxCollider.mode = CollisionMode::Box;
			boxCollider.data.box = Box();
		}

		monkeyMaterial.vertShaderFilePath = "assets/shaders/default.vert";
		monkeyMaterial.fragShaderFilePath = "assets/shaders/default.frag";
		monkey = scene.CreateEntity();
		monkey.AddComponent<Transform>();
		monkey.AddComponent<Mesh>(&Defaults::MeshDataMonkey(), &monkeyMaterial);
		Collider& monkeyCollider = monkey.AddComponent<Collider>();
		monkeyCollider.mode = CollisionMode::Mesh;
		monkeyCollider.data.meshData = &Defaults::MeshDataMonkey();

		GenerateShapesForCurrentCase();
	}
	void Game::Terminate()
	{
		scene.DestroyEntity(monkey);
		for (int i = 0; i < MAX_TEST_COUNT + 1; i++)
		{
			scene.DestroyEntity(spheres[i]);
			scene.DestroyEntity(capsules[i]);
			scene.DestroyEntity(boxes[i]);
		}
		viewer.Terminate(scene);
	}
	void Game::OnUpdate(float deltaTime, float time)
	{
		if (Input::KeyDown(Input::KeyCode::Space))
			GenerateShapesForCurrentCase();

		viewer.UpdateCamera(deltaTime);

		switch (currentTestCase)
		{

		case TestCase::PointLineClosestPoint:
		{
			Renderer::Debug::AddLine(lines[0], lines[1], COLOR_BLUE);
			for (int i = 0; i < testCount; i++)
			{
				glm::vec3 closestPoint = Geometry::ClosestPointPointSegment(points[i], lines[0], lines[1]);
				Renderer::Debug::AddLine(closestPoint, points[i], COLOR_RED);
			}
			return;
		}
		case TestCase::PointTriangleClosestPoint:
		{
			Renderer::Debug::AddLine(triangles[0], triangles[1], COLOR_BLUE);
			Renderer::Debug::AddLine(triangles[1], triangles[2], COLOR_BLUE);
			Renderer::Debug::AddLine(triangles[2], triangles[0], COLOR_BLUE);
			for (int i = 0; i < testCount; i++)
			{
				glm::vec3 closestPoint = Geometry::ClosestPointPointTriangle(points[i], triangles[0], triangles[1], triangles[2]);
				Renderer::Debug::AddLine(closestPoint, points[i], COLOR_RED);
			}
			return;
		}
		case TestCase::PointBoxClosestPoint:
		{
			Box worldSpaceBox = WorldSpaceBox(boxes[0]);
			DRAW_BOX(boxes[0], COLOR_BLUE);
			for (int i = 0; i < testCount; i++)
			{
				glm::vec3 closestPoint = Geometry::ClosestPointPointBox(points[i], worldSpaceBox);
				Renderer::Debug::AddLine(closestPoint, points[i], COLOR_RED);
			}
			return;
		}
		case TestCase::LineLineClosestPoints:
		{
			Renderer::Debug::AddLine(lines[0], lines[1], COLOR_BLUE);
			for (int i = 0; i < testCount; i++)
			{
				Renderer::Debug::AddLine(lines[i * 2 + 2], lines[i * 2 + 2 + 1], COLOR_LIGHT_BLUE);
				glm::vec3 closestPoint0, closestPoint1;
				Geometry::ClosestPointsSegmentSegment(lines[0], lines[1], lines[i * 2 + 2], lines[i * 2 + 2 + 1], closestPoint0, closestPoint1);
				Renderer::Debug::AddLine(closestPoint0, closestPoint1, COLOR_RED);
			}
			return;
		}
		case TestCase::LineTriangleClosestPoints:
		{
			Renderer::Debug::AddLine(triangles[0], triangles[1], COLOR_BLUE);
			Renderer::Debug::AddLine(triangles[1], triangles[2], COLOR_BLUE);
			Renderer::Debug::AddLine(triangles[2], triangles[0], COLOR_BLUE);
			for (int i = 0; i < testCount; i++)
			{
				Renderer::Debug::AddLine(lines[i * 2], lines[i * 2 + 1], COLOR_LIGHT_BLUE);
				glm::vec3 closestPointSeg, closestPointTri;
				Geometry::ClosestPointsSegmentTriangle(lines[i * 2], lines[i * 2 + 1], triangles[0], triangles[1], triangles[2], closestPointSeg, closestPointTri);
				Renderer::Debug::AddLine(closestPointSeg, closestPointTri, COLOR_RED);
			}
			return;
		}
		case TestCase::LineAABBClosestPoints:
		{
			Renderer::Debug::AddLine(aabbMin, glm::vec3(aabbMax.x, aabbMin.y, aabbMin.z), COLOR_BLUE);
			Renderer::Debug::AddLine(aabbMin, glm::vec3(aabbMin.x, aabbMax.y, aabbMin.z), COLOR_BLUE);
			Renderer::Debug::AddLine(aabbMin, glm::vec3(aabbMin.x, aabbMin.y, aabbMax.z), COLOR_BLUE);
			Renderer::Debug::AddLine(aabbMax, glm::vec3(aabbMin.x, aabbMax.y, aabbMax.z), COLOR_BLUE);
			Renderer::Debug::AddLine(aabbMax, glm::vec3(aabbMax.x, aabbMin.y, aabbMax.z), COLOR_BLUE);
			Renderer::Debug::AddLine(aabbMax, glm::vec3(aabbMax.x, aabbMax.y, aabbMin.z), COLOR_BLUE);
			Renderer::Debug::AddLine(
				glm::vec3(aabbMax.x, aabbMax.y, aabbMin.z),
				glm::vec3(aabbMin.x, aabbMax.y, aabbMin.z), COLOR_BLUE);
			Renderer::Debug::AddLine(
				glm::vec3(aabbMin.x, aabbMax.y, aabbMax.z),
				glm::vec3(aabbMin.x, aabbMin.y, aabbMax.z), COLOR_BLUE);
			Renderer::Debug::AddLine(
				glm::vec3(aabbMin.x, aabbMax.y, aabbMax.z),
				glm::vec3(aabbMin.x, aabbMax.y, aabbMin.z), COLOR_BLUE);
			Renderer::Debug::AddLine(
				glm::vec3(aabbMin.x, aabbMin.y, aabbMax.z),
				glm::vec3(aabbMax.x, aabbMin.y, aabbMax.z), COLOR_BLUE);
			Renderer::Debug::AddLine(
				glm::vec3(aabbMax.x, aabbMin.y, aabbMin.z),
				glm::vec3(aabbMax.x, aabbMax.y, aabbMin.z), COLOR_BLUE);
			Renderer::Debug::AddLine(
				glm::vec3(aabbMax.x, aabbMin.y, aabbMin.z),
				glm::vec3(aabbMax.x, aabbMin.y, aabbMax.z), COLOR_BLUE);
			for (int i = 0; i < testCount; i++)
			{
				bool segmentIntersectsAABB;
				glm::vec3 closestPointLine, closestPointAABB;
				Geometry::ClosestPointsSegmentAABB(lines[i * 2], lines[i * 2 + 1], aabbMin, aabbMax, closestPointLine, closestPointAABB, segmentIntersectsAABB);
				Renderer::Debug::AddLine(lines[i * 2], lines[i * 2 + 1], COLOR_LIGHT_BLUE);
				Renderer::Debug::AddLine(closestPointLine, closestPointAABB, COLOR_RED);
			}
			return;
		}
		case TestCase::LineTriangleIntersection:
		{
			Renderer::Debug::AddLine(triangles[0], triangles[1], COLOR_BLUE);
			Renderer::Debug::AddLine(triangles[1], triangles[2], COLOR_BLUE);
			Renderer::Debug::AddLine(triangles[2], triangles[0], COLOR_BLUE);
			for (int i = 0; i < testCount; i++)
			{
				glm::vec3 intersectionPoint;
				glm::vec3 lineColor = Geometry::IntersectTriangleSegment(triangles[0], triangles[1], triangles[2], lines[i * 2], lines[i * 2 + 1], &intersectionPoint) ? COLOR_RED : COLOR_LIGHT_BLUE;
				Renderer::Debug::AddLine(lines[i * 2], lines[i * 2 + 1], lineColor);
			}
			break;
		}
		case TestCase::CircleCircleIntersection:
		{
			Renderer::Debug::AddLine(glm::vec3(points[0].x - points[0].z, points[0].y, 0.0f), glm::vec3(points[0].x + points[0].z, points[0].y, 0.0f), COLOR_BLUE);
			Renderer::Debug::AddLine(glm::vec3(points[0].x, points[0].y - points[0].z, 0.0f), glm::vec3(points[0].x, points[0].y + points[0].z, 0.0f), COLOR_BLUE);
			Renderer::Debug::AddLine(glm::vec3(points[1].x - points[1].z, points[1].y, 0.0f), glm::vec3(points[1].x + points[1].z, points[1].y, 0.0f), COLOR_BLUE);
			Renderer::Debug::AddLine(glm::vec3(points[1].x, points[1].y - points[1].z, 0.0f), glm::vec3(points[1].x, points[1].y + points[1].z, 0.0f), COLOR_BLUE);
			glm::vec2 intersectionPoints[2];
			if (Geometry::IntersectCircleCircle2D({ points[0].x, points[0].y }, points[0].z, { points[1].x, points[1].y }, points[1].z, intersectionPoints[0], intersectionPoints[1]))
			{
				Renderer::Debug::AddLine(glm::vec3(intersectionPoints[0].x - 0.01f, intersectionPoints[0].y, 0.0f), glm::vec3(intersectionPoints[0].x + 0.01f, intersectionPoints[0].y, 0.0f), COLOR_RED);
				Renderer::Debug::AddLine(glm::vec3(intersectionPoints[0].x, intersectionPoints[0].y - 0.01f, 0.0f), glm::vec3(intersectionPoints[0].x, intersectionPoints[0].y + 0.01f, 0.0f), COLOR_RED);
				Renderer::Debug::AddLine(glm::vec3(intersectionPoints[1].x - 0.01f, intersectionPoints[1].y, 0.0f), glm::vec3(intersectionPoints[1].x + 0.01f, intersectionPoints[1].y, 0.0f), COLOR_RED);
				Renderer::Debug::AddLine(glm::vec3(intersectionPoints[1].x, intersectionPoints[1].y - 0.01f, 0.0f), glm::vec3(intersectionPoints[1].x, intersectionPoints[1].y + 0.01f, 0.0f), COLOR_RED);
			}
			break;
		}
		case TestCase::SphereSphereIntersection:
		{
			Sphere fixedSc = WorldSpaceSphere(spheres[0]);
			DRAW_SPHERE(spheres[0], COLOR_BLUE);
			for (int i = 0; i < testCount; i++)
			{
				Sphere sc = WorldSpaceSphere(spheres[i + 1]);
				if (Geometry::IntersectSphereSphere(fixedSc, sc))
					DRAW_SPHERE(spheres[i + 1], COLOR_RED);
				else
					DRAW_SPHERE(spheres[i + 1], COLOR_GREEN);
			}
			return;
		}
		case TestCase::SphereCapsuleIntersection:
		{
			Capsule fixedCc = WorldSpaceCapsule(capsules[0]);
			DRAW_CAPSULE(capsules[0], COLOR_BLUE);
			for (int i = 0; i < testCount; i++)
			{
				Sphere sc = WorldSpaceSphere(spheres[i]);
				if (Geometry::IntersectSphereCapsule(sc, fixedCc))
					DRAW_SPHERE(spheres[i], COLOR_RED);
				else
					DRAW_SPHERE(spheres[i], COLOR_GREEN);
			}
			return;
		}
		case TestCase::SphereBoxIntersection:
		{
			Box fixedBc = WorldSpaceBox(boxes[0]);
			DRAW_BOX(boxes[0], COLOR_BLUE);
			for (int i = 0; i < testCount; i++)
			{
				Sphere sc = WorldSpaceSphere(spheres[i]);
				if (Geometry::IntersectSphereBox(sc, fixedBc))
					DRAW_SPHERE(spheres[i], COLOR_RED);
				else
					DRAW_SPHERE(spheres[i], COLOR_GREEN);
			}
			return;
		}
		case TestCase::CapsuleCapsuleIntersection:
		{
			Capsule fixedCc = WorldSpaceCapsule(capsules[0]);
			DRAW_CAPSULE(capsules[0], COLOR_BLUE);
			for (int i = 0; i < testCount; i++)
			{
				Capsule cc = WorldSpaceCapsule(capsules[i + 1]);
				if (Geometry::IntersectCapsuleCapsule(cc, fixedCc))
					DRAW_CAPSULE(capsules[i + 1], COLOR_RED);
				else
					DRAW_CAPSULE(capsules[i + 1], COLOR_GREEN);
			}
			return;
		}
		case TestCase::CapsuleBoxIntersection:
		{
			Box fixedBc = WorldSpaceBox(boxes[0]);
			DRAW_BOX(boxes[0], COLOR_BLUE);
			for (int i = 0; i < testCount; i++)
			{
				Capsule cc = WorldSpaceCapsule(capsules[i]);
				if (Geometry::IntersectCapsuleBox(cc, fixedBc))
					DRAW_CAPSULE(capsules[i], COLOR_RED);
				else
					DRAW_CAPSULE(capsules[i], COLOR_GREEN);
			}
			return;
		}
		case TestCase::BoxBoxIntersection:
		{
			Box fixedBc = WorldSpaceBox(boxes[0]);
			DRAW_BOX(boxes[0], COLOR_BLUE);
			for (int i = 0; i < testCount; i++)
			{
				Box bc = WorldSpaceBox(boxes[i + 1]);
				if (Geometry::IntersectBoxBox(bc, fixedBc))
					DRAW_BOX(boxes[i + 1], COLOR_RED);
				else
					DRAW_BOX(boxes[i + 1], COLOR_GREEN);
			}
			return;
		}
		case TestCase::BoxTriangleIntersection:
		{
			Box fixedBc = WorldSpaceBox(boxes[0]);
			DRAW_BOX(boxes[0], COLOR_BLUE);
			for (int i = 0; i < testCount; i++)
			{
				glm::vec3 color = Geometry::IntersectBoxTriangle(fixedBc, triangles[i * 3], triangles[i * 3 + 1], triangles[i * 3 + 2]) ?
					COLOR_RED : COLOR_GREEN;
				Renderer::Debug::AddLine(triangles[i * 3 + 0], triangles[i * 3 + 1], color);
				Renderer::Debug::AddLine(triangles[i * 3 + 1], triangles[i * 3 + 2], color);
				Renderer::Debug::AddLine(triangles[i * 3 + 2], triangles[i * 3 + 0], color);
			}
			return;
		}
		case TestCase::TriangleTriangleIntersection:
		{
			Renderer::Debug::AddLine(triangles[0], triangles[1], COLOR_BLUE);
			Renderer::Debug::AddLine(triangles[1], triangles[2], COLOR_BLUE);
			Renderer::Debug::AddLine(triangles[2], triangles[0], COLOR_BLUE);
			for (int i = 0; i < testCount; i++)
			{
				glm::vec3 color = Geometry::IntersectTriangleTriangle(
						triangles[0], triangles[1], triangles[2],
						triangles[i * 3 + 3], triangles[i * 3 + 1 + 3], triangles[i * 3 + 2 + 3]) ?
					COLOR_RED : COLOR_GREEN;
				Renderer::Debug::AddLine(triangles[i * 3 + 0 + 3], triangles[i * 3 + 1 + 3], color);
				Renderer::Debug::AddLine(triangles[i * 3 + 1 + 3], triangles[i * 3 + 2 + 3], color);
				Renderer::Debug::AddLine(triangles[i * 3 + 2 + 3], triangles[i * 3 + 0 + 3], color);
			}
			break;
			return;
		}
		case TestCase::MeshSphereIntersection:
		{
			for (int i = 0; i < testCount; i++)
			{
				if (EntityIntersect::SphereMesh(spheres[i], monkey))
					DRAW_SPHERE(spheres[i], COLOR_RED);
				else
					DRAW_SPHERE(spheres[i], COLOR_GREEN);
			}
			return;
		}
		case TestCase::MeshCapsuleIntersection:
		{
			for (int i = 0; i < testCount; i++)
			{
				if (EntityIntersect::CapsuleMesh(capsules[i], monkey))
					DRAW_CAPSULE(capsules[i], COLOR_RED);
				else
					DRAW_CAPSULE(capsules[i], COLOR_GREEN);
			}
			break;
		}
		case TestCase::MeshBoxIntersection:
		{
			for (int i = 0; i < testCount; i++)
			{
				if (EntityIntersect::BoxMesh(boxes[i], monkey))
					DRAW_BOX(boxes[i], COLOR_RED);
				else
					DRAW_BOX(boxes[i], COLOR_GREEN);
			}
			break;
		}
		case TestCase::MovingSphereMesh:
		{
			monkey.GetComponent<Transform>().rotation = glm::quat(glm::vec3(0.0f, time * 0.2f, 0.0f));
			Geometry::RayHit rh;
			bool collided = EntityIntersect::MovingSphereMesh(spheres[0], glm::vec3(3.0f, 0.0f, 0.0f), monkey, &rh);
			DRAW_SPHERE(spheres[0], COLOR_BLUE);
			if (collided)
			{
				spheres[1].GetComponent<Transform>().position = spheres[0].GetComponent<Transform>().position + glm::vec3(1.0f, 0.0f, 0.0f) * rh.distance;
				DRAW_SPHERE(spheres[1], COLOR_RED);
			}
			break;
		}
		case TestCase::MovingCapsuleMesh:
		{
			monkey.GetComponent<Transform>().rotation = glm::quat(glm::vec3(0.0f, time * 0.2f, 0.0f));
			Geometry::RayHit rh;
			bool collided = EntityIntersect::MovingCapsuleMesh(capsules[0], glm::vec3(3.0f, 0.0f, 0.0f), monkey, &rh);
			DRAW_CAPSULE(capsules[0], COLOR_BLUE);
			if (collided)
			{
				capsules[1].GetComponent<Transform>().position = capsules[0].GetComponent<Transform>().position + glm::vec3(1.0f, 0.0f, 0.0f) * rh.distance;
				DRAW_CAPSULE(capsules[1], COLOR_RED);
			}
			break;
		}
		default:
			assert(false);
			return;
		}
	}
	void Game::ImGuiCall()
	{
		if (ImGui::BeginMainMenuBar())
		{
			if (ImGui::BeginMenu("Case"))
			{
				if (ImGui::MenuItem("PointLineClosestPoint", NULL, currentTestCase == TestCase::PointLineClosestPoint)) { currentTestCase = TestCase::PointLineClosestPoint; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("PointTriangleClosestPoint", NULL, currentTestCase == TestCase::PointTriangleClosestPoint)) { currentTestCase = TestCase::PointTriangleClosestPoint; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("PointBoxClosestPoint", NULL, currentTestCase == TestCase::PointBoxClosestPoint)) { currentTestCase = TestCase::PointBoxClosestPoint; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("LineLineClosestPoints", NULL, currentTestCase == TestCase::LineLineClosestPoints)) { currentTestCase = TestCase::LineLineClosestPoints; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("LineTriangleClosestPoints", NULL, currentTestCase == TestCase::LineTriangleClosestPoints)) { currentTestCase = TestCase::LineTriangleClosestPoints; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("LineAABBClosestPoints", NULL, currentTestCase == TestCase::LineAABBClosestPoints)) { currentTestCase = TestCase::LineAABBClosestPoints; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("LineTriangleIntersection", NULL, currentTestCase == TestCase::LineTriangleIntersection)) { currentTestCase = TestCase::LineTriangleIntersection; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("CircleCircleIntersection", NULL, currentTestCase == TestCase::CircleCircleIntersection)) { currentTestCase = TestCase::CircleCircleIntersection; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("SphereSphereIntersection", NULL, currentTestCase == TestCase::SphereSphereIntersection)) { currentTestCase = TestCase::SphereSphereIntersection; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("SphereCapsuleIntersection", NULL, currentTestCase == TestCase::SphereCapsuleIntersection)) { currentTestCase = TestCase::SphereCapsuleIntersection; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("SphereBoxIntersection", NULL, currentTestCase == TestCase::SphereBoxIntersection)) { currentTestCase = TestCase::SphereBoxIntersection; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("CapsuleCapsuleIntersection", NULL, currentTestCase == TestCase::CapsuleCapsuleIntersection)) { currentTestCase = TestCase::CapsuleCapsuleIntersection; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("CapsuleBoxIntersection", NULL, currentTestCase == TestCase::CapsuleBoxIntersection)) { currentTestCase = TestCase::CapsuleBoxIntersection; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("BoxBoxIntersection", NULL, currentTestCase == TestCase::BoxBoxIntersection)) { currentTestCase = TestCase::BoxBoxIntersection; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("BoxTriangleIntersection", NULL, currentTestCase == TestCase::BoxTriangleIntersection)) { currentTestCase = TestCase::BoxTriangleIntersection; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("TriangleTriangleIntersection", NULL, currentTestCase == TestCase::TriangleTriangleIntersection)) { currentTestCase = TestCase::TriangleTriangleIntersection; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("MeshSphereIntersection", NULL, currentTestCase == TestCase::MeshSphereIntersection)) { currentTestCase = TestCase::MeshSphereIntersection; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("MeshCapsuleIntersection", NULL, currentTestCase == TestCase::MeshCapsuleIntersection)) { currentTestCase = TestCase::MeshCapsuleIntersection; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("MeshBoxIntersection", NULL, currentTestCase == TestCase::MeshBoxIntersection)) { currentTestCase = TestCase::MeshBoxIntersection; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("MovingSphereMesh", NULL, currentTestCase == TestCase::MovingSphereMesh)) { currentTestCase = TestCase::MovingSphereMesh; GenerateShapesForCurrentCase(); }
				if (ImGui::MenuItem("MovingCapsuleMesh", NULL, currentTestCase == TestCase::MovingCapsuleMesh)) { currentTestCase = TestCase::MovingCapsuleMesh; GenerateShapesForCurrentCase(); }

				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Parameters"))
			{
				ImGui::SliderInt("Test count", (int*)&testCount, 0, MAX_TEST_COUNT);
				ImGui::EndMenu();
			}
			ImGui::EndMainMenuBar();
		}
		viewer.ImGuiCall();
	}
}