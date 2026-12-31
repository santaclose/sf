#pragma once

#include <VectorGraphic.h>
#include <Alignment.h>

namespace sf {

	struct VectorImage
	{
		const VectorGraphic* vectorGraphic;
		float scale = 1.0f; // screen pixels per VectorGraphic unit
		Alignment alignmentH = Alignment::Left;
		Alignment alignmentV = Alignment::Top;
		uint32_t renderTargetId = 0;

		inline VectorImage(const VectorGraphic* vectorGraphic)
		{
			this->vectorGraphic = vectorGraphic;
		}
	};
}