$input v_texcoord0, v_color0

#include <bgfx_shader.sh>

// One direction of a Gaussian blur: seventeen taps, spread further apart as the blur gets wider.
SAMPLER2D(s_texColor, 0);
uniform vec4 u_uiBlur; // xy: one tap's step in texture coordinates, z: sigma in steps

void main()
{
	vec3 total   = vec3_splat(0.0);
	float weight = 0.0;
	for (int i = -8; i <= 8; ++i)
	{
		float offset = float(i);
		float part   = exp(-0.5 * offset * offset / (u_uiBlur.z * u_uiBlur.z));
		total += texture2D(s_texColor, v_texcoord0 + u_uiBlur.xy * offset).rgb * part;
		weight += part;
	}
	gl_FragColor = vec4(total / weight, 1.0);
}
