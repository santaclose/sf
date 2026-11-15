#pragma once

#include <VectorGraphic.h>

namespace sf {

	/* Quad facing the camera, centered on the entity's Transform position */
	struct VectorBillboard
	{
		const VectorGraphic* vectorGraphic;
		float size = 1.0f; // world space radius of the circle going through the quad's 4 corners

		inline VectorBillboard(const VectorGraphic* vectorGraphic, float size = 1.0f)
		{
			this->vectorGraphic = vectorGraphic;
			this->size = size;
		}
	};
}
