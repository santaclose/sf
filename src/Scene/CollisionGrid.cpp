#include "CollisionGrid.h"

#include <algorithm>
#include <cassert>
#include <limits>

namespace
{
	/* 21 bits per axis, cells from -2^20 to 2^20 - 1 */
	constexpr int CellCoordLimit = 1 << 20;

	uint64_t GetCellKey(const glm::ivec3& cell)
	{
		assert(glm::all(glm::greaterThanEqual(cell, glm::ivec3(-CellCoordLimit))) && glm::all(glm::lessThan(cell, glm::ivec3(CellCoordLimit))));
		const uint64_t mask = (1ull << 21) - 1;
		return ((uint64_t)cell.x & mask) | (((uint64_t)cell.y & mask) << 21) | (((uint64_t)cell.z & mask) << 42);
	}

	/* Entities in more than one cell were added once per cell */
	void RemoveDuplicates(std::vector<entt::entity>& entities)
	{
		std::sort(entities.begin(), entities.end());
		entities.erase(std::unique(entities.begin(), entities.end()), entities.end());
	}
}

void sf::CollisionGrid::SetCellSize(float cellSize)
{
	assert(cellSize > 0.0f);
	assert(cells.empty());
	this->cellSize = cellSize;
}

glm::ivec3 sf::CollisionGrid::GetCell(const glm::vec3& point) const
{
	/* floor and not a cast, which rounds towards zero and would make cells -1 and 0 one double sized cell */
	return glm::ivec3(glm::floor(point / cellSize));
}

void sf::CollisionGrid::Insert(entt::entity entity, const AAB& worldBounds)
{
	glm::ivec3 minCell = GetCell(worldBounds.min);
	glm::ivec3 maxCell = GetCell(worldBounds.max);
	for (int z = minCell.z; z <= maxCell.z; z++)
		for (int y = minCell.y; y <= maxCell.y; y++)
			for (int x = minCell.x; x <= maxCell.x; x++)
				cells[GetCellKey({ x, y, z })].push_back(entity);
}

void sf::CollisionGrid::Remove(entt::entity entity, const AAB& worldBounds)
{
	glm::ivec3 minCell = GetCell(worldBounds.min);
	glm::ivec3 maxCell = GetCell(worldBounds.max);
	for (int z = minCell.z; z <= maxCell.z; z++)
	{
		for (int y = minCell.y; y <= maxCell.y; y++)
		{
			for (int x = minCell.x; x <= maxCell.x; x++)
			{
				auto cell = cells.find(GetCellKey({ x, y, z }));
				assert(cell != cells.end());
				std::vector<entt::entity>& entities = cell->second;
				auto it = std::find(entities.begin(), entities.end(), entity);
				assert(it != entities.end());
				*it = entities.back();
				entities.pop_back();
				if (entities.empty())
					cells.erase(cell);
			}
		}
	}
}

void sf::CollisionGrid::Clear()
{
	cells.clear();
}

void sf::CollisionGrid::AddCellEntities(const glm::ivec3& cell, std::vector<entt::entity>& out) const
{
	auto it = cells.find(GetCellKey(cell));
	if (it != cells.end())
		out.insert(out.end(), it->second.begin(), it->second.end());
}

void sf::CollisionGrid::Query(const AAB& bounds, std::vector<entt::entity>& out) const
{
	out.clear();
	glm::ivec3 minCell = GetCell(bounds.min);
	glm::ivec3 maxCell = GetCell(bounds.max);
	for (int z = minCell.z; z <= maxCell.z; z++)
		for (int y = minCell.y; y <= maxCell.y; y++)
			for (int x = minCell.x; x <= maxCell.x; x++)
				AddCellEntities({ x, y, z }, out);
	RemoveDuplicates(out);
}

void sf::CollisionGrid::Query(const glm::vec3& origin, const glm::vec3& dir, float maxDistance, std::vector<entt::entity>& out) const
{
	out.clear();
	/* Walks the cells along the ray one face crossing at a time. tNext is the distance to the next crossing on
	each axis, tStep the distance between crossings on that axis */
	glm::ivec3 cell = GetCell(origin);
	glm::ivec3 cellStep;
	glm::vec3 tNext, tStep;
	for (int axis = 0; axis < 3; axis++)
	{
		if (dir[axis] > 0.0f)
		{
			cellStep[axis] = 1;
			tNext[axis] = ((cell[axis] + 1) * cellSize - origin[axis]) / dir[axis];
			tStep[axis] = cellSize / dir[axis];
		}
		else if (dir[axis] < 0.0f)
		{
			cellStep[axis] = -1;
			tNext[axis] = (cell[axis] * cellSize - origin[axis]) / dir[axis];
			tStep[axis] = -cellSize / dir[axis];
		}
		else
		{
			cellStep[axis] = 0;
			tNext[axis] = std::numeric_limits<float>::max();
			tStep[axis] = std::numeric_limits<float>::max();
		}
	}
	while (true)
	{
		AddCellEntities(cell, out);
		int axis = tNext.x < tNext.y ? (tNext.x < tNext.z ? 0 : 2) : (tNext.y < tNext.z ? 1 : 2);
		if (tNext[axis] > maxDistance)
			break;
		cell[axis] += cellStep[axis];
		tNext[axis] += tStep[axis];
	}
	RemoveDuplicates(out);
}
