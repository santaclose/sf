#pragma once

#include <Bitmap.h>
#include <Alignment.h>

namespace sf {

	struct BitmapImage
	{
		const Bitmap* bitmap;
		int alignmentH = ALIGNMENT_LEFT;
		int alignmentV = ALIGNMENT_TOP;
		uint32_t renderTargetId = 0;

		inline BitmapImage(const Bitmap* bitmap)
		{
			this->bitmap = bitmap;
		}
	};
}