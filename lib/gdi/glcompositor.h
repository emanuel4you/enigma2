#ifndef __lib_gdi_glcompositor_h
#define __lib_gdi_glcompositor_h

#include <lib/gdi/color.h>
#include <lib/gdi/erect.h>
#include <lib/gdi/gpixmap.h>
#include <lib/gdi/region.h>

#include <EGL/egl.h>
#include <EGL/fbdev_window.h>
#include <GLES2/gl2.h>

#include <map>
#include <mutex>
#include <vector>

struct gGLRectCmd
{
	eRect rect;
	gRGB color0;
	gRGB color1;
	gRGB color2;
	int numColors = 1;
	int gradDir = 0;
	float radius = 0.0f;
	int cornerEdges = 15;
	float borderWidth = 0.0f;
	gRGB borderColor;
	float alpha = 1.0f;
	int zOrder = 0;
	uint64_t seq = 0;
};

struct gGLLayer
{
	uintptr_t key;
	gUnmanagedSurface *surface;
	ePoint position;
	eSize size;
	gRegion dirty;
	float alpha;
	int zPosition;
};

class gGLCompositor
{
public:
	static gGLCompositor *getInstance();

	bool init(int width, int height);
	void shutdown();
	bool isActive() const { return m_initialized; }
	bool hasActiveLayers() const;

	void removeLayer(uintptr_t key);
	void upsertLayerWidgetRect(uintptr_t layerKey, uintptr_t widgetKey, const gGLRectCmd &cmd);
	void removeWidgetRect(uintptr_t widgetKey);
	void clearAllRects();
	void beginFrame();
	void enqueueFrameRect(const gGLRectCmd &cmd);
	void compositeLayers(const std::vector<gGLLayer> &layers, bool swap = true);
	void setPendingDirtyRegion(const gRegion &dirty);
	gRegion consumePendingDirtyRegion();
	void blitSurface(gUnmanagedSurface *surface, const gRegion &dirty, bool swap = true);
	void drawRoundedRect(const gGLRectCmd &cmd);
	void swapBuffers();
	bool readPixelsBGRA(void *dst, int width, int height, int stride);

	int width() const { return m_width; }
	int height() const { return m_height; }

private:
	gGLCompositor();
	~gGLCompositor();

	struct TextureTile
	{
		GLuint tex = 0;
		int x = 0;
		int y = 0;
		int w = 0;
		int h = 0;
	};

	struct TextureEntry
	{
		int totalWidth = 0;
		int totalHeight = 0;
		const void *lastDataPtr = nullptr;
		std::vector<TextureTile> tiles;
	};

	bool compileShaders();
	GLuint compileShader(GLenum type, const char *src);
	void freeTextureEntry(TextureEntry &entry);
	void uploadSurface(TextureEntry &entry, gUnmanagedSurface *surface, const gRegion &dirty);
	void drawQuad(GLuint tex, int x, int y, int w, int h, float alpha);

	static gGLCompositor *m_instance;
	mutable std::recursive_mutex m_mutex;

	bool m_initialized = false;
	bool m_has_layers = false;
	int m_width = 0;
	int m_height = 0;
	int m_fb_width = 0;
	int m_fb_height = 0;
	gRegion m_pending_dirty;
	GLint m_max_tex_size = 2048;

	EGLDisplay m_display = EGL_NO_DISPLAY;
	EGLSurface m_surface = EGL_NO_SURFACE;
	EGLContext m_context = EGL_NO_CONTEXT;
	fbdev_window m_native_window = { 0, 0 };

	GLuint m_program = 0;
	GLint m_attr_pos = -1;
	GLint m_attr_uv = -1;
	GLint m_uni_rect = -1;
	GLint m_uni_screen = -1;
	GLint m_uni_alpha = -1;
	GLint m_uni_tex = -1;

	GLuint m_rect_program = 0;
	GLint m_rattr_pos = -1;
	GLint m_rattr_uv = -1;
	GLint m_runi_rect = -1;
	GLint m_runi_screen = -1;
	GLint m_runi_color0 = -1;
	GLint m_runi_color1 = -1;
	GLint m_runi_color2 = -1;
	GLint m_runi_params = -1;
	GLint m_runi_borderColor = -1;
	GLint m_runi_alpha = -1;

	std::map<uintptr_t, TextureEntry> m_textures;
	std::map<uintptr_t, std::map<uintptr_t, gGLRectCmd> > m_widget_rects;
	std::vector<gGLRectCmd> m_frame_rects;
};

#endif
