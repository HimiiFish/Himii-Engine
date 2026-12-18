#type vertex
#version 450 core

layout(location = 0) out vec2 v_TextureCoordinate;

void main()
{
	vec2 positions[3] = vec2[](
		vec2(-1.0, -1.0),
		vec2(3.0, -1.0),
		vec2(-1.0, 3.0));
	vec2 textureCoordinates[3] = vec2[](
		vec2(0.0, 0.0),
		vec2(2.0, 0.0),
		vec2(0.0, 2.0));

	gl_Position = vec4(positions[gl_VertexIndex], 0.0, 1.0);
	v_TextureCoordinate = textureCoordinates[gl_VertexIndex];
}

#type fragment
#version 450 core

layout(location = 0) out vec4 o_Color;

layout(location = 0) in vec2 v_TextureCoordinate;

layout(std140, binding = 5) uniform SceneColorResolveUniforms
{
	vec4 u_ExposureParameters; // x = Exposure, y = SceneReferredFilmic (0 = display-referred blit)
	uvec4 u_SelectionParameters;
};

layout(binding = 0) uniform sampler2D u_HdrColorTexture;
layout(binding = 1) uniform isampler2D u_EntityIdentifiers;
layout(binding = 2) uniform sampler2D u_Selection;

int SelectionLevel(int identifier)
{
	if (identifier == -1)
		return 0;
	uint value = uint(identifier);
	if (value == u_SelectionParameters.y)
		return 2;
	if (u_SelectionParameters.x == 1u)
		return 0;

	int width = textureSize(u_Selection, 0).x;
	int first = 0;
	int last = int(u_SelectionParameters.x);
	while (first < last)
	{
		int middle = (first + last) / 2;
		ivec2 coordinate = ivec2(middle % width, middle / width);
		uint candidate = packUnorm4x8(texelFetch(u_Selection, coordinate, 0));
		if (candidate == value)
			return 1;
		if (candidate < value)
			first = middle + 1;
		else
			last = middle;
	}
	return 0;
}

vec4 DrawSelectionOutline(vec4 color)
{
	ivec2 size = textureSize(u_EntityIdentifiers, 0);
	ivec2 position = clamp(ivec2(v_TextureCoordinate * vec2(size)), ivec2(0), size - 1);
	int center = texelFetch(u_EntityIdentifiers, position, 0).r;
	int level = 0;
	int inside = -1;
	float coverage = 0.0;
	for (int vertical = -1; vertical <= 1; ++vertical)
	{
		for (int horizontal = -1; horizontal <= 1; ++horizontal)
		{
			if (vertical == 0 && horizontal == 0)
				continue;
			ivec2 neighbor = clamp(position + ivec2(horizontal, vertical), ivec2(0), size - 1);
			int adjacent = texelFetch(u_EntityIdentifiers, neighbor, 0).r;
			if (center == adjacent)
				continue;
			int outside = SelectionLevel(adjacent);
			if (inside < 0)
				inside = SelectionLevel(center);
			int priority = max(outside, inside);
			if (priority == 0 || priority < level)
				continue;
			if (priority > level)
				coverage = 0.0;
			level = priority;
			float weight = horizontal * vertical == 0 ? 1.0 : 0.48;
			coverage = max(coverage, weight * (outside >= inside ? 1.0 : 0.55));
		}
	}
	vec3 outline = level == 2 ? vec3(1.0, 0.68, 0.24) : vec3(0.83, 0.51, 0.20);
	return mix(color, vec4(outline, 1.0), coverage);
}

// Narkowicz 2015 ACES fitted approximation (common real-time filmic curve).
vec3 ApplyAcesFilmicToneMap(vec3 color)
{
	const float exposureBias = 2.51;
	const float whiteScaleA = 2.43;
	const float whiteScaleB = 0.59;
	const float whiteScaleC = 0.14;
	return clamp(
		(color * (exposureBias * color + vec3(0.03))) /
			(color * (whiteScaleA * color + vec3(whiteScaleB)) + vec3(whiteScaleC)),
		0.0,
		1.0);
}

vec3 ApproximateLinearToSrgb(vec3 color)
{
	return pow(color, vec3(1.0 / 2.2));
}

void main()
{
	vec4 hdrSample = texture(u_HdrColorTexture, v_TextureCoordinate);
	float safeExposure = max(u_ExposureParameters.x, 0.001);
	vec3 exposedLinear = hdrSample.rgb * safeExposure;
	if (u_ExposureParameters.y > 0.5)
	{
		vec3 toneMapped = ApplyAcesFilmicToneMap(exposedLinear);
		o_Color = vec4(ApproximateLinearToSrgb(toneMapped), hdrSample.a);
	}
	else
		o_Color = vec4(clamp(exposedLinear, 0.0, 1.0), hdrSample.a);
	if (u_SelectionParameters.x > 0u)
		o_Color = DrawSelectionOutline(o_Color);
}
