/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#pragma once

#include <vector>

class PathfindCell;
class PathfindCellInfo;

// TheSuperHackers @info The PathfindCellList class acts as a new management class for the pathfindcell open and closed lists
class PathfindCellList
{
	friend class PathfindCell;

public:
	PathfindCellList() : m_head(nullptr), m_tail(nullptr), m_heapSeq(0) {}

#if RETAIL_COMPATIBLE_PATHFINDING
	void reset(PathfindCell* newHead = nullptr) { m_head = newHead; m_tail = nullptr; m_heap.clear(); m_heapSeq = 0; }
#else
	void reset() { m_head = nullptr; m_tail = nullptr; m_heap.clear(); m_heapSeq = 0; }
#endif

	PathfindCell* getHead() const { return m_head; }

	Bool empty() const { return m_head == nullptr; }

	Bool canReverseSort(PathfindCell& currentCell) const;

private:
	PathfindCell* m_head;
	PathfindCell* m_tail;

	// ZH2: with fixed pathfinding the open list is a binary heap ordered by (total cost, insertion
	// order): the same order as the sorted list (a new cell goes after every cell of equal or lower
	// cost), so searches and paths are unchanged, but an insert costs log n instead of a list walk.
	// m_head is the heap's top. The closed list stays a linked list.
	std::vector<PathfindCellInfo*> m_heap;
	UnsignedInt m_heapSeq;
};
