#ifndef __lib_gui_ewindow_h
#define __lib_gui_ewindow_h

#include <lib/gui/ewidget.h>
#include <lib/gui/ewindowstyle.h>
#include <lib/gui/ewindowanimation.h>
#include <lib/base/ebase.h>

class eWidgetDesktop;

class eWindow: public eWidget
{
	friend class eWindowStyle;
public:
	eWindow(eWidgetDesktop *desktop, int z = 0);
	~eWindow();
	void setTitle(const std::string &string);
	std::string getTitle() const;
	eWidget *child() { return m_child; }
	void show();
	void hide();
	void setOSDAutoHideActive(bool active);

	enum {
		wfNoBorder = 1,
		wfModal = 2,
		wfModalFull = 4,
	};

	void setBackgroundColor(const gRGB &col) override;
	void setBackgroundGradient(const gRGB &startcolor, const gRGB &midcolor, const gRGB &endcolor, uint8_t direction, bool alphablend);
	void setCornerRadius(int radius, uint8_t edges);

	void setFlag(int flags);
	void clearFlag(int flags);
	void setAnimationMode(int mode);
	PSignal0<void> hideAnimationFinished;
	bool setShowHideAnimation(const std::string &animation_key);
	void neverAnimate();
protected:
	enum eWindowEvents
	{
		evtTitleChanged = evtUserWidget,
	};
	int event(int event, void *data=0, void *data2=0);
private:
	void borderFlagChanged(int oldFlags);
	std::string m_title;
	eWidget *m_child;
	int m_flags;
	bool m_osdAutoHideActive = false;
	eWidgetDesktop *m_desktop;
	int m_animation_mode;
	static int m_has_animation_mode;
	std::string m_animationKey;
	bool m_neverAnimate = false;
	bool m_animHiding = false;
	bool m_animRunning = false;
	int64_t m_animStartMs = 0;
	int64_t m_animDurationMs = 0;
	ePoint m_animBasePos;
	eSize m_animBaseSize;
	ePtr<eTimer> m_animTimer;
	void animStep();
};

#endif
