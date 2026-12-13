$input v_texcoord0, v_color0

#include <bgfx_shader.sh>

SAMPLER2D(s_texColor, 0);

// A straight copy. Sampled with linear filtering at half size it averages each 2x2 block.
void main()
{
	gl_FragColor = vec4(texture2D(s_texColor, v_texcoord0).rgb, 1.0);
}
