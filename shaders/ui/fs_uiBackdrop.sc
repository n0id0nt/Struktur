$input v_texcoord0, v_color0

#include <bgfx_shader.sh>

// The blurred picture behind a UI element, cut to a rounded box (see UI::UIBackdrop), with an optional lens look:
// the picture bends towards the screen's edges and splits into two tinted copies, pushed apart outwards.
// v_texcoord0 is the pixel's offset from the box's centre, in UI pixels.
SAMPLER2D(s_texColor, 0);
uniform vec4 u_uiShape;  // half width, half height, corner radius, opacity
uniform vec4 u_uiEffect; // x: fringe width in screen pixels, y: bend, z: calm radius (0 centre, 1 corner),
                         // w: 1 on the unblurred picture
uniform vec4 u_uiTintA;  // colour of the fringe on the inner side
uniform vec4 u_uiTintB;  // colour of the fringe on the outer side

void main()
{
	float radius  = min(u_uiShape.z, min(u_uiShape.x, u_uiShape.y));
	vec2 outside  = abs(v_texcoord0) - u_uiShape.xy + vec2_splat(radius);
	float range   = length(max(outside, vec2_splat(0.0))) + min(max(outside.x, outside.y), 0.0) - radius;
	float covered = clamp(0.5 - range, 0.0, 1.0);

	// gl_FragCoord and a render target's texture coordinates share their origin on every backend.
	vec2 fromCentre = gl_FragCoord.xy * u_viewTexel.xy - vec2_splat(0.5);
	float reach     = length(fromCentre) * 1.4142136;
	vec2 position   = vec2_splat(0.5) + fromCentre * (1.0 - u_uiEffect.y * reach * reach);
	float edge      = smoothstep(u_uiEffect.z, 1.0, reach);
	vec2 split      = fromCentre / max(length(fromCentre), 0.0001) * edge * u_uiEffect.x * u_viewTexel.xy;

	// Where one copy is brighter than the other - an edge in the picture - the pixel takes that copy's tint, so one
	// side of an edge shows the first tint and the other the second, exactly. Where the copies agree the picture is
	// unchanged.
	vec3 inner   = texture2D(s_texColor, position - split).rgb;
	vec3 outer   = texture2D(s_texColor, position + split).rgb;
	float differ = dot(inner - outer, vec3(0.299, 0.587, 0.114));
	vec3 color   = (inner + outer) * 0.5;
	float tint   = 1.8;
	// On the unblurred picture, averaging the two copies would soften it: keep the pixel as it is and tint it more lightly.
	if (u_uiEffect.w > 0.5)
	{
		color = texture2D(s_texColor, position).rgb;
		tint  = 1.0;
	}
	color        = mix(color, u_uiTintA.rgb, clamp(differ * tint, 0.0, 1.0));
	color        = mix(color, u_uiTintB.rgb, clamp(-differ * tint, 0.0, 1.0));

	gl_FragColor = vec4(color, covered * u_uiShape.w * v_color0.a);
}
