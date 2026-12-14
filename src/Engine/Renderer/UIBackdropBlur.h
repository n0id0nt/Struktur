#pragma once

#include <bgfx/bgfx.h>

#include <cstdint>

namespace Struktur
{
namespace Renderer
{
class GraphicsDevice;

// The blurred copy of the game's picture that UI::UIBackdrop elements show. While something wants it, the game's
// views draw into an off-screen buffer (GraphicsDevice::SetSceneCapture); these passes copy that to where it would
// have gone, shrink it to a quarter and blur the small copy with a two-direction Gaussian. Nothing wanting it costs
// nothing: the views draw straight to the screen again.
class UIBackdropBlur
{
public:
	// Adds its views. Call once, before the UI's own view is added.
	void Initialise(GraphicsDevice& device);
	void Shutdown(GraphicsDevice& device);

	// Call once a frame, after the game's views have been submitted. `wanted` is whether anything will show the
	// blurred picture, `sigma` the blur's standard deviation in the UI's pixels, on a screen `referenceHeight` of them
	// tall. Returns the blurred texture to draw with this frame, or an invalid handle while there is none - the first
	// frame something asks, since the game has already drawn past the capture buffer.
	bgfx::TextureHandle Update(GraphicsDevice& device, bool wanted, float sigma, float referenceHeight);

	// The unblurred picture, full size. Only valid to draw with when Update returned a texture this frame.
	bgfx::TextureHandle GetSceneTexture() const;

private:
	struct Target
	{
		bgfx::FrameBufferHandle frameBuffer = BGFX_INVALID_HANDLE;
		uint16_t width                      = 0;
		uint16_t height                     = 0;
	};

	void CreateTargets(uint16_t width, uint16_t height);
	void DestroyTargets();
	// Draws `source` over the whole of `target` with an embedded program.
	void Pass(bgfx::ViewId view, bgfx::FrameBufferHandle target, uint16_t width, uint16_t height,
	          bgfx::TextureHandle source, const char* program);

	bgfx::ViewId m_copyView    = 0;
	bgfx::ViewId m_halfView    = 0;
	bgfx::ViewId m_quarterView = 0;
	bgfx::ViewId m_acrossView  = 0;
	bgfx::ViewId m_downView    = 0;

	Target m_scene;  // the game's picture, at full size with a depth buffer
	Target m_half;
	Target m_quarter;  // blurred in the end
	Target m_scratch;  // blurred across only

	bgfx::UniformHandle m_sampler     = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle m_blurUniform = BGFX_INVALID_HANDLE;
	bgfx::VertexLayout m_layout;
	bool m_capturing = false;
};
}  // namespace Renderer
}  // namespace Struktur
