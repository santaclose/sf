#pragma once

#include <Bitmap.h>

namespace sf {

	/* Quad facing the camera, centered on the entity's Transform position */
	struct BitmapBillboard
	{
		const Bitmap* bitmap;
		float size = 1.0f; // world space radius of the circle going through the quad's 4 corners

		inline BitmapBillboard(const Bitmap* bitmap, float size = 1.0f)
		{
			this->bitmap = bitmap;
			this->size = size;
		}
	};
}
