#include "UIBackdropBlur.h"

#include <algorithm>
#include <cstring>

#include "Engine/Renderer/EmbeddedShaders.h"
#include "Engine/Renderer/GraphicsDevice.h"
#include "Engine/Renderer/QuadVertex.h"

static constexpr uint64_t kClampSampling = BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;

void Struktur::Renderer::UIBackdropBlur::Initialise(GraphicsDevice& device)
{
	m_copyView    = device.AddView(GraphicsDevice::ViewTarget::Own);
	m_halfView    = device.AddView(GraphicsDevice::ViewTarget::Own);
	m_quarterView = device.AddView(GraphicsDevice::ViewTarget::Own);
	m_acrossView  = device.AddView(GraphicsDevice::ViewTarget::Own);
	m_downView    = device.AddView(GraphicsDevice::ViewTarget::Own);
	m_sampler     = bgfx::createUniform("s_texColor", bgfx::UniformType::Sampler);
	m_blurUniform = bgfx::createUniform("u_uiBlur", bgfx::UniformType::Vec4);
	m_layout.begin()
	    .add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float)
	    .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
	    .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
	    .end();
}

void Struktur::Renderer::UIBackdropBlur::Shutdown(GraphicsDevice& device)
{
	if (m_capturing)
	{
		device.SetSceneCapture(BGFX_INVALID_HANDLE);
		m_capturing = false;
	}
	DestroyTargets();
	if (bgfx::isValid(m_sampler))
	{
		bgfx::destroy(m_sampler);
		m_sampler = BGFX_INVALID_HANDLE;
	}
	if (bgfx::isValid(m_blurUniform))
	{
		bgfx::destroy(m_blurUniform);
		m_blurUniform = BGFX_INVALID_HANDLE;
	}
}

bgfx::TextureHandle Struktur::Renderer::UIBackdropBlur::GetSceneTexture() const
{
	return bgfx::getTexture(m_scene.frameBuffer);
}

bgfx::TextureHandle Struktur::Renderer::UIBackdropBlur::Update(GraphicsDevice& device, bool wanted, float sigma,
                                                               float referenceHeight)
{
	uint16_t width                            = 0;
	uint16_t height                           = 0;
	const bgfx::FrameBufferHandle finalTarget = device.GetFinalTarget(width, height);
	if (!wanted || width < 4 || height < 4)
	{
		if (m_capturing)
		{
			device.SetSceneCapture(BGFX_INVALID_HANDLE);
			m_capturing = false;
		}
		return BGFX_INVALID_HANDLE;
	}

	const bool resized = m_scene.width != width || m_scene.height != height;
	if (!m_capturing || resized)
	{
		if (resized)
		{
			DestroyTargets();
			CreateTargets(width, height);
		}
		device.SetSceneCapture(m_scene.frameBuffer);
		m_capturing = true;
		return BGFX_INVALID_HANDLE;
	}

	const bgfx::TextureHandle scene = bgfx::getTexture(m_scene.frameBuffer);
	Pass(m_copyView, finalTarget, width, height, scene, "uiBlit");
	Pass(m_halfView, m_half.frameBuffer, m_half.width, m_half.height, scene, "uiBlit");
	Pass(m_quarterView, m_quarter.frameBuffer, m_quarter.width, m_quarter.height, bgfx::getTexture(m_half.frameBuffer),
	     "uiBlit");

	// Sigma in the quarter-size picture's own pixels. Past 4 the taps spread out instead of adding more of them.
	const float texelSigma = std::max(sigma * height / std::max(referenceHeight, 1.0f) * 0.25f, 0.5f);
	const float step       = std::max(texelSigma / 4.0f, 1.0f);
	const float across[4]  = {step / m_quarter.width, 0.0f, texelSigma / step, 0.0f};
	bgfx::setUniform(m_blurUniform, across);
	Pass(m_acrossView, m_scratch.frameBuffer, m_scratch.width, m_scratch.height,
	     bgfx::getTexture(m_quarter.frameBuffer), "uiBlur");
	const float down[4] = {0.0f, step / m_quarter.height, texelSigma / step, 0.0f};
	bgfx::setUniform(m_blurUniform, down);
	Pass(m_downView, m_quarter.frameBuffer, m_quarter.width, m_quarter.height, bgfx::getTexture(m_scratch.frameBuffer),
	     "uiBlur");

	return bgfx::getTexture(m_quarter.frameBuffer);
}

void Struktur::Renderer::UIBackdropBlur::CreateTargets(uint16_t width, uint16_t height)
{
	const bgfx::TextureHandle sceneTextures[2] = {
	    bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::BGRA8, BGFX_TEXTURE_RT | kClampSampling),
	    bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::D24S8, BGFX_TEXTURE_RT_WRITE_ONLY)};
	m_scene = {bgfx::createFrameBuffer(2, sceneTextures, true), width, height};

	const uint16_t halfWidth     = static_cast<uint16_t>(width / 2);
	const uint16_t halfHeight    = static_cast<uint16_t>(height / 2);
	const uint16_t quarterWidth  = static_cast<uint16_t>(width / 4);
	const uint16_t quarterHeight = static_cast<uint16_t>(height / 4);
	m_half                       = {BGFX_INVALID_HANDLE, halfWidth, halfHeight};
	m_quarter                    = {BGFX_INVALID_HANDLE, quarterWidth, quarterHeight};
	m_scratch                    = {BGFX_INVALID_HANDLE, quarterWidth, quarterHeight};
	Target* const smaller[]      = {&m_half, &m_quarter, &m_scratch};
	for (Target* target : smaller)
	{
		target->frameBuffer = bgfx::createFrameBuffer(target->width, target->height, bgfx::TextureFormat::BGRA8,
		                                              BGFX_TEXTURE_RT | kClampSampling);
	}
}

void Struktur::Renderer::UIBackdropBlur::DestroyTargets()
{
	Target* const targets[] = {&m_scene, &m_half, &m_quarter, &m_scratch};
	for (Target* target : targets)
	{
		if (bgfx::isValid(target->frameBuffer))
		{
			bgfx::destroy(target->frameBuffer);
		}
		*target = Target{};
	}
}

void Struktur::Renderer::UIBackdropBlur::Pass(bgfx::ViewId view, bgfx::FrameBufferHandle target, uint16_t width,
                                              uint16_t height, bgfx::TextureHandle source, const char* program)
{
	bgfx::setViewFrameBuffer(view, target);
	bgfx::setViewRect(view, 0, 0, width, height);

	if (bgfx::getAvailTransientVertexBuffer(3, m_layout) < 3)
	{
		return;
	}
	bgfx::TransientVertexBuffer buffer;
	bgfx::allocTransientVertexBuffer(&buffer, 3, m_layout);
	// One triangle big enough to cover the view. Texture rows run downwards except on OpenGL.
	const bool bottomUp       = bgfx::getCaps()->originBottomLeft;
	const float corners[3][2] = {{-1.0f, -1.0f}, {3.0f, -1.0f}, {-1.0f, 3.0f}};
	QuadVertex vertices[3];
	for (int i = 0; i < 3; ++i)
	{
		const float x = corners[i][0];
		const float y = corners[i][1];
		vertices[i]   = {x, y, (x + 1.0f) * 0.5f, bottomUp ? (y + 1.0f) * 0.5f : (1.0f - y) * 0.5f, 0xffffffffu};
	}
	std::memcpy(buffer.data, vertices, sizeof(vertices));

	bgfx::setVertexBuffer(0, &buffer);
	bgfx::setTexture(0, m_sampler, source, kClampSampling);
	bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
	bgfx::submit(view, GetEmbeddedProgram(program));
}
