#include <lib/gui/ewindow.h>
#include <lib/gui/ewidgetdesktop.h>
#include <lib/driver/avcontrol.h>

#include <lib/gui/ewindowstyle.h>
#include <lib/gui/ewindowstyleskinned.h>

#include <lib/gdi/epng.h>

int eWindow::m_has_animation_mode = -1;

#include <chrono>
#include <algorithm>

DEFINE_REF(eProgressInterpolator);
DEFINE_REF(eFloatAnimation);
DEFINE_REF(ePointAnimation);
DEFINE_REF(eSizeAnimation);
DEFINE_REF(eMatrixAnimation);
DEFINE_REF(eWindowAnimationSet);

namespace {
std::map<std::string, ePtr<eWindowAnimationSet>> g_animSets;
std::string g_defaultAnimKey = eWindowAnimationManager::KEY_DISABLED;
bool g_animsEnabled = true;
bool g_widgetAnimsEnabled = false;

int64_t nowMs()
{
	using namespace std::chrono;
	return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
}

PSignal0<void> eWindowAnimationManager::defaultAnimationChanged;
PSignal0<void> eWindowAnimationManager::defaultWidgetAnimationChanged;

void eWindowAnimationManager::setAnimationSet(ePtr<eWindowAnimationSet> set)
{
	if (set)
		g_animSets[set->getKey()] = set;
}

ePtr<eWindowAnimationSet> eWindowAnimationManager::getAnimationSet(const std::string &key)
{
	auto it = g_animSets.find(key);
	if (it != g_animSets.end())
		return it->second;
	return 0;
}

PyObject *eWindowAnimationManager::getAnimations()
{
	PyObject *dict = PyDict_New();
	for (const auto &kv : g_animSets)
	{
		if (!kv.second || kv.second->isInternal())
			continue;
		PyObject *val = PyUnicode_FromString(kv.second->getName().c_str());
		PyDict_SetItemString(dict, kv.first.c_str(), val);
		Py_DECREF(val);
	}
	return dict;
}

void eWindowAnimationManager::setDefault(const std::string &key)
{
	if (g_defaultAnimKey != key)
	{
		g_defaultAnimKey = key;
		defaultAnimationChanged();
	}
}

std::string eWindowAnimationManager::getDefault()
{
	return g_defaultAnimKey;
}

void eWindowAnimationManager::setAnimationsEnabled(bool enabled)
{
	g_animsEnabled = enabled;
}

bool eWindowAnimationManager::isAnimationsEnabled()
{
	return g_animsEnabled;
}

void eWindowAnimationManager::setWidgetDefault()
{
	defaultWidgetAnimationChanged();
}

bool eWindowAnimationManager::isWidgetAnimationsEnabled()
{
	return g_widgetAnimsEnabled;
}

void eWindowAnimationManager::setWidgetAnimationsEnabled(bool enabled)
{
	g_widgetAnimsEnabled = enabled;
}

bool eWindow::setShowHideAnimation(const std::string &animation_key)
{
	m_animationKey = animation_key;
	return true;
}

void eWindow::neverAnimate()
{
	m_neverAnimate = true;
}

void eWindow::animStep()
{
	if (!m_animRunning)
		return;
	std::string key = m_animationKey.empty() ? eWindowAnimationManager::getDefault() : m_animationKey;
	ePtr<eWindowAnimationSet> set = eWindowAnimationManager::getAnimationSet(key);
	if (!set || m_animDurationMs <= 0)
	{
		m_animRunning = false;
		if (m_animHiding)
		{
			m_animHiding = false;
			eWidget::hide();
			move(m_animBasePos);
			resize(m_animBaseSize);
			hideAnimationFinished();
		}
		return;
	}

	int64_t elapsed = nowMs() - m_animStartMs;
	bool done = elapsed >= m_animDurationMs;
	if (done)
		elapsed = m_animDurationMs;

	ePtr<ePointAnimation> posAnim = m_animHiding ? set->getPosReverse() : set->getPos();
	if (posAnim)
	{
		ePoint delta = posAnim->at(elapsed, false);
		move(ePoint(m_animBasePos.x() + delta.x(), m_animBasePos.y() + delta.y()));
	}

	ePtr<eSizeAnimation> sizeAnim = m_animHiding ? set->getSizeReverse() : set->getSize();
	if (sizeAnim && m_animBaseSize.width() > 0 && m_animBaseSize.height() > 0)
	{
		eSize s = sizeAnim->at(elapsed, false);
		int nw = sizeAnim->animateW() ? std::max(1, m_animBaseSize.width() - s.width()) : m_animBaseSize.width();
		int nh = sizeAnim->animateH() ? std::max(1, m_animBaseSize.height() - s.height()) : m_animBaseSize.height();
		resize(eSize(nw, nh));
		if (sizeAnim->isCentered())
		{
			int ox = (m_animBaseSize.width() - nw) / 2;
			int oy = (m_animBaseSize.height() - nh) / 2;
			move(ePoint(m_animBasePos.x() + ox, m_animBasePos.y() + oy));
		}
	}

	ePtr<eMatrixAnimation> matAnim = m_animHiding ? set->getMatrixReverse() : set->getMatrix();
	if (matAnim && m_animBaseSize.width() > 0 && m_animBaseSize.height() > 0)
	{
		eMatrix4x4 m = matAnim->at(elapsed, false);
		float sx = std::max(0.05f, std::fabs(m.at(0, 0)));
		float sy = std::max(0.05f, std::fabs(m.at(1, 1)));
		int nw = std::max(1, static_cast<int>(m_animBaseSize.width() * sx));
		int nh = std::max(1, static_cast<int>(m_animBaseSize.height() * sy));
		int ox = (m_animBaseSize.width() - nw) / 2;
		int oy = (m_animBaseSize.height() - nh) / 2;
		resize(eSize(nw, nh));
		move(ePoint(m_animBasePos.x() + ox, m_animBasePos.y() + oy));
	}

	if (done)
	{
		m_animRunning = false;
		if (m_animHiding)
		{
			m_animHiding = false;
			eWidget::hide();
			move(m_animBasePos);
			resize(m_animBaseSize);
			hideAnimationFinished();
		}
		else
		{
			move(m_animBasePos);
			resize(m_animBaseSize);
		}
	}
	else if (m_animTimer)
	{
		m_animTimer->start(16, true);
	}
}


eWindow::eWindow(eWidgetDesktop *desktop, int z): eWidget(0)
{
	m_flags = 0;

	// check animation_mode once
	if(eWindow::m_has_animation_mode==-1) {
		if (::access("/proc/stb/fb/animation_mode", R_OK) < 0)
		{
			eDebug("[eWindow] animation mode not supported");
			m_animation_mode = 0;
			eWindow::m_has_animation_mode=0;
		}
		else {
			eDebug("[eWindow] animation mode supported");
			m_animation_mode = 0x11;
			eWindow::m_has_animation_mode=1;
		}
	}
	
	m_desktop = desktop;
		/* ask style manager for current style */
	ePtr<eWindowStyleManager> mgr;
	eWindowStyleManager::getInstance(mgr);

	ePtr<eWindowStyle> style;
	if (mgr)
		mgr->getStyle(desktop->getStyleID(), style);

		/* when there is either no style manager or no style, revert to simple style. */
	if (!style)
		style = new eWindowStyleSimple();

	setStyle(style);

	setZPosition(z); /* must be done before addRootWidget */

		/* we are the parent for the child window. */
		/* as we are in the constructor, this is thread safe. */
	m_child = this;
	m_child = new eWidget(this);
	desktop->addRootWidget(this);
}

eWindow::~eWindow()
{
	if (m_desktop->getStyleID() == 0 && eAVControl::getInstance())
		eAVControl::getInstance()->setOSDWindowVisible(this, false);
	m_desktop->removeRootWidget(this);
	m_child->destruct();
}

void eWindow::setTitle(const std::string &string)
{
	if (m_title == string)
		return;
	m_title = string;
	event(evtTitleChanged);
}

std::string eWindow::getTitle() const
{
	return m_title;
}

void eWindow::setBackgroundColor(const gRGB &col)
{
		/* set background color for child, too */
	eWidget::setBackgroundColor(col);
	m_child->setBackgroundColor(col);
}

void eWindow::setFlag(int flags)
{
	const int oldFlags = m_flags;
	m_flags |= flags;
	if (flags & (wfModal | wfModalFull))
		setModal(m_flags & wfModalFull ? 2 : 1);
	borderFlagChanged(oldFlags);
}

void eWindow::clearFlag(int flags)
{
	const int oldFlags = m_flags;
	m_flags &= ~flags;
	if (flags & (wfModal | wfModalFull))
		setModal(m_flags & wfModalFull ? 2 : (m_flags & wfModal ? 1 : 0));
	borderFlagChanged(oldFlags);
}

void eWindow::borderFlagChanged(int oldFlags)
{
	/* Relayout an already sized window (skin reload) when wfNoBorder toggles. */
	const eSize clientSize = csize();
	if (!((oldFlags ^ m_flags) & wfNoBorder) || clientSize.width() <= 0 || clientSize.height() <= 0)
		return;
	resize(clientSize);
	invalidate();
}

int eWindow::event(int event, void *data, void *data2)
{
	switch (event)
	{
	case evtWillChangeSize:
	{
		eSize &new_size = *static_cast<eSize*>(data);
		eSize &offset = *static_cast<eSize*>(data2);
		if (!(m_flags & wfNoBorder))
		{
			ePtr<eWindowStyle> style;
			if (!getStyle(style))
			{
//			eDebug("[eWindow] evtWillChangeSize to %d %d", new_size.width(), new_size.height());
				style->handleNewSize(this, new_size, offset);
			}
		}
		else
		{
			/* No decoration: drop the inset left over from a bordered layout. */
			m_child->move(ePoint(0, 0));
			m_child->resize(new_size);
		}
		break;
	}
	case evtPaint:
	{
		if (!(m_flags & wfNoBorder))
		{
			ePtr<eWindowStyle> style;
			if (!getStyle(style))
			{
				gPainter &painter = *static_cast<gPainter*>(data2);
				style->paintWindowDecoration(this, painter, m_title);
			}
		}
		return 0;
	}
	case evtTitleChanged:
			/* m_visible_region contains, in contrast to m_visible_with_childs,
			   only the decoration. though repainting the whole decoration is bad,
			   repainting the whole window is even worse. */
		invalidate(m_visible_region);
		break;
	default:
		break;
	}
	return eWidget::event(event, data, data2);
}

void eWindow::show()
{
	if (m_osdAutoHideActive && m_desktop->getStyleID() == 0 && eAVControl::getInstance())
		eAVControl::getInstance()->setOSDWindowVisible(this, true);
	if (m_animation_mode & 0x01)
		m_desktop->sendShow(position(), size());
	if (m_animTimer)
		m_animTimer->stop();
	m_animRunning = false;
	m_animHiding = false;
	std::string key = m_animationKey.empty() ? eWindowAnimationManager::getDefault() : m_animationKey;
	ePtr<eWindowAnimationSet> set = (!m_neverAnimate && eWindowAnimationManager::isAnimationsEnabled() && key != eWindowAnimationManager::KEY_DISABLED) ? eWindowAnimationManager::getAnimationSet(key) : ePtr<eWindowAnimationSet>();
	if (set && (set->getPos() || set->getSize() || set->getMatrix() || set->getAlpha()))
	{
		m_animBasePos = position();
		m_animBaseSize = size();
		int64_t dur = 0;
		if (set->getPos()) dur = std::max(dur, set->getPos()->getDuration());
		if (set->getSize()) dur = std::max(dur, set->getSize()->getDuration());
		if (set->getMatrix()) dur = std::max(dur, set->getMatrix()->getDuration());
		if (set->getAlpha()) dur = std::max(dur, set->getAlpha()->getDuration());
		if (dur > 0)
		{
			m_animDurationMs = dur;
			m_animStartMs = nowMs();
			m_animRunning = true;
			if (!m_animTimer)
			{
				m_animTimer = eTimer::create(eApp);
				CONNECT(m_animTimer->timeout, eWindow::animStep);
			}
			animStep();
		}
	}
	eWidget::show();
}

void eWindow::hide()
{
	if (m_desktop->getStyleID() == 0 && eAVControl::getInstance())
		eAVControl::getInstance()->setOSDWindowVisible(this, false);
	if (m_animation_mode & 0x10)
		m_desktop->sendHide(position(), size());
	std::string key = m_animationKey.empty() ? eWindowAnimationManager::getDefault() : m_animationKey;
	ePtr<eWindowAnimationSet> set = (!m_neverAnimate && isVisible() && eWindowAnimationManager::isAnimationsEnabled() && key != eWindowAnimationManager::KEY_DISABLED) ? eWindowAnimationManager::getAnimationSet(key) : ePtr<eWindowAnimationSet>();
	if (set && (set->getPosReverse() || set->getSizeReverse() || set->getMatrixReverse() || set->getAlphaReverse()))
	{
		if (!m_animRunning)
		{
			m_animBasePos = position();
			m_animBaseSize = size();
		}
		int64_t dur = 0;
		if (set->getPosReverse()) dur = std::max(dur, set->getPosReverse()->getDuration());
		if (set->getSizeReverse()) dur = std::max(dur, set->getSizeReverse()->getDuration());
		if (set->getMatrixReverse()) dur = std::max(dur, set->getMatrixReverse()->getDuration());
		if (set->getAlphaReverse()) dur = std::max(dur, set->getAlphaReverse()->getDuration());
		if (dur > 0)
		{
			m_animHiding = true;
			m_animDurationMs = dur;
			m_animStartMs = nowMs();
			m_animRunning = true;
			if (!m_animTimer)
			{
				m_animTimer = eTimer::create(eApp);
				CONNECT(m_animTimer->timeout, eWindow::animStep);
			}
			animStep();
			return;
		}
	}
	eWidget::hide();
	hideAnimationFinished();
}

void eWindow::setOSDAutoHideActive(bool active)
{
	m_osdAutoHideActive = active;
	if (m_desktop->getStyleID() == 0 && eAVControl::getInstance())
		eAVControl::getInstance()->setOSDWindowVisible(this, active && isVisible());
}

void eWindow::setAnimationMode(int mode)
{ 
	/*
	 * 0x00 = animation off
	 * 0x01 = show on
	 * 0x10 = hide on
	 * 0x11 = animation on
	 */
	m_animation_mode = (eWindow::m_has_animation_mode==1) ? mode : 0;
}

void eWindow::setBackgroundGradient(const gRGB &startcolor, const gRGB &midcolor, const gRGB &endcolor, uint8_t direction, bool alphablend)
{
	/* set background gradient for child, too */
	eWidget::setBackgroundGradient(startcolor, midcolor, endcolor, direction, alphablend);
	m_child->setBackgroundGradient(startcolor, midcolor, endcolor, direction, alphablend);
}

void eWindow::setCornerRadius(int radius, uint8_t edges)
{
	/* set corner radius for child, too */
	eWidget::setCornerRadius(radius, edges);
	m_child->setCornerRadius(radius, edges);
}
