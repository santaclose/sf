#include "ObjImporter.h"

#include <cstring>
#include <fstream>
#include <iostream>
#include <unordered_map>

#include <Importer/ImportCommon.h>

namespace sf::ObjImporter {

	struct ObjVertex {

		uint32_t posID;
		uint32_t normalID;
		uint32_t coordsID;
	};
	std::ostream& operator<<(std::ostream& o, const ObjVertex& v)
	{
		o << v.posID << "/" << v.coordsID << "/" << v.normalID;
		return o;
	}

	bool operator==(const ObjVertex& l, const ObjVertex& r)
	{
		return l.posID == r.posID && l.normalID == r.normalID && l.coordsID == r.coordsID;
	}
	struct ObjVertexHash {
		std::size_t operator()(const ObjVertex& v) const
		{
			std::string toHash = std::to_string(v.posID) + '/' + std::to_string(v.normalID) + '/' + std::to_string(v.coordsID);
			return std::hash<std::string>()(toHash);
		}
	};
	struct ObjFace {

		std::vector<ObjVertex> vertices;
	};
	struct ObjMesh {

		std::vector<glm::vec3> positions;
		std::vector<glm::vec3> normals;
		std::vector<glm::vec2> texCoords;
		/* The faces of each piece */
		std::vector<std::vector<ObjFace>> pieces;

		std::vector<ObjMarkerExt> markers;
	};

	int parseString(const std::string& line, std::string& target, int start = 0)
	{
		int q, p;
		for (q = start; line[q] == ' ' || line[q] == '\t'; q++);
		for (p = q; p < line.length() && line[p] != ' ' && line[p] != '\t'; p++);
		target = line.substr(q, p - q);
		return p;
	}
	int parseQuat(const std::string& line, glm::quat& target, int start = 0)
	{
		int q, p;
		for (q = start; line[q] == ' ' || line[q] == '\t'; q++);
		for (p = q; line[p] != ' ' && line[p] != '\t'; p++);
		target.x = std::stof(line.substr(q, p - q));
		for (q = p; line[q] == ' ' || line[q] == '\t'; q++);
		for (p = q; line[p] != ' ' && line[p] != '\t'; p++);
		target.y = std::stof(line.substr(q, p - q));
		for (q = p; line[q] == ' ' || line[q] == '\t'; q++);
		for (p = q; line[p] != ' ' && line[p] != '\t'; p++);
		target.z = std::stof(line.substr(q, p - q));
		for (q = p; line[q] == ' ' || line[q] == '\t'; q++);
		for (p = q; p < line.length() && line[p] != ' ' && line[p] != '\t'; p++);
		target.w = std::stof(line.substr(q, p - q));
		return p;
	}
	int parseVec3(const std::string& line, glm::vec3& target, int start = 0)
	{
		int q, p;
		for (q = start; line[q] == ' ' || line[q] == '\t'; q++);
		for (p = q; line[p] != ' ' && line[p] != '\t'; p++);
		target.x = std::stof(line.substr(q, p - q));
		for (q = p; line[q] == ' ' || line[q] == '\t'; q++);
		for (p = q; line[p] != ' ' && line[p] != '\t'; p++);
		target.y = std::stof(line.substr(q, p - q));
		for (q = p; line[q] == ' ' || line[q] == '\t'; q++);
		for (p = q; p < line.length() && line[p] != ' ' && line[p] != '\t'; p++);
		target.z = std::stof(line.substr(q, p - q));
		return p;
	}
	int parseVec2(const std::string& line, glm::vec2& target, int start = 0)
	{
		int q, p;
		for (q = start; line[q] == ' ' || line[q] == '\t'; q++);
		for (p = q; line[p] != ' ' && line[p] != '\t'; p++);
		target.x = std::stof(line.substr(q, p - q));
		for (q = p; line[q] == ' ' || line[q] == '\t'; q++);
		for (p = q; p < line.length() && line[p] != ' ' && line[p] != '\t'; p++);
		target.y = std::stof(line.substr(q, p - q));
		return p;
	}
	void parseFace(const std::string& line, std::vector<glm::ivec3>& target, int start = 0)
	{
		int pos = start;
		int end;

		while (pos < line.size())
		{
			for (; pos < line.size() && (line[pos] == ' ' || line[pos] == '\t' || line[pos] == '\r'); pos++);
			if (pos >= line.size())
				break;

			for (end = pos; end < line.size() &&
				   line[end] != ' ' &&
				   line[end] != '\t' &&
				   line[end] != '\r'; end++);

			std::string token = line.substr(pos, end - pos);

			int v  = -1;
			int vt = -1;
			int vn = -1;

			int s1 = token.find('/');
			if (s1 == std::string::npos)
				v = std::stoi(token);
			else
			{
				int s2 = token.find('/', s1 + 1);

				if (s1 > 0)
					v = std::stoi(token.substr(0, s1));

				if (s2 == std::string::npos)
				{
					// v/vt
					if (s1 + 1 < token.size())
						vt = std::stoi(token.substr(s1 + 1));
				}
				else
				{
					// v/vt/vn or v//vn
					if (s2 > s1 + 1)
						vt = std::stoi(token.substr(s1 + 1, s2 - s1 - 1));
					if (s2 + 1 < token.size())
						vn = std::stoi(token.substr(s2 + 1));
				}
			}
			target.emplace_back(v, vt, vn);
			pos = end;
		}
	}

