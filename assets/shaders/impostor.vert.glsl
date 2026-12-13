/* The three frames closest to the view direction. Where the view ray hits each frame's plane, divided by w
in the fragment shader since it isn't linear across the quad, see FramePlaneHit */
layout(location = 0) out vec3 fFrameHit0;
layout(location = 1) out vec3 fFrameHit1;
layout(location = 2) out vec3 fFrameHit2;
/* How far a frame's position moves per unit of height above its plane, as xy / z, see FrameParallax */
layout(location = 3) out vec3 fFrameParallax0;
layout(location = 4) out vec3 fFrameParallax1;
layout(location = 5) out vec3 fFrameParallax2;
/* Bottom left corner of each frame in the atlas, and the size of a frame in the atlas */
layout(location = 6) out vec4 fFrameCorners01;
layout(location = 7) out vec3 fFrameCorner2AndSize;
layout(location = 8) out vec3 fFrameWeights;
/* Where the fragment is on the quad, and the bounding sphere in world space, for the depth the fragment shader writes */
layout(location = 9) out vec3 fQuadPosition;
layout(location = 10) flat out vec4 fSphere;

layout(binding = 0) uniform SharedGpuData
{
	mat4 modelMatrix;
	mat4 cameraMatrix;
	float cameraPositionX;
	float cameraPositionY;
	float cameraPositionZ;
	float renderTargetSizeX;
	float renderTargetSizeY;
};

/* Same as the Impostor that baked the atlas */
uniform float framesPerSide;
uniform bool hemisphere;
uniform vec3 boundingSphereCenter; // object space
uniform float boundingSphereRadius;

/* Impostor::GetFrameDirection with the frame as floats */
vec3 FrameDirection(vec2 frame)
{
	vec2 p = frame / (framesPerSide - 1.0) * 2.0 - 1.0;
	vec3 direction;
	if (hemisphere)
	{
		vec2 t = vec2(p.x + p.y, p.x - p.y) * 0.5;
		direction = vec3(t.x, 1.0 - abs(t.x) - abs(t.y), t.y);
	}
	else
	{
		direction = vec3(p.x, 1.0 - abs(p.x) - abs(p.y), p.y);
		if (direction.y < 0.0)
		{
			float x = (1.0 - abs(direction.z)) * (direction.x >= 0.0 ? 1.0 : -1.0);
			float z = (1.0 - abs(direction.x)) * (direction.z >= 0.0 ? 1.0 : -1.0);
			direction.x = x;
			direction.z = z;
		}
	}
	return normalize(direction);
}

/* Inverse of FrameDirection, the frame is fractional between the baked ones */
vec2 DirectionToFrame(vec3 direction)
{
	direction /= abs(direction.x) + abs(direction.y) + abs(direction.z);
	vec2 p;
	if (hemisphere)
		p = vec2(direction.x + direction.z, direction.x - direction.z);
	else
	{
		p = direction.xz;
		if (direction.y < 0.0)
			p = (1.0 - abs(direction.zx)) * vec2(direction.x >= 0.0 ? 1.0 : -1.0, direction.z >= 0.0 ? 1.0 : -1.0);
	}
	return (p * 0.5 + 0.5) * (framesPerSide - 1.0);
}

/* Impostor::GetFrameUp */
vec3 FrameUp(vec3 frameDirection)
{
	vec3 up = vec3(0.0, 1.0, 0.0) - frameDirection * frameDirection.y;
	if (length(up) < 1e-3)
		return vec3(0.0, 0.0, -1.0);
	return normalize(up);
}

/* Follows the ray from the camera through a point of the quad to the plane the frame was taken on, through the bounding
sphere's center and facing the frame's direction, and returns where it lands in the frame from 0 to 1 as xy / z.
Both are linear across the quad so they can be interpolated, the division isn't.
cameraLocal and quadLocal are in object space relative to the bounding sphere's center */
vec3 FramePlaneHit(vec2 frame, vec3 cameraLocal, vec3 quadLocal)
{
	vec3 frameDirection = FrameDirection(frame);
	vec3 frameUp = FrameUp(frameDirection);
	vec3 frameRight = normalize(cross(frameUp, frameDirection));
	frameUp = cross(frameDirection, frameRight);
	/* The hit is cameraLocal + ray / k, with k linear in the ray */
	vec3 ray = quadLocal - cameraLocal;
	float k = -dot(ray, frameDirection) / dot(cameraLocal, frameDirection);
	vec2 numerator = vec2(dot(cameraLocal, frameRight), dot(cameraLocal, frameUp)) * k + vec2(dot(ray, frameRight), dot(ray, frameUp));
	/* The bake camera was orthographic and spanned the bounding sphere's diameter, the 0.5 is added after dividing */
	float w = k * 2.0 * boundingSphereRadius;
	return vec3(numerator, w);
}

