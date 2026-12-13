$input v_texcoord0, v_color0

#include <bgfx_shader.sh>

// A rounded box with a Gaussian-soft edge (see UI::UIShadow), worked out per pixel instead of blurred.
// v_texcoord0 is the pixel's offset from the box's centre, in UI pixels.
uniform vec4 u_uiShape; // half width, half height, corner radius, sigma

// The error function, to within 0.0002 (Winitzki's approximation).
float erfApprox(float value)
{
	float square = value * value;
	float scaled = square * (1.2732395 + 0.147 * square) / (1.0 + 0.147 * square);
	return sign(value) * sqrt(1.0 - exp(-scaled));
}

void main()
{
	float radius  = min(u_uiShape.z, min(u_uiShape.x, u_uiShape.y));
	vec2 outside  = abs(v_texcoord0) - u_uiShape.xy + vec2_splat(radius);
	float range   = length(max(outside, vec2_splat(0.0))) + min(max(outside.x, outside.y), 0.0) - radius;
	float covered = 0.5 - 0.5 * erfApprox(range / (max(u_uiShape.w, 0.01) * 1.4142136));
	gl_FragColor  = vec4(v_color0.rgb, v_color0.a * covered);
}
