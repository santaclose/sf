#pragma once

namespace sf
{
	/* For either axis, Left and Top are the same value and so are Right and Bottom.
	The renderer multiplies the value by half the size, so the order matters */
	enum class Alignment
	{
		Left = 0,
		Top = 0,
		Center = 1,
		Right = 2,
		Bottom = 2
	};
}
