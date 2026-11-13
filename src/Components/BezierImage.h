#pragma once

#include <BezierList.h>
#include <Alignment.h>

namespace sf {

	struct BezierImage
	{
		const BezierList* bezierList;
		float scale = 1.0f; // screen pixels per BezierList unit
		int alignmentH = ALIGNMENT_LEFT;
		int alignmentV = ALIGNMENT_TOP;
		uint32_t renderTargetId = 0;

		inline BezierImage(const BezierList* bezierList)
		{
			this->bezierList = bezierList;
		}
	};
}