/* A surface point h above a frame's plane, on the ray from where the view ray hits the plane towards the camera, is
in the frame at the hit's position plus (dot(v, right), dot(v, up)) / dot(v, frameDirection) * h, with v pointing to
the camera. In frame units h is divided by the frame's size 2R, the fragment shader multiplies by that from the depth.
v doesn't need to be normalized, so the three dot products are linear across the quad and the division is done after */
vec3 FrameParallax(vec2 frame, vec3 cameraLocal, vec3 quadLocal)
{
	vec3 frameDirection = FrameDirection(frame);
	vec3 frameUp = FrameUp(frameDirection);
	vec3 frameRight = normalize(cross(frameUp, frameDirection));
	frameUp = cross(frameDirection, frameRight);
	vec3 toCamera = cameraLocal - quadLocal;
	return vec3(dot(toCamera, frameRight), dot(toCamera, frameUp), dot(toCamera, frameDirection));
}

void main()
{
	vec3 cameraPosition = vec3(cameraPositionX, cameraPositionY, cameraPositionZ);
	float scale = length(modelMatrix[0].xyz);
	vec3 center = (modelMatrix * vec4(boundingSphereCenter, 1.0)).xyz;
	float radius = boundingSphereRadius * scale;

	/* A quad covering the bounding sphere, always facing the camera. It's at the front of the sphere, where it covers all
	of it, so the depth the fragment shader writes only moves back from the quad's. Closer when the camera is near
	so it stays in front of it */
	float cameraDistance = length(cameraPosition - center);
	vec3 toCamera = (cameraPosition - center) / cameraDistance;
	vec3 billboardUp = abs(toCamera.y) > 0.999 ? vec3(0.0, 0.0, -1.0) : vec3(0.0, 1.0, 0.0);
	vec3 billboardRight = normalize(cross(billboardUp, toCamera));
	billboardUp = cross(toCamera, billboardRight);
	vec2 corner = VA_UV * 2.0 - 1.0;
	vec3 worldPosition = center + toCamera * min(radius, cameraDistance * 0.5) + (billboardRight * corner.x + billboardUp * corner.y) * radius;
	gl_Position = cameraMatrix * vec4(worldPosition, 1.0);
	fQuadPosition = worldPosition;
	fSphere = vec4(center, radius);

	/* In object space so the object's rotation picks other frames */
	mat3 worldToObject = transpose(mat3(modelMatrix)) / (scale * scale);
	vec3 toCameraObject = normalize(worldToObject * toCamera);
	if (hemisphere && toCameraObject.y < 0.0)
		toCameraObject = normalize(vec3(toCameraObject.x, 0.0, toCameraObject.z));
	vec2 grid = clamp(DirectionToFrame(toCameraObject), vec2(0.0), vec2(framesPerSide - 1.0));

	/* The grid cell around the view direction is split along its diagonal, the frames are the corners of the half
	it's in, weighted by how close it is to each of them */
	vec2 cell = min(floor(grid), vec2(framesPerSide - 2.0));
	vec2 f = grid - cell;
	vec2 middleCorner;
	if (f.x >= f.y)
	{
		middleCorner = vec2(1.0, 0.0);
		fFrameWeights = vec3(1.0 - f.x, f.x - f.y, f.y);
	}
	else
	{
		middleCorner = vec2(0.0, 1.0);
		fFrameWeights = vec3(1.0 - f.y, f.y - f.x, f.x);
	}

	vec3 cameraLocal = worldToObject * (cameraPosition - center);
	vec3 quadLocal = worldToObject * (worldPosition - center);
	fFrameHit0 = FramePlaneHit(cell, cameraLocal, quadLocal);
	fFrameHit1 = FramePlaneHit(cell + middleCorner, cameraLocal, quadLocal);
	fFrameHit2 = FramePlaneHit(cell + vec2(1.0), cameraLocal, quadLocal);
	fFrameParallax0 = FrameParallax(cell, cameraLocal, quadLocal);
	fFrameParallax1 = FrameParallax(cell + middleCorner, cameraLocal, quadLocal);
	fFrameParallax2 = FrameParallax(cell + vec2(1.0), cameraLocal, quadLocal);
	fFrameCorners01 = vec4(cell, cell + middleCorner) / framesPerSide;
	fFrameCorner2AndSize = vec3((cell + vec2(1.0)) / framesPerSide, 1.0 / framesPerSide);
}