	std::vector<ObjMesh*> meshes;
}

int sf::ObjImporter::Load(const std::string& filePath)
{
	static std::unordered_map <std::string, int> alreadyImportedCache;
	if (alreadyImportedCache.find(filePath) != alreadyImportedCache.end())
		return alreadyImportedCache[filePath];

	std::ifstream infile(filePath);
	if (infile.fail())
	{
		std::cout << "[ObjImporter] Could not read file: " << filePath << "\n";
		return -1;
	}

	ObjMesh* newObjMesh = new ObjMesh();

	/* One piece per material, files can switch back and forth between them many times. Without materials, one per object */
	std::unordered_map<std::string, uint32_t> pieceByMaterial;
	uint32_t currentPiece = 0;
	newObjMesh->pieces.emplace_back();

	std::string line;
	while (std::getline(infile, line))
	{
		if (line.find("o ") == 0)
		{
			if (pieceByMaterial.size() == 0)
			{
				currentPiece = newObjMesh->pieces.size();
				newObjMesh->pieces.emplace_back();
			}
		}
		else if (line.find("usemtl ") == 0)
		{
			/* Names can have spaces */
			std::string materialName = line.substr(7);
			if (pieceByMaterial.find(materialName) == pieceByMaterial.end())
			{
				pieceByMaterial[materialName] = newObjMesh->pieces.size();
				newObjMesh->pieces.emplace_back();
			}
			currentPiece = pieceByMaterial[materialName];
		}
		else if (line.find("v ") == 0)
		{
			newObjMesh->positions.emplace_back();
			parseVec3(line, newObjMesh->positions.back(), 1);
		}
		else if (line.find("vn ") == 0)
		{
			newObjMesh->normals.emplace_back();
			parseVec3(line, newObjMesh->normals.back(), 2);

			glm::normalize(newObjMesh->normals.back());
		}
		else if (line.find("vt ") == 0)
		{
			newObjMesh->texCoords.emplace_back();
			parseVec2(line, newObjMesh->texCoords.back(), 2);
		}
		else if (line.find("f ") == 0)
		{
			newObjMesh->pieces[currentPiece].emplace_back();
			ObjFace& newFace = newObjMesh->pieces[currentPiece].back();

			std::vector<glm::ivec3> parseTarget;
			parseFace(line, parseTarget, 1);
			ObjVertex nVtx;
			for (const glm::ivec3& v : parseTarget)
			{
				ObjVertex nVtx;
				if (v.x > -1) nVtx.posID = v.x - 1;
				if (v.y > -1) nVtx.coordsID = v.y - 1;
				if (v.z > -1) nVtx.normalID = v.z - 1;
				newFace.vertices.push_back(nVtx);
			}
		}
		else if (line.find("# marker: ") == 0)
		{
			int p;
			newObjMesh->markers.emplace_back();
			p = parseString(line, newObjMesh->markers.back().name, 9);
			p = parseVec3(line, newObjMesh->markers.back().position, p);
			p = parseQuat(line, newObjMesh->markers.back().rotation, p);
		}
	}

	int newId = meshes.size();
	alreadyImportedCache[filePath] = newId;

	printf("[ObjImporter] Assigning ID %d to file %s\n", newId, filePath.c_str());
	meshes.push_back(newObjMesh);
	return newId;
}

void sf::ObjImporter::Destroy(int id)
{
	assert(id > -1 && id < meshes.size());
	assert(meshes[id] != nullptr);
	delete meshes[id];
	meshes[id] = nullptr;
}

