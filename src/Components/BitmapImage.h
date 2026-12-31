#pragma once

#include <Bitmap.h>
#include <Alignment.h>

namespace sf {

	struct BitmapImage
	{
		const Bitmap* bitmap;
		Alignment alignmentH = Alignment::Left;
		Alignment alignmentV = Alignment::Top;
		uint32_t renderTargetId = 0;

		inline BitmapImage(const Bitmap* bitmap)
		{
			this->bitmap = bitmap;
		}
	};
}