bool sf::ObjImporter::GenerateMeshData(int id, Buffer::Layout vertexLayout, MeshData& meshData)
{
	assert(id > -1 && id < meshes.size());
	assert(meshes[id] != nullptr);

	// assert(mesh.pieces == nullptr && mesh.vertexBuffer == nullptr && mesh.indexBuffer == nullptr);
	bool meshHasNormals = vertexLayout.GetComponentInfo(Buffer::Component::Normal) != nullptr;
	bool meshHasUVs = vertexLayout.GetComponentInfo(Buffer::Component::UV) != nullptr;

	DataType positionDataType = vertexLayout.GetComponentInfo(Buffer::Component::Position)->dataType;
	assert(positionDataType == DataType::vec3f32);

	if (meshHasNormals)
	{
		DataType normalDataType = vertexLayout.GetComponentInfo(Buffer::Component::Normal)->dataType;
		assert(normalDataType == DataType::vec3f32);
	}
	if (meshHasUVs)
	{
		DataType uvsDataType = vertexLayout.GetComponentInfo(Buffer::Component::UV)->dataType;
		assert(uvsDataType == DataType::vec2f32);
	}

	uint8_t* vertexBuffer = nullptr;
	std::vector<uint32_t> indices;
	std::vector<uint32_t> pieces;

	// triangulate
	std::vector<ObjVertex> triangulatedVtxSequence;

	for (const std::vector<ObjFace>& pieceFaces : meshes[id]->pieces)
	{
		/* Like the one an object line starts right before its first material */
		if (pieceFaces.size() == 0)
			continue;
		pieces.push_back(triangulatedVtxSequence.size());
		for (const ObjFace& f : pieceFaces)
		{
			for (int i = 2; i < f.vertices.size(); i++)
			{
				triangulatedVtxSequence.push_back(f.vertices[0]);
				triangulatedVtxSequence.push_back(f.vertices[i - 1]);
				triangulatedVtxSequence.push_back(f.vertices[i]);
			}
		}
	}

	// build mesh
	std::unordered_map<ObjVertex, uint32_t, ObjVertexHash> uniqueVertices;
	std::vector<ObjVertex> finalVertices;

	for (int vi = 0; vi < triangulatedVtxSequence.size(); vi++)
	{
		int vertexCounter = 0;
		const ObjVertex& v = triangulatedVtxSequence[vi];
		if (uniqueVertices.find(v) == uniqueVertices.end()) // not found
		{
			finalVertices.push_back(v);
			uniqueVertices.insert({ v, finalVertices.size() - 1 });
		}
		indices.push_back(uniqueVertices[v]);
	}

	/* Initialize vertex buffer with zeroes for components we don't write */
	vertexBuffer = new uint8_t[vertexLayout.GetSize() * finalVertices.size()]();
	for (int i = 0; i < finalVertices.size(); i++)
	{
		glm::vec3* posPtr = vertexLayout.Access<glm::vec3>(vertexBuffer, Buffer::Component::Position, i);
		*posPtr = meshes[id]->positions[finalVertices[i].posID];
		if (meshes[id]->normals.size() > 0 && meshHasNormals)
		{
			glm::vec3* normalPtr = vertexLayout.Access<glm::vec3>(vertexBuffer, Buffer::Component::Normal, i);
			*normalPtr = meshes[id]->normals[finalVertices[i].normalID];
		}
		if (meshes[id]->texCoords.size() > 0 && meshHasUVs)
		{
			glm::vec2* coordsPtr = vertexLayout.Access<glm::vec2>(vertexBuffer, Buffer::Component::UV, i);
			*coordsPtr = meshes[id]->texCoords[finalVertices[i].coordsID];
		}
	}

	uint32_t vertexCount = finalVertices.size();
	ImportCommon::OptimizeMesh(vertexLayout, vertexBuffer, vertexCount, indices, pieces);
	meshData.Destroy();
	meshData.Create(vertexLayout, vertexBuffer, vertexCount, indices, &pieces);
	printf("[ObjImporter] Generated mesh data with %u vertices, %u indices, and %u pieces for ID %u\n", meshData.vertexCount, meshData.indexCount, meshData.pieceCount, id);
	return true;
}

const std::vector<sf::ObjImporter::ObjMarkerExt>* sf::ObjImporter::GetMarkers(int id)
{
	return &(meshes[id]->markers);